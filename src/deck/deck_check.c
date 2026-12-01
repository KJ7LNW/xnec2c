/*
 * deck_check.c - per-card checks the deck parser runs on the cards it reads
 */

#include <math.h>
#include <string.h>
#include "deck_check.h"
#include "../shared.h"

/* Checks of one card mnemonic: its check lists each failure at the card, may
 * repair a field in place, and returns the card's verdict */
typedef struct
{
  const char *mnemonic;
  deck_card_verdict_t (*check)( deck_problems_t *list, deck_card_t at,
      deck_card_fields_t *card );
} deck_card_check_t;

static deck_card_verdict_t Tag_Seg_Error( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_arc( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_taper_radii( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_ngf_card( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *_card );
static deck_card_verdict_t check_frequency_range( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_ground_radials( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_load_tag_steps( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_line_impedance( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_pattern_request( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );

/* Checks per card mnemonic, ended by a row naming no mnemonic */
static const deck_card_check_t deck_card_checks[] =
{
  { .mnemonic = "GW", .check = Tag_Seg_Error },
  { .mnemonic = "GA", .check = check_arc },
  { .mnemonic = "GH", .check = Tag_Seg_Error },
  { .mnemonic = "GC", .check = check_taper_radii },
  { .mnemonic = "GF", .check = check_ngf_card },
  { .mnemonic = "FR", .check = check_frequency_range },
  { .mnemonic = "GN", .check = check_ground_radials },
  { .mnemonic = "LD", .check = check_load_tag_steps },
  { .mnemonic = "TL", .check = check_line_impedance },
  { .mnemonic = "RP", .check = check_pattern_request },
  { .mnemonic = NULL }
};

/*-----------------------------------------------------------------------*/

/**
 * Tag_Seg_Error() - check a GW, GA or GH card's tag and segment count
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I1 its tag and I2 its segment count; a count below 1
 *        is raised to one segment in place
 *
 * A zero tag leaves the wire untagged, which NEC permits: a card referencing
 * an untagged segment selects it by absolute position in the whole structure.
 *
 * Return: DECK_CARD_SKIP for a negative tag, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
Tag_Seg_Error( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  int tag  = card->iv[0];
  int segs = card->iv[1];
  deck_card_verdict_t verdict = DECK_CARD_ACCEPT;

  if( tag < 0 )
  {
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_NONE,
        _("Geometry data error\n"
          "Tag number is negative") );
    verdict = DECK_CARD_SKIP;
  }

  if( segs <= 0 )
  {
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_NONE,
        _("Geometry data error\n"
          "Number of segments is less than 1") );
    card->iv[1] = 1;
  }

  if( segs > 1000000 )
    pr_warn("warning - number of segments is greater than 1000000\n");

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_arc() - check a GA card's tag, segment count and angular span
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I1 its tag, I2 its segment count, F2 its first and
 *        F3 its last angle in degrees; a span wider than a full circle is cut
 *        in place to a full circle from F2, toward F3
 *
 * Return: Tag_Seg_Error()'s verdict on the card's tag and segment count
 */
  static deck_card_verdict_t
check_arc( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  deck_card_verdict_t verdict = Tag_Seg_Error( list, at, card );
  double span = card->fv[2] - card->fv[1];

  if( dl_fgt(fabs(span), ARC_SPAN_MAX_DEG) )
  {
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_NONE,
        _("Arc angle exceeds 360 degrees") );
    card->fv[2] = card->fv[1] + copysign( ARC_SPAN_MAX_DEG, span );
  }

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_taper_radii() - check a GC card's first and last radius
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, F2 its first and F3 its last radius
 *
 * Return: DECK_CARD_SKIP when either radius is zero, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_taper_radii( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  deck_card_verdict_t verdict;

  if( (card->fv[1] == 0.0) || (card->fv[2] == 0.0) )
  {
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_NONE,
        _("Geometry GC data card error") );
    verdict = DECK_CARD_SKIP;
  }
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_ngf_card() - list a GF card, whose NGF solution xnec2c lacks, as a
 * warning that the load ignores it
 * @list: problem list taking the failure
 * @at: the card checked
 * @_card: unused: a GF card fails by its mnemonic alone
 *
 * Return: DECK_CARD_SKIP
 */
  static deck_card_verdict_t
check_ngf_card( deck_problems_t *list, deck_card_t at, deck_card_fields_t *_card )
{
  deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_NONE,
      _("\"GF\" card (NGF solution)\n"
        "is not supported") );
  return( DECK_CARD_SKIP );
}

/*-----------------------------------------------------------------------*/

/**
 * deck_fr_stepping() - derive the frequency stepping an FR card states
 * @card: the FR card's fields: I1 its stepping form, I2 its step count, F1 its
 *        first frequency, F2 its increment or ratio, or for the range forms 2
 *        and 3 its last frequency
 *
 * A step count below 1 registers one step.
 *
 * Return: the card's stepping
 */
  deck_fr_stepping_t
deck_fr_stepping( const deck_card_fields_t *card )
{
  deck_fr_stepping_t stepping =
  {
    .card_steps = card->iv[1],
    .ifreq      = card->iv[0],
    .max_freq   = 0.0,
    .delta_freq = NAN
  };

  if( stepping.card_steps <= 0 ) stepping.card_steps = 1;
  stepping.freq_steps = stepping.card_steps;

  /* My addition, max frequency */
  if( stepping.ifreq == 0 )
    stepping.max_freq = card->fv[0] + card->fv[1] * (double)(card->iv[1] - 1);
  else if( stepping.ifreq == 1 )
    stepping.max_freq = card->fv[0] * pow( card->fv[1], (double)(card->iv[1] - 1) );

  /* My addition, extra features in "fr" card. */
  /* Specifies lower and upper value of frequency range */
  if( stepping.ifreq == 2 )
  {
    stepping.freq_steps++;

    /* Linear frequency stepping */
    if( stepping.freq_steps > 1 )
      stepping.delta_freq =
        ( card->fv[1] - card->fv[0] ) / (double)( stepping.freq_steps - 1 );
    stepping.ifreq    = 0;
    stepping.max_freq = card->fv[1]; /* Max frequency */
  }
  else if( stepping.ifreq == 3 )
  {
    stepping.freq_steps++;

    /* Multiplicative frequency stepping */
    if( stepping.freq_steps > 1 )
      stepping.delta_freq =
        pow( (card->fv[1] - card->fv[0]), 1.0 / (double)(stepping.freq_steps - 1) );
    stepping.ifreq    = 1;
    stepping.max_freq = card->fv[1]; /* Max frequency */
  }
  else stepping.delta_freq = card->fv[1];

  return( stepping );
}

/*-----------------------------------------------------------------------*/

/**
 * frequency_range_report() - list an FR card whose range ends at or below its
 * start
 * @list: problem list taking the problem
 * @at: the card listed
 * @severity: DECK_WARNING for a range its check swapped, DECK_ERROR for a range
 *            the load skips
 */
  static void
frequency_range_report( deck_problems_t *list, deck_card_t at, deck_severity_t severity )
{
  pr_err("Max frequency <= Min frequency in FR card\n");
  deck_problem_add( list, at, severity, DECK_FIELD_NONE,
      _("Max frequency <= Min frequency in FR card\n"
        "Please check FR card data and correct") );
}

/*-----------------------------------------------------------------------*/

/**
 * check_frequency_range() - check that an FR card's range ends above its start
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 its stepping form, F1 its first frequency and,
 *        for the range forms 2 and 3, F2 its last; a range given high to low is
 *        swapped in place to run from its low end
 *
 * Return: DECK_CARD_SKIP when a card sweeping more than one frequency, its
 * range swapped, still ends at or below its first frequency, else
 * DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_frequency_range( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  gboolean range_form = (card->iv[0] == 2) || (card->iv[0] == 3);
  deck_fr_stepping_t stepping = deck_fr_stepping( card );
  deck_card_verdict_t verdict;

  if( range_form && FREQ_LT(card->fv[1], card->fv[0]) )
  {
    double first = card->fv[0];

    /* Sweep a range given high to low from its low end */
    card->fv[0] = card->fv[1];
    card->fv[1] = first;
    frequency_range_report( list, at, DECK_WARNING );
    verdict = DECK_CARD_ACCEPT;
  }
  else if( (stepping.freq_steps > 1) && (stepping.max_freq <= card->fv[0]) )
  {
    frequency_range_report( list, at, DECK_ERROR );
    verdict = DECK_CARD_SKIP;
  }
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_ground_radials() - check that a GN card's radial wires lie over a
 * ground model allowing them
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 its ground type and I2 its radial count
 *
 * Return: DECK_CARD_SKIP for radial wires over the Sommerfeld ground, I1 = 2,
 * else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_ground_radials( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  deck_card_verdict_t verdict;

  if( (card->iv[1] > 0) && (card->iv[0] == 2) )
  {
    pr_err("radial wire g.s. approximation: may not be used with Sommerfeld ground option\n");
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_NONE,
        _("radial wire g.s. approximation\n"
          "may not be used with Sommerfeld ground option") );
    verdict = DECK_CARD_SKIP;
  }
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_load_tag_steps() - check that an LD card's tag step range runs forwards
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I3 its first and I4 its last tag step; an I4 of 0
 *        ends the range at I3, and a range given high to low is swapped in
 *        place to run forwards
 *
 * Return: DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_load_tag_steps( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  if( (card->iv[3] != 0) && (card->iv[3] < card->iv[2]) )
  {
    int first = card->iv[2];

    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_NONE,
        _("Data fault on loading card\n"
          "itag step1 is greater than itag step2") );
    card->iv[2] = card->iv[3];
    card->iv[3] = first;
  }

  return( DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * check_line_impedance() - check that a TL card states a line impedance
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, F1 its characteristic impedance
 *
 * Return: DECK_CARD_SKIP for a zero impedance, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_line_impedance( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  deck_card_verdict_t verdict;

  if( card->fv[0] == 0.0 )
  {
    pr_err("Transmission Line impedance = 0: is not valid. Please correct NT or TL card\n");
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_NONE,
        _("Transmission Line impedance = 0\n"
          "is not valid. Please correct NT or TL card") );
    verdict = DECK_CARD_SKIP;
  }
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_pattern_request() - check an RP card's option and angle counts
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 its option, I2 its theta and I3 its phi angle
 *        count; a count below 1 is raised to one angle in place
 *
 * Return: DECK_CARD_SKIP for the surface wave option, I1 = 1, which xnec2c
 * does not implement and the load ignores with a warning, else
 * DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_pattern_request( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  deck_card_verdict_t verdict;

  if( card->iv[0] == 1 )
  {
    pr_warn("Surface wave option (I1=1): of RP command not implemented\n");
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_NONE,
        _("Surface wave option (I1=1)\n"
          "of RP command not implemented") );
    verdict = DECK_CARD_SKIP;
  }
  else
  {
    if( card->iv[1] <= 0 ) card->iv[1] = 1;
    if( card->iv[2] <= 0 ) card->iv[2] = 1;
    verdict = DECK_CARD_ACCEPT;
  }

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * deck_check_card() - run the checks of a card's mnemonic on its fields
 * @list: problem list taking each failure
 * @at: the card checked, whose mnemonic selects its checks
 * @card: the card's fields; a check may repair one in place
 *
 * Return: DECK_CARD_SKIP when a check keeps the card out of the model, else
 * DECK_CARD_ACCEPT, as for a mnemonic holding no checks
 */
  deck_card_verdict_t
deck_check_card( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  const deck_card_check_t *row = deck_card_checks;
  deck_card_verdict_t verdict;

  /* Find the row of the card's mnemonic, or the ending row */
  while( (row->mnemonic != NULL) && (strcmp(row->mnemonic, at.mnemonic) != 0) )
    row++;

  /* A mnemonic holding no checks passes */
  if( row->mnemonic != NULL )
    verdict = row->check( list, at, card );
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}
