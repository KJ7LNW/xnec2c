/*
 * deck_text.h - open the input deck and index its cards
 */

#ifndef __DECK_TEXT_H
#define __DECK_TEXT_H

#include <glib.h>
#include "deck_problem.h"
#include "../common.h"

/* Structure element a geometry card adds: a wire segment or a surface patch */
typedef enum
{
  DECK_ELEMENT_SEGMENT,
  DECK_ELEMENT_PATCH,
  DECK_ELEMENT_COUNT
} deck_element_t;

gboolean deck_text_open( char *path );
deck_card_t deck_card_current( void );
gboolean deck_card_unread( void );
void deck_card_elements_mark( int segments, int patches );
deck_card_t deck_card_last( deck_section_t section, const char *mnemonic );
deck_card_t deck_card_of_fault( fault_subject_t subject, int index );
void deck_element_report( deck_element_t kind, int index, deck_severity_t severity,
    const char *fmt, ... ) __attribute__((format(printf, 4, 5)));
void deck_repair_append( deck_section_t section, const char *mnemonic,
    const char *fmt, ... ) __attribute__((format(printf, 3, 4)));
void deck_card_table_free( void );

#endif
