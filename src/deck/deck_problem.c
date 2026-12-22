/*
 * deck_problem.c - problems a deck load finds, and their log lines
 *
 * A problem's log line leads with the deck path, the card's physical line
 * and its NEC2 editor card, as a compiler locates a diagnostic.
 */

#include <stdarg.h>

#include "deck_problem.h"
#include "deck_text.h"
#include "../shared.h"

/* Problems the current load found */
static deck_problems_t load_problems;

/* Problems the current model's sweeps raised; the GTK main thread owns it */
static deck_problems_t run_problems;

/**
 * deck_card_same() - report whether two cards are one card of the load's card
 * table
 * @a: card
 * @b: card
 *
 * A card's table position names it across edits moving its NEC2 editor row.
 *
 * Return: TRUE when @a and @b share their section and card table position
 */
gboolean
deck_card_same( deck_card_t a, deck_card_t b )
{
  return( (a.section == b.section) && (a.number == b.number) );
}

/**
 * deck_spans_join() - report whether two spans form one
 * @a: span
 * @b: span
 *
 * Return: TRUE when @a and @b overlap or no place stands between them
 */
gboolean
deck_spans_join( const deck_span_t *a, const deck_span_t *b )
{
  return( (b->first <= a->last + 1) && (a->first <= b->last + 1) );
}

/**
 * deck_span_widen() - extend a span over another it joins
 * @span: span extended
 * @other: span joining it
 */
void
deck_span_widen( deck_span_t *span, const deck_span_t *other )
{
  span->first = MIN( span->first, other->first );
  span->last = MAX( span->last, other->last );
}

/**
 * deck_value_ranges_init() - start each value's range at one place's values
 * @ranges: ranges set, one per value
 * @values: the place's values, in order
 * @digits: significant digits each value shows, ended by 0
 */
void
deck_value_ranges_init( deck_value_range_t *ranges, const double *values,
    const int *digits )
{
  for( int idx = 0; digits[idx] > 0; idx++ )
    ranges[idx] = (deck_value_range_t){ .low = values[idx], .high = values[idx] };
}

/**
 * deck_value_ranges_widen() - extend each value's range over another's
 * @ranges: ranges extended, one per value
 * @others: ranges of the same values
 * @digits: significant digits each value shows, ended by 0
 */
void
deck_value_ranges_widen( deck_value_range_t *ranges,
    const deck_value_range_t *others, const int *digits )
{
  for( int idx = 0; digits[idx] > 0; idx++ )
  {
    ranges[idx].low = fmin( ranges[idx].low, others[idx].low );
    ranges[idx].high = fmax( ranges[idx].high, others[idx].high );
  }
}

/**
 * deck_value_range_text() - show a value's lowest and highest
 * @range: the value's range
 * @digits: significant digits each end shows
 *
 * Return: both ends, or one when they read the same; released with g_free()
 */
gchar *
deck_value_range_text( const deck_value_range_t *range, int digits )
{
  gchar *low = g_strdup_printf( "%.*g", digits, range->low );
  gchar *high = g_strdup_printf( "%.*g", digits, range->high );
  gchar *text = (strcmp(low, high) == 0) ? g_strdup( low ) :
    g_strdup_printf( "%s–%s", low, high );

  g_free( low );
  g_free( high );
  return( text );
}

/**
 * deck_problem_equal() - report whether two problems say the same thing
 * @a: problem
 * @b: problem
 *
 * Interned subjects match by address.
 *
 * Return: TRUE when severity, card, field, text, target and subject all match
 */
static gboolean
deck_problem_equal( const deck_problem_t *a, const deck_problem_t *b )
{
  return( (a->severity == b->severity) &&
      deck_card_same(a->card, b->card) &&
      (a->card.line == b->card.line) &&
      (strcmp(a->card.mnemonic, b->card.mnemonic) == 0) &&
      (a->field == b->field) &&
      (strcmp(a->text, b->text) == 0) &&
      (a->target == b->target) &&
      (a->subject == b->subject) );
}

