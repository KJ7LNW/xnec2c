/*
 * deck_problem_ui_clicks.c - clicks and key presses in the problem pane and
 * the NEC2 editor's card lists
 *
 * A click on a pane row selects its card's row in the card lists, activating
 * the row opens its target, the card's editor focused on the problem's field
 * or Symbol Overrides focused on the problem's symbol, and selecting a card
 * row no problem names clears the pane's selection.
 */

#include "deck_problem_ui_internal.h"
#include "../shared.h"
#include "../sy_overrides.h"

static void card_field_open( const problem_keys_t *keys );
static void symbol_override_open( const problem_keys_t *keys );

/* Opener of each target a pane row's activation opens */
static const problem_opener_t problem_openers[DECK_TARGET_COUNT] =
{
  [DECK_TARGET_CARD_FIELD]      = { .open = card_field_open },
  [DECK_TARGET_SYMBOL_OVERRIDE] = { .open = symbol_override_open },
};

/**
 * event_selects_row() - tell whether a tree view's input event can select
 * another row
 * @event: event the tree view handled
 *
 * A primary button press selects the row it lands on, and a key press can
 * move the selection, eg an arrow key; no other event selects a row.
 *
 * Return: TRUE for a primary button press or a key press, FALSE otherwise
 */
static gboolean
event_selects_row( const GdkEvent *event )
{
  return( ((event->type == GDK_BUTTON_PRESS) &&
        (event->button.button == GDK_BUTTON_PRIMARY)) ||
      (event->type == GDK_KEY_PRESS) );
}

/**
 * problem_card_reveal() - select a card's row, put its card list's cursor on
 * it and scroll it into view
 * @view: NEC2 editor card list holding the card
 * @number: the card's card table position
 *
 * Return: TRUE when the card list holds a row listing the card, FALSE
 * otherwise
 */
static gboolean
problem_card_reveal( GtkTreeView *view, int number )
{
  GtkTreeModel *model = gtk_tree_view_get_model( view );
  GtkTreeIter iter;
  gboolean held = gtk_tree_model_get_iter_first( model, &iter );

  /* Find the row listing the card, which edits since the load can have moved
   * or removed */
  while( held && (card_of_row(model, &iter).number != number) )
    held = gtk_tree_model_iter_next( model, &iter );

  /* Reveal only a row the card list still holds; the cursor lets the arrow
   * keys move on from the revealed row */
  if( held )
  {
    GtkTreePath *path = gtk_tree_model_get_path( model, &iter );

    gtk_tree_view_set_cursor( view, path, NULL, FALSE );
    gtk_tree_view_scroll_to_cell( view, path, NULL, FALSE, 0.0f, 0.0f );
    gtk_tree_path_free( path );
    selected_treeview = view;
  }
  else
  {
    /* The next load lists the deck's rows again and refreshes the pane */
  }

  return( held );
}

/**
 * problem_row_reveal() - reveal the card row a problem pane row names
 * @keys: the keys of the problem's pane row
 *
 * Return: the card list revealing the row, NULL when the problem names no
 * card or its card list lacks the row
 */
static GtkTreeView *
problem_row_reveal( problem_keys_t keys )
{
  GtkTreeView *revealed = NULL;

  /* Reveal the card's row, unless the problem names no card */
  if( (keys.section != DECK_SECTION_NONE) &&
      problem_card_reveal(*section_lists[keys.section].view, keys.number) )
    revealed = *section_lists[keys.section].view;
  else
  {
    /* No card row exists to select */
  }

  return( revealed );
}

/**
 * on_nec2_problem_treeview_event_after() - reveal the card row of the problem
 * a click or key press selected in the problem pane
 * @widget: the problem pane
 * @event: event the pane handled
 * @_data: unused; the selected pane row names the card
 *
 * Revealing opens no card editor, so one click goes to the card's row; a
 * double click reveals at its first press, and its activation opens the
 * editor.
 */
void
on_nec2_problem_treeview_event_after( GtkWidget *widget, GdkEvent *event,
    gpointer _data )
{
  GtkTreeModel *model;
  GtkTreeIter iter;

  /* Most events are pointer motion, which selects no row */
  if( likely(!event_selects_row(event)) )
    return;

  if( gtk_tree_selection_get_selected(
        gtk_tree_view_get_selection(GTK_TREE_VIEW(widget)), &model, &iter) )
    problem_row_reveal( problem_keys_read(model, &iter) );
  else
  {
    /* The input left no problem selected, eg a key press in an empty pane */
  }
}

/**
 * on_nec2_card_treeview_event_after() - clear the problem pane's selection
 * once a click or key press selects a card row no listed problem names
 * @widget: NEC2 editor card list
 * @event: event the card list handled
 * @_data: unused; the list's section and selected row name the card
 *
 * A card row holding a problem leaves the pane's selection standing.  Rows
 * the program selects raise no event, so a pane click's reveal clears
 * nothing.
 */
void
on_nec2_card_treeview_event_after( GtkWidget *widget, GdkEvent *event,
    gpointer _data )
{
  deck_card_t card;
  const deck_problem_t *problem;

  /* Most events are pointer motion, which selects no row */
  if( likely(!event_selects_row(event)) )
    return;

  /* An input leaving no card row selected selects no clean row */
  card = card_of_selected_row( GTK_TREE_VIEW(widget) );
  if( card.section == DECK_SECTION_NONE )
    return;

  problem = card_row_most_severe_problem( shown_lists, card );

  if( problem == NULL )
    gtk_tree_selection_unselect_all(
        gtk_tree_view_get_selection(problem_pane_view()) );
  else
  {
    /* The selected card holds a problem the pane can show */
  }
}

/**
 * card_field_open() - open the card editor of the card a problem pane row
 * names, focused on the problem's field
 * @keys: the keys of the activated pane row
 *
 * The card's row is revealed first, as one click reveals it.
 */
static void
card_field_open( const problem_keys_t *keys )
{
  GtkTreeView *card_list = problem_row_reveal( *keys );

  /* Open the revealed card's editor at the problem's field */
  if( (card_list != NULL) && open_card_editor(card_list) )
    selected_card_field_focus( card_list, keys->field );
  else
  {
    /* No card row exists to select, or the open editor keeps a card it
     * refused, so no editor holds the problem's card */
  }
}

/**
 * symbol_override_open() - open Symbol Overrides focused on the override of
 * the symbol a problem pane row names
 * @keys: the keys of the activated pane row
 *
 * Serves the openers' one signature.  The SY card's editor stays closed, since
 * the override supersedes the card's edits; one click on the row reveals the
 * card.
 */
static void
symbol_override_open( const problem_keys_t *keys )
{
  sy_overrides_symbol_focus( keys->subject );
}

/**
 * on_nec2_problem_treeview_row_activated() - open the target a problem pane
 * row names
 * @view: the problem pane
 * @path: activated row
 * @_column: unused; every column of a row names the same problem
 * @_data: unused; the row holds the target it names
 *
 * Enter and a double click activate a row.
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

  if( unlikely((unsigned int)keys.target >= DECK_TARGET_COUNT) )
    BUG( "problem pane row names target %d, which no opener opens\n",
        (int)keys.target );
  else
    problem_openers[keys.target].open( &keys );
}
