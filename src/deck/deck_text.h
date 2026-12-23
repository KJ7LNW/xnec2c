/*
 * deck_text.h - open the input deck and index its cards
 */

#ifndef __DECK_TEXT_H
#define __DECK_TEXT_H

#include <glib.h>
#include "deck_problem.h"
#include "../common.h"

/* Most values a segment check's text gives */
#define DECK_SEGMENT_CHECK_VALUES 4

/* How a geometry card changes elements of earlier cards in place */
typedef enum
{
  DECK_TRANSFORM_NONE,
  DECK_TRANSFORM_MOVE,
  DECK_TRANSFORM_SCALE,
  DECK_TRANSFORM_COUNT
} deck_transform_kind_t;

/* In-place change one geometry card makes to every patch and to the segments
 * from one on whose tags lie in a range */
typedef struct
{
  deck_transform_kind_t kind;

  /* 0-based index of the first segment covered */
  int                   segment;

  /* Tags covered, both ends included; zeros for a card covering every tag */
  deck_span_t           tags;

  /* Increment added to the tag of each covered segment holding one */
  int                   tag_step;

  /* Factor multiplying each length and radius; 0 for a move */
  double                factor;
} deck_transform_t;

/* What one segment geometry check lists: the severity and the faulty part of
 * its problems, and their text */
typedef struct
{
  deck_severity_t      severity;
  deck_element_part_t  part;

  /* Either segment of a failing pair can hold the fault, so the problem lists
   * at the later of the cards that set their faulty part; FALSE for a check
   * naming the faulty segment itself */
  gboolean             mutual;

  /* Text for one segment, and text for a range of them, NULL when the first
   * reads for both.  Each takes strings: the faulty segments, the segments they
   * fail against when the check compares pairs, then the check's values */
  const char          *single;
  const char          *range;

  /* Significant digits each value shows, ended by 0 */
  int                  digits[DECK_SEGMENT_CHECK_VALUES + 1];
} deck_segment_check_t;

/* Range of segments one check lists as one problem */
typedef struct deck_segment_fault deck_segment_fault_t;

/* Card and field a structure location resolves to */
typedef struct
{
  deck_card_t  card;
  deck_field_t field;
} deck_address_t;

/* Contiguous segments of one tag that one card creates, or that the same cards
 * copy, move or scale from segments one card creates */
typedef struct
{
  /* Card that set the part of the segments a problem names */
  deck_card_t card;
  int         tag;

  /* 0-based index of one of the segments, which the same cards built */
  int         index;

  /* Positions within the tag, from 1; 0 for a span holding no segment */
  deck_span_t positions;
} deck_segment_span_t;

deck_address_t deck_locus_resolve( deck_locus_t locus );
gchar *deck_locus_text( deck_locus_t locus, const char *detail );
deck_segment_span_t deck_locus_segments( deck_locus_t locus );
gboolean deck_segment_spans_join( const deck_segment_span_t *a,
    const deck_segment_span_t *b );
gboolean deck_text_open( char *path );
deck_card_t deck_card_current( void );
gboolean deck_card_unread( void );
void deck_card_elements_mark( int segments, int patches );
void deck_card_elements_shift( deck_locus_kind_t kind, int index, int count );
void deck_card_transform_mark( const deck_transform_t *transform );
deck_card_t deck_card_last( deck_section_t section, const char *mnemonic );
void deck_locus_report( deck_problems_t *list, deck_locus_t locus,
    deck_severity_t severity, const char *fmt, ... )
  __attribute__((format(printf, 4, 5)));
void deck_segment_fault_add( deck_segment_fault_t **faults,
    const deck_segment_check_t *check, int index, const double *values );
void deck_segment_pair_fault_add( deck_segment_fault_t **faults,
    const deck_segment_check_t *check, int index, int partner,
    const double *values );
void deck_segment_faults_report( deck_segment_fault_t **faults );
void deck_repair_append( deck_section_t section, const char *mnemonic,
    const char *fmt, ... ) __attribute__((format(printf, 3, 4)));
void deck_card_table_free( void );

#endif
