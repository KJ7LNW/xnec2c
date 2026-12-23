/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU Library General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 *  The official website and doumentation for xnec2c is available here:
 *    https://www.xnec2c.org/
 */

#include "callback_func.h"
#include "anim/anim_dialog.h"
#include "cairo/cairo_draw.h"
#include "config/widget/config_widget.h"
#include "shared.h"
#include "prerender/prerender_state.h"
#include "prerender/prerender_color.h"
#include "color/color_palette.h"
#include "chroma/chroma.h"
#include "render/render_geometry.h"
#include "structure_crnt.h"
#include "window_lifecycle.h"
#include "mem/mem_track.h"

#include "sy_expr.h"
#include "expr_edit.h"
#include "deck/deck_problem.h"
#include "deck/deck_problem_ui.h"
#include "deck/deck_text.h"
#include "optimizers/opt_session.h"

/* Name why the NEC2 editor cannot open, for the disabled menu items' tooltip
 * and the editor's refusal */
static const char *const nec2_editor_no_deck_reason = N_("No open NEC2 input file");

/* Card editors, ended by a row naming no window; each edits one NEC2 editor
 * row through a list store iterator it stores. The GE editor opens through
 * Gend_Editor(), which creates its own window, so its row names no card */
static const card_editor_t card_editors[] =
{
  { .mnemonic = "GW", .shared = { "GC" }, .window = &wire_editor,
    .builder = &wire_editor_builder, .create = create_wire_editor, .edit = Wire_Editor },
  { .mnemonic = "GA", .window = &arc_editor, .builder = &arc_editor_builder,
    .create = create_arc_editor, .edit = Arc_Editor },
  { .mnemonic = "GH", .window = &helix_editor, .builder = &helix_editor_builder,
    .create = create_helix_editor, .edit = Helix_Editor },
  { .mnemonic = "SP", .shared = { "SC", "SM" }, .window = &patch_editor,
    .builder = &patch_editor_builder, .create = create_patch_editor, .edit = Patch_Editor },
  { .mnemonic = "GX", .window = &reflect_editor, .builder = &reflect_editor_builder,
    .create = create_reflect_editor, .edit = Reflect_Editor },
  { .mnemonic = "GS", .window = &scale_editor, .builder = &scale_editor_builder,
    .create = create_scale_editor, .edit = Scale_Editor },
  { .mnemonic = "GR", .window = &cylinder_editor, .builder = &cylinder_editor_builder,
    .create = create_cylinder_editor, .edit = Cylinder_Editor },
  { .mnemonic = "GM", .window = &transform_editor, .builder = &transform_editor_builder,
    .create = create_transform_editor, .edit = Transform_Editor },
  { .window = &gend_editor, .builder = &gend_editor_builder, .edit = Gend_Editor },
  { .mnemonic = "EX", .window = &excitation_command, .builder = &excitation_editor_builder,
    .create = create_excitation_command, .edit = Excitation_Command },
  { .mnemonic = "FR", .window = &frequency_command, .builder = &frequency_editor_builder,
    .create = create_frequency_command, .edit = Frequency_Command },
  { .mnemonic = "GN", .window = &ground_command, .builder = &ground_editor_builder,
    .create = create_ground_command, .edit = Ground_Command },
  { .mnemonic = "GD", .window = &ground2_command, .builder = &ground2_editor_builder,
    .create = create_ground2_command, .edit = Ground2_Command },
  { .mnemonic = "LD", .window = &loading_command, .builder = &loading_editor_builder,
    .create = create_loading_command, .edit = Loading_Command },
  { .mnemonic = "NT", .window = &network_command, .builder = &network_editor_builder,
    .create = create_network_command, .edit = Network_Command },
  { .mnemonic = "TL", .window = &txline_command, .builder = &txline_editor_builder,
    .create = create_txline_command, .edit = Txline_Command },
  { .mnemonic = "RP", .window = &radiation_command, .builder = &radiation_editor_builder,
    .create = create_radiation_command, .edit = Radiation_Command },
  { .mnemonic = "NE", .shared = { "NH" }, .window = &nearfield_command,
    .builder = &nearfield_editor_builder, .create = create_nearfield_command,
    .edit = Nearfield_Command },
  { .mnemonic = "EK", .window = &kernel_command, .builder = &kernel_editor_builder,
    .create = create_kernel_command, .edit = Kernel_Command },
  { .mnemonic = "KH", .window = &intrange_command, .builder = &intrange_editor_builder,
    .create = create_intrange_command, .edit = Intrange_Command },
  { .mnemonic = "XQ", .window = &execute_command, .builder = &execute_editor_builder,
    .create = create_execute_command, .edit = Execute_Command },
  { .mnemonic = "Z0", .window = &zo_command, .builder = &zo_editor_builder,
    .create = create_zo_command, .edit = Zo_Command },
  { .window = NULL }
};

/* Object data key of a card editor window's glade title */
static const gchar card_editor_title_key[] = "card-editor-title";

/* Object data key of the card row a card editor window's title names */
static const gchar card_editor_row_key[] = "card-editor-row";

/* The card row an open request names, held from card_open_request_begin()
 * to card_open_request_end() while the request's editor applies the card it
 * holds first */
static GtkTreeRowReference *card_open_row;

/*-----------------------------------------------------------------------*/

/* Save_Pixbuf()
 *
 * Saves pixbufs as png files
 */
  gboolean
Save_Pixbuf( gpointer save_data )
{
  save_data_t *data = save_data;
  GdkPixbuf *pixbuf;
  GError *error = NULL;

  pixbuf = canvas_capture(data->canvas, data->width, data->height);
  if( pixbuf == NULL )
  {
    pr_err("failed to capture image for %s\n", data->filename);
    return FALSE;
  }

  if( !gdk_pixbuf_save(pixbuf, data->filename, "png", &error, NULL) )
  {
    pr_err("failed to save image %s: %s\n", data->filename, error->message);
    g_error_free(error);
  }

  g_object_unref(pixbuf);
  return FALSE;

} /* Save_Pixbuf() */

/*-----------------------------------------------------------------------*/

/* Nec2_Edit_Save()
 *
 * Prompts user to save NEC2 data if edited
 */
  gboolean
Nec2_Edit_Save( void )
{
  if( isFlagSet(NEC2_EDIT_SAVE) )
  {
    if( nec2_save_dialog == NULL )
    {
      nec2_save_dialog = create_nec2_save_dialog( &nec2_save_dialog_builder );
      gtk_widget_show( nec2_save_dialog );
    }
    return( TRUE );
  }
  else return( FALSE );

} /* Nec2_Edit_Save() */

/*-----------------------------------------------------------------------*/