/**
 * deck_problems_hold() - report whether a list holds a problem
 * @list: problem list
 * @problem: problem to look for
 *
 * Return: TRUE when @list holds a problem equal to @problem
 */
static gboolean
deck_problems_hold( const deck_problems_t *list, const deck_problem_t *problem )
{
  int idx = mem_array_count( list->items );

  while( (idx > 0) && !deck_problem_equal(&list->items[idx - 1], problem) )
    idx--;

  return( idx > 0 );
}

/**
 * deck_card_label() - name a card by its mnemonic and 1-based editor row
 * @at: card to name
 *
 * Return: "<MN> <row>", or "" when @at names no card; released with g_free()
 */
char *
deck_card_label( deck_card_t at )
{
  char *label;

  if( at.section == DECK_SECTION_NONE )
    label = g_strdup( "" );
  else
    label = g_strdup_printf( "%s %d", at.mnemonic, at.row + 1 );

  return( label );
}

/**
 * deck_card_has_line() - report whether a card holds a physical deck line
 * @at: card to test
 *
 * A card a repair inserted and a card list row added since the deck was listed
 * hold line 0.
 *
 * Return: TRUE when @at holds a 1-based deck line
 */
gboolean
deck_card_has_line( deck_card_t at )
{
  return( at.line > 0 );
}

/**
 * deck_card_location() - compose the diagnostic prefix locating a card in a deck
 * @deck: deck file name in the form the caller shows it
 * @at: card to locate
 *
 * Return: "<deck>:<line>: ", or "<deck>: " when @at holds no deck line;
 * released with g_free()
 */
gchar *
deck_card_location( const char *deck, deck_card_t at )
{
  gchar *location;

  if( deck_card_has_line(at) )
    location = g_strdup_printf( "%s:%d: ", deck, at.line );
  else
  {
    /* Locate a card holding no deck line by its deck alone */
    location = g_strdup_printf( "%s: ", deck );
  }

  return( location );
}

/**
 * deck_message_vformat() - format a problem or repair message as one line
 * @fmt: printf-style message format
 * @args: arguments matching @fmt
 *
 * The problem pane and the console each show a message on one line, so a
 * message holding a line break is a program bug, reported and folded.
 *
 * Return: the one-line message; released with g_free()
 */
static gchar *
deck_message_vformat( const char *fmt, va_list args )
{
  gchar *text = g_strdup_vprintf( fmt, args );

  if( unlikely(strchr(text, '\n') != NULL) )
  {
    mesg_fold_line( text );
    BUG( "deck message holds a line break: %s\n", text );
  }

  return( text );
}

/**
 * deck_problem_line() - compose the one-line log text naming a card
 * @at: card the line names
 * @text: one-line message
 *
 * Return: "<deck path>:<line>: <MN> <row>: <text>", omitting the line of an
 * inserted card, or "<deck path>: <text>" when @at names no card; released
 * with g_free()
 */
static gchar *
deck_problem_line( deck_card_t at, const char *text )
{
  gchar *location = deck_card_location( rc_config.input_file, at );
  gchar *card, *line;

  /* Name the card after the location, as the problem pane names it */
  if( at.section == DECK_SECTION_NONE )
    card = g_strdup( "" );
  else
  {
    char *label = deck_card_label( at );

    card = g_strdup_printf( "%s: ", label );
    g_free( label );
  }

  line = g_strdup_printf( "%s%s%s", location, card, text );
  g_free( card );
  g_free( location );

  return( line );
}

/**
 * deck_problem_log() - log a problem's line at its severity's console level
 * @severity: problem severity
 * @line: the problem's one-line log text
 */
void
deck_problem_log( deck_severity_t severity, const char *line )
{
  switch( severity )
  {
    case DECK_INFO:
      pr_notice( "%s\n", line );
      break;

    case DECK_WARNING:
      pr_warn( "%s\n", line );
      break;

    case DECK_ERROR:
      pr_err( "%s\n", line );
      break;

    case DECK_SEVERITY_COUNT:
      BUG( "deck problem severity %d names no severity\n", (int)severity );
      break;
  }
}

