/*
 * deck_text.h - open the input deck and index its cards
 */

#ifndef __DECK_TEXT_H
#define __DECK_TEXT_H

#include <glib.h>
#include "deck_problem.h"

gboolean deck_text_open( char *path );
deck_card_t deck_card_current( void );
void deck_repair_append( deck_section_t section, const char *mnemonic,
    const char *fmt, ... ) __attribute__((format(printf, 3, 4)));
void deck_card_table_free( void );

#endif