/**
 * nec2_save_prompt_drop() - drop what awaits a NEC2 editor save that failed
 *
 * Clears the file open, new project and quit requests and the window close
 * that run once a save answering the unsaved-data prompt completes, so a save
 * that failed leaves the session and the editor's edits as they were.
 */
  void
nec2_save_prompt_drop( void )
{
  ClearFlag( OPEN_INPUT | OPEN_NEW_NEC2 | MAIN_QUIT );
  kill_window = NULL;
}

/*-----------------------------------------------------------------------*/

/* Delete_Event()
 *
 * Handles user request to delete a window
 */
  void
Delete_Event( gchar *mesg )
{
  quit_dialog = create_quit_dialog( &quit_dialog_builder );
  gtk_widget_show( quit_dialog );

  if(freq_sweep_active())
  {
    if( isFlagSet(MAIN_QUIT) )
      gtk_label_set_text( GTK_LABEL(
            Builder_Get_Object(quit_dialog_builder, "quit_label")),
          _("The frequency loop is running\n"
            "Are you sure you wish to end the calculation?") );
    else gtk_label_set_text( GTK_LABEL(
          Builder_Get_Object(quit_dialog_builder, "quit_label")),
        _("The frequency loop is running\n"
          "Are you sure you wish to close this window?") );
  }
  else gtk_label_set_text( GTK_LABEL(
        Builder_Get_Object(quit_dialog_builder, "quit_label")), mesg );

} /* Delete_Event() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_edits() - report whether a card editor edits a card
 * @editor: the card editor's card_editors[] row
 * @mnemonic: the card's mnemonic as its row or card button names it
 *
 * The editor's own card matches in either letter case, as its card button's
 * lowercase id names it; a card sharing the editor, eg GC, matches only in
 * capitals.
 *
 * Return: TRUE when @editor edits the card
 */
  static gboolean
card_editor_edits( const card_editor_t *editor, const char *mnemonic )
{
  gboolean edits = (editor->mnemonic != NULL) &&
    (g_ascii_strcasecmp(editor->mnemonic, mnemonic) == 0);

  for( size_t idx = 0; !edits && (editor->shared[idx] != NULL); idx++ )
    edits = (strcmp(editor->shared[idx], mnemonic) == 0);

  return( edits );
} /* card_editor_edits() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_of() - find the card editor a card opens
 * @mnemonic: the card's mnemonic as its row or card button names it
 *
 * Return: the card editor's card_editors[] row; NULL for a card no card
 * editor opens on, eg PQ, a blank or typed name, or GE, whose editor opens
 * through Gend_Editor()
 */
  const card_editor_t *
card_editor_of( const char *mnemonic )
{
  const card_editor_t *editor = card_editors;

  while( (editor->window != NULL) && !card_editor_edits(editor, mnemonic) )
    editor++;

  return( (editor->window != NULL) ? editor : NULL );
} /* card_editor_of() */

/*-----------------------------------------------------------------------*/

/**
 * Open_Editor() - open the card editor of a card list's selected row
 * @view: NEC2 Editor card list holding the selected row
 *
 * Pops up the card editor the selected row's card names, on a user
 * right-click on a NEC2 Editor treeview. SY and GE cards open their own
 * editors; CM, CE and EN cards open nothing.
 *
 * Return: FALSE when @view selects no row, its card names no card editor, a
 * blank or typed name included, or the editor keeps a card it refused; TRUE
 * otherwise.
 */
  gboolean
Open_Editor( GtkTreeView *view )
{
  deck_card_t card = card_of_selected_row( view );

  /* A list selecting no row names no card */
  if( card.section == DECK_SECTION_NONE )
    return( FALSE );

  /* Ignore cards from comments */
  if( (strcmp(card.mnemonic, "CM") == 0) ||
      (strcmp(card.mnemonic, "CE") == 0) )
    return( TRUE );

  /* SY cards use a dedicated text editor (no glade button) */
  if( strcmp(card.mnemonic, "SY") == 0 )
  {
    Sy_Card_Editor( view, EDITOR_EDIT );
    return( TRUE );
  }

  /* The GE editor creates its own window */
  if( strcmp(card.mnemonic, "GE") == 0 )
  {
    Gend_Editor( EDITOR_EDIT );
    return( TRUE );
  }

  /* EN Not editable */
  if( strcmp(card.mnemonic, "EN") == 0 )
    return( TRUE );

  /* Open the card editor the card names; a card naming none, a blank or
   * typed name included, opens nothing */
  return( Card_Clicked(card_editor_of(card.mnemonic), EDITOR_EDIT) );
} /* Open_Editor() */

/*-----------------------------------------------------------------------*/

/**
 * card_fields_exprs_attach() - let each card editor field one field row names
 * hold an SY expression
 * @builder: the card editor's builder
 * @ids: each card field's builder id, NULL for a card field no single editor
 *       field shows
 */
  static void
card_fields_exprs_attach( GtkBuilder *builder, const char *const *ids )
{
  deck_field_t field;

  for( field = DECK_FIELD_I1; field < DECK_FIELD_COUNT; field++ )
  {
    if( ids[field] == NULL ) continue;
    expr_edit_field_attach(
        GTK_SPIN_BUTTON(Builder_Get_Object(builder, ids[field])) );
  }
}

/*-----------------------------------------------------------------------*/

/**
 * card_editor_exprs_attach() - let a card editor's fields showing card fields
 * hold SY expressions
 * @editor: the card editor's card_editors[] row, its window built
 *
 * A card editor writes a card's fields only when it edits a card, so a new
 * card's fields take expressions through handlers the window gains here.
 */
  static void
card_editor_exprs_attach( const card_editor_t *editor )
{
  const char *const *ids;
  int index;

  for( index = 0, ids = card_field_widget_ids(editor, 0); ids != NULL;
      ids = card_field_widget_ids(editor, ++index) )
    card_fields_exprs_attach( *editor->builder, ids );
}

/*-----------------------------------------------------------------------*/

/**
 * card_editor_edits_drop() - discard a card editor's unapplied edits, closing
 * its window when open
 * @editor_fun: the card editor's function, which applies nothing when it finds
 *   EDITOR_QUIT set
 */
  static void
card_editor_edits_drop( gboolean editor_fun(int) )
{
  SetFlag( EDITOR_QUIT );
  editor_fun( EDITOR_APPLY );

  /* A busy card editor returns before reading the flag */
  ClearFlag( EDITOR_QUIT );

} /* card_editor_edits_drop() */

/*-----------------------------------------------------------------------*/