/**
 * deck_problem_print() - print a listed problem's console line
 * @problem: listed problem
 */
void
deck_problem_print( const deck_problem_t *problem )
{
  gchar *line = deck_problem_line( problem->card, problem->text );

  deck_problem_log( problem->severity, line );
  g_free( line );
}

/**
 * deck_problem_release() - release what a listed problem owns
 * @elem: listed problem, as mem_array_resize() passes an element it drops
 */
static void
deck_problem_release( void *elem )
{
  deck_problem_t *problem = elem;

  mem_free( &problem->text );
  mem_free( &problem->steps );
}

/**
 * deck_problem_insert() - list a problem at a row of its list
 * @list: problem list receiving the problem
 * @row: 0-based row the problem takes, up to the list's count
 * @problem: the problem's severity, card, field and target, its text and steps
 * unset
 *
 * Return: the listed problem, whose text the caller sets; valid until the list
 * next changes
 */
deck_problem_t *
deck_problem_insert( deck_problems_t *list, int row,
    const deck_problem_t *problem )
{
  int count = mem_array_count( list->items );

  mem_array_realloc( &list->items, count + 1 );
  memmove( &list->items[row + 1], &list->items[row],
      (size_t)(count - row) * sizeof(*list->items) );
  list->items[row] = *problem;

  return( &list->items[row] );
}

/**
 * deck_problem_remove() - drop one problem from its list
 * @list: problem list
 * @row: 0-based row of the problem
 */
void
deck_problem_remove( deck_problems_t *list, int row )
{
  int count = mem_array_count( list->items );
  deck_problem_t dropped = list->items[row];

  /* Move the problem last, where the shrink releases it */
  memmove( &list->items[row], &list->items[row + 1],
      (size_t)(count - row - 1) * sizeof(*list->items) );
  list->items[count - 1] = dropped;
  mem_array_resize( &list->items, count - 1, deck_problem_release );
}

/**
 * deck_problem_text_set() - replace a listed problem's text
 * @problem: listed problem
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 */
void
deck_problem_text_set( deck_problem_t *problem, const char *fmt, ... )
{
  va_list args;
  gchar *text;

  va_start( args, fmt );
  text = deck_message_vformat( fmt, args );
  va_end( args );

  mem_free( &problem->text );
  problem->text = mem_strdup( text );
  g_free( text );
}

/**
 * deck_problem_vrecord() - record a problem once and log it
 * @list: problem list receiving the problem
 * @found: the problem's severity, card, field and target, its text unset
 * @fmt: printf-style message format
 * @args: arguments matching @fmt
 *
 * The log records a new problem's line once, at its severity's console level.
 */
static void
deck_problem_vrecord( deck_problems_t *list, const deck_problem_t *found,
    const char *fmt, va_list args )
{
  gchar *text = deck_message_vformat( fmt, args );
  deck_problem_t problem = *found;
  deck_problem_t *listed;

  problem.text = text;

  /* List a problem once, though the NEC2 editor's re-reading of the deck
   * reports it again */
  if( deck_problems_hold(list, &problem) )
  {
    g_free( text );
    return;
  }

  listed = deck_problem_insert( list, mem_array_count(list->items), found );
  listed->text = mem_strdup( text );
  deck_problem_print( listed );
  g_free( text );
}

/**
 * deck_load_problems() - name the problem list of the current deck load
 *
 * Return: the list the load owners clear before each read of the deck
 */
deck_problems_t *
deck_load_problems( void )
{
  return( &load_problems );
}

/**
 * deck_run_problems() - name the problem list of the current model's sweeps
 *
 * Return: the list each load and each full sweep start clear, which each sweep
 * step's errors and warnings fill on the GTK main thread
 */
deck_problems_t *
deck_run_problems( void )
{
  return( &run_problems );
}

/**
 * deck_problems_clear() - empty a problem list and release its entries
 * @list: problem list
 */
void
deck_problems_clear( deck_problems_t *list )
{
  int idx;

  for( idx = 0; idx < mem_array_count(list->items); idx++ )
    deck_problem_release( &list->items[idx] );

  mem_array_free( &list->items );
}

