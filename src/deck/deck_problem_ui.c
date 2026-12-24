/*
 * deck_problem_ui.c - the main window's problem indicator, each severity's
 * presentation, and the refresh showing the current load's and its sweeps'
 * problems
 *
 * The indicator counts the current deck load's and its sweeps' errors and
 * warnings, as an IDE's status bar counts a build's and a run's diagnostics.
 * The refresh also lists the problems in the NEC2 editor's pane and repaints
 * its card list rows.
 */

#include "deck_problem_ui_internal.h"
#include "../shared.h"

/* Presentation of each severity; information outlines no field and paints no
 * row, so its class and color stay NULL */
const severity_style_t severity_styles[DECK_SEVERITY_COUNT] =
{
  [DECK_INFO]    = { .icon = "dialog-information" },
  [DECK_WARNING] = { .icon = "dialog-warning", .field_class = "deck-warning",
                     .row_color = "warning_color" },
  [DECK_ERROR]   = { .icon = "dialog-error", .field_class = "deck-error",
                     .row_color = "error_color" },
};

/* Problem lists the indicator counts, the pane shows, the card list rows paint
 * and deck_problem_ui_lists_clear() empties: the current load's, then its
 * sweeps' */
const problem_list_get_t shown_lists[] =
{
  deck_load_problems,
  deck_run_problems,
  NULL,
};

/**
 * deck_problem_ui_lists_clear() - empty every shown problem list
 *
 * Touches no widget: the exit cleanup runs it in xnec2c once the windows are
 * gone and in each forked child, which builds none.  A caller leaving the
 * windows open calls deck_problem_ui_refresh() to show the emptied lists.
 */
void
deck_problem_ui_lists_clear( void )
{
  int idx;

  for( idx = 0; shown_lists[idx] != NULL; idx++ )
    deck_problems_clear( shown_lists[idx]() );
}

/**
 * problem_count_show() - show the shown lists' count of one severity in an
 * indicator label
 * @severity: severity counted
 * @label_id: builder id of the main window label showing the count
 */
static void
problem_count_show( deck_severity_t severity, const char *label_id )
{
  int total = 0;
  int idx;
  gchar *count;

  for( idx = 0; shown_lists[idx] != NULL; idx++ )
    total += deck_problems_count( shown_lists[idx](), severity );

  count = g_strdup_printf( "%d", total );
  gtk_label_set_text( GTK_LABEL(
        Builder_Get_Object(main_window_builder, label_id)), count );
  g_free( count );
}

/**
 * deck_problem_ui_refresh() - show the current load's and its sweeps' problems
 * in the main window's indicator, the NEC2 editor's pane and its card list row
 * colors
 *
 * The indicator shows from the first load on, so its zero counts report a
 * clean deck.  Open card editors keep their marks, which describe the values
 * each editor shows; an editor's opening, Apply or New marks it anew.
 */
void
deck_problem_ui_refresh( void )
{
  problem_count_show( DECK_ERROR, "main_problem_error_label" );
  problem_count_show( DECK_WARNING, "main_problem_warning_label" );
  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_problem_button") );

  if( nec2_edit_window != NULL )
  {
    problem_pane_refresh( shown_lists );
    card_lists_redraw();
  }
  else
  {
    /* The pane and the card lists exist only in an open NEC2 editor, and
     * opening the editor refreshes the pane and draws the lists */
  }
}

/**
 * deck_problem_ui_run_clear() - drop the current model's run problems and show
 * the problem lists without them
 *
 * An empty run list leaves everything shown unchanged, so it refreshes nothing.
 */
void
deck_problem_ui_run_clear( void )
{
  deck_problems_t *list = deck_run_problems();

  if( mem_array_count(list->items) == 0 )
    return;

  deck_problems_clear( list );
  deck_problem_ui_refresh();
}

/**
 * on_main_problem_button_clicked() - show the NEC2 editor listing the problems
 * @_button: unused; one indicator exists
 * @_data: unused; the editor reads the load's problem list itself
 *
 * A closed editor opens through the editor's open routine, which reports why
 * the editor stays closed; an open one is raised.
 */
void
on_main_problem_button_clicked( GtkButton *_button, gpointer _data )
{
  if( nec2_edit_window == NULL )
    nec2_editor_open();
  else
    gtk_window_present( GTK_WINDOW(nec2_edit_window) );
}
