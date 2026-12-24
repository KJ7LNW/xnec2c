/*
 * deck_check.c - per-card checks the deck parser runs on the cards it reads
 */

#include <limits.h>
#include <math.h>
#include <string.h>
#include "deck_check.h"
#include "../shared.h"

/* Segment count above which a card's structure matrix outgrows host memory */
#define SEGMENT_COUNT_LARGE 1000000

/* Checks of one card mnemonic: its check lists each failure at the card, may
 * repair a field in place, and returns the card's verdict */
typedef struct
{
  const char *mnemonic;
  deck_card_verdict_t (*check)( deck_problems_t *list, deck_card_t at,
      deck_card_fields_t *card );
} deck_card_check_t;

/* Fields of a card holding one reference to a tagged segment: the tag, the
 * segment's position among the segments carrying that tag, and the end of a
 * range of positions some cards state */
typedef struct
{
  const char *mnemonic;

  /* Whether the card's form holds this reference, NULL when every form does */
  gboolean (*names_segment)( const deck_card_fields_t *card );

  deck_field_t tag;
  deck_field_t segment;

  /* DECK_FIELD_NONE when the card states no range end */
  deck_field_t segment_last;

  /* Lowest value the segment field accepts: 1 where the card names one
   * segment, 0 where a zero selects every segment of the tag, and INT_MIN
   * where the card is read and ignored */
  int position_min;
} deck_tag_ref_t;

