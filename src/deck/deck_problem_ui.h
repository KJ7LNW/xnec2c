/*
 * deck_problem_ui.h - the deck problem surfaces: the main window's problem
 * indicator, the NEC2 editor's problem pane and card list row colors, and the
 * card editor field marks
 */

#ifndef __DECK_PROBLEM_UI_H
#define __DECK_PROBLEM_UI_H

#include <gtk/gtk.h>
#include "deck_check.h"
#include "../common.h"

void deck_problem_ui_attach( void );
void deck_problem_ui_lists_clear( void );
void deck_problem_ui_refresh( void );
void deck_problem_ui_run_clear( void );
void deck_problem_ui_mark_selected( GtkTreeView *view );
deck_card_t card_of_row( GtkTreeModel *model, GtkTreeIter *iter );
deck_card_t card_of_selected_row( GtkTreeView *view );
const char *const *card_field_widget_ids( const card_editor_t *editor,
    int index );
gboolean deck_problem_ui_check_row( const card_editor_t *editor,
    GtkTreeModel *model, GtkTreeIter *iter, const gchar *name,
    deck_card_fields_t fields );
void deck_problem_ui_card_row_paint( GtkTreeViewColumn *column,
    GtkCellRenderer *renderer, GtkTreeModel *model, GtkTreeIter *iter,
    gpointer data );
void field_mark( GtkWidget *field, deck_severity_t severity, const char *text );
void deck_problem_ui_marks_clear( const char *mnemonic );
void on_nec2_problem_treeview_row_activated( GtkTreeView *view,
    GtkTreePath *path, GtkTreeViewColumn *column, gpointer data );
void on_nec2_problem_treeview_event_after( GtkWidget *widget, GdkEvent *event,
    gpointer data );
void on_nec2_card_treeview_event_after( GtkWidget *widget, GdkEvent *event,
    gpointer data );
void on_main_problem_button_clicked( GtkButton *button, gpointer data );

#endif
