/*
 * deck_problem_ui_pane.c - the NEC2 editor's problem pane
 *
 * The pane lists the current deck load's problems, errors first, as an IDE's
 * problems panel lists a build's diagnostics.
 */

#include "deck_problem_ui_internal.h"
#include "../shared.h"

/* Columns of the problem pane's store: the texts a row shows, then the
 * severity, section and row its order reads, the card table position its
 * reveal finds the card's row by, the card field its activation focuses, and
 * the target and subject its activation opens */
typedef enum
{
  PROBLEM_COLUMN_ICON,
  PROBLEM_COLUMN_CARD,
  PROBLEM_COLUMN_LINE,
  PROBLEM_COLUMN_TEXT,
  PROBLEM_COLUMN_SEVERITY,
  PROBLEM_COLUMN_SECTION,
  PROBLEM_COLUMN_ROW,
  PROBLEM_COLUMN_NUMBER,
  PROBLEM_COLUMN_FIELD,
  PROBLEM_COLUMN_TARGET,
  PROBLEM_COLUMN_SUBJECT,
  PROBLEM_COLUMN_COUNT
} problem_column_t;

/* A shown text column of the pane and its horizontal alignment */
typedef struct
{
  problem_column_t column;
  gfloat           xalign;
} problem_text_column_t;

/* Shown text columns, left to right after the icon */
static const problem_text_column_t problem_text_columns[] =
{
  { .column = PROBLEM_COLUMN_CARD },
  { .column = PROBLEM_COLUMN_LINE, .xalign = 1.0f },
  { .column = PROBLEM_COLUMN_TEXT },
  { .column = PROBLEM_COLUMN_COUNT },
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
  [PROBLEM_COLUMN_NUMBER]   = G_TYPE_INT,
  [PROBLEM_COLUMN_FIELD]    = G_TYPE_INT,
  [PROBLEM_COLUMN_TARGET]   = G_TYPE_INT,

  /* The problem's interned subject, which outlives the store */
  [PROBLEM_COLUMN_SUBJECT]  = G_TYPE_POINTER,
};

/**
 * problem_pane_view() - name the open NEC2 editor's problem pane
 *
 * Return: the pane's tree view
 */
GtkTreeView *
problem_pane_view( void )
{
  return( GTK_TREE_VIEW(
        Builder_Get_Object(nec2_editor_builder, "nec2_problem_treeview")) );
}

/**
 * problem_keys_read() - read the severity, card position, card field and
 * activation target a pane row holds
 * @model: the pane's store
 * @iter: row to read
 *
 * Return: the row's keys
 */
problem_keys_t
problem_keys_read( GtkTreeModel *model, GtkTreeIter *iter )
{
  gint severity, section, row, number, field, target;
  gpointer subject;

  gtk_tree_model_get( model, iter,
      PROBLEM_COLUMN_SEVERITY, &severity,
      PROBLEM_COLUMN_SECTION,  &section,
      PROBLEM_COLUMN_ROW,      &row,
      PROBLEM_COLUMN_NUMBER,   &number,
      PROBLEM_COLUMN_FIELD,    &field,
      PROBLEM_COLUMN_TARGET,   &target,
      PROBLEM_COLUMN_SUBJECT,  &subject,
      -1 );

  return( (problem_keys_t){
      .severity = (deck_severity_t)severity,
      .section  = (deck_section_t)section,
      .row      = row,
      .number   = number,
      .field    = (deck_field_t)field,
      .target   = (deck_target_t)target,
      .subject  = subject } );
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
    order = deck_severity_rank( second.severity ) -
      deck_severity_rank( first.severity );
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
  if( deck_card_has_line(problem->card) )
    line = g_strdup_printf( "%d", problem->card.line );
  else
    line = g_strdup( "" );

  gtk_list_store_insert_with_values( store, NULL, -1,
      PROBLEM_COLUMN_ICON,     severity_styles[problem->severity].icon,
      PROBLEM_COLUMN_CARD,     card,
      PROBLEM_COLUMN_LINE,     line,
      PROBLEM_COLUMN_TEXT,     text,
      PROBLEM_COLUMN_SEVERITY, problem->severity,
      PROBLEM_COLUMN_SECTION,  problem->card.section,
      PROBLEM_COLUMN_ROW,      problem->card.row,
      PROBLEM_COLUMN_NUMBER,   problem->card.number,
      PROBLEM_COLUMN_FIELD,    problem->field,
      PROBLEM_COLUMN_TARGET,   problem->target,
      PROBLEM_COLUMN_SUBJECT,  problem->subject,
      -1 );

  g_free( line );
  g_free( text );
  g_free( card );
}

/**
 * problem_pane_refresh() - list problem lists in the open NEC2 editor's pane
 * @lists: accessors of the problem lists the pane shows, NULL-terminated
 *
 * The pane shows only while @lists hold problems.
 */
void
problem_pane_refresh( const problem_list_get_t lists[] )
{
  GtkListStore *store =
    GTK_LIST_STORE( gtk_tree_view_get_model(problem_pane_view()) );
  int shown = 0;
  int list_idx, idx;

  gtk_list_store_clear( store );
  for( list_idx = 0; lists[list_idx] != NULL; list_idx++ )
  {
    const deck_problems_t *list = lists[list_idx]();

    for( idx = 0; idx < mem_array_count(list->items); idx++ )
      problem_pane_row_add( store, &list->items[idx] );
    shown += mem_array_count( list->items );
  }

  gtk_widget_set_visible(
      Builder_Get_Object(nec2_editor_builder, "nec2_problem_scrolledwindow"),
      shown > 0 );
}
