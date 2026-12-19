/*
 * deck_problem.h - problems a deck load finds, and the cards they name
 */

#ifndef __DECK_PROBLEM_H
#define __DECK_PROBLEM_H

#include <glib.h>

/* Severity of a deck problem; deck_severity_rank() orders severities */
typedef enum
{
  DECK_INFO,
  DECK_WARNING,
  DECK_ERROR,
  DECK_SEVERITY_COUNT
} deck_severity_t;

/* Deck section a card belongs to; each section has its own NEC2 editor list */
typedef enum
{
  DECK_SECTION_NONE = -1,
  DECK_SECTION_COMMENT,
  DECK_SECTION_GEOMETRY,
  DECK_SECTION_COMMAND,
  DECK_SECTION_COUNT
} deck_section_t;

/* Card field a problem names: the integer fields, then the float fields */
typedef enum
{
  DECK_FIELD_NONE = -1,
  DECK_FIELD_I1,
  DECK_FIELD_I2,
  DECK_FIELD_I3,
  DECK_FIELD_I4,
  DECK_FIELD_F1,
  DECK_FIELD_F2,
  DECK_FIELD_F3,
  DECK_FIELD_F4,
  DECK_FIELD_F5,
  DECK_FIELD_F6,
  DECK_FIELD_F7,
  DECK_FIELD_COUNT
} deck_field_t;

/* Target a problem's activation opens: its card's editor at the field it
 * names, the zero value every card problem holds, or a window listing the
 * problem's subject outside the card */
typedef enum
{
  DECK_TARGET_CARD_FIELD,
  DECK_TARGET_SYMBOL_OVERRIDE,
  DECK_TARGET_COUNT
} deck_target_t;

/* Position of one card in the deck and in the NEC2 editor */
typedef struct
{
  /* DECK_SECTION_NONE when a problem names no card */
  deck_section_t section;

  /* 0-based row in the section's editor list */
  int row;

  /* 1-based physical line; 0 for a card a repair inserted */
  int line;

  /* 1-based position in the load's card table, naming the card across edits
   * that move its editor row; 0 for a card no load listed, eg a row added
   * since the listing */
  int number;

  char mnemonic[3];
} deck_card_t;

/* One problem a deck load found */
typedef struct
{
  deck_severity_t severity;
  deck_card_t     card;
  deck_field_t    field;

  /* Target the problem's activation opens */
  deck_target_t   target;

  /* Interned name of the target's subject, eg a symbol, matched by address
   * and never released; NULL for a card field */
  const char     *subject;

  /* Translated message with its newlines; a managed string */
  char *text;
} deck_problem_t;

/* Problems one load found, in the order found */
typedef struct
{
  /* Managed array; its header holds the count */
  deck_problem_t *items;
} deck_problems_t;

/* Outcome of reading one card from the deck stream */
typedef enum
{
  /* The card's fields hold the card */
  DECK_READ_OK,

  /* The card is unreadable and the load's problem list holds why; the next
   * card follows */
  DECK_READ_SKIP,

  /* The card is unreadable and the load's problem list holds no entry for
   * it, so the section ends unread */
  DECK_READ_FAIL,

  DECK_READ_COUNT
} deck_read_t;

gboolean deck_card_same( deck_card_t a, deck_card_t b );
char *deck_card_label( deck_card_t at );
gboolean deck_card_has_line( deck_card_t at );
gchar *deck_card_location( const char *deck, deck_card_t at );
deck_problems_t *deck_load_problems( void );
deck_problems_t *deck_run_problems( void );
void deck_problems_clear( deck_problems_t *list );
int deck_problems_count( const deck_problems_t *list, deck_severity_t severity );
gboolean deck_problems_error_free( const deck_problems_t *list );
int deck_severity_rank( deck_severity_t severity );
void deck_problem_add( deck_problems_t *list, deck_card_t at,
    deck_severity_t severity, deck_field_t field, const char *fmt, ... )
  __attribute__((format(printf, 5, 6)));
void deck_report( deck_severity_t severity, deck_field_t field,
    const char *fmt, ... ) __attribute__((format(printf, 3, 4)));
void deck_report_target( deck_severity_t severity, deck_target_t target,
    const char *subject, const char *fmt, ... )
  __attribute__((format(printf, 4, 5)));
void deck_repair_log( deck_card_t at, const char *fmt, ... )
  __attribute__((format(printf, 2, 3)));

#endif
