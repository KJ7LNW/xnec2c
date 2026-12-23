/*
 * deck_step_diag.c - errors and warnings one frequency step's computation raises
 *
 * The process computing a step fills its record with numbers alone; the GTK
 * main thread turns them into run problems.  One row covers each range of
 * contiguous steps raising a message over the same contiguous segments, or at
 * one other structure location, naming the range's frequencies and the lowest
 * and highest of each value.
 */

#include "deck_step_diag.h"
#include "deck_text.h"
#include "../shared.h"

/* Severity and text of one message; the format takes each of the diagnostic's
 * values in order as a string, its lowest and highest over the steps covered */
typedef struct
{
  deck_severity_t  severity;
  const char      *format;

  /* Significant digits each value shows, ended by 0 */
  int              digits[STEP_DIAG_VALUES + 1];
} step_message_t;

/* Contiguous sweep steps of one FR card that raised one message over the same
 * segments, or at one other structure location, listed as one run problem */
struct deck_step_range
{
  step_msg_t          msg;

  /* The location raising it, the lowest one of a range of segments, and the
   * segments covered, none for a location naming no segment */
  deck_locus_t        locus;
  deck_segment_span_t segments;

  /* Steps by 0-based index */
  deck_span_t         span;

  deck_value_range_t  values[STEP_DIAG_VALUES];

  /* The console holds a line showing the row's text as it stands */
  gboolean            printed;
};

/* Test of a listed range against another range */
typedef gboolean (*step_range_match_t)( const deck_step_range_t *listed,
    const deck_step_range_t *range );

/* Counts, tags and positions show every digit of an int */
static const step_message_t step_messages[STEP_MSG_COUNT] =
{
  [STEP_MSG_JOINT_ONE_WAY] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Segment joined one way: tag %s segment %s joins one that does not "
      "join back, their ends must coincide"),
    .digits   = { 10, 10 },
  },
  [STEP_MSG_MATRIX_SINGULAR] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Matrix singular: coincident segments or conflicting network cards "
      "cause this"),
  },
  [STEP_MSG_SOMMERFELD_DIVERGED] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Sommerfeld ground did not converge: dielectric constant is %s, "
      "conductivity %s S/m, IPERF 0 avoids this integral"),
    .digits   = { 4, 4 },
  },
  [STEP_MSG_LOAD_UNMATCHED] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Load (LD) matches no segment: sets tag %s segments %s to %s, "
      "the structure holds %s segments"),
    .digits   = { 10, 10, 10, 10 },
  },
  [STEP_MSG_INTERNAL] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Computation stopped: an xnec2c internal check failed"),
  },
  [STEP_MSG_UNLISTED] =
  {
    .severity = DECK_WARNING,
    /* xgettext:c-format */
    .format   = N_("Run problems not itemized: %s"),
    .digits   = { 10 },
  },
  [STEP_MSG_BEAM_OFF_AXIS] =
  {
    .severity = DECK_WARNING,
    /* xgettext:c-format */
    .format   = N_("Beam outside XY plane: gain peaks at θ = %s°, expected within "
      "%s° of 90° for antenna temperature"),
    .digits   = { 4, 4 },
  },
  [STEP_MSG_GAIN_EXCESS] =
  {
    .severity = DECK_WARNING,
    /* xgettext:c-format */
    .format   = N_("Average gain above lossless bound: is %s, expected at most %s"),
    .digits   = { 5, 5 },
  },
  [STEP_MSG_INTEGRAL_UNCONVERGED] =
  {
    .severity = DECK_WARNING,
    /* xgettext:c-format */
    .format   = N_("Field integral did not converge: a wire, field point or ground is "
      "too close to tag %s segment %s"),
    .digits   = { 10, 10 },
  },
  [STEP_MSG_PIVOT_SEGMENT] =
  {
    .severity = DECK_WARNING,
    /* xgettext:c-format */
    .format   = N_("Matrix nearly singular: pivot is %s, expected at least %s, first "
      "seen at tag %s segment %s, nearly coincident wires or patches cause this"),
    .digits   = { 3, 3, 10, 10 },
  },
  [STEP_MSG_PIVOT_PATCH] =
  {
    .severity = DECK_WARNING,
    /* xgettext:c-format */
    .format   = N_("Matrix nearly singular: pivot is %s, expected at least %s, first "
      "seen at the patch centered at (%s, %s, %s) m, nearly coincident wires or "
      "patches cause this"),
    .digits   = { 3, 3, 4, 4, 4 },
  },
};

