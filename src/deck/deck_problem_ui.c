/*
 * deck_problem_ui.c - the NEC2 editor's problem pane and the main window's
 * problem indicator
 *
 * Both show the problem list of the current deck load, as an IDE's problems
 * panel and status bar counts show a build's diagnostics; activating a pane
 * row selects its card's row in the card lists and opens its card editor.
 */

#include "deck_problem_ui.h"
#include "deck_problem.h"
#include "../shared.h"

/* Columns of the problem pane's store: the texts a row shows, then the
 * severity, section and row its order and activation read */
typedef enum
{
  PROBLEM_COLUMN_ICON,
  PROBLEM_COLUMN_CARD,
  PROBLEM_COLUMN_LINE,
  PROBLEM_COLUMN_TEXT,
  PROBLEM_COLUMN_SEVERITY,
  PROBLEM_COLUMN_SECTION,
  PROBLEM_COLUMN_ROW,
  PROBLEM_COLUMN_COUNT
} problem_column_t;

/* A shown text column of the pane and its horizontal alignment */
typedef struct
{
  problem_column_t column;
  gfloat           xalign;
} problem_text_column_t;

/* Severity and card position one pane row holds */
typedef struct
{
  deck_severity_t severity;
  deck_section_t  section;
  int             row;
} problem_keys_t;

/* Icon a pane row shows for each severity */
static const char *const severity_icon[DECK_SEVERITY_COUNT] =
{
  [DECK_INFO]    = "dialog-information",
  [DECK_WARNING] = "dialog-warning",
  [DECK_ERROR]   = "dialog-error",
};

/* Shown text columns, left to right after the icon */
static const problem_text_column_t problem_text_columns[] =
{
  { .column = PROBLEM_COLUMN_CARD },
  { .column = PROBLEM_COLUMN_LINE, .xalign = 1.0f },
  { .column = PROBLEM_COLUMN_TEXT },
  { .column = PROBLEM_COLUMN_COUNT },
};

/* NEC2 editor card list holding each section's rows */
static GtkTreeView **const section_views[DECK_SECTION_COUNT] =
{
  [DECK_SECTION_COMMENT]  = &cmnt_treeview,
  [DECK_SECTION_GEOMETRY] = &geom_treeview,
  [DECK_SECTION_COMMAND]  = &cmnd_treeview,
};

/* Type of each pane store column */
static GType problem_column_types[PROBLEM_COLUMN_COUNT] =
{
  [PROBLEM_COLUMN_ICON]     = G_TYPE_STRING,
  [PROBLEM_COLUMN_CARD]     = G_TYPE_STRING,
  [PROBLEM_COLUMN_LINE]     = G_TYPE_STRING,
  [PROBLEM_COLUMN_TEXT]     = G_TYPE_STRING,
  [PROBLEM_COLUMN_SEVERITY] = G_TYPE_INT,
  [PROBLEM_COLUMN_SECTION]  = G_TYPE_INT,
  [PROBLEM_COLUMN_ROW]      = G_TYPE_INT,
};

/**
 * problem_pane_view() - name the open NEC2 editor's problem pane
 *
 * Return: the pane's tree view
 */
static GtkTreeView *
problem_pane_view( void )
{
  return( GTK_TREE_VIEW(
        Builder_Get_Object(nec2_editor_builder, "nec2_problem_treeview")) );
}

/**
 * problem_keys_read() - read the severity and card position a pane row holds
 * @model: the pane's store
 * @iter: row to read
 *
 * Return: the row's keys
 */
static problem_keys_t
problem_keys_read( GtkTreeModel *model, GtkTreeIter *iter )
{
  gint severity, section, row;

  gtk_tree_model_get( model, iter,
      PROBLEM_COLUMN_SEVERITY, &severity,
      PROBLEM_COLUMN_SECTION,  &section,
      PROBLEM_COLUMN_ROW,      &row,
      -1 );

  return( (problem_keys_t){
      .severity = (deck_severity_t)severity,
      .section  = (deck_section_t)section,
      .row      = row } );
}