/**
 * deck_severity_rank() - rank a deck problem severity
 * @severity: severity ranked
 *
 * Ranks leave gaps, so a severity added between two takes a free rank.
 *
 * Return: a rank higher for a more severe problem
 */
int
deck_severity_rank( deck_severity_t severity )
{
  int rank = 0;

  switch( severity )
  {
    case DECK_INFO:
      rank = 10;
      break;

    case DECK_WARNING:
      rank = 20;
      break;

    case DECK_ERROR:
      rank = 30;
      break;

    case DECK_SEVERITY_COUNT:
      BUG( "deck problem severity %d holds no rank\n", (int)severity );
      break;
  }

  return( rank );
}

/**
 * deck_problems_count() - count a problem list's entries of one severity
 * @list: problem list
 * @severity: severity to count
 *
 * Return: the number of @list entries holding @severity
 */
int
deck_problems_count( const deck_problems_t *list, deck_severity_t severity )
{
  int count = 0;
  int idx;

  for( idx = 0; idx < mem_array_count(list->items); idx++ )
  {
    /* Count only the entries holding the asked severity */
    if( list->items[idx].severity != severity ) continue;
    count++;
  }

  return( count );
}

/**
 * deck_problems_error_free() - tell whether a problem list holds no error
 * @list: problem list
 *
 * An error in a deck's or a card's problem list rejects it; warnings and
 * information leave it accepted.
 *
 * Return: TRUE when @list holds no entry of severity DECK_ERROR
 */
gboolean
deck_problems_error_free( const deck_problems_t *list )
{
  return( deck_problems_count(list, DECK_ERROR) == 0 );
}

/**
 * deck_problem_add() - record a problem at a named card
 * @list: problem list receiving the problem
 * @at: card holding the problem's fault
 * @severity: problem severity
 * @field: card field the problem names, DECK_FIELD_NONE for the whole card
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 */
void
deck_problem_add( deck_problems_t *list, deck_card_t at,
    deck_severity_t severity, deck_field_t field, const char *fmt, ... )
{
  va_list args;

  va_start( args, fmt );
  deck_problem_vrecord( list,
      &(deck_problem_t){ .severity = severity, .card = at, .field = field },
      fmt, args );
  va_end( args );
}

/**
 * deck_report() - record a problem at the card the parser read last
 * @severity: problem severity
 * @field: card field the problem names, DECK_FIELD_NONE for the whole card
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 */
void
deck_report( deck_severity_t severity, deck_field_t field,
    const char *fmt, ... )
{
  va_list args;

  va_start( args, fmt );
  deck_problem_vrecord( &load_problems,
      &(deck_problem_t){ .severity = severity, .card = deck_card_current(),
        .field = field },
      fmt, args );
  va_end( args );
}

/**
 * deck_report_target() - record, at the card the parser read last, a problem
 * whose activation opens a window listing its subject outside the card
 * @severity: problem severity
 * @target: window the problem's activation opens
 * @subject: name the window lists the subject by, eg a symbol
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 *
 * The problem names no card field, since its target lies outside the card.
 */
void
deck_report_target( deck_severity_t severity, deck_target_t target,
    const char *subject, const char *fmt, ... )
{
  va_list args;

  va_start( args, fmt );
  deck_problem_vrecord( &load_problems,
      &(deck_problem_t){ .severity = severity, .card = deck_card_current(),
        .field = DECK_FIELD_NONE, .target = target,
        .subject = g_intern_string(subject) },
      fmt, args );
  va_end( args );
}

/**
 * deck_repair_log() - log a lossless deck repair on one line
 * @at: card the repair inserted or moved
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 *
 * A repair changes nothing the deck means, so it records no problem.
 */
void
deck_repair_log( deck_card_t at, const char *fmt, ... )
{
  va_list args;
  gchar *text, *line;

  va_start( args, fmt );
  text = deck_message_vformat( fmt, args );
  va_end( args );

  line = deck_problem_line( at, text );
  pr_notice( "%s\n", line );
  g_free( line );
  g_free( text );
}
