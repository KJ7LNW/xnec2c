/*
 * deck_problem_ui_card_rows.c - the NEC2 editor's card list rows: the card
 * each row holds and the color its problems paint it
 *
 * Card list rows take the system theme color of their card's most severe
 * problem as their background.
 */

#include "deck_problem_ui_internal.h"
#include "../shared.h"
#include "../editors.h"

/* NEC2 editor card list holding each section's rows */
const section_list_t section_lists[DECK_SECTION_COUNT] =
{
  [DECK_SECTION_COMMENT]  = { .view = &cmnt_treeview, .store = &cmnt_store,
                              .name_column = CMNT_COL_NAME, .line_column = -1,
                              .card_column = CMNT_COL_CARD },
  [DECK_SECTION_GEOMETRY] = { .view = &geom_treeview, .store = &geom_store,
                              .name_column = GEOM_COL_NAME, .line_column = GEOM_COL_LINE,
                              .card_column = GEOM_COL_CARD },
  [DECK_SECTION_COMMAND]  = { .view = &cmnd_treeview, .store = &cmnd_store,
                              .name_column = CMND_COL_NAME, .line_column = CMND_COL_LINE,
                              .card_column = CMND_COL_CARD },
};

/**
 * card_list_section() - name the deck section a NEC2 editor card list holds
 * @model: the card list's store
 *
 * Return: the list's section, DECK_SECTION_NONE for a store listing no section
 */
static deck_section_t
card_list_section( GtkTreeModel *model )
{
  deck_section_t found = DECK_SECTION_NONE;
  int section;

  for( section = 0; section < DECK_SECTION_COUNT; section++ )
  {
    if( GTK_TREE_MODEL(*section_lists[section].store) != model ) continue;
    found = (deck_section_t)section;
  }

  return( found );
}

/**
 * card_row_most_severe_problem() - find the most severe problem naming the
 * card of a card list row
 * @lists: NULL-terminated accessors of the problem lists read
 * @card: the row's card
 *
 * Return: the first of the card's most severe problems, NULL for a card no
 * problem names
 */
const deck_problem_t *
card_row_most_severe_problem( const problem_list_get_t lists[], deck_card_t card )
{
  const deck_problem_t *found = NULL;
  int list_idx, idx;

  for( list_idx = 0; lists[list_idx] != NULL; list_idx++ )
  {
    const deck_problems_t *list = lists[list_idx]();

    for( idx = 0; idx < mem_array_count(list->items); idx++ )
    {
      const deck_problem_t *problem = &list->items[idx];

      if( !deck_card_same(problem->card, card) )
        continue;

      /* Keep the most severe problem */
      if( (found == NULL) ||
          (deck_severity_rank(problem->severity) >
           deck_severity_rank(found->severity)) )
        found = problem;
      else
      {
        /* An earlier problem of the row is at least as severe */
      }
    }
  }

  return( found );
}

/**
 * card_row_color() - name the system theme color painting a card list row
 * @lists: NULL-terminated accessors of the problem lists read
 * @card: the row's card
 *
 * Return: the color name of the card's most severe problem, NULL for a card no
 * problem names or whose most severe problem paints no row
 */
static const char *
card_row_color( const problem_list_get_t lists[], deck_card_t card )
{
  const deck_problem_t *problem = card_row_most_severe_problem( lists, card );
  const char *color = NULL;

  if( problem != NULL )
    color = severity_styles[problem->severity].row_color;
  else
  {
    /* No problem names the row */
  }

  return( color );
}

/**
 * deck_problem_ui_card_row_paint() - paint a NEC2 editor card list cell's
 * background with the system theme color of its card's most severe problem
 * @column: the cell's column, whose tree view's style names the row colors
 * @renderer: the cell's renderer
 * @model: the card list's store, which names the deck section
 * @iter: the cell's row
 * @_data: unused; the store and the row name the card
 *
 * A cell data function of every card list column.  A row no problem names, a
 * row holding only information and a theme naming no such color paint no
 * background.
 */
void
deck_problem_ui_card_row_paint( GtkTreeViewColumn *column,
    GtkCellRenderer *renderer, GtkTreeModel *model, GtkTreeIter *iter,
    gpointer _data )
{
  GtkWidget *view = gtk_tree_view_column_get_tree_view( column );
  deck_card_t card = card_of_row( model, iter );
  const char *color;
  GdkRGBA rgba;

  /* card_of_row() reported the store no card list holds */
  if( card.section == DECK_SECTION_NONE )
    return;

  color = card_row_color( shown_lists, card );

  /* Paint the color the theme names, else clear the background a renderer
   * reused across rows carries from the row it drew before */
  if( (color != NULL) && gtk_style_context_lookup_color(
        gtk_widget_get_style_context(view), color, &rgba) )
    g_object_set( renderer, "cell-background-rgba", &rgba, NULL );
  else
    g_object_set( renderer, "cell-background-set", FALSE, NULL );
}

/**
 * card_lists_redraw() - redraw the NEC2 editor's card lists, whose row colors
 * follow the load's problem list
 */
void
card_lists_redraw( void )
{
  int section;

  for( section = 0; section < DECK_SECTION_COUNT; section++ )
    gtk_widget_queue_draw( GTK_WIDGET(*section_lists[section].view) );
}

/**
 * card_of_row() - read the card a NEC2 editor card list row holds
 * @model: the list's store, which names the card's deck section
 * @iter: the row
 *
 * Return: the card, by section, row, deck line, card table position and
 * mnemonic; a comment row's card and a row added since the deck was listed
 * hold line 0, and an added row holds position 0.  A store no
 * card list holds gives a card of DECK_SECTION_NONE.
 */
deck_card_t
card_of_row( GtkTreeModel *model, GtkTreeIter *iter )
{
  deck_card_t card = { .section = card_list_section( model ) };
  const section_list_t *list;
  GtkTreePath *path;
  gchar *mnemonic;

  if( card.section == DECK_SECTION_NONE )
  {
    BUG( "card row read from a store no NEC2 editor card list holds\n" );
    return( card );
  }

  list = &section_lists[card.section];
  path = gtk_tree_model_get_path( model, iter );
  card.row = gtk_tree_path_get_indices( path )[0];
  gtk_tree_path_free( path );
  gtk_tree_model_get( model, iter, list->name_column, &mnemonic,
      list->card_column, &card.number, -1 );
  g_strlcpy( card.mnemonic, mnemonic, sizeof(card.mnemonic) );
  g_free( mnemonic );

  if( list->line_column >= 0 )
    gtk_tree_model_get( model, iter, list->line_column, &card.line, -1 );
  else
  {
    /* Comment rows hold no deck line, so their cards keep line 0 */
  }

  return( card );
}

/**
 * card_of_selected_row() - read the card a NEC2 editor card list's selected
 * row holds
 * @view: the card list
 *
 * Return: the card, as card_of_row() reads it; a list selecting no row gives
 * a card of DECK_SECTION_NONE.
 */
deck_card_t
card_of_selected_row( GtkTreeView *view )
{
  GtkTreeModel *model;
  GtkTreeIter iter;

  /* A list selecting no row holds no card */
  if( !gtk_tree_selection_get_selected(
        gtk_tree_view_get_selection(view), &model, &iter) )
    return( (deck_card_t){ .section = DECK_SECTION_NONE } );

  return( card_of_row(model, &iter) );
}
