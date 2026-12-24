/*
 * deck_check.h - per-card checks the deck parser runs on the cards it reads
 */

#ifndef __DECK_CHECK_H
#define __DECK_CHECK_H

#include <glib.h>
#include "deck_problem.h"

/* Numeric fields of one card as its reader parsed them: geometry cards fill
 * I1, I2 and F1 to F7, command cards I1 to I4 and F1 to F6 */
typedef struct
{
  int    iv[4];
  double fv[7];
} deck_card_fields_t;

/* Outcome of a card's checks */
typedef enum
{
  /* The card enters the model, its fields as its checks left them */
  DECK_CARD_ACCEPT,

  /* The card stays out of the model, and the problem list holds why */
  DECK_CARD_SKIP,

  DECK_CARD_VERDICT_COUNT
} deck_card_verdict_t;

/* Frequency stepping an FR card states */
typedef struct
{
  /* Frequency steps the card registers, at least one */
  int card_steps;

  /* Stepping form: 0 linear, 1 multiplicative; the range forms 2 and 3 fold
   * into these, and other forms pass through as the card states them */
  int ifreq;

  /* Frequencies the card sweeps: its steps, and one more for a range form */
  int freq_steps;

  double max_freq;

  /* Frequency increment or ratio between steps */
  double delta_freq;
} deck_fr_stepping_t;

deck_card_verdict_t deck_check_card( deck_problems_t *list, deck_card_t at,
    deck_card_fields_t *card );
deck_card_verdict_t deck_check_patch_chained( deck_problems_t *list,
    deck_card_t at, const deck_card_fields_t *card );
deck_card_verdict_t deck_check_tag_refs( deck_problems_t *list, deck_card_t at,
    const deck_card_fields_t *card );
gboolean deck_field_names_tag( const char *mnemonic, const deck_card_fields_t *card,
    deck_field_t field );
deck_fr_stepping_t deck_fr_stepping( const deck_card_fields_t *card );

#endif