/**
 * step_locus_same() - report whether two structure locations are one
 * @a: structure location
 * @b: structure location
 *
 * Return: TRUE when kind, element and part all match
 */
static gboolean
step_locus_same( const deck_locus_t *a, const deck_locus_t *b )
{
  return( (a->kind == b->kind) && (a->index == b->index) &&
      (a->partner == b->partner) &&
      (a->part == b->part) );
}

/**
 * step_diag_slot_takes() - report whether a record slot takes a diagnostic
 * @slot: record slot
 * @diag: diagnostic raised
 *
 * Return: TRUE when @slot is empty or holds the same message at the same
 * structure location
 */
static gboolean
step_diag_slot_takes( const step_diag_t *slot, const step_diag_t *diag )
{
  return( (slot->count == 0) ||
      ((slot->msg == diag->msg) &&
       step_locus_same(&slot->locus, &diag->locus)) );
}

/**
 * step_diags_failed() - report whether an error voided a step's result
 * @diags: the step's record
 *
 * Return: TRUE when @diags holds an error
 */
gboolean
step_diags_failed( const freq_step_diags_t *diags )
{
  return( diags->items[0].count > 0 );
}

/**
 * step_diags_empty() - report whether a step raised no diagnostic
 * @diags: the step's record
 *
 * Return: TRUE when @diags holds neither an error nor a warning
 */
gboolean
step_diags_empty( const freq_step_diags_t *diags )
{
  return( !step_diags_failed(diags) && (diags->items[1].count == 0) );
}

/**
 * step_diags_add() - record a diagnostic a frequency step raised
 * @diags: the step's record
 * @diag: diagnostic raised, its count unset
 *
 * A message the step already raised at the same location adds to that slot's
 * count.  The first error takes slot 0, which no warning fills, and a
 * diagnostic finding no free slot adds to the unlisted count.
 */
void
step_diags_add( freq_step_diags_t *diags, const step_diag_t *diag )
{
  gboolean error = (step_messages[diag->msg].severity == DECK_ERROR);
  int idx = (error || step_diags_failed(diags)) ? 0 : 1;

  /* Slots fill in order, so a slot holding the message precedes every empty one */
  while( (idx < STEP_DIAG_SLOTS) &&
      !step_diag_slot_takes(&diags->items[idx], diag) )
    idx++;

  if( idx == STEP_DIAG_SLOTS )
    diags->unlisted++;
  else if( diags->items[idx].count > 0 )
    diags->items[idx].count++;
  else
  {
    /* Fill the empty slot */
    diags->items[idx] = *diag;
    diags->items[idx].count = 1;
  }
}

/**
 * step_range_init() - give the range holding one step's diagnostic
 * @diag: diagnostic the current model raised
 * @fstep: step that raised it
 *
 * Return: the range, no console line showing it
 */
static deck_step_range_t
step_range_init( const step_diag_t *diag, int fstep )
{
  deck_step_range_t range = { .msg = diag->msg, .locus = diag->locus,
    .segments = deck_locus_segments( diag->locus ),
    .span = { .first = fstep, .last = fstep } };

  deck_value_ranges_init( range.values, diag->values,
      step_messages[diag->msg].digits );

  return( range );
}

/**
 * step_range_widen() - extend a range over another it joins
 * @range: range extended
 * @other: range joining it, by its steps or by its segments
 */
static void
step_range_widen( deck_step_range_t *range, const deck_step_range_t *other )
{
  if( other->segments.positions.first < range->segments.positions.first )
    range->locus = other->locus;
  else
  {
    /* The range's location already names the lowest segment */
  }

  deck_span_widen( &range->segments.positions, &other->segments.positions );
  deck_span_widen( &range->span, &other->span );
  deck_value_ranges_widen( range->values, other->values,
      step_messages[range->msg].digits );
}

/**
 * step_ranges_same() - report whether two ranges hold one problem
 * @listed: range
 * @range: range
 *
 * Return: TRUE when both raised one message over the same segments, or at one
 * other structure location
 */
static gboolean
step_ranges_same( const deck_step_range_t *listed, const deck_step_range_t *range )
{
  return( (listed->msg == range->msg) &&
      step_locus_same(&listed->locus, &range->locus) &&
      (listed->segments.positions.last == range->segments.positions.last) );
}

