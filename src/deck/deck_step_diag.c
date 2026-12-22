/*
 * deck_step_diag.c - errors and warnings one frequency step's computation raises
 *
 * The process computing a step fills its record with numbers alone; the GTK
 * main thread turns each one into a run problem naming the step's frequency.
 */

#include "deck_step_diag.h"
#include "deck_text.h"
#include "../shared.h"

/* Severity and text of one message; the format takes the diagnostic's values
 * in order, each a double, and leaves out those its message does not hold */
typedef struct
{
  deck_severity_t  severity;
  const char      *format;
} step_message_t;

static const step_message_t step_messages[STEP_MSG_COUNT] =
{
  [STEP_MSG_JOINT_ONE_WAY] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Segment joined one way: tag %.0f segment %.0f joins one that does not "
      "join back, their ends must coincide"),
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
    .format   = N_("Sommerfeld ground did not converge: dielectric constant is %.4g, "
      "conductivity %.4g S/m, IPERF 0 avoids this integral"),
  },
  [STEP_MSG_LOAD_UNMATCHED] =
  {
    .severity = DECK_ERROR,
    /* xgettext:c-format */
    .format   = N_("Load (LD) matches no segment: sets tag %.0f segments %.0f to %.0f, "
      "the structure holds %.0f segments"),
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
    .format   = N_("Run problems not itemized: %.0f"),
  },
};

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
       (slot->locus.kind == diag->locus.kind) &&
       (slot->locus.index == diag->locus.index) &&
       (slot->locus.part == diag->locus.part)) );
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
 * step_diag_text() - compose a diagnostic's one-line text
 * @diag: diagnostic
 * @freq_mhz: frequency of the step that raised it
 *
 * Return: the translated text naming the frequency last; released with g_free()
 */
static gchar *
step_diag_text( const step_diag_t *diag, double freq_mhz )
{
  const double *values = diag->values;
  gchar *detail = g_strdup_printf( _(step_messages[diag->msg].format),
      values[0], values[1], values[2], values[3] );
  gchar *text = g_strdup_printf( _("%s, at %.3f MHz"), detail, freq_mhz );

  g_free( detail );
  return( text );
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
 * @freq_mhz: frequency of the step
 *
 * Each diagnostic lists at the card holding its structure location, and the
 * diagnostics the record had no slot for list as one counted warning.
 */
void
step_diags_report( deck_problems_t *list, const freq_step_diags_t *diags,
    double freq_mhz )
{
  int idx;

  for( idx = 0; idx <= STEP_DIAG_SLOTS; idx++ )
  {
    step_diag_t diag = step_diags_item( diags, idx );
    gchar *text;

    if( diag.count == 0 ) continue;

    text = step_diag_text( &diag, freq_mhz );
    deck_locus_report( list, diag.locus, step_messages[diag.msg].severity,
        "%s", text );
    g_free( text );
  }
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
    gchar *text;

    if( diag.count == 0 ) continue;

    text = step_diag_text( &diag, freq_mhz );
    deck_problem_log( step_messages[diag.msg].severity, text );
    g_free( text );
  }
}