/**
 * problem_keys_compare() - order two pane rows
 * @model: the pane's store
 * @a: row
 * @b: row
 * @_data: unused; the rows hold every key the order reads
 *
 * Return: negative, zero or positive as @a sorts before, with or after @b
 */
static gint
problem_keys_compare( GtkTreeModel *model, GtkTreeIter *a, GtkTreeIter *b,
    gpointer _data )
{
  problem_keys_t first = problem_keys_read( model, a );
  problem_keys_t second = problem_keys_read( model, b );
  gint order;

  /* Sort more severe problems first, then by section, then by row */
  if( first.severity != second.severity )
    order = (gint)second.severity - (gint)first.severity;
  else if( first.section != second.section )
    order = (gint)first.section - (gint)second.section;
  else
    order = first.row - second.row;

  return( order );
}

/**
 * deck_problem_ui_attach() - give a new NEC2 editor's problem pane its store
 * and columns
 *
 * The store keeps its rows sorted errors first, then warnings, then
 * information, each in card order.
 */
void
deck_problem_ui_attach( void )
{
  GtkTreeView *view = problem_pane_view();
  GtkListStore *store =
    gtk_list_store_newv( PROBLEM_COLUMN_COUNT, problem_column_types );
  const problem_text_column_t *text;

  gtk_tree_view_insert_column_with_attributes( view, -1, "",
      gtk_cell_renderer_pixbuf_new(), "icon-name", PROBLEM_COLUMN_ICON, NULL );

  for( text = problem_text_columns;
      text->column != PROBLEM_COLUMN_COUNT; text++ )
  {
    GtkCellRenderer *renderer = gtk_cell_renderer_text_new();

    g_object_set( renderer, "xalign", text->xalign, NULL );
    gtk_tree_view_insert_column_with_attributes( view, -1, "",
        renderer, "text", text->column, NULL );
  }

  gtk_tree_sortable_set_default_sort_func( GTK_TREE_SORTABLE(store),
      problem_keys_compare, NULL, NULL );
  gtk_tree_sortable_set_sort_column_id( GTK_TREE_SORTABLE(store),
      GTK_TREE_SORTABLE_DEFAULT_SORT_COLUMN_ID, GTK_SORT_ASCENDING );

  /* Hand the store to the view, which releases it with the editor */
  gtk_tree_view_set_model( view, GTK_TREE_MODEL(store) );
  g_object_unref( store );
}

/**
 * problem_pane_row_add() - list one problem in the pane's store
 * @store: the pane's store
 * @problem: problem the row shows
 */
static void
problem_pane_row_add( GtkListStore *store, const deck_problem_t *problem )
{
  char *card = deck_card_label( problem->card );
  char *text = mesg_fold_line( g_strdup(problem->text) );
  gchar *line;

  /* Leave the line blank for a card a repair inserted, which has none */
  if( problem->card.line > 0 )
    line = g_strdup_printf( "%d", problem->card.line );
  else
    line = g_strdup( "" );

  gtk_list_store_insert_with_values( store, NULL, -1,
      PROBLEM_COLUMN_ICON,     severity_icon[problem->severity],
      PROBLEM_COLUMN_CARD,     card,
      PROBLEM_COLUMN_LINE,     line,
      PROBLEM_COLUMN_TEXT,     text,
      PROBLEM_COLUMN_SEVERITY, problem->severity,
      PROBLEM_COLUMN_SECTION,  problem->card.section,
      PROBLEM_COLUMN_ROW,      problem->card.row,
      -1 );

  g_free( line );
  g_free( text );
  g_free( card );
}

/**
 * problem_pane_refresh() - list a problem list in the open NEC2 editor's pane
 * @list: problem list the pane shows
 *
 * The pane shows only while @list holds problems.
 */
static void
problem_pane_refresh( const deck_problems_t *list )
{
  GtkListStore *store =
    GTK_LIST_STORE( gtk_tree_view_get_model(problem_pane_view()) );
  int idx;

  gtk_list_store_clear( store );
  for( idx = 0; idx < mem_array_count(list->items); idx++ )
    problem_pane_row_add( store, &list->items[idx] );

  gtk_widget_set_visible(
      Builder_Get_Object(nec2_editor_builder, "nec2_problem_scrolledwindow"),
      mem_array_count(list->items) > 0 );
}