/**
 * step_ranges_neighbor() - report whether two ranges of one step cover
 * neighboring segments
 * @a: range
 * @b: range
 *
 * Return: TRUE when both raised one message at one part of segments that the
 * same cards built under one tag, with none between them
 */
static gboolean
step_ranges_neighbor( const deck_step_range_t *a, const deck_step_range_t *b )
{
  return( (a->msg == b->msg) && (a->locus.kind == b->locus.kind) &&
      (a->locus.part == b->locus.part) &&
      (a->segments.positions.first > 0) &&
      deck_segment_spans_join(&a->segments, &b->segments) );
}

/**
 * step_ranges_neighbor_seek() - find a step's first range neighboring another
 * @ranges: ranges of the step
 * @count: number of @ranges
 * @idx: range the search starts at
 * @range: range tested against
 *
 * Return: the range's index, or @count when none from @idx on neighbors @range
 */
static int
step_ranges_neighbor_seek( const deck_step_range_t *ranges, int count, int idx,
    const deck_step_range_t *range )
{
  while( (idx < count) && !step_ranges_neighbor(&ranges[idx], range) )
    idx++;

  return( idx );
}

/**
 * step_ranges_gather() - add a diagnostic to the ranges of its step
 * @ranges: ranges of the step, holding room for one more
 * @count: number of @ranges
 * @diag: diagnostic
 * @fstep: the step
 *
 * A diagnostic naming a segment widens the range its segment neighbors,
 * whatever order the step raised them in; every other one adds a range.
 *
 * Return: the number of ranges the step now holds
 */
static int
step_ranges_gather( deck_step_range_t *ranges, int count,
    const step_diag_t *diag, int fstep )
{
  deck_step_range_t range = step_range_init( diag, fstep );
  int idx = step_ranges_neighbor_seek( ranges, count, 0, &range );

  if( idx == count )
    ranges[count++] = range;
  else
  {
    int next;

    step_range_widen( &ranges[idx], &range );

    /* A segment standing between two ranges joins them */
    next = step_ranges_neighbor_seek( ranges, count, idx + 1, &ranges[idx] );
    if( next < count )
    {
      step_range_widen( &ranges[idx], &ranges[next] );
      count--;
      memmove( &ranges[next], &ranges[next + 1],
          (size_t)(count - next) * sizeof(*ranges) );
    }
    else
    {
      /* No other range reaches the segment */
    }
  }

  return( count );
}

/**
 * step_ranges_join() - report whether two ranges list as one row
 * @listed: range
 * @range: range
 *
 * Return: TRUE when both hold one problem, and one FR card sweeps their steps
 * with none between them
 */
static gboolean
step_ranges_join( const deck_step_range_t *listed, const deck_step_range_t *range )
{
  return( step_ranges_same(listed, range) &&
      deck_spans_join(&listed->span, &range->span) &&
      (freq_step_card(listed->span.first) == freq_step_card(range->span.first)) );
}

/**
 * step_range_follows() - report whether a listed range follows another range of
 * its problem
 * @listed: listed range
 * @range: range
 *
 * Return: TRUE when both hold one problem and @listed covers the later steps
 */
static gboolean
step_range_follows( const deck_step_range_t *listed, const deck_step_range_t *range )
{
  return( step_ranges_same(listed, range) &&
      (listed->span.first > range->span.first) );
}

/**
 * step_range_seek() - find the first listed range passing a test
 * @list: problem list
 * @row: row the search starts at
 * @match: test each listed range takes against @range
 * @range: range tested against
 *
 * Return: the row, or @list's count when no row from @row on passes
 */
static int
step_range_seek( const deck_problems_t *list, int row, step_range_match_t match,
    const deck_step_range_t *range )
{
  int count = mem_array_count( list->items );

  while( (row < count) && !((list->items[row].steps != NULL) &&
        match(list->items[row].steps, range)) )
    row++;

  return( row );
}

/**
 * step_range_text() - compose a range's one-line problem text
 * @range: range of steps
 * @low_mhz: frequency of its first step
 * @high_mhz: frequency of its last step
 *
 * Return: the translated text naming the frequencies last, and telling when
 * several steps are every step of the sweep; released with g_free()
 */
