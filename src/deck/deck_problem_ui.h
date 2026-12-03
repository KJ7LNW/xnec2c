/*
 * deck_problem_ui.h - the NEC2 editor's problem pane and the main window's
 * problem indicator
 */

#ifndef __DECK_PROBLEM_UI_H
#define __DECK_PROBLEM_UI_H

#include <gtk/gtk.h>

void deck_problem_ui_attach( void );
void deck_problem_ui_refresh( void );
void deck_problem_ui_mark_selected( GtkTreeView *view );
void deck_problem_ui_card_row_paint( GtkTreeViewColumn *column,
    GtkCellRenderer *renderer, GtkTreeModel *model, GtkTreeIter *iter,
    gpointer data );
void deck_problem_ui_marks_clear( const char *mnemonic );
void on_nec2_problem_treeview_row_activated( GtkTreeView *view,
    GtkTreePath *path, GtkTreeViewColumn *column, gpointer data );
void on_nec2_problem_treeview_event_after( GtkWidget *widget, GdkEvent *event,
    gpointer data );
void on_nec2_card_treeview_event_after( GtkWidget *widget, GdkEvent *event,
    gpointer data );
void on_main_problem_button_clicked( GtkButton *button, gpointer data );

#endif