/**
 * Card_Clicked() - open a card editor on a card
 * @editor: the card editor's card_editors[] row, NULL for a card no card
 *   editor opens on
 * @action: EDITOR_NEW for a new card, EDITOR_EDIT for the card a card list's
 *   selected row holds
 *
 * An editor already open applies the card it holds first, and one whose card
 * is refused keeps it, its typed values and its marks, coming to the front.
 *
 * Return: TRUE when the editor opened on the card; FALSE when @editor is NULL
 * or the editor keeps the card it refused
 */
  gboolean
Card_Clicked( const card_editor_t *editor, int action )
{
  gboolean opened = TRUE;

  if( editor == NULL )
    return( FALSE );

  if( *editor->window == NULL )
  {
    /* The edits a closed window left unapplied belong to no open card */
    card_editor_edits_drop( editor->edit );
    *editor->window = editor->create( editor->builder );
    card_editor_exprs_attach( editor );
    gtk_widget_show( *editor->window );
  }
  else opened = editor->edit( EDITOR_APPLY );

  if( opened )
    editor->edit( action );
  else gtk_window_present( GTK_WINDOW(*editor->window) );

  return( opened );
}/* Card_Clicked() */

/*-----------------------------------------------------------------------*/

/**
 * card_open_request_begin() - hold the card row an open request names
 * @view: the card list whose selected row the request opens
 *
 * The held row names the card the request's editor edits, while the editor
 * applies the card it holds first; card_open_request_end() releases it.
 */
  void
card_open_request_begin( GtkTreeView *view )
{
  GtkTreeModel *model;
  GtkTreeIter iter;
  GtkTreePath *path;

  if( card_open_row != NULL )
  {
    BUG( "card_open_request_begin(): an open request already holds a card row\n" );
    return;
  }

  if( gtk_tree_selection_get_selected(gtk_tree_view_get_selection(view), &model, &iter) )
  {
    path = gtk_tree_model_get_path( model, &iter );
    card_open_row = gtk_tree_row_reference_new( model, path );
    gtk_tree_path_free( path );
  }
  else
  {
    /* A card list selecting no row names no card, and Open_Editor opens none */
  }

} /* card_open_request_begin() */

/*-----------------------------------------------------------------------*/

/**
 * card_open_request_end() - release the card row card_open_request_begin() held
 */
  void
card_open_request_end( void )
{
  gtk_tree_row_reference_free( card_open_row );
  card_open_row = NULL;

} /* card_open_request_end() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_title_base() - give a card editor window's glade title
 * @editor: the card editor window
 *
 * Keeps the title the window shows when first asked, its glade title, as
 * object data of the window for every later title.
 *
 * Return: the glade title, owned by @editor
 */
  static const gchar *
card_editor_title_base( GtkWidget *editor )
{
  gchar *base = g_object_get_data( G_OBJECT(editor), card_editor_title_key );

  if( base != NULL ) return( base );

  base = g_strdup( gtk_window_get_title(GTK_WINDOW(editor)) );
  g_object_set_data_full( G_OBJECT(editor), card_editor_title_key, base, g_free );

  return( base );
} /* card_editor_title_base() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_title_set() - title a card editor window with the card a row holds
 * @editor: the card editor window
 * @store: the card list holding the row
 * @iter: the card's row
 *
 * Titles the window with its glade title, then the card's deck file and line,
 * its mnemonic and its row as the problem pane numbers them, and the tag a
 * wire card gives.  A row added since the deck was listed holds no deck line
 * and shows no file and line.
 */
  void
card_editor_title_set( GtkWidget *editor, GtkListStore *store, GtkTreeIter *iter )
{
  deck_card_t card = card_of_row( GTK_TREE_MODEL(store), iter );
  gchar *deck_name, *location, *label, *title;
  gint tag;

  /* Deck file name and line, in the problem log lines' file:line form */
  if( deck_card_has_line(card) )
  {
    deck_name = g_path_get_basename( rc_config.input_file );
    location = deck_card_location( deck_name, card );
    g_free( deck_name );
  }
  else
  {
    /* A row added since the deck was listed has no deck line */
    location = g_strdup( "" );
  }

  /* Glade title, then the card and row as the problem pane names them, then a
   * wire's tag, each title shape one translatable layout */
  label = deck_card_label( card );
  if( wire_card_named(card.mnemonic) )
  {
    gtk_tree_model_get( GTK_TREE_MODEL(store), iter, GEOM_COL_I1, &tag, -1 );
    title = g_strdup_printf( _("%s — %s%s, Tag Number %d"),
        card_editor_title_base(editor), location, label, tag );
  }
  else
  {
    /* Other cards give no wire a tag */
    title = g_strdup_printf( _("%s — %s%s"),
        card_editor_title_base(editor), location, label );
  }
  g_free( label );
  g_free( location );

  gtk_window_set_title( GTK_WINDOW(editor), title );
  g_free( title );
} /* card_editor_title_set() */

/*-----------------------------------------------------------------------*/

/**
 * card_radio_activate() - check the radio button a card field's value names
 * @builder: the card editor's builder holding the radio buttons
 * @names: radio button widget ids in value order
 * @count: number of ids @names holds
 * @first: the field value names[0] stands for
 * @field: the card mnemonic and field the buttons show, eg "GN I1"
 * @value: the field's value
 *
 * Checks the button standing for @value, and logs a value no button stands
 * for, which leaves the group's checked button unchanged.
 */
  void
card_radio_activate( GtkBuilder *builder, gchar *const *names, int count,
    int first, const char *field, int value )
{
  if( !builder_radio_activate(builder, names, count, value - first) )
    pr_warn( _("Card field %s holds %d, which none of its radio buttons shows\n"),
        field, value );
  else
  {
    /* The button standing for the value is checked */
  }
} /* card_radio_activate() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_title_clear() - title a card editor window with its glade title
 * @editor: the card editor window
 *
 * A card editor starting a New card edits no card row, and an editor whose
 * card row a change removed holds none, so its title names no card and
 * follows no row.
 */
  void
card_editor_title_clear( GtkWidget *editor )
{
  g_object_set_data( G_OBJECT(editor), card_editor_row_key, NULL );
  gtk_window_set_title( GTK_WINDOW(editor), card_editor_title_base(editor) );
} /* card_editor_title_clear() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_row_hold() - title a card editor window with a card row's card
 * and follow the row
 * @editor: the card editor window
 * @store: the card list holding the row
 * @iter: the card's row
 *
 * The window keeps a reference to the row, which follows the row as rows
 * ahead of it come, go or move, until the editor names another row, starts
 * a New card or closes.
 */
  static void