static gchar *
step_range_text( const deck_step_range_t *range, double low_mhz, double high_mhz )
{
  const step_message_t *message = &step_messages[range->msg];
  const deck_span_t *span = &range->span;
  gchar *args[STEP_DIAG_VALUES] = { NULL };
  gchar *stated, *detail, *text;

  _Static_assert( G_N_ELEMENTS(args) == 5,
      "the format call below passes each string of args" );

  for( int idx = 0; message->digits[idx] > 0; idx++ )
    args[idx] = deck_value_range_text( &range->values[idx], message->digits[idx] );

  stated = g_strdup_printf( _(message->format),
      args[0], args[1], args[2], args[3], args[4] );

  /* The cards that copied a faulty element stand ahead of the frequencies */
  detail = deck_locus_text( range->locus, stated );
  g_free( stated );

  if( span->first == span->last )
    text = g_strdup_printf( _("%s, at %.3f MHz"), detail, low_mhz );
  else if( (span->first == 0) && (span->last == calc_data.steps_total - 1) )
    text = g_strdup_printf( _("%s, at %.3f–%.3f MHz (all steps)"), detail,
        low_mhz, high_mhz );
  else
  {
    /* Name a part of the sweep by both its ends */
    text = g_strdup_printf( _("%s, at %.3f–%.3f MHz"), detail, low_mhz,
        high_mhz );
  }

  for( int idx = 0; idx < STEP_DIAG_VALUES; idx++ )
    g_free( args[idx] );
  g_free( detail );

  return( text );
}

/**
 * step_range_sweep_text() - compose the problem text of a range of the current
 * model's sweep steps
 * @range: range of steps
 *
 * Return: the translated text; released with g_free()
 */
static gchar *
step_range_sweep_text( const deck_step_range_t *range )
{
  return( step_range_text(range, save.freq[range->span.first],
        save.freq[range->span.last]) );
}

/**
 * step_range_print() - print a listed range's console line
 * @problem: run problem holding a range
 */
static void
step_range_print( deck_problem_t *problem )
{
  deck_problem_print( problem );
  problem->steps->printed = TRUE;
}

/**
 * step_range_insert() - list a range joining no listed one as its own row
 * @list: problem list receiving it
 * @range: range of steps
 *
 * The rows of one problem stand in step order, whatever order their steps land
 * in.  A problem's first row prints as it lands; step_ranges_print() prints its
 * others once the steps between them can no longer land.
 */
static void
step_range_insert( deck_problems_t *list, const deck_step_range_t *range )
{
  deck_address_t address = deck_locus_resolve( range->locus );
  gboolean listed = step_range_seek( list, 0, step_ranges_same, range ) <
    mem_array_count( list->items );
  int row = step_range_seek( list, 0, step_range_follows, range );
  deck_problem_t *problem = deck_problem_insert( list, row,
      &(deck_problem_t){ .severity = step_messages[range->msg].severity,
        .card = address.card, .field = address.field } );
  gchar *text = step_range_sweep_text( range );

  mem_new( &problem->steps );
  *problem->steps = *range;
  deck_problem_text_set( problem, "%s", text );
  g_free( text );

  if( !listed )
    step_range_print( problem );
  else
  {
    /* The problem's first row told the console of it */
  }
}

/**
 * step_range_extend() - extend a listed range over another it joins
 * @list: problem list holding the listed range
 * @row: row of the listed range
 * @range: range joining it
 */
static void
step_range_extend( deck_problems_t *list, int row, const deck_step_range_t *range )
{
  deck_step_range_t *steps = list->items[row].steps;
  gchar *text;
  int next;

  step_range_widen( steps, range );

  /* A step filling the gap between two rows joins them */
  next = step_range_seek( list, row + 1, step_ranges_join, steps );
  if( next < mem_array_count(list->items) )
  {
    step_range_widen( steps, list->items[next].steps );
    deck_problem_remove( list, next );
  }
  else
  {
    /* No other row reaches the range */
  }

  text = step_range_sweep_text( steps );
  if( strcmp(text, list->items[row].text) != 0 )
  {
    deck_problem_text_set( &list->items[row], "%s", text );
    steps->printed = FALSE;
  }
  else
  {
    /* A step computed again to the same values leaves the row unchanged */
  }
  g_free( text );
}

/**
 * step_ranges_print() - print each row of steps whose text the console lacks
 * @list: problem list
 *
 * A sweep calls it once it ends, complete or stopped, so a range prints as it
 * stands then rather than once per step joining it.  A check changing a row
 * outside a sweep and a failed batch run quitting ahead of the sweep's end each
 * call it for themselves.
 */