/**
 * problem_count_show() - show a problem list's count of one severity in an
 * indicator label
 * @list: problem list counted
 * @severity: severity counted
 * @label_id: builder id of the main window label showing the count
 */
static void
problem_count_show( const deck_problems_t *list, deck_severity_t severity,
    const char *label_id )
{
  gchar *count = g_strdup_printf( "%d", deck_problems_count(list, severity) );

  gtk_label_set_text( GTK_LABEL(
        Builder_Get_Object(main_window_builder, label_id)), count );
  g_free( count );
}

/**
 * deck_problem_ui_refresh() - show the current load's problems in the main
 * window's indicator and the NEC2 editor's pane
 *
 * The indicator shows from the first load on, so its zero counts report a
 * clean deck.
 */
void
deck_problem_ui_refresh( void )
{
  const deck_problems_t *list = deck_load_problems();

  problem_count_show( list, DECK_ERROR, "main_problem_error_label" );
  problem_count_show( list, DECK_WARNING, "main_problem_warning_label" );
  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_problem_button") );

  if( nec2_edit_window != NULL )
    problem_pane_refresh( list );
  else
  {
    /* The pane exists only in an open NEC2 editor, and opening the editor
     * refreshes it */
  }
}

/**
 * problem_card_reveal() - select a card's row, scroll it into view and open
 * its card editor
 * @view: NEC2 editor card list holding the row
 * @row: 0-based row
 */
static void
problem_card_reveal( GtkTreeView *view, int row )
{
  GtkTreePath *path = gtk_tree_path_new_from_indices( row, -1 );
  GtkTreeIter iter;

  /* Reveal only a row the card list still holds, since removing rows after
   * the load leaves a problem naming a row the list lacks */
  if( gtk_tree_model_get_iter(gtk_tree_view_get_model(view), &iter, path) )
  {
    gtk_tree_selection_select_iter( gtk_tree_view_get_selection(view), &iter );
    gtk_tree_view_scroll_to_cell( view, path, NULL, FALSE, 0.0f, 0.0f );
    selected_treeview = view;
    open_card_editor( view );
  }
  else
  {
    /* The next load lists the deck's rows again and refreshes the pane */
  }

  gtk_tree_path_free( path );
}

/**
 * on_nec2_problem_treeview_row_activated() - go to the card a problem pane
 * row names
 * @view: the problem pane
 * @path: activated row
 * @_column: unused; every column of a row names the same problem
 * @_data: unused; the row holds the card it names
 */
void
on_nec2_problem_treeview_row_activated( GtkTreeView *view, GtkTreePath *path,
    GtkTreeViewColumn *_column, gpointer _data )
{
  GtkTreeModel *model = gtk_tree_view_get_model( view );
  GtkTreeIter iter;
  problem_keys_t keys;

  if( !gtk_tree_model_get_iter(model, &iter, path) )
  {
    BUG( "problem pane activated a row its store lacks\n" );
    return;
  }

  keys = problem_keys_read( model, &iter );

  /* Reveal the card's row, unless the problem names no card or a card the
   * NEC2 editor lists no row for */
  if( (keys.section != DECK_SECTION_NONE) && (keys.row >= 0) )
    problem_card_reveal( *section_views[keys.section], keys.row );
  else
  {
    /* No card row exists to select, so no card editor opens */
  }
}

/**
 * on_main_problem_button_clicked() - show the NEC2 editor listing the problems
 * @_button: unused; one indicator exists
 * @_data: unused; the editor reads the load's problem list itself
 *
 * A closed editor opens through its menu item, whose handler reports why the
 * editor stays closed; an open one is raised.
 */
void
on_main_problem_button_clicked( GtkButton *_button, gpointer _data )
{
  if( nec2_edit_window == NULL )
    gtk_menu_item_activate( GTK_MENU_ITEM(
          Builder_Get_Object(main_window_builder, "nec2_edit")) );
  else
    gtk_window_present( GTK_WINDOW(nec2_edit_window) );
}