card_editor_row_hold( GtkWidget *editor, GtkListStore *store, GtkTreeIter *iter )
{
  GtkTreePath *path = gtk_tree_model_get_path( GTK_TREE_MODEL(store), iter );

  g_object_set_data_full( G_OBJECT(editor), card_editor_row_key,
      gtk_tree_row_reference_new(GTK_TREE_MODEL(store), path),
      (GDestroyNotify)gtk_tree_row_reference_free );
  gtk_tree_path_free( path );
  card_editor_title_set( editor, store, iter );

} /* card_editor_row_hold() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_title_follow() - retitle a card editor window whose card row a
 * card list change moved or rewrote
 * @editor: the card editor window
 * @model: the card list's store
 * @row: the card row the window's title names, a row of @model
 * @first: first 0-based row the change moved or rewrote
 * @last: last 0-based row the change moved or rewrote
 *
 * A row outside @first to @last keeps its card, place and deck line, and so
 * the title naming it.
 */
  static void
card_editor_title_follow(
    GtkWidget *editor,
    GtkTreeModel *model,
    GtkTreeRowReference *row,
    gint first,
    gint last )
{
  GtkTreePath *path;
  GtkTreeIter iter;
  gint row_index;

  /* A change removing the card's row leaves the editor naming no card */
  if( !gtk_tree_row_reference_valid(row) )
  {
    card_editor_title_clear( editor );
    return;
  }

  path = gtk_tree_row_reference_get_path( row );
  row_index = gtk_tree_path_get_indices( path )[0];
  if( (row_index >= first) && (row_index <= last) )
  {
    gtk_tree_model_get_iter( model, &iter, path );
    card_editor_title_set( editor, GTK_LIST_STORE(model), &iter );
  }
  else
  {
    /* The change left the card's row where it was, holding what it held */
  }
  gtk_tree_path_free( path );

} /* card_editor_title_follow() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_titles_follow_rows() - retitle the open card editors whose card
 * rows a card list change moved or rewrote
 * @model: the card list's store
 * @first: first 0-based row the change moved or rewrote
 * @last: last 0-based row the change moved or rewrote
 */
  static void
card_editor_titles_follow_rows( GtkTreeModel *model, gint first, gint last )
{
  GtkTreeRowReference *row;

  for( const card_editor_t *card_editor = card_editors;
      card_editor->window != NULL; card_editor++ )
  {
    GtkWidget *editor = *card_editor->window;

    /* Only an open editor whose title names a row of this card list follows it */
    if( editor == NULL ) continue;
    row = g_object_get_data( G_OBJECT(editor), card_editor_row_key );
    if( (row == NULL) || (gtk_tree_row_reference_get_model(row) != model) ) continue;

    card_editor_title_follow( editor, model, row, first, last );
  }

} /* card_editor_titles_follow_rows() */

/*-----------------------------------------------------------------------*/

/**
 * card_row_changed() - retitle the card editors naming a card list row a write
 * rewrote, eg the tag an Apply gave it or the deck line a reload gave it
 * @model: the card list's store
 * @path: the rewritten row
 * @_iter: unused; @path names the row
 * @_data: unused; the handler is connected with no data
 */
  static void
card_row_changed( GtkTreeModel *model, GtkTreePath *path, GtkTreeIter *_iter, gpointer _data )
{
  gint row_index = gtk_tree_path_get_indices( path )[0];

  card_editor_titles_follow_rows( model, row_index, row_index );

} /* card_row_changed() */

/*-----------------------------------------------------------------------*/

/**
 * card_row_inserted() - retitle the card editors naming card list rows that a
 * row inserted ahead of them moved down
 * @model: the card list's store
 * @path: the inserted row, which holds no card until its write
 * @_iter: unused; @path names the row
 * @_data: unused; the handler is connected with no data
 */
  static void
card_row_inserted( GtkTreeModel *model, GtkTreePath *path, GtkTreeIter *_iter, gpointer _data )
{
  card_editor_titles_follow_rows( model, gtk_tree_path_get_indices(path)[0] + 1, G_MAXINT );

} /* card_row_inserted() */

/*-----------------------------------------------------------------------*/

/**
 * card_row_deleted() - retitle the card editors naming card list rows that a
 * row removed ahead of them moved up, and clear those naming the removed row
 * @model: the card list's store
 * @path: the removed row's place
 * @_data: unused; the handler is connected with no data
 */
  static void
card_row_deleted( GtkTreeModel *model, GtkTreePath *path, gpointer _data )
{
  card_editor_titles_follow_rows( model, gtk_tree_path_get_indices(path)[0], G_MAXINT );

} /* card_row_deleted() */

/*-----------------------------------------------------------------------*/

/**
 * card_rows_reordered() - retitle the card editors naming rows of a card list
 * whose rows moved, eg a card moved behind the owner row an Apply landed
 * @model: the card list's store
 * @_path: unused; a list store reorders its only level
 * @_iter: unused; as @_path
 * @_new_order: unused; each editor's row reference gives its card's new row
 * @_data: unused; the handler is connected with no data
 */
  static void
card_rows_reordered(
    GtkTreeModel *model,
    GtkTreePath *_path,
    GtkTreeIter *_iter,
    gpointer _new_order,
    gpointer _data )
{
  card_editor_titles_follow_rows( model, 0, G_MAXINT );

} /* card_rows_reordered() */

/*-----------------------------------------------------------------------*/

/**
 * card_editor_titles_follow() - keep the titles of card editors naming rows of
 * a card list naming their cards as the list changes
 * @store: the card list's store
 *
 * A write rewriting a card's row, eg the tag an Apply gives it or the deck
 * line a reload gives it, retitles the editors naming that row; rows
 * inserted, removed or moved ahead of a card retitle the editors naming the
 * rows they move.
 */
  void
card_editor_titles_follow( GtkListStore *store )
{
  g_signal_connect( store, "row-changed", G_CALLBACK(card_row_changed), NULL );
  g_signal_connect( store, "row-inserted", G_CALLBACK(card_row_inserted), NULL );
  g_signal_connect( store, "row-deleted", G_CALLBACK(card_row_deleted), NULL );
  g_signal_connect( store, "rows-reordered", G_CALLBACK(card_rows_reordered), NULL );

} /* card_editor_titles_follow() */

/*-----------------------------------------------------------------------*/

/**
 * card_row_open() - read the card row an open request names into its editor
 * @editor: the card editor window, titled with the card it edits
 * @view: the card list the editor edits
 * @store: the card list's store
 * @iter: the editor's card row, set to the request's row
 * @name: set to the card's mnemonic, three bytes
 *
 * An editor opened on a row while it holds another card applies that card
 * first, and the apply can select a row it inserts or an owner row, or
 * remove the request's row.  The row card_open_request_begin() held names
 * the card the editor edits and becomes the selected row; a request whose
 * row the apply removed leaves @iter on the card the editor holds.  The
 * editor's title names the card @iter holds and follows its row.
 */
  void
