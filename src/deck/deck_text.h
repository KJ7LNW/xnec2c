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

/* Part of a structure element a fault names: where the element lies, or how
 * finely its card divides it; DECK_PART_NONE for a fault no single part holds */
typedef enum
{
  DECK_PART_NONE = -1,
  DECK_PART_POSITION,
  DECK_PART_SUBDIVISION,
  DECK_PART_COUNT
} deck_element_part_t;

/* Faults one element check found, grouped by the card creating each element */
typedef struct deck_element_faults deck_element_faults_t;

gboolean deck_text_open( char *path );
deck_card_t deck_card_current( void );
gboolean deck_card_unread( void );
void deck_card_elements_mark( int segments, int patches );
deck_card_t deck_card_last( deck_section_t section, const char *mnemonic );
deck_card_t deck_card_of_fault( fault_subject_t subject, int index );
void deck_element_report( deck_element_t kind, int index, deck_severity_t severity,
    deck_element_part_t part, const char *fmt, ... )
  __attribute__((format(printf, 5, 6)));
deck_element_faults_t *deck_element_faults_new( deck_element_t kind,
    deck_severity_t severity, deck_element_part_t part );
void deck_element_fault_add( deck_element_faults_t *faults, int index,
    const char *fmt, ... ) __attribute__((format(printf, 3, 4)));
void deck_element_pair_fault_add( deck_element_faults_t *faults, int index,
    int partner, const char *fmt, ... ) __attribute__((format(printf, 4, 5)));
void deck_element_faults_report( deck_element_faults_t **faults );
void deck_repair_append( deck_section_t section, const char *mnemonic,
    const char *fmt, ... ) __attribute__((format(printf, 3, 4)));
void deck_card_table_free( void );

#endif
