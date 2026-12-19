/*
 * deck_problem_ui_internal.h - definitions the problem indicator, the problem
 * pane, the card editor field marks, the card list rows and the problem clicks
 * share
 */

#ifndef __DECK_PROBLEM_UI_INTERNAL_H
#define __DECK_PROBLEM_UI_INTERNAL_H

#include <gtk/gtk.h>
#include "deck_problem_ui.h"
#include "deck_problem.h"

/* Severity, card position, card field and activation target one pane row
 * holds */
typedef struct
{
  deck_severity_t severity;
  deck_section_t  section;
  int             row;
  int             number;
  deck_field_t    field;

  /* Target the row's activation opens */
  deck_target_t   target;

  /* Interned name of the target's subject; NULL for a card field */
  const char     *subject;
} problem_keys_t;

/* Opener of one activation target, reading the keys it needs from the
 * activated row's */
typedef struct
{
  void (*open)( const problem_keys_t *keys );
} problem_opener_t;

/* NEC2 editor card list holding one deck section's rows */
typedef struct
{
  GtkTreeView **view;

  /* The list's store global */
  GtkListStore **store;

  /* Store column holding each row's card mnemonic */
  int name_column;

  /* Store column holding each row's deck line; negative for a list whose rows
   * hold no deck line */
  int line_column;

  /* Store column holding each row's card table position */
  int card_column;
} section_list_t;

/* Presentation of one severity: the icon its pane rows and card editor fields
 * show, the style class outlining a card editor field and the system theme
 * color painting a card list row whose most severe problem has it */
typedef struct
{
  const char *icon;
  const char *field_class;
  const char *row_color;
} severity_style_t;

/* Accessor naming one problem list the indicator and the pane show */
typedef deck_problems_t *(*problem_list_get_t)( void );

extern const severity_style_t severity_styles[DECK_SEVERITY_COUNT];
extern const section_list_t section_lists[DECK_SECTION_COUNT];
extern const problem_list_get_t shown_lists[];

GtkTreeView *problem_pane_view( void );
problem_keys_t problem_keys_read( GtkTreeModel *model, GtkTreeIter *iter );
void problem_pane_refresh( const problem_list_get_t lists[] );
const deck_problem_t *card_row_most_severe_problem(
    const problem_list_get_t lists[], deck_card_t card );
void card_lists_redraw( void );
void selected_card_field_focus( GtkTreeView *view, deck_field_t field );

#endif