card_row_open(
    GtkWidget *editor,
    GtkTreeView *view,
    GtkListStore *store,
    GtkTreeIter *iter,
    gchar *name )
{
  GtkTreePath *path;
  gchar *str;

  if( (card_open_row == NULL) ||
      (gtk_tree_row_reference_get_model(card_open_row) != GTK_TREE_MODEL(store)) )
  {
    BUG( "card_row_open(): no open request names a row of the editor's card list\n" );
    return;
  }

  if( gtk_tree_row_reference_valid(card_open_row) )
  {
    path = gtk_tree_row_reference_get_path( card_open_row );
    gtk_tree_model_get_iter( GTK_TREE_MODEL(store), iter, path );
    gtk_tree_path_free( path );
    gtk_tree_selection_select_iter( gtk_tree_view_get_selection(view), iter );
  }
  else
  {
    /* The apply of the editor's card removed the request's row, so the
     * editor keeps that card */
  }

  gtk_tree_model_get( GTK_TREE_MODEL(store), iter, GEOM_COL_NAME, &str, -1 );
  Strlcpy( name, str, 3 );
  g_free( str );

  card_editor_row_hold( editor, store, iter );

} /* card_row_open() */

/*-----------------------------------------------------------------------*/

/* Main_Rdpattern_Activate()
 *
 * Callback function for the Radiation Pattern draw button
 */
  void
Main_Rdpattern_Activate( gboolean from_menu )
{
  /* Sync common projection spinbuttons from the master view. */
  if( rdpattern_view != NULL && rdpattern_view->rotation_master != NULL )
  {
    view_update_spin_display( rdpattern_view );
  }
  else if( rdpattern_view != NULL )
  {
    /* Initialize radiation pattern projection from its spin widgets */
    double wr = gtk_spin_button_get_value( rotate_rdpattern );
    double wi = gtk_spin_button_get_value( incline_rdpattern );
    view_set_angles( rdpattern_view, wr, wi );
  }

  /* Reset zoom value */
  if( rdpattern_view != NULL )
    view_set_zoom( rdpattern_view,
        (float)(gtk_spin_button_get_value( rdpattern_zoom ) / 100.0) );

  /* Redo currents if not reaching this function
   * from the menu callback (e.g. not user action) */
  if( !from_menu ) fetch_freq_data();

  /* Display frequency in freq spinbutton */
  if( from_menu && calc_data.FR_cards )
    gtk_spin_button_set_value( GTK_SPIN_BUTTON(rdpattern_frequency), calc_data.freq_mhz );

} /* Main_Rdpattern_Activate() */

/*-----------------------------------------------------------------------*/

/* Main_Freqplots_Activate()
 *
 * Callback function for for the main Frequency Plots button
 */
  void
Main_Freqplots_Activate( void )
{
  /* Feedpoint-undefined excitations still plot the radiation-derived panels;
   * notify the user that the VSWR and impedance panels are suppressed. */
  if( !fpat_has_feedpoint() )
    pr_notice(_("Excitation type %d has no feedpoint: VSWR and impedance plots are hidden.\n"), fpat.ixtyp);

} /* Main_Freqplots_Activate() */

/*-----------------------------------------------------------------------*/

/** rdpattern_mode_apply() - Apply the radiation-pattern field mode
 *
 * Config post_apply hook for rc_config.rdpattern_mode.  Runs at window
 * create, on restore, and on every field-mode toggle change; the enum
 * member selects far-field gain, near E/H field, or neither.  Without valid
 * card data the renderer shows the status message on the queued redraw.
 */
  void
rdpattern_mode_apply( void )
{
  gboolean have_data;

  if( rc_config.rdpattern_mode == RDPAT_FIELD_GAIN )
    have_data = isFlagSet( ENABLE_RDPAT );
  else if( rc_config.rdpattern_mode == RDPAT_FIELD_EHFIELD )
    have_data = ( fpat.nfeh != 0 );
  else if( rc_config.rdpattern_mode == RDPAT_FIELD_DISABLED )
    have_data = FALSE;
  else
  {
    BUG("invalid rdpattern_mode=%d\n",
        rc_config.rdpattern_mode);
    have_data = FALSE;
  }

  if( have_data )
  {
    if( window_is_open(RDPATTERN_WINDOW) && !freq_sweep_active())
      fetch_freq_data();
  }
  else
    canvas_queue_redraw(CANVAS_RDPATTERN, TRUE);

  Set_Window_Labels();

  /* The active pattern surface decides whether near- or far-field classes
   * present content, so the animation controls re-read that truth here. */
  anim_panel_sensitivity();
} /* rdpattern_mode_apply() */

const config_refresh_t rdpattern_mode_apply_refresh =
  { .fn = rdpattern_mode_apply, .cls = REFRESH_COMMIT_ONLY };

/*-----------------------------------------------------------------------*/

/** structure_view_apply() - Apply the main-window structure view
 *
 * Config post_apply hook for rc_config.structure_view.  Runs at window
 * create, on restore, and on every view radio change; the enum member
 * selects geometry, charges, or currents.  Currents and charges fetch the
 * step data.  The rad-pattern structure overlay tracks the same view.
 */
  void
structure_view_apply( void )
{
  const char *label;

  if( rc_config.structure_view == STRUCT_VIEW_CURRENTS )
    label = _("View Currents");
  else if( rc_config.structure_view == STRUCT_VIEW_CHARGES )
    label = _("View Charges");
  else /* STRUCT_VIEW_DISABLED: geometry only */
    label = _("View Geometry");

  gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
          main_window_builder, "struct_label")), label );

  if( rc_config.structure_view == STRUCT_VIEW_DISABLED )
  {
    /* Geometry view: redraw the structure if a frequency loop is not
     * running */
    if(!freq_sweep_active())
      canvas_queue_redraw(CANVAS_STRUCTURE, TRUE);
  }
  else
  {
    /* Currents or charges: fetch the step data while no sweep owns the step
     * index; a cache hit rebuilds the structure through freq_step_update_ui() */
    if(!freq_sweep_active())
      fetch_freq_data();
  }

  /* The rad-pattern structure overlay tracks the structure view */
  if( overlay_struct_active() )
    canvas_queue_redraw(CANVAS_RDPATTERN, TRUE);

  /* The displayed quantity decides whether the segment and patch classes
   * present content, so the animation controls re-read that truth here. */
  anim_panel_sensitivity();

} /* structure_view_apply() */

const config_refresh_t structure_view_apply_refresh =
  { .fn = structure_view_apply, .cls = REFRESH_COMMIT_ONLY };

/*-----------------------------------------------------------------------*/