static deck_card_verdict_t Tag_Seg_Error( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_arc( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_taper_radii( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_ngf_card( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *_card );
static deck_card_verdict_t check_move( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_reflection( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_cylinder( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_patch( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_surface( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_frequency_range( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_ground_radials( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_load( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_line_impedance( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static deck_card_verdict_t check_pattern_request( deck_problems_t *list,
    deck_card_t at, deck_card_fields_t *card );
static gboolean excitation_names_segment( const deck_card_fields_t *card );
static gboolean load_names_segment( const deck_card_fields_t *card );
static int card_int_field( const deck_card_fields_t *card, deck_field_t field );

/* Checks per card mnemonic, ended by a row naming no mnemonic; an SC card has
 * none, since deck_check_patch_chained() checks only one chaining a patch */
static const deck_card_check_t deck_card_checks[] =
{
  { .mnemonic = "GW", .check = Tag_Seg_Error },
  { .mnemonic = "GA", .check = check_arc },
  { .mnemonic = "GH", .check = Tag_Seg_Error },
  { .mnemonic = "GC", .check = check_taper_radii },
  { .mnemonic = "GF", .check = check_ngf_card },
  { .mnemonic = "GM", .check = check_move },
  { .mnemonic = "GX", .check = check_reflection },
  { .mnemonic = "GR", .check = check_cylinder },
  { .mnemonic = "SP", .check = check_patch },
  { .mnemonic = "SM", .check = check_surface },
  { .mnemonic = "FR", .check = check_frequency_range },
  { .mnemonic = "GN", .check = check_ground_radials },
  { .mnemonic = "LD", .check = check_load },
  { .mnemonic = "TL", .check = check_line_impedance },
  { .mnemonic = "RP", .check = check_pattern_request },
  { .mnemonic = NULL }
};

/* Tag references per card mnemonic, one row per reference, ended by a row
 * naming no mnemonic */
static const deck_tag_ref_t tag_ref_fields[] =
{
  { .mnemonic = "CP", .tag = DECK_FIELD_I1, .segment = DECK_FIELD_I2,
    .segment_last = DECK_FIELD_NONE, .position_min = INT_MIN },
  { .mnemonic = "CP", .tag = DECK_FIELD_I3, .segment = DECK_FIELD_I4,
    .segment_last = DECK_FIELD_NONE, .position_min = INT_MIN },
  { .mnemonic = "EX", .names_segment = excitation_names_segment,
    .tag = DECK_FIELD_I2, .segment = DECK_FIELD_I3, .segment_last = DECK_FIELD_NONE,
    .position_min = 1 },
  { .mnemonic = "LD", .names_segment = load_names_segment,
    .tag = DECK_FIELD_I2, .segment = DECK_FIELD_I3, .segment_last = DECK_FIELD_I4,
    .position_min = 0 },
  { .mnemonic = "NT", .tag = DECK_FIELD_I1, .segment = DECK_FIELD_I2,
    .segment_last = DECK_FIELD_NONE, .position_min = 1 },
  { .mnemonic = "NT", .tag = DECK_FIELD_I3, .segment = DECK_FIELD_I4,
    .segment_last = DECK_FIELD_NONE, .position_min = 1 },
  { .mnemonic = "PQ", .tag = DECK_FIELD_I2, .segment = DECK_FIELD_I3,
    .segment_last = DECK_FIELD_I4, .position_min = INT_MIN },
  { .mnemonic = "PT", .tag = DECK_FIELD_I2, .segment = DECK_FIELD_I3,
    .segment_last = DECK_FIELD_I4, .position_min = INT_MIN },
  { .mnemonic = "TL", .tag = DECK_FIELD_I1, .segment = DECK_FIELD_I2,
    .segment_last = DECK_FIELD_NONE, .position_min = 1 },
  { .mnemonic = "TL", .tag = DECK_FIELD_I3, .segment = DECK_FIELD_I4,
    .segment_last = DECK_FIELD_NONE, .position_min = 1 },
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
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_I1,
        _("Tag number (ITG) negative: is %d, must be at least 0"), tag );
    verdict = DECK_CARD_SKIP;
  }

  if( segs <= 0 )
  {
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_I2,
        _("Segment count (NS) too small: is %d, must be at least 1"), segs );
    card->iv[1] = 1;
  }

  if( segs > SEGMENT_COUNT_LARGE )
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_I2,
        _("Segment count (NS) too large: is %d, expected at most %d, as its "
          "matrix needs terabytes"),
        segs, SEGMENT_COUNT_LARGE );
  else
  {
    /* A segment count up to the bound fits a host's memory */
  }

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
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_F3,
        _("Arc span too large: is %g°, must be at most %g°"),
        fabs(span), ARC_SPAN_MAX_DEG );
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
    deck_field_t field;
    const char *text;

    /* Name the first radius that is zero; past the guard, a nonzero first
     * radius leaves the last one zero */
    if( card->fv[1] == 0.0 )
    {
      field = DECK_FIELD_F2;
      text  = _("First taper radius (RAD1) missing: is 0, must be above 0");
    }
    else
    {
      field = DECK_FIELD_F3;
      text  = _("Last taper radius (RAD2) missing: is 0, must be above 0");
    }

    deck_problem_add( list, at, DECK_ERROR, field, "%s", text );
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
      _("GF card unsupported: xnec2c computes no NGF solution, remove the card") );
  return( DECK_CARD_SKIP );
}

/*-----------------------------------------------------------------------*/

/**
 * card_field_below() - list an integer field holding less than its minimum
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields
 * @field: one of DECK_FIELD_I1 to DECK_FIELD_I4
 * @minimum: the least value the field takes
 * @fmt: translated error format naming the field and taking its value, then
 *       @minimum
 *
 * Return: TRUE when the field lies below @minimum, its error listed at @at
 */
  static gboolean
card_field_below( deck_problems_t *list, deck_card_t at,
    const deck_card_fields_t *card, deck_field_t field, int minimum,
    const char *fmt )
{
  int value = card_int_field( card, field );
  gboolean below = (value < minimum);

  if( below )
    deck_problem_add( list, at, DECK_ERROR, field, fmt, value, minimum );
  else
  {
    /* The field holds a value its card takes */
  }

  return( below );
}

/*-----------------------------------------------------------------------*/

/**
 * check_move() - check a GM card's copy count and the tag its move starts at
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I2 its copy count and F7 its ITS, the tag whose
 *        first segment starts the structure moved; an ITS of 0 moves the whole
 *        structure, and an accepted ITS is rounded in place to its tag number
 *
 * Return: DECK_CARD_SKIP for a negative copy count, an ITS outside the tag
 * numbers, or an ITS no segment carries in a structure holding segments, else
 * DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_move( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  double first_tag = card->fv[6];
  gboolean first_tag_outside = isnan(first_tag) || (first_tag < 0.0) ||
    (first_tag >= (double)G_MAXINT + 0.5);

  /* Round ITS to the tag number move() searches for; an int holds none
   * outside the range */
  int its = first_tag_outside ? 0 : (int)( first_tag + 0.5 );
  gboolean copies_below = card_field_below( list, at, card, DECK_FIELD_I2, 0,
      /* xgettext:c-format */
      _("Copy count (NRPT) negative: is %d, must be at least %d") );
  deck_card_verdict_t verdict;

  if( first_tag_outside )
  {
    /* No segment carries a tag number outside the integer range */
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_F7,
        _("First tag moved (ITS) out of range: is %g, must be from 0 "
          "to %d"), first_tag, G_MAXINT );
    verdict = DECK_CARD_SKIP;
  }
  else if( copies_below )
  {
    /* The copy count listed above keeps the card out of the model */
    verdict = DECK_CARD_SKIP;
  }
  else if( (its > 0) && (data.n > 0) && (segment_of_tag( its, 1 ) < 0) )
  {
    /* The card starts its move at a tag no segment carries */
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_F7,
        _("First tag moved (ITS) not found: is %d, and no card above this one "
          "creates it"), its );
    verdict = DECK_CARD_SKIP;
  }
  else
  {
    /* ITS names a carried tag or the whole structure, or no segment exists */
    card->fv[6] = its;
    verdict = DECK_CARD_ACCEPT;
  }

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * symmetry_fields_below() - list the negative fields of a card reflecting or
 * rotating the structure
 * @list: problem list taking each failure
 * @at: the GX or GR card
 * @card: the card's fields, I1 its tag increment
 * @copies_fmt: translated error format naming what I2 states and taking its
 *              value, then its minimum
 *
 * Return: TRUE when either field is negative, each such field listed
 */
  static gboolean
symmetry_fields_below( deck_problems_t *list, deck_card_t at,
    const deck_card_fields_t *card, const char *copies_fmt )
{
  gboolean tag_below = card_field_below( list, at, card, DECK_FIELD_I1, 0,
      /* xgettext:c-format */
      _("Tag increment (ITI) negative: is %d, must be at least %d") );
  gboolean copies_below = card_field_below( list, at, card, DECK_FIELD_I2, 0,
      copies_fmt );

  return( tag_below || copies_below );
}

/*-----------------------------------------------------------------------*/

/**
 * check_reflection() - check a GX card's tag increment and reflection digits
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I1 its tag increment and I2 its reflection digits
 *
 * Return: DECK_CARD_SKIP when either field is negative, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_reflection( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  gboolean below = symmetry_fields_below( list, at, card,
      /* xgettext:c-format */
      _("Reflection digits (I2) negative: is %d, must be at least %d") );

  return( below ? DECK_CARD_SKIP : DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * check_cylinder() - check a GR card's tag increment and copy count
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I1 its tag increment and I2 its copy count
 *
 * Return: DECK_CARD_SKIP when either field is negative, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_cylinder( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  gboolean below = symmetry_fields_below( list, at, card,
      /* xgettext:c-format */
      _("Cylinder copy count (I2) negative: is %d, must be at least %d") );

  return( below ? DECK_CARD_SKIP : DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * patch_first_field_set() - list a patch card's first field holding a value
 * @list: problem list taking the failure
 * @at: the SP card, or the SC card chained after another patch
 * @card: the card's fields, I1 the field NEC-2 leaves blank
 *
 * Return: TRUE when the field holds a value, listed at @at
 */
  static gboolean
patch_first_field_set( deck_problems_t *list, deck_card_t at,
    const deck_card_fields_t *card )
{
  gboolean set = (card->iv[0] != 0);

  if( set )
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_I1,
        _("First field (I1) not blank: is %d, must be 0 on this card"),
        card->iv[0] );
  else
  {
    /* The field is blank, or holds the 0 a blank field reads as */
  }

  return( set );
}

/*-----------------------------------------------------------------------*/

/**
 * check_patch() - check that an SP card's first field is blank
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 the field NEC-2 leaves blank
 *
 * Return: DECK_CARD_SKIP when the field holds a value, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_patch( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  gboolean set = patch_first_field_set( list, at, card );

  return( set ? DECK_CARD_SKIP : DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * check_surface() - check an SM card's patch counts
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I1 its patch count along the surface's first side
 *        and I2 along its second
 *
 * Return: DECK_CARD_SKIP when either count is below 1, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_surface( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  gboolean nx_below = card_field_below( list, at, card, DECK_FIELD_I1, 1,
      /* xgettext:c-format */
      _("Patch count (NX) too small: is %d, must be at least %d") );
  gboolean ny_below = card_field_below( list, at, card, DECK_FIELD_I2, 1,
      /* xgettext:c-format */
      _("Patch count (NY) too small: is %d, must be at least %d") );

  return( (nx_below || ny_below) ? DECK_CARD_SKIP : DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * deck_check_patch_chained() - check an SC card chaining a patch of its own
 * after another patch
 * @list: problem list taking each failure
 * @at: the card checked
 * @card: the card's fields, I1 the field NEC-2 leaves blank and I2 its patch
 *        shape
 *
 * An SC card continuing an SP or SM card states neither field, so its reader
 * calls this check for a chained card alone.
 *
 * Return: DECK_CARD_SKIP when the first field holds a value or the shape is
 * none an SC card chains, else DECK_CARD_ACCEPT
 */
  deck_card_verdict_t
deck_check_patch_chained( deck_problems_t *list, deck_card_t at,
    const deck_card_fields_t *card )
{
  gboolean first_field_set = patch_first_field_set( list, at, card );
  gboolean shape_unknown = (card->iv[1] != 1) && (card->iv[1] != 3);

  if( shape_unknown )
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_I2,
        _("Patch shape (NS) unknown: is %d, must be 1 or 3 on a chained "
          "SC card"), card->iv[1] );
  else
  {
    /* The card chains a rectangular or a quadrilateral patch */
  }

  return( (first_field_set || shape_unknown) ? DECK_CARD_SKIP : DECK_CARD_ACCEPT );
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
 * check_frequency_range() - check that an FR card sweeps upward from above 0 MHz
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 its stepping form, F1 its first frequency and,
 *        for the range forms 2 and 3, F2 its last; a range given high to low is
 *        swapped in place to run from its low end
 *
 * A frequency at or below 0 MHz names the field holding it; every other problem
 * names F2, which states the range's end or the step reaching it.
 *
 * Return: DECK_CARD_SKIP when a card's sweep reaches 0 MHz or below, or a card
 * sweeping more than one frequency, its range swapped, still ends at or below
 * its first frequency, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_frequency_range( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  gboolean range_form = (card->iv[0] == 2) || (card->iv[0] == 3);
  gboolean reversed = range_form && FREQ_LT(card->fv[1], card->fv[0]);
  deck_fr_stepping_t stepping = deck_fr_stepping( card );

  /* A range given high to low holds its lowest frequency in F2 */
  double lowest = reversed ? card->fv[1] : card->fv[0];
  deck_field_t lowest_field = reversed ? DECK_FIELD_F2 : DECK_FIELD_F1;
  deck_card_verdict_t verdict;

  if( FREQ_LE(lowest, 0.0) )
  {
    /* A segment's length in wavelengths takes its frequency's sign, and the
     * field integrations never finish over a negative length */
    deck_problem_add( list, at, DECK_ERROR, lowest_field,
        _("Frequency too low: is %g MHz, must be above 0 MHz"), lowest );
    verdict = DECK_CARD_SKIP;
  }
  else if( reversed )
  {
    double first = card->fv[0];

    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_F2,
        _("Frequency range reversed: is %g to %g MHz, expected lowest first, "
          "so xnec2c swaps them"), first, card->fv[1] );

    /* Sweep a range given high to low from its low end */
    card->fv[0] = card->fv[1];
    card->fv[1] = first;
    verdict = DECK_CARD_ACCEPT;
  }
  else if( (stepping.freq_steps > 1) && (stepping.ifreq == 1) &&
      dl_flt(stepping.delta_freq, 0.0) )
  {
    /* Every second step of a negative multiplier lies below 0 MHz; a reversed
     * range, its multiplier computed ahead of its swap, is judged above */
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_F2,
        _("Frequency multiplier negative: is %g, must be above 1"),
        stepping.delta_freq );
    verdict = DECK_CARD_SKIP;
  }
  else if( (stepping.freq_steps > 1) && (stepping.max_freq <= card->fv[0]) )
  {
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_F2,
        _("Last frequency too low: is %g MHz, must be above the first "
          "frequency, %g MHz"), stepping.max_freq, card->fv[0] );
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
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_I2,
        _("Radial wire count (NRADL) too large: is %d, must be 0 over "
          "Sommerfeld ground (IPERF 2)"), card->iv[1] );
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

    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_I4,
        _("Segment range reversed: is %d to %d, expected lowest first, so "
          "xnec2c swaps them"),
        first, card->iv[3] );
    card->iv[2] = card->iv[3];
    card->iv[3] = first;
  }

  return( DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * check_load_type() - check that an LD card names a load type NEC2 defines
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 its load type: 0 to 5 a load load() computes,
 *        -1 the reset of every earlier load
 *
 * Return: DECK_CARD_SKIP for a load type outside -1 to 5, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
check_load_type( deck_problems_t *list, deck_card_t at, const deck_card_fields_t *card )
{
  deck_card_verdict_t verdict;

  if( (card->iv[0] < -1) || (card->iv[0] > 5) )
  {
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_I1,
        _("Load type (LDTYP) unknown: is %d, must be from -1 to 5"),
        card->iv[0] );
    verdict = DECK_CARD_SKIP;
  }
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * check_load() - check an LD card's load type and tag step range
 * @list: problem list taking the failures
 * @at: the card checked
 * @card: the card's fields; check_load_tag_steps() runs a high to low range
 *        forwards in place
 *
 * Both checks run on a load, so a card failing both lists both problems; a
 * type -1 card reads no range, so its range goes unchecked.
 *
 * Return: check_load_type()'s verdict; the range check always accepts
 */
  static deck_card_verdict_t
check_load( deck_problems_t *list, deck_card_t at, deck_card_fields_t *card )
{
  deck_card_verdict_t verdict = check_load_type( list, at, card );

  if( load_names_segment(card) )
    check_load_tag_steps( list, at, card );

  return( verdict );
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
    deck_problem_add( list, at, DECK_ERROR, DECK_FIELD_F1,
        _("Line impedance (ZC) missing: is 0 Ω, must be nonzero, negative for "
          "a crossed line") );
    verdict = DECK_CARD_SKIP;
  }
  else
    verdict = DECK_CARD_ACCEPT;

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * pattern_count_default() - give an RP card's angle count below 1 the one
 * angle NEC2 computes, listed as information
 * @list: problem list taking the information
 * @at: the card checked
 * @card: the card's fields
 * @field: DECK_FIELD_I2, the theta angle count, or DECK_FIELD_I3, the phi count
 * @fmt: translated information format naming the count and taking its value
 */
  static void
pattern_count_default( deck_problems_t *list, deck_card_t at,
    deck_card_fields_t *card, deck_field_t field, const char *fmt )
{
  int *count = &card->iv[field - DECK_FIELD_I1];

  /* A count of one angle or more computes as given */
  if( *count >= 1 ) return;

  deck_problem_add( list, at, DECK_INFO, field, fmt, *count );
  *count = 1;
}

/*-----------------------------------------------------------------------*/

/**
 * check_pattern_request() - check an RP card's option and angle counts
 * @list: problem list taking the failure
 * @at: the card checked
 * @card: the card's fields, I1 its option, I2 its theta and I3 its phi angle
 *        count; a count below 1 is raised to one angle in place and listed as
 *        information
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
    deck_problem_add( list, at, DECK_WARNING, DECK_FIELD_I1,
        _("Surface wave mode (I1) unsupported: is 1, expected 0 or 2 to 6, so "
          "xnec2c skips this card") );
    verdict = DECK_CARD_SKIP;
  }
  else
  {
    pattern_count_default( list, at, card, DECK_FIELD_I2,
        /* xgettext:c-format */
        _("Theta angle count (NTH) too small: is %d, expected at least 1, "
          "computing 1") );
    pattern_count_default( list, at, card, DECK_FIELD_I3,
        /* xgettext:c-format */
        _("Phi angle count (NPH) too small: is %d, expected at least 1, "
          "computing 1") );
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

/*-----------------------------------------------------------------------*/

/**
 * card_int_field() - read one integer field of a card
 * @card: the card's fields
 * @field: one of DECK_FIELD_I1 to DECK_FIELD_I4
 *
 * Return: the field's value
 */
  static int
card_int_field( const deck_card_fields_t *card, deck_field_t field )
{
  return( card->iv[field - DECK_FIELD_I1] );
}

/*-----------------------------------------------------------------------*/

/**
 * excitation_names_segment() - report whether an EX card's I2 and I3 name a
 * segment
 * @card: the EX card's fields, I1 its excitation type
 *
 * Return: TRUE for the voltage sources, types 0 and 5; the plane wave and
 * current source types hold angle counts or nothing in I2 and I3
 */
  static gboolean
excitation_names_segment( const deck_card_fields_t *card )
{
  return( (card->iv[0] == 0) || (card->iv[0] == 5) );
}

/*-----------------------------------------------------------------------*/

/**
 * load_names_segment() - report whether an LD card's I2 to I4 name segments
 * @card: the LD card's fields, I1 its load type
 *
 * Return: FALSE for type -1, which clears every earlier load and reads no
 * other field, else TRUE
 */
  static gboolean
load_names_segment( const deck_card_fields_t *card )
{
  return( card->iv[0] != -1 );
}

/*-----------------------------------------------------------------------*/

/**
 * tag_ref_missing_field() - name the field of a tag reference whose segment
 * no wire carries
 * @ref: the reference's fields
 * @card: the card's fields
 *
 * A position below 1 that the row accepts names every segment of the tag, or
 * of the structure for a zero tag, and leaves a range end unread, as load()
 * does; from position 1 on, a range end past the first position extends the
 * reference to that end.
 *
 * Return: DECK_FIELD_NONE when the structure holds every segment named; else
 * the tag's field when no segment carries the tag, or the field of the first
 * position past the tag's segments, or past the structure's for a zero tag
 */
  static deck_field_t
tag_ref_missing_field( const deck_tag_ref_t *ref, const deck_card_fields_t *card )
{
  int tag = card_int_field( card, ref->tag );
  int segment = card_int_field( card, ref->segment );
  int first = MAX( segment, 1 );
  int last;
  deck_field_t missing;

  /* Extend the reference to a range end past its first position, which a
   * position naming every segment leaves unread */
  if( (ref->segment_last == DECK_FIELD_NONE) || (segment < 1) )
    last = first;
  else
    last = MAX( card_int_field( card, ref->segment_last ), first );

  /* Name the tag when it carries no segment, else the first position past
   * its segments; a zero tag naming the whole structure lacks none */
  if( (tag == 0) && (segment < 1) )
    missing = DECK_FIELD_NONE;
  else if( (tag != 0) && (isegno( tag, 1 ) < 0) )
    missing = ref->tag;
  else if( isegno( tag, first ) < 0 )
    missing = ref->segment;
  else if( isegno( tag, last ) < 0 )
    missing = ref->segment_last;
  else
    missing = DECK_FIELD_NONE;

  return( missing );
}

/*-----------------------------------------------------------------------*/

/**
 * tag_missing_report() - list a tag reference naming a tag no segment carries
 * @list: problem list taking the problem
 * @at: the card holding the reference
 * @field: the card's field naming the tag
 * @tag: the tag the field names
 */
  static void
tag_missing_report( deck_problems_t *list, deck_card_t at, deck_field_t field, int tag )
{
  segment_tag_range_t carried = segment_tag_range();

  if( carried.lowest != 0 )
    deck_problem_add( list, at, DECK_ERROR, field,
        _("Tag %d not found: lowest geometry tag is %d, highest is %d"),
        tag, carried.lowest, carried.highest );
  else
  {
    /* The structure holds untagged segments, patches or nothing */
    deck_problem_add( list, at, DECK_ERROR, field,
        _("Tag %d not found: the geometry holds no tagged segment"), tag );
  }
}

/*-----------------------------------------------------------------------*/

/**
 * tag_absolute_report() - list a segment a card chooses by its number in the
 * whole structure
 * @list: problem list taking the problem
 * @at: the card holding the reference
 * @field: the card's field holding the zero tag
 * @segment: the segment's number in the structure, which holds it, from 1
 */
  static void
tag_absolute_report( deck_problems_t *list, deck_card_t at, deck_field_t field, int segment )
{
  int idx = segment - 1;

  if( data.segments[idx].itag != 0 )
    deck_problem_add( list, at, DECK_WARNING, field,
        _("Segment chosen without a tag: segment %d of the whole structure is "
          "tag %d segment %d, expected that tag, as added wires shift the count"),
        segment, data.segments[idx].itag, segment_tag_position( idx ) );
  else
  {
    /* No tag names an untagged wire's segment */
    deck_problem_add( list, at, DECK_WARNING, field,
        _("Segment chosen without a tag: segment %d counts through the whole "
          "structure, expected a tagged wire, as added wires shift the count"),
        segment );
  }
}

/*-----------------------------------------------------------------------*/

/**
 * position_missing_report() - list a tag reference naming a position past the
 * last segment it counts
 * @list: problem list taking the problem
 * @at: the card holding the reference
 * @field: the card's field naming the position
 * @tag: the reference's tag, 0 when it counts through the whole structure
 * @position: the position the field names
 */
  static void
position_missing_report( deck_problems_t *list, deck_card_t at, deck_field_t field,
    int tag, int position )
{
  if( tag != 0 )
    deck_problem_add( list, at, DECK_ERROR, field,
        _("Segment position too large: is %d, must be at most %d, the segment "
          "count of tag %d"),
        position, segment_tag_count( tag ), tag );
  else
  {
    /* A zero tag counts tagged and untagged segments alike */
    deck_problem_add( list, at, DECK_ERROR, field,
        _("Segment number too large: is %d, must be at most %d, the segment "
          "count of the whole structure"),
        position, data.n );
  }
}

/*-----------------------------------------------------------------------*/

/**
 * tag_ref_position_min() - give the lowest position a tag reference accepts
 * @ref: the reference's fields
 * @card: the card's fields
 *
 * On a card whose position 0 names every segment, a zero tag names the whole
 * structure only while its range end is 0 too, since load() runs a stated
 * range from the first position itself.
 *
 * Return: 1 for such a card stating a zero tag and a range end, else the
 * lowest position @ref accepts
 */
  static int
tag_ref_position_min( const deck_tag_ref_t *ref, const deck_card_fields_t *card )
{
  gboolean range_stated = (ref->segment_last != DECK_FIELD_NONE) &&
    (card_int_field( card, ref->segment_last ) != 0);
  int position_min;

  if( (ref->position_min == 0) && (card_int_field( card, ref->tag ) == 0) &&
      range_stated )
    position_min = 1;
  else
    position_min = ref->position_min;

  return( position_min );
}

/*-----------------------------------------------------------------------*/

/**
 * tag_ref_check() - check one tag reference a card holds
 * @list: problem list taking a failure or a zero tag's warning
 * @at: the card checked
 * @ref: the reference's fields
 * @card: the card's fields
 *
 * A zero tag selects its segment by absolute position in the assembled
 * structure, so geometry inserted ahead of it moves the reference onto
 * another conductor; tagging the wire and selecting the segment within that
 * tag binds the reference to the intended conductor. The card is accepted
 * with a warning while the structure holds that segment, since absolute
 * positioning is legal NEC input.
 *
 * Return: DECK_CARD_SKIP when the reference names a position below the lowest
 * its card accepts or a segment no wire carries, else DECK_CARD_ACCEPT
 */
  static deck_card_verdict_t
tag_ref_check( deck_problems_t *list, deck_card_t at, const deck_tag_ref_t *ref,
    const deck_card_fields_t *card )
{
  int tag = card_int_field( card, ref->tag );
  int segment = card_int_field( card, ref->segment );
  int position_min = tag_ref_position_min( ref, card );
  deck_field_t missing = tag_ref_missing_field( ref, card );
  deck_card_verdict_t verdict;

  if( (tag == 0) && (segment > 0) && (missing == DECK_FIELD_NONE) )
  {
    /* List a segment selected by absolute position */
    tag_absolute_report( list, at, ref->tag, segment );
    verdict = DECK_CARD_ACCEPT;
  }
  else if( segment < position_min )
  {
    /* The reference's position lies below every position its card names */
    deck_problem_add( list, at, DECK_ERROR, ref->segment,
        _("Segment position too small: is %d, must be at least %d"),
        segment, position_min );
    verdict = DECK_CARD_SKIP;
  }
  else if( missing == DECK_FIELD_NONE )
  {
    /* The reference names segments its tag carries, or none by tag */
    verdict = DECK_CARD_ACCEPT;
  }
  else if( missing == ref->tag )
  {
    /* No segment carries the reference's tag */
    tag_missing_report( list, at, missing, tag );
    verdict = DECK_CARD_SKIP;
  }
  else
  {
    /* The reference names a position past the segments it counts */
    position_missing_report( list, at, missing, tag,
        card_int_field( card, missing ) );
    verdict = DECK_CARD_SKIP;
  }

  return( verdict );
}

/*-----------------------------------------------------------------------*/

/**
 * tag_ref_held() - report whether a card holds a tag reference
 * @ref: the reference's fields
 * @mnemonic: the card's mnemonic
 * @card: the card's fields, whose form decides whether it holds @ref
 *
 * Return: TRUE when @ref is a reference of the card @mnemonic names, in a form
 * of that card holding it
 */
  static gboolean
tag_ref_held( const deck_tag_ref_t *ref, const char *mnemonic,
    const deck_card_fields_t *card )
{
  return( (strcmp( ref->mnemonic, mnemonic ) == 0) &&
      ((ref->names_segment == NULL) || ref->names_segment( card )) );
}

/*-----------------------------------------------------------------------*/

/**
 * deck_check_tag_refs() - check the tagged segments a control card references
 * @list: problem list taking each failure
 * @at: the card checked, whose mnemonic selects its tag references
 * @card: the card's fields
 *
 * Return: DECK_CARD_SKIP when a reference names a segment no wire carries,
 * else DECK_CARD_ACCEPT, as for a mnemonic holding no tag references
 */
  deck_card_verdict_t
deck_check_tag_refs( deck_problems_t *list, deck_card_t at,
    const deck_card_fields_t *card )
{
  const deck_tag_ref_t *ref;
  gboolean skip = FALSE;

  for( ref = tag_ref_fields; ref->mnemonic != NULL; ref++ )
  {
    /* Take the card's own references, in the forms holding them */
    if( !tag_ref_held( ref, at.mnemonic, card ) )
      continue;

    /* Check every reference, so each missing one lists */
    skip = (tag_ref_check( list, at, ref, card ) == DECK_CARD_SKIP) || skip;
  }

  return( skip ? DECK_CARD_SKIP : DECK_CARD_ACCEPT );
}

/*-----------------------------------------------------------------------*/

/**
 * deck_field_names_tag() - report whether a card field names a tag
 * @mnemonic: the card's mnemonic
 * @card: the card's fields, whose form selects the references it holds
 * @field: one of DECK_FIELD_I1 to DECK_FIELD_I4
 *
 * Return: TRUE when @field holds the tag of a reference to a tagged segment
 * the card holds, else FALSE, as for a mnemonic holding no tag references
 */
  gboolean
deck_field_names_tag( const char *mnemonic, const deck_card_fields_t *card,
    deck_field_t field )
{
  const deck_tag_ref_t *ref;
  gboolean names = FALSE;

  for( ref = tag_ref_fields; (ref->mnemonic != NULL) && !names; ref++ )
    names = tag_ref_held( ref, mnemonic, card ) && (ref->tag == field);

  return( names );
}