void
step_ranges_print( deck_problems_t *list )
{
  for( int row = 0; row < mem_array_count(list->items); row++ )
  {
    deck_problem_t *problem = &list->items[row];

    if( (problem->steps == NULL) || problem->steps->printed ) continue;

    step_range_print( problem );
  }
}

/**
 * step_range_report() - list a range of one frequency step as a problem
 * @list: problem list receiving it
 * @range: range covering the step alone
 * @freq_mhz: frequency of the step
 *
 * A sweep step joins the row its steps reach.  The slot past the sweep holds
 * whichever frequency the user selected last, so each of its frequencies lists
 * as its own row.
 */
static void
step_range_report( deck_problems_t *list, const deck_step_range_t *range,
    double freq_mhz )
{
  if( range->span.first < calc_data.steps_total )
  {
    int row = step_range_seek( list, 0, step_ranges_join, range );

    if( row < mem_array_count(list->items) )
      step_range_extend( list, row, range );
    else
      step_range_insert( list, range );
  }
  else
  {
    /* List the selected frequency alone */
    deck_address_t address = deck_locus_resolve( range->locus );
    gchar *text = step_range_text( range, freq_mhz, freq_mhz );

    deck_problem_add( list, address.card, step_messages[range->msg].severity,
        address.field, "%s", text );
    g_free( text );
  }
}

/**
 * step_diag_report() - list one diagnostic of a frequency step as a problem
 * @list: problem list receiving it
 * @diag: diagnostic
 * @fstep: step that raised it
 * @freq_mhz: frequency of the step
 */
void
step_diag_report( deck_problems_t *list, const step_diag_t *diag, int fstep,
    double freq_mhz )
{
  deck_step_range_t range = step_range_init( diag, fstep );

  step_range_report( list, &range, freq_mhz );
}

/**
 * step_diags_item() - give one diagnostic of a step's record
 * @diags: the step's record
 * @idx: slot, or STEP_DIAG_SLOTS for the diagnostics no slot held
 *
 * Return: the diagnostic, its count 0 when the record holds none at @idx
 */
static step_diag_t
step_diags_item( const freq_step_diags_t *diags, int idx )
{
  step_diag_t unlisted = { .msg = STEP_MSG_UNLISTED,
    .locus = { .kind = DECK_LOCUS_STRUCTURE },
    .values = { diags->unlisted }, .count = diags->unlisted };

  return( (idx < STEP_DIAG_SLOTS) ? diags->items[idx] : unlisted );
}

/**
 * step_diags_report() - list a step's diagnostics as problems
 * @list: problem list receiving them
 * @diags: the step's record
 * @fstep: the step
 * @freq_mhz: frequency of the step
 *
 * Each diagnostic lists at the card holding its structure location, those of
 * neighboring segments as one row, and the diagnostics the record had no slot
 * for list as one counted warning.
 */
void
step_diags_report( deck_problems_t *list, const freq_step_diags_t *diags,
    int fstep, double freq_mhz )
{
  deck_step_range_t ranges[STEP_DIAG_SLOTS + 1];
  int count = 0;
  int idx;

  for( idx = 0; idx <= STEP_DIAG_SLOTS; idx++ )
  {
    step_diag_t diag = step_diags_item( diags, idx );

    if( diag.count == 0 ) continue;

    count = step_ranges_gather( ranges, count, &diag, fstep );
  }

  for( idx = 0; idx < count; idx++ )
    step_range_report( list, &ranges[idx], freq_mhz );
}

/**
 * step_diags_log() - log a step's diagnostics without listing them
 * @diags: the step's record
 * @freq_mhz: frequency of the step
 *
 * Serves a step of a model a later load replaced, whose locations name nothing
 * the deck holds now.
 */
void
step_diags_log( const freq_step_diags_t *diags, double freq_mhz )
{
  int idx;

  for( idx = 0; idx <= STEP_DIAG_SLOTS; idx++ )
  {
    step_diag_t diag = step_diags_item( diags, idx );
    deck_step_range_t range;
    gchar *text;

    if( diag.count == 0 ) continue;

    /* The step's index and the location name nothing in the model now loaded,
     * and one step's text shows its values and frequency alone */
    range = (deck_step_range_t){ .msg = diag.msg };
    deck_value_ranges_init( range.values, diag.values,
        step_messages[diag.msg].digits );
    text = step_range_text( &range, freq_mhz, freq_mhz );
    deck_problem_log( step_messages[diag.msg].severity, text );
    g_free( text );
  }
}