/* Open_Filechooser()
 *
 * Opens the file chooser dialog to select open or save files
 */
  GtkWidget *
Open_Filechooser(
    GtkFileChooserAction action,
    char *pattern,
    char *prefix,
    char *filename,
    char *foldername )
{
  /* Create file chooser and set action */
  GtkBuilder *builder;
  GtkWidget *chooser = create_filechooserdialog( &builder );
  gtk_file_chooser_set_action( GTK_FILE_CHOOSER(chooser), action );

  /* Create and set a filter for the file pattern */
  GtkFileFilter *filter = gtk_file_filter_new();
  gtk_file_filter_add_pattern( filter, pattern );

  /* Set the filter name */
  if( strcmp(pattern, "*.png") == 0 )
    gtk_file_filter_set_name( filter, _("PNG images (*.png)") );
  else if( strcmp(pattern, "*.gplot") == 0 )
    gtk_file_filter_set_name( filter, _("GNUplot files (*.gplot)") );
  else if( strcmp(pattern, "*.nec") == 0 )
    gtk_file_filter_set_name( filter, _("NEC2 files (*.nec)") );
  else if( strcmp(pattern, "*.s1p") == 0 )
    gtk_file_filter_set_name( filter, _("Touchstone 1-port files (*.s1p)") );
  else if( strcmp(pattern, "*.s2p") == 0 )
    gtk_file_filter_set_name( filter, _("Touchstone 2-port files (*.s2p)") );
  else if( strcmp(pattern, "*.csv") == 0 )
    gtk_file_filter_set_name( filter, _("Comma-separated CSV files (*.csv)") );

  /* Add and set filter */
  gtk_file_chooser_add_filter( GTK_FILE_CHOOSER(chooser), filter );
  gtk_file_chooser_set_filter( GTK_FILE_CHOOSER(chooser), filter );

  /* Set current filename if given */
  if( filename != NULL )
  {
    char fname[144];
    if( prefix != NULL )
    {
      Strlcpy( fname, rc_config.working_dir, sizeof(fname) );
      Strlcat( fname, filename, sizeof(fname) );
    }
    else
      Strlcpy( fname, filename, sizeof(fname) );

    gtk_file_chooser_set_current_name(
        GTK_FILE_CHOOSER(chooser), fname );
  }

  /* Set folder name if given */
  if( foldername != NULL )
    gtk_file_chooser_set_current_folder(
        GTK_FILE_CHOOSER(chooser), foldername );
  gtk_widget_show( chooser);
  g_object_unref( builder );

  return( chooser );

} /* Open_Filechooser() */

/*-----------------------------------------------------------------------*/

/* Filechooser_Response()
 *
 * Handles the on_filechooserdialog_response callback
 */
  void
Filechooser_Response(
    GtkDialog *dialog,
    gint response_id,
    int saveas_width,
    int saveas_height )
{
  /* User selects a file name to save a pixbuf to file */
  if( response_id == GTK_RESPONSE_OK )
  {
    gchar *fname;
    gchar filename[LINE_LEN];
    char *str;

    /* Get the "save as" file name */
    fname = gtk_file_chooser_get_filename( GTK_FILE_CHOOSER(dialog) );
    Strlcpy( filename, fname, sizeof(filename) );
    Gtk_Widget_Destroy( (GtkWidget **)&dialog );

    if( isFlagSet(NEC2_SAVE) )
    {
      /* Cat a file extension if not already there */
      str = strstr( filename, ".nec" );
      if( (str == NULL) || (str[4] != '\0') )
        Strlcat( filename, ".nec", sizeof(filename) );

      /* The deck written to the new file name becomes the input file; a
       * failed save keeps the edits, dropping what awaits the save */
      if( !nec2_editor_save_apply(filename) )
        nec2_save_prompt_drop();
    }
    else if( isFlagSet(OPEN_INPUT) )
    {
      input_open_request( fname );
      ClearFlag( OPEN_INPUT );
    }
    else if( isFlagSet(IMAGE_SAVE) )
    {
      /* cat a file extension if not already there */
      str = strstr( filename, ".png" );
      if( (str == NULL) || (str[4] != '\0') )
        Strlcat( filename, ".png", sizeof(filename) );

      /* Save screen shots after redraw and when GTK is finished tasks */
      static save_data_t save_data;

      canvas_queue_redraw( saveas_canvas, TRUE );

      save_data.canvas = saveas_canvas;
      save_data.width  = saveas_width;
      save_data.height = saveas_height;
      Strlcpy( save_data.filename, filename, sizeof(save_data.filename) );
      g_idle_add( Save_Pixbuf, (gpointer)&save_data );
      ClearFlag( IMAGE_SAVE );
    }
    else if( isFlagSet(RDPAT_GNUPLOT_SAVE) )
    {
      /* cat a file extension if not already there */
      str = strstr( filename, ".gplot" );
      if( (str == NULL) || (str[6] != '\0') )
        Strlcat( filename, ".gplot", sizeof(filename) );
      Save_RadPattern_Gnuplot_Data( filename );
      ClearFlag( RDPAT_GNUPLOT_SAVE );
    }
    else if( isFlagSet(PLOTS_GNUPLOT_SAVE) )
    {
      /* cat a file extension if not already there */
      str = strstr( filename, ".gplot" );
      if( (str == NULL) || (str[6] != '\0') )
        Strlcat( filename, ".gplot", sizeof(filename) );
      Save_FreqPlots_Gnuplot_Data( filename );
      ClearFlag( PLOTS_GNUPLOT_SAVE );
    }
    else if( isFlagSet(STRUCT_GNUPLOT_SAVE) )
    {
      /* cat a file extension if not already there */
      str = strstr( filename, ".gplot" );
      if( (str == NULL) || (str[6] != '\0') )
        Strlcat( filename, ".gplot", sizeof(filename) );
      Save_Struct_Gnuplot_Data( filename );
      ClearFlag( STRUCT_GNUPLOT_SAVE );
    }
    else if ( filechooser_callback != NULL )
    {
      str = strstr( filename, filechooser_callback->extension );
      if( (str == NULL) || (str[strlen(filechooser_callback->extension)] != '\0') )
        Strlcat( filename, filechooser_callback->extension, sizeof(filename) );
      filechooser_callback->callback(filename);
      mem_free(&filechooser_callback);
    }
    g_free( fname );

    /* Open file chooser if user requested an input file to be opened */
    if( isFlagSet(OPEN_INPUT) )
    {
      file_chooser = Open_Filechooser(
          GTK_FILE_CHOOSER_ACTION_OPEN,
          "*.nec", NULL, NULL, rc_config.working_dir );
      return;
    }

    /* Open a new NEC2 project */
    if( isFlagSet(OPEN_NEW_NEC2) )
    {
      /* A new project holds no deck */
      input_deck_close();

      /* Open editor window if needed */
      if( nec2_edit_window == NULL )
      {
        Open_Nec2_Editor( NEC2_EDITOR_NEW );
      }
      else Nec2_Input_File_Treeview( NEC2_EDITOR_NEW );

      rc_config.input_file[0] = '\0';
      selected_treeview = cmnt_treeview;
    }

    /* A quit that reached this prompt completes through the one quit
     * coordinator, which persists the configuration at the exit edge */
    if( isFlagSet(MAIN_QUIT) )
      xnec2c_request_quit();
    else
      /* Kill window that initiated edited data save */
      Gtk_Widget_Destroy( &kill_window );

  } /* if( response_id == GTK_RESPONSE_OK ) */
  else
  {
    mem_free(&filechooser_callback);
    ClearFlag( ALL_CHOOSER_FLAGS );
  }

} /* Filechooser_Response() */

/*-----------------------------------------------------------------------*/

/* Open_Nec2_Editor()
 *
 * Opens NEC2 editor window and fills
 * tree view according to action flag
 */
  void
Open_Nec2_Editor( int action )
{
  nec2_edit_window = create_nec2_editor( &nec2_editor_builder );
  Set_Window_Geometry( nec2_edit_window,
      rc_config.nec2_edit_x, rc_config.nec2_edit_y,
      rc_config.nec2_edit_width, rc_config.nec2_edit_height );
  gtk_widget_show( nec2_edit_window );
  Update_Window_Titles();

  cmnt_treeview = GTK_TREE_VIEW(
      Builder_Get_Object(nec2_editor_builder, "nec2_cmnt_treeview") );
  geom_treeview = GTK_TREE_VIEW(
      Builder_Get_Object(nec2_editor_builder, "nec2_geom_treeview") );
  cmnd_treeview = GTK_TREE_VIEW(
      Builder_Get_Object(nec2_editor_builder, "nec2_cmnd_treeview") );
  deck_problem_ui_attach();

  /* List the deck's cards, then the current load's problems */
  Nec2_Input_File_Treeview( action );
  deck_problem_ui_refresh();

  geom_adjustment =
    gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(
          Builder_Get_Object(nec2_editor_builder, "geom_scrolledwindow")) );
  cmnd_adjustment =
    gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(
          Builder_Get_Object(nec2_editor_builder, "cmnd_scrolledwindow")) );

  Update_Window_Titles();

} /* Open_Nec2_Editor() */

/**
 * nec2_editor_open() - open the NEC2 editor on the loaded deck
 *
 * Opens a closed editor listing the loaded deck's cards, with its comment card
 * list selected, and leaves an open editor and the card list its user selected
 * as they are. While no deck is open the editor stays closed, and the refusal
 * reports why.
 */
void
nec2_editor_open( void )
{
  /* Abort if no open input file */
  if( input_fp == NULL )
  {
    Stop( ERR_OK, "%s", _(nec2_editor_no_deck_reason) );
    return;
  }

  if( nec2_edit_window == NULL )
  {
    Open_Nec2_Editor( NEC2_EDITOR_RELOAD );
    selected_treeview = cmnt_treeview;
  }
  else
  {
    /* An open editor keeps the card list its user selected */
  }
}

/**
 * nec2_editor_item_sync() - Show whether a window's NEC2 editor item can open
 * @type: window holding the menu item
 *
 * Disables the item, its tooltip naming why, while no deck is open, and
 * enables it with no tooltip otherwise.  A window holding no builder holds no
 * item to show.
 */
void
nec2_editor_item_sync( window_t type )
{
  GtkWidget *item = window_nec2_edit_item( type );

  if( item == NULL )
    return;

  if( input_fp == NULL )
  {
    gtk_widget_set_sensitive( item, FALSE );
    gtk_widget_set_tooltip_text( item, _(nec2_editor_no_deck_reason) );
  }
  else
  {
    gtk_widget_set_sensitive( item, TRUE );
    gtk_widget_set_tooltip_text( item, NULL );
  }
}

/**
 * nec2_editor_items_sync() - Show whether every window's NEC2 editor item can
 * open, after the deck opens or closes
 */
void
nec2_editor_items_sync( void )
{
  for( window_t type = MAIN_WINDOW; type < WINDOW_COUNT; type++ )
    nec2_editor_item_sync( type );
}

/**
 * menu_items_sync() - Show whether each action item of a menu can run
 * @builder: builder holding the menu's items
 * @items: the menu's action item rows, ended by a row naming no item
 *
 * Disables each item, its tooltip naming why, while its action cannot run;
 * otherwise enables it, its tooltip showing the row's advice or none.
 */
void
menu_items_sync( GtkBuilder *builder, const menu_item_t *items )
{
  for( const menu_item_t *row = items; row->item_id != NULL; row++ )
  {
    GtkWidget *item = Builder_Get_Object( builder, row->item_id );
    const char *refusal = row->refusal();

    gtk_widget_set_sensitive( item, refusal == NULL );
    if( refusal != NULL )
      gtk_widget_set_tooltip_text( item, refusal );
    else if( row->hint != NULL )
      gtk_widget_set_tooltip_text( item, row->hint() );
    else
      // a row naming no advice query shows no tooltip while its action can run
      gtk_widget_set_tooltip_text( item, NULL );
  }
}

/*-----------------------------------------------------------------------*/

/* Nec2_Apply_Checkbuton()
 *
 * Checks whether the NEC2 editor's "Apply" check button is active
 */

  gboolean
Nec2_Apply_Checkbutton( void )
{
  return( gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(
          Builder_Get_Object(nec2_editor_builder, "nec2_apply_checkbutton" ))) );
}

/*-----------------------------------------------------------------------*/

/* engine_buffers_free()
 *
 * Frees every mem-tracked owner shared by parent and child: the math library,
 * the per-frequency model caches, engine data and scratch buffers, the symbol
 * table, child_procs (inherited across fork), and the locale, then emits the
 * report.  Both cleanup paths end here.
 */
  static void
engine_buffers_free( void )
{
  /* Free the per-frequency model caches owned by parent and child alike. */
  free_rdpattern_buffers();
  Free_Nearfield_Fstep_Buffers();
  free_crnt_fstep_buffers();
  prerender_state_free();
  free_struct_colors();

  /* Free the draw-time patch-flow scratch before its borrowed geometry. */
  render_patch_flow_free();

  /* Free the engine data buffers owned by parent and child alike. */
  input_data_free();
  geometry_data_free();
  ggrid_free();
  calc_data_free();

  /* Free the engine scratch buffers kept in file-scope statics. */
  fields_data_free();
  ground_data_free();
  somnec_data_free();
  matrix_data_free();
  calc_scratch_free();
  gnuplot_data_free();

  /* Free the symbol table now that every reader has stopped. */
  sy_cleanup();

  /* Free the deck's card table, the last load's problems and its sweeps'
   * problems; parent and children each read the deck. */
  deck_card_table_free();
  deck_problems_clear( deck_load_problems() );
  deck_problems_clear( deck_run_problems() );

  /* child_procs is inherited across fork(); both processes free their copy. */
  child_procs_free();

  /* Emit the report now; an empty registry makes any survivor an ownership bug. */
  if( rc_config.mem_report_enabled )
    mem_report("exit");

} /* engine_buffers_free() */

/*-----------------------------------------------------------------------*/

/**
 * parent_cleanup() - Release parent process state after gtk_main() returns
 *
 * Stop asynchronous work and tear down the windows, views, and frequency-plot
 * state the child never builds before shared engine storage.
 */
  void
parent_cleanup( void )
{
  /* Stop both optimizers before any structure they read is torn down:
   * opt_shutdown cancels and joins the built-in simplex/PSO worker;
   * optimizer_output_stop signals the external inotify watcher's run flag
   * and joins it. */
  opt_shutdown();
  optimizer_output_stop();

  /* Free a deck path an open holds for the optimizer run's end: a quit
   * during the run returns from its completion handler before the load,
   * and no load starts once teardown begins. */
  input_open_pending_free();

  /* Join the frequency driver before the state its steps write is freed. */
  Stop_Frequency_Loop();

  /* Dispatch the transport refresh its tail posts: gtk_main() has returned,
   * so no loop remains to run that source or release its payload.  The
   * windows still stand, so the refresh reaches live widgets. */
  while( g_main_context_iteration(NULL, FALSE) ) {}

  /* Destroy every top-level window to halt drawing and run each destroy
   * chain; the SY window's chain frees its renderer. */
  main_windows_destroy();
  config_widget_cleanup();

  free_structure_segs();

  /* Free the views that no widget can reach now. */
  view_free( &structure_view );
  view_free( &rdpattern_view );

  /* Free the frequency-plot views before the freq_loop_data array their
   * entries point into. */
  freqplots_cleanup();

  engine_buffers_free();

} /* parent_cleanup() */

/*-----------------------------------------------------------------------*/

/* child_cleanup()
 *
 * Forked-child teardown, run from child_exit() on command-pipe EOF.  The child
 * builds no windows, views, or optimizers, so it frees only the shared engine
 * buffers and emits its report.
 */
  void
child_cleanup( void )
{
  engine_buffers_free();

} /* child_cleanup() */

/*-----------------------------------------------------------------------*/


/*-----------------------------------------------------------------------*/

/**
 * Draw_Colorcode() - Draw the radiation pattern gain legend strip
 * @cr: cairo context of the radiation-pattern color-code drawing area
 *
 * Sweeps the magnitude ramp linearly across the strip so each column
 * carries the color the far-field surface shows at that fraction of its
 * gain range.
 */
  void
Draw_Colorcode( cairo_t *cr )
{
  const palette_t *ramp = palette_get( PALETTE_RAMP );
  int idx;

  for( idx = 0; idx < COLORCODE_WIDTH; idx++ )
  {
    double gain_fraction =
      (double)idx / (double)(COLORCODE_WIDTH - 1);

    cairo_set_source_rgb_f( cr,
        palette_lookup_scaled( ramp, gain_fraction, 1.0 ) );
    Cairo_Draw_Line( cr, idx, 0, idx, COLORCODE_HEIGHT );
  }

} /* Draw_Colorcode() */

/*-----------------------------------------------------------------------*/

/**
 * draw_colorcode_projected() - Draw the structure legend strip
 * @cr: cairo context of the main-window color-code drawing area
 *
 * Colorizes each strip position through the active color projection and
 * scale so the legend matches the displayed wire/patch mapping; bounds
 * for the dB floor come from the displayed quantity's cmin/cmax.
 */
  void
draw_colorcode_projected( cairo_t *cr )
{
  chroma_proj_t proj = chroma_proj_active();
  color_tone_t fam = color_tone_active();
  const chroma_proj_row_t *row = &chroma_proj_rows[proj];
  const palette_t *pal = palette_get(chroma_proj_palette_kind(row->hue_enc));
  tone_param_t tp;
  int idx;

  tone_param_init( &tp, fam );

  for( idx = 0; idx < COLORCODE_WIDTH; idx++ )
  {
    double p = (double)idx / (double)(COLORCODE_WIDTH - 1);
    /* Ramp maps the value axis through the tone transfer s(n); the diverging
     * and cyclic wheels sweep their domain linearly. */
    double coord = (row->hue_enc == HUE_MAG_RAMP)
        ? color_tones[fam].transfer( p, &tp ) : p;
    rgb_f_t c = palette_lookup_scaled( pal, coord, 1.0 );

    cairo_set_source_rgb( cr, c.r, c.g, c.b );
    Cairo_Draw_Line( cr, idx, 0, idx, COLORCODE_HEIGHT );
  }

} /* draw_colorcode_projected() */

/*-----------------------------------------------------------------------*/

/* Gtk_Widget_Destroy()
 *
 * A safety wrapper around gtk_widget_destroy()
 * Checks that the widget is not null before killing it
 */
  void
Gtk_Widget_Destroy( GtkWidget **widget )
{
  if( *widget != NULL )
  {
    gtk_widget_destroy( *widget );
    *widget = NULL;
  }

} /* Gtk_Widget_Destroy() */

/*------------------------------------------------------------------*/

/**
 * card_editors_close() - close every open card editor window
 *
 * Each card editor edits one NEC2 editor row through a list store iterator it
 * stores; closing them leaves no iterator naming a row about to be removed.
 */
  void
card_editors_close( void )
{
  for( const card_editor_t *editor = card_editors; editor->window != NULL; editor++ )
    Gtk_Widget_Destroy( editor->window );

} /* card_editors_close() */

/*------------------------------------------------------------------*/

/**
 * card_editor_quit() - close a card editor window, discarding its unapplied
 * edits
 * @editor: the card editor's window, NULL while it is closed
 * @editor_fun: the card editor's function, which closes its window, applying
 *   nothing, when it finds EDITOR_QUIT set
 */
  void
card_editor_quit( GtkWidget *editor, gboolean editor_fun(int) )
{
  if( editor != NULL )
    card_editor_edits_drop( editor_fun );
  else
  {
    /* A closed card editor holds no card row */
  }

} /* card_editor_quit() */

/*------------------------------------------------------------------*/

