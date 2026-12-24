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

#include "nec2_model.h"
#include "shared.h"
#include "input.h"
#include "expr_edit.h"
#include "deck/deck_problem_ui.h"
#include "deck/deck_text.h"
#include "optimizers/opt_session.h"

/**
 * struct cell_refusal - a card list cell edit the evaluator refused, whose
 * cell reopens its editor holding the refused text
 * @view: the card list holding the cell
 * @column: the cell's column
 * @renderer: the cell's renderer
 * @row: the cell's row, which a relisted store invalidates
 * @text: the refused text
 * @messages: the evaluator's messages, a newline apart
 */
typedef struct cell_refusal
{
  GtkTreeView         *view;
  GtkTreeViewColumn   *column;
  GtkCellRenderer     *renderer;
  GtkTreeRowReference *row;
  gchar               *text;
  gchar               *messages;
} cell_refusal_t;

/* Idle source of the queued save and apply of committed edits; 0 while none waits */
static guint nec2_editor_apply_source;

/*------------------------------------------------------------------------*/

/* Zero_Store()
 *
 * Zeros out a list store row properly handling data types
 * start_idx: Starting column index to zero out (after name column)
 * stop_idx: Optional stopping column index, or -1 for all columns
 */
void Zero_Store(GtkListStore *store, GtkTreeIter *iter, int ncols, int start_idx, int stop_idx)
{
  int idx;

  if (ncols == CMNT_NUM_COLS)
  {
    if (start_idx <= CMNT_COL_NAME && (stop_idx == -1 || CMNT_COL_NAME <= stop_idx))
      gtk_list_store_set(store, iter, CMNT_COL_NAME, "", -1);
    if (start_idx <= CMNT_COL_COMMENT && (stop_idx == -1 || CMNT_COL_COMMENT <= stop_idx))
      gtk_list_store_set(store, iter, CMNT_COL_COMMENT, "", -1);
  }
  else if (ncols == GEOM_NUM_COLS)
  {
    if (start_idx <= GEOM_COL_NAME && (stop_idx == -1 || GEOM_COL_NAME <= stop_idx))
      gtk_list_store_set(store, iter, GEOM_COL_NAME, "", -1);
    for (idx = (start_idx <= GEOM_COL_I1 ? GEOM_COL_I1 : start_idx);
         idx <= (stop_idx == -1 ? GEOM_COL_I2 : MIN(stop_idx, GEOM_COL_I2)); idx++)
      gtk_list_store_set(store, iter, idx, 0, -1);
    for (idx = (start_idx <= GEOM_COL_F1 ? GEOM_COL_F1 : start_idx);
         idx <= (stop_idx == -1 ? GEOM_COL_F7 : MIN(stop_idx, GEOM_COL_F7)); idx++)
      gtk_list_store_set(store, iter, idx, 0.0, -1);

    /* Clear shadow expression columns corresponding to zeroed visible columns */
    for (idx = (start_idx <= GEOM_COL_I1 ? GEOM_COL_I1 : start_idx);
         idx <= (stop_idx == -1 ? GEOM_COL_F7 : MIN(stop_idx, GEOM_COL_F7)); idx++)
      gtk_list_store_set(store, iter, GEOM_EXPR_COL(idx), "", -1);
    if (stop_idx == -1)
      gtk_list_store_set(store, iter, GEOM_COL_RAW, "", -1);
  }
  else if (ncols == CMND_NUM_COLS)
  {
    if (start_idx <= CMND_COL_NAME && (stop_idx == -1 || CMND_COL_NAME <= stop_idx))
      gtk_list_store_set(store, iter, CMND_COL_NAME, "", -1);
    for (idx = (start_idx <= CMND_COL_I1 ? CMND_COL_I1 : start_idx);
         idx <= (stop_idx == -1 ? CMND_COL_I4 : MIN(stop_idx, CMND_COL_I4)); idx++)
      gtk_list_store_set(store, iter, idx, 0, -1);
    for (idx = (start_idx <= CMND_COL_F1 ? CMND_COL_F1 : start_idx);
         idx <= (stop_idx == -1 ? CMND_COL_F6 : MIN(stop_idx, CMND_COL_F6)); idx++)
      gtk_list_store_set(store, iter, idx, 0.0, -1);

    /* Clear shadow expression columns corresponding to zeroed visible columns */
    for (idx = (start_idx <= CMND_COL_I1 ? CMND_COL_I1 : start_idx);
         idx <= (stop_idx == -1 ? CMND_COL_F6 : MIN(stop_idx, CMND_COL_F6)); idx++)
      gtk_list_store_set(store, iter, CMND_EXPR_COL(idx), "", -1);
    if (stop_idx == -1)
      gtk_list_store_set(store, iter, CMND_COL_RAW, "", -1);
  }
}

/* Insert_Columns()
 *
 * Inserts columns in a list store using direct text binding (no shadow columns).
 * Used for the comments treeview only.  Each cell takes its row's problem
 * background.
 */
  static void
Insert_Columns(
    GtkTreeView *view,
    GtkListStore* store,
    int ncols,
    char *colname[] )
{
  int idx;
  GtkTreeModel *model;
  GtkCellRenderer *renderer;
  gint column_count;

  for( idx = 0; idx < ncols; idx++ )
  {
    renderer = gtk_cell_renderer_text_new();
    g_object_set(renderer, "editable", TRUE, NULL);
    g_signal_connect( renderer, "edited",
        (GCallback)cell_edited_callback, view );
    g_object_set_data( G_OBJECT(renderer),
        "column", GUINT_TO_POINTER(idx) );
    column_count = gtk_tree_view_insert_column_with_attributes(
        view, -1, colname[idx], renderer, "text", idx, NULL );

    /* Paint each row's problem background once the text attribute applies */
    gtk_tree_view_column_set_cell_data_func(
        gtk_tree_view_get_column(view, column_count - 1), renderer,
        deck_problem_ui_card_row_paint, NULL, NULL );
  }
  model = GTK_TREE_MODEL(store);
  gtk_tree_view_set_model( view, model );

  /* Destroy model automatically with view */
  g_object_unref( model );

} /* Insert_Columns() */

/*------------------------------------------------------------------------*/

/* Per-column layout info passed as user_data to expr_cell_data_func.
 * Parameterizes the single cell-data function for both geometry and
 * command treeviews. */
typedef struct
{
  guint vis_col;   /* visible column index (0=Name, 1+=data) */
  int   raw_col;   /* column index for raw card text: SY or unreadable card */
  int   name_col;  /* column index for card mnemonic */
  int   first_i;   /* first integer data column */
  int   last_i;    /* last integer data column */
  int   first_ei;  /* first shadow expression column */
} ExprCellInfo;

/*------------------------------------------------------------------------*/

/* expr_cell_data_func()
 *
 * Unified cell-data function for geometry and command treeview columns.
 *   - Raw rows (raw_col non-empty, an SY or unreadable card): name column
 *     shows the raw text, rest blank, and no cell edits, since the raw column
 *     alone holds the card's text; activating the row opens its card editor.
 *   - Shadow expression column non-empty: display expression text.
 *   - Otherwise: render stored numeric value.
 * Every cell takes its row's problem background first.
 */
static void
expr_cell_data_func( GtkTreeViewColumn *col, GtkCellRenderer *renderer,
    GtkTreeModel *model, GtkTreeIter *iter, gpointer data )
{
  ExprCellInfo *info = (ExprCellInfo *)data;
  gchar *raw = NULL;
  gchar *expr = NULL;
  gchar buf[64];

  /* Paint the row's problem background ahead of the branches that return
   * after filling the cell's text */
  deck_problem_ui_card_row_paint( col, renderer, model, iter, NULL );

  gtk_tree_model_get(model, iter, info->raw_col, &raw, -1);
  gboolean raw_row = (raw != NULL) && (raw[0] != '\0');

  /* A raw row's cells edit nothing; every other row's cells edit its fields */
  g_object_set( renderer, "editable", !raw_row, NULL );

  if( unlikely(raw_row) )
  {
    /* Raw row: name column shows the raw text, numeric columns blank */
    if( info->vis_col == 0 )
      g_object_set(renderer, "text", raw, NULL);
    else
      g_object_set(renderer, "text", "", NULL);

    g_free(raw);
    return;
  }

  g_free(raw);
  raw = NULL;

  if( info->vis_col == 0 )
  {
    gchar *name = NULL;

    gtk_tree_model_get(model, iter, info->name_col, &name, -1);
    g_object_set(renderer, "text", name != NULL ? name : "", NULL);
    g_free(name);
    return;
  }

  /* Map visible column index to data column and shadow expression column */
  int data_col = info->first_i + (info->vis_col - 1);
  int expr_col = data_col - info->first_i + info->first_ei;

  gtk_tree_model_get(model, iter, expr_col, &expr, -1);

  if( expr != NULL && expr[0] != '\0' )
  {
    g_object_set(renderer, "text", expr, NULL);
    g_free(expr);
    return;
  }

  g_free(expr);
  expr = NULL;

  /* Plain numeric: format int or double */
  if( data_col <= info->last_i )
  {
    gint iv = 0;

    gtk_tree_model_get(model, iter, data_col, &iv, -1);
    g_snprintf(buf, sizeof(buf), "%d", iv);
  }
  else
  {
    gdouble fv = 0.0;

    gtk_tree_model_get(model, iter, data_col, &fv, -1);
    g_snprintf(buf, sizeof(buf), "%g", fv);
  }

  g_object_set(renderer, "text", buf, NULL);

} /* expr_cell_data_func() */

/*------------------------------------------------------------------------*/

/* Insert_Expr_Columns()
 *
 * Inserts treeview columns using a cell-data function to render expression
 * text from shadow columns in preference to plain numeric values.
 * Allocates an ExprCellInfo per column; GTK frees via destroy_notify.
 */
  static void
Insert_Expr_Columns(
    GtkTreeView *view,
    GtkListStore *store,
    int ncols,
    char *colname[],
    int raw_col,
    int name_col,
    int first_i,
    int last_i,
    int first_ei )
{
  int idx;
  GtkTreeViewColumn *col;
  GtkCellRenderer *renderer;

  for( idx = 0; idx < ncols; idx++ )
  {
    renderer = gtk_cell_renderer_text_new();
    g_signal_connect( renderer, "edited",
        (GCallback)cell_edited_callback, view );
    g_object_set_data( G_OBJECT(renderer),
        "column", GUINT_TO_POINTER(idx) );

    ExprCellInfo *info = g_new(ExprCellInfo, 1);
    info->vis_col  = idx;
    info->raw_col  = raw_col;
    info->name_col = name_col;
    info->first_i  = first_i;
    info->last_i   = last_i;
    info->first_ei = first_ei;

    col = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(col, colname[idx]);
    gtk_tree_view_column_pack_start(col, renderer, TRUE);
    gtk_tree_view_column_set_cell_data_func(col, renderer,
        expr_cell_data_func, info, g_free);
    gtk_tree_view_append_column(view, col);
  }

  gtk_tree_view_set_model(view, GTK_TREE_MODEL(store));
  g_object_unref(GTK_TREE_MODEL(store));

} /* Insert_Expr_Columns() */

/*------------------------------------------------------------------------*/

/* Create_List_Stores()
 *
 * Create stores needed for the treeview
 */
  static void
Create_List_Stores( void )
{
  /* Comments column names */
  char *cmnt_col_name[CMNT_NUM_VIS_COLS] =
  { _("Card"), _("Comments") };

  /* Geometry visible column names — shadow columns are data-only, not displayed */
  char *geom_col_name[GEOM_NUM_VIS_COLS] =
  { _("Card"), "I1", "I2", "F1", "F2", "F3", "F4", "F5", "F6", "F7" };

  /* Command visible column names — shadow columns are data-only, not displayed */
  char *cmnd_col_name[CMND_NUM_VIS_COLS] =
  { _("Card"), "I1", "I2", "I3", "I4", "F1", "F2", "F3", "F4", "F5", "F6" };


  /* Create list stores only if needed */
  if( cmnt_store != NULL ) return;

  /* Create comments list store */
  cmnt_store = gtk_list_store_new(
      CMNT_NUM_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT );

  /* Create geometry data list store
   * Visible: Name(str), I1-I2(int), F1-F7(double)
   * Shadow:  EI1-EI2(str), EF1-EF7(str), RAW(str), LINE(int), CARD(int) */
  geom_store = gtk_list_store_new(
      GEOM_NUM_COLS, G_TYPE_STRING,
      G_TYPE_INT, G_TYPE_INT,
      G_TYPE_DOUBLE, G_TYPE_DOUBLE,
      G_TYPE_DOUBLE, G_TYPE_DOUBLE,
      G_TYPE_DOUBLE, G_TYPE_DOUBLE,
      G_TYPE_DOUBLE,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING,
      G_TYPE_STRING,
      G_TYPE_INT, G_TYPE_INT );

  /* Create control commands data list store
   * Visible: Name(str), I1-I4(int), F1-F6(double)
   * Shadow:  EI1-EI4(str), EF1-EF6(str), RAW(str), LINE(int), CARD(int) */
  cmnd_store = gtk_list_store_new(
      CMND_NUM_COLS, G_TYPE_STRING,
      G_TYPE_INT, G_TYPE_INT,
      G_TYPE_INT, G_TYPE_INT,
      G_TYPE_DOUBLE, G_TYPE_DOUBLE,
      G_TYPE_DOUBLE, G_TYPE_DOUBLE,
      G_TYPE_DOUBLE, G_TYPE_DOUBLE,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING, G_TYPE_STRING,
      G_TYPE_STRING,
      G_TYPE_INT, G_TYPE_INT );

  /* Insert visible comment columns (plain text binding; no shadow columns) */
  Insert_Columns(
      cmnt_treeview, cmnt_store, CMNT_NUM_VIS_COLS, cmnt_col_name );

  /* Insert visible geometry columns with expression-aware cell-data renderer */
  Insert_Expr_Columns(
      geom_treeview, geom_store, GEOM_NUM_VIS_COLS, geom_col_name,
      GEOM_COL_RAW, GEOM_COL_NAME, GEOM_COL_I1, GEOM_COL_I2, GEOM_COL_EI1 );

  /* Insert visible command columns with expression-aware cell-data renderer */
  Insert_Expr_Columns(
      cmnd_treeview, cmnd_store, CMND_NUM_VIS_COLS, cmnd_col_name,
      CMND_COL_RAW, CMND_COL_NAME, CMND_COL_I1, CMND_COL_I4, CMND_COL_EI1 );

  /* Open card editors' titles follow their cards through each card list change */
  card_editor_titles_follow( geom_store );
  card_editor_titles_follow( cmnd_store );

} /* Create_List_Stores() */

/*------------------------------------------------------------------------*/

/**
 * editor_stores_clear() - clear every NEC2 editor card list
 *
 * Each card editor edits its card's rows through list store iterators it
 * stores, so the card editors close before the rows vanish.
 */
  static void
editor_stores_clear( void )
{
  card_editors_close();
  gtk_list_store_clear( cmnt_store );
  gtk_list_store_clear( geom_store );
  gtk_list_store_clear( cmnd_store );

} /* editor_stores_clear() */

/*------------------------------------------------------------------------*/

/* Create_Default_File()
 *
 * Creates a default NEC2 file if needed
 */
  static void
Create_Default_File( void )
{
  GtkTreeIter iter;
  char str[64];
  size_t s = sizeof( str );
  GtkTreeSelection *selection =
    gtk_tree_view_get_selection( cmnt_treeview );


  /* Clear all tree views */
  editor_stores_clear();

  /* Append a default comment row */
  Strlcpy( str, _("--- NEC2 Input File created or edited by "), s );
  Strlcat( str, PACKAGE_STRING, s );
  Strlcat( str, " ---", s );
  gtk_list_store_append( cmnt_store, &iter );
  gtk_list_store_set(
      cmnt_store, &iter,
      CMNT_COL_NAME, "CM",
      CMNT_COL_COMMENT, str, -1 );

  gtk_tree_selection_select_iter( selection, &iter );

  /* Append a default CE card */
  gtk_list_store_append( cmnt_store, &iter );
  gtk_list_store_set(
      cmnt_store, &iter,
      CMNT_COL_NAME, "CE",
      CMNT_COL_COMMENT,
      _("--- End Comments ---"),
      -1 );

  /* Append a dipole wire (GW) card */
  gtk_list_store_append( geom_store, &iter );
  gtk_list_store_set( geom_store, &iter,
      GEOM_COL_NAME, "GW",
      GEOM_COL_I1, 1,
      GEOM_COL_I2, 15,
      GEOM_COL_F1, 0.0,
      GEOM_COL_F2, 0.0,
      GEOM_COL_F3, -1.0,
      GEOM_COL_F4, 0.0,
      GEOM_COL_F5, 0.0,
      GEOM_COL_F6, 1.0,
      GEOM_COL_F7, 0.015,
      -1 );

  /* Append a geometry end (GE) card */
  gtk_list_store_append( geom_store, &iter );
  gtk_list_store_set( geom_store,
      &iter, GEOM_COL_NAME, "GE", -1 );
  Zero_Store(geom_store, &iter, GEOM_NUM_COLS, GEOM_COL_I1, -1);

  /* Append an excitation (EX) card */
  gtk_list_store_append( cmnd_store, &iter );
  gtk_list_store_set( cmnd_store, &iter,
      CMND_COL_NAME, "EX",
      CMND_COL_I1, 0,
      CMND_COL_I2, 1,
      CMND_COL_I3, 8,
      CMND_COL_I4, 0,
      CMND_COL_F1, 1.0,
      CMND_COL_F2, 0.0,
      CMND_COL_F3, 0.0,
      CMND_COL_F4, 0.0,
      CMND_COL_F5, 0.0,
      CMND_COL_F6, 0.0,
      -1 );

  /* Append a frequency (FR) card */
  gtk_list_store_append( cmnd_store, &iter );
  gtk_list_store_set( cmnd_store, &iter,
      CMND_COL_NAME, "FR",
      CMND_COL_I1, 0,
      CMND_COL_I2, 11,
      CMND_COL_I3, 0,
      CMND_COL_I4, 0,
      CMND_COL_F1, 50.0,
      CMND_COL_F2, 5.0,
      CMND_COL_F3, 0.0,
      CMND_COL_F4, 0.0,
      CMND_COL_F5, 0.0,
      CMND_COL_F6, 0.0,
      -1 );

  /* Append a near H field (NH) card */
  gtk_list_store_append( cmnd_store, &iter );
  gtk_list_store_set( cmnd_store, &iter,
      CMND_COL_NAME, "NH",
      CMND_COL_I1, 0,
      CMND_COL_I2, 0,
      CMND_COL_I3, 0,
      CMND_COL_I4, 0,
      CMND_COL_F1, 0.0,
      CMND_COL_F2, 0.0,
      CMND_COL_F3, 0.0,
      CMND_COL_F4, 0.0,
      CMND_COL_F5, 0.0,
      CMND_COL_F6, 0.0,
      -1 );

  /* Append a near E field (NE) card */
  gtk_list_store_append( cmnd_store, &iter );
  gtk_list_store_set( cmnd_store, &iter,
      CMND_COL_NAME, "NE",
      CMND_COL_I1, 0,
      CMND_COL_I2, 10,
      CMND_COL_I3, 1,
      CMND_COL_I4, 10,
      CMND_COL_F1, -1.35,
      CMND_COL_F2, 0.0,
      CMND_COL_F3, -1.35,
      CMND_COL_F4, 0.3,
      CMND_COL_F5, 0.0,
      CMND_COL_F6, 0.3,
      -1 );

  /* Append a radiation pattern (RP) card */
  gtk_list_store_append( cmnd_store, &iter );
  gtk_list_store_set( cmnd_store, &iter,
      CMND_COL_NAME, "RP",
      CMND_COL_I1, 0,
      CMND_COL_I2, 19,
      CMND_COL_I3, 37,
      CMND_COL_I4, 1000,
      CMND_COL_F1, 0.0,
      CMND_COL_F2, 0.0,
      CMND_COL_F3, 10.0,
      CMND_COL_F4, 10.0,
      CMND_COL_F5, 0.0,
      CMND_COL_F6, 0.0,
      -1 );

  /* Append a file end (EN) card */
  gtk_list_store_append( cmnd_store, &iter );
  gtk_list_store_set( cmnd_store,
      &iter, CMND_COL_NAME, "EN", -1 );

  Zero_Store( cmnd_store, &iter, CMND_NUM_COLS, CMND_COL_I1, -1);

} /* Create_Default_File() */

/*------------------------------------------------------------------------*/

/**
 * editor_rows_remove_from() - remove a listed store's rows from one row onward
 * @store: the NEC2 editor list store a listing filled
 * @iter: the first row past the listed deck's last card
 * @valid: whether @iter names a row
 *
 * A removed row's iterator keeps the store's stamp, so a card editor still
 * holding it would read the removed row; the card editors close before the
 * first removal.
 */
  static void
editor_rows_remove_from( GtkListStore *store, GtkTreeIter *iter, gboolean valid )
{
  /* Return when no row lies past the deck's last card */
  if( !valid ) return;

  card_editors_close();
  while( valid )
    valid = gtk_list_store_remove( store, iter );

} /* editor_rows_remove_from() */

/*------------------------------------------------------------------------*/

/* List_Comments()
 *
 * Reads comments from file and lists in tree view
 */
  static void
List_Comments( void )
{
  GtkTreeIter iter;
  gboolean ret;
  gboolean eof = FALSE;
  GtkTreeSelection *selection =
    gtk_tree_view_get_selection( cmnt_treeview );

  /* "Card" mnemonic and line buffer */
  char ain[3], line_buf[LINE_LEN+1];

  /* Take the store's first row; ret holds whether a row remains to overwrite */
  ret = gtk_tree_model_get_iter_first(
      GTK_TREE_MODEL(cmnt_store), &iter );

  /* Keep reading till the CE card or the end of the file */
  do
  {
    /* Read a line from input file; deck_text_open() closes the comments
     * with a CE card, so the end of the file reached first is a defect,
     * appending no row and ending the listing */
    if( Load_Line(line_buf, input_fp) == EOF )
    {
      BUG( "comment listing reached the end of the repaired deck before its CE card\n" );
      eof = TRUE;
      continue;
    }

    /* Each CM and CE card holds its two-character mnemonic, so a shorter
     * line is a defect, listed under a placeholder mnemonic */
    if( strlen(line_buf) < 2 )
    {
      BUG( "comment listing read a %zu-character line holding no mnemonic\n",
          strlen(line_buf) );
      Strlcpy( line_buf, "XX ", sizeof(line_buf) );
    }

    /* If only mnemonic in card,
     * "cut" the rest of line buffer */
    if( strlen(line_buf) == 2 ) line_buf[3] = '\0';

    /* Separate card's id mnemonic */
    Strlcpy( ain, line_buf, sizeof(ain) );

    /* Capitalize the mnemonic, as the deck reader compares it */
    ain[0] = g_ascii_toupper( ain[0] );
    ain[1] = g_ascii_toupper( ain[1] );

    /* Append a comment row and fill in text and card table position if
     * opening call */
    if( !ret ) gtk_list_store_append( cmnt_store, &iter );
    gtk_list_store_set(
        cmnt_store, &iter,
        CMNT_COL_NAME, ain,
        CMNT_COL_COMMENT,
        &line_buf[3],
        CMNT_COL_CARD, deck_card_current().number, -1 );

    /* Get new row if available */
    ret = gtk_tree_model_iter_next(
        GTK_TREE_MODEL(cmnt_store), &iter);

  } /* do */
  while( !eof && (strcmp(ain, "CE") != 0) );

  /* Remove rows a longer earlier deck left after this deck's last card */
  editor_rows_remove_from( cmnt_store, &iter, ret );

  /* A relist in place keeps the row its user selected; a listing holding
   * no selected row selects its first row */
  if( gtk_tree_selection_get_selected(selection, NULL, NULL) )
  {
    /* The selected row survives the relist */
  }
  else if( gtk_tree_model_get_iter_first(GTK_TREE_MODEL(cmnt_store), &iter) )
    gtk_tree_selection_select_iter( selection, &iter );
  else
  {
    /* A comment list holding no row has none to select */
  }

} /* List_Comments() */

/*------------------------------------------------------------------------*/

/* List_Geometry()
 *
 * Reads geometry cards from file and lists in tree view
 */
  static void
List_Geometry( void )
{
  GtkTreeIter iter;

  /* "Card" mnemonic */
  char ain[3];

  /* int data from cards */
  int iv[4];

  /* float data from cards */
  double fv[7];

  int idx;
  gboolean ret;

  /* Expression shadow text arrays for each parsed field */
  char iexprs[2][EXPR_FIELD_LEN];
  char fexprs[7][EXPR_FIELD_LEN];
  const char *raw_text = NULL;


  /* Take the store's first row; ret holds whether a row remains to overwrite */
  ret = gtk_tree_model_get_iter_first(
      GTK_TREE_MODEL(geom_store), &iter );
  do
  {
    /* Read a geometry card; an unreadable card the load's problem list holds
     * keeps its row, so the rows stay one per deck card */
    if( readgm( ain, &iv[0], &iv[1],
        &fv[0], &fv[1], &fv[2], &fv[3],
        &fv[4], &fv[5], &fv[6]) == DECK_READ_FAIL )
      break;

    /* Retrieve expression text preserved during parsing */
    readgm_get_field_exprs(iexprs, fexprs);
    raw_text = readgm_get_raw_text();

    /* Append a geometry row if needed */
    if( !ret )
      gtk_list_store_append( geom_store, &iter );

    /* Set numeric data to list store */
    gtk_list_store_set(
        geom_store, &iter, GEOM_COL_NAME, ain, -1 );
    for( idx = GEOM_COL_I1; idx <= GEOM_COL_I2; idx++ )
      gtk_list_store_set(
          geom_store, &iter, idx, iv[idx-GEOM_COL_I1], -1 );
    for( idx = GEOM_COL_F1; idx <= GEOM_COL_F7; idx++ )
      gtk_list_store_set(
          geom_store, &iter, idx, fv[idx-GEOM_COL_F1], -1 );

    /* Set expression shadow columns */
    expr_edit_write_exprs(geom_store, &iter,
        GEOM_COL_EI1, iexprs, 2);
    expr_edit_write_exprs(geom_store, &iter,
        GEOM_COL_EF1, fexprs, 7);

    /* Store the card text its fields cannot hold: an SY definition, or an
     * unreadable card's text */
    gtk_list_store_set(geom_store, &iter,
        GEOM_COL_RAW, raw_text != NULL ? raw_text : "", -1);

    /* Store the deck line and card table position of the card read */
    deck_card_t listed = deck_card_current();
    gtk_list_store_set( geom_store, &iter,
        GEOM_COL_LINE, listed.line,
        GEOM_COL_CARD, listed.number, -1 );

    /* Get new row if available */
    ret = gtk_tree_model_iter_next(
        GTK_TREE_MODEL(geom_store), &iter);
  }
  while( strcmp(ain, "GE") != 0 );

  /* Remove rows a longer earlier deck left after this deck's last card */
  editor_rows_remove_from( geom_store, &iter, ret );

} /* List_Geometry() */

/*------------------------------------------------------------------------*/

/* List_Commands()
 *
 * Reads command cards from file and lists in tree view
 */
  static void
List_Commands( void )
{
  GtkTreeIter iter;

  /* "Card" mnemonic and line buffer */
  char ain[3];

  /* int data from cards */
  int iv[4];

  /* float data from cards */
  double fv[7];

  int idx;
  gboolean ret;

  /* Expression shadow text arrays for each parsed field */
  char iexprs[4][EXPR_FIELD_LEN];
  char fexprs[6][EXPR_FIELD_LEN];
  const char *raw_text = NULL;


  /* Take the store's first row; ret holds whether a row remains to overwrite */
  ret = gtk_tree_model_get_iter_first(
      GTK_TREE_MODEL(cmnd_store), &iter );
  do
  {
    /* Read a command card. Errors are handled in readmn() */
    readmn(
        ain, &iv[0], &iv[1], &iv[2], &iv[3], &fv[0],
        &fv[1], &fv[2], &fv[3], &fv[4], &fv[5] );

    /* Retrieve expression text preserved during parsing */
    readmn_get_field_exprs(iexprs, fexprs);
    raw_text = readmn_get_raw_text();

    /* Append a command row if needed */
    if( !ret )
      gtk_list_store_append( cmnd_store, &iter );

    /* Set the card token, canonicalising a legacy alias to its canonical
     * spelling in the editor and on save; an unknown token has no canonical
     * form and passes through unchanged */
    const char *canon = cmnd_mnemonic( cmnd_mnemonic_num( ain ) );
    gtk_list_store_set(
        cmnd_store, &iter, CMND_COL_NAME,
        canon ? canon : ain, -1 );
    for( idx = CMND_COL_I1; idx <= CMND_COL_I4; idx++ )
      gtk_list_store_set(
          cmnd_store, &iter, idx, iv[idx-CMND_COL_I1], -1 );
    for( idx = CMND_COL_F1; idx <= CMND_COL_F6; idx++ )
      gtk_list_store_set(
          cmnd_store, &iter, idx, fv[idx-CMND_COL_F1], -1 );

    /* Set expression shadow columns */
    expr_edit_write_exprs(cmnd_store, &iter,
        CMND_COL_EI1, iexprs, 4);
    expr_edit_write_exprs(cmnd_store, &iter,
        CMND_COL_EF1, fexprs, 6);

    /* Store the card text its fields cannot hold: an SY definition, or an
     * unreadable card's text */
    gtk_list_store_set(cmnd_store, &iter,
        CMND_COL_RAW, raw_text != NULL ? raw_text : "", -1);

    /* Store the deck line and card table position of the card read */
    deck_card_t listed = deck_card_current();
    gtk_list_store_set( cmnd_store, &iter,
        CMND_COL_LINE, listed.line,
        CMND_COL_CARD, listed.number, -1 );

    /* Get new row if available */
    ret = gtk_tree_model_iter_next(
        GTK_TREE_MODEL(cmnd_store), &iter);
  }
  while( strcmp(ain, "EN") != 0 );

  /* Remove rows a longer earlier deck left after this deck's last card */
  editor_rows_remove_from( cmnd_store, &iter, ret );

} /* List_Commands() */

/*------------------------------------------------------------------------*/

/* Nec2_Input_File_Treeview()
 *
 * Reads a NEC2 input file and renders it in a tree view
 */
  void
Nec2_Input_File_Treeview( int action )
{
  /* Abort if editor window is not opened */
  if( nec2_edit_window == NULL ) return;

  /* Implement user action */
  switch( action )
  {
    case NEC2_EDITOR_REVERT: /* Revert editor to file contents */
      /* Discard the editor's rows and reload the deck, whose load lists the
       * deck's problems and its cards, so the editor, the file and the model
       * agree */
      editor_stores_clear();
      ClearFlag( NEC2_EDIT_SAVE );
      input_reload_now();
      return;

    case NEC2_EDITOR_NEW: /* Create new default input file */
      /* If tree view stores are already
       * created, just make the new file */
      Create_List_Stores(); /* Only done if needed */
      Create_Default_File();
      ClearFlag( OPEN_NEW_NEC2 );
      return;

    case NEC2_EDITOR_RELOAD: /* Just reload input file */
      Create_List_Stores();  /* Only done if needed */
      break;

    case NEC2_EDITOR_CLEAR: /* Just clear the tree view */
      editor_stores_clear();
      break;

  } /* switch( action ) */

  /* A deck that failed to open holds no card to list, and Open_File()
   * reported the failure, so the editor holds no row */
  if( input_fp == NULL )
    editor_stores_clear();
  else
  {
    /* Rewind NEC2 input file */
    rewind( input_fp );

    /*** List Comment cards ***/
    List_Comments();

    /*** List Geometry cards ***/
    List_Geometry();

    /*** Read Command cards ***/
    List_Commands();
  }

  return;
} /* Nec2_Input_File_Treeview() */

/*------------------------------------------------------------------------*/

/**
 * cell_refusal_free() - release a refused card list cell edit's record
 * @data: the cell_refusal_t record
 */
static void
cell_refusal_free( gpointer data )
{
  cell_refusal_t *refusal = data;

  mem_free( &refusal->messages );
  mem_free( &refusal->text );
  gtk_tree_row_reference_free( refusal->row );
  g_object_unref( refusal->renderer );
  g_object_unref( refusal->column );
  g_object_unref( refusal->view );
  mem_free( &refusal );
}

/**
 * cell_refusal_show() - reopen a refused card list cell's editor holding the
 * refused text, outlined with the evaluator's messages
 * @data: the cell_refusal_t record cell_refusal_reopen() queued
 *
 * A store relisted or a card list destroyed since the refusal holds no row
 * for the edit, whose card stays as it was, so nothing reopens.
 *
 * Return: G_SOURCE_REMOVE, since a refusal reopens its cell once
 */
static gboolean
cell_refusal_show( gpointer data )
{
  const cell_refusal_t *refusal = data;
  GtkTreePath *path;
  GtkCellEditable *editable;

  if( !gtk_tree_row_reference_valid(refusal->row) ||
      (gtk_tree_view_get_model(refusal->view) !=
       gtk_tree_row_reference_get_model(refusal->row)) )
    return( G_SOURCE_REMOVE );

  /* Start editing the cell as a click on it does, then give its entry the
   * refused text and the messages */
  path = gtk_tree_row_reference_get_path( refusal->row );
  gtk_tree_view_set_cursor_on_cell( refusal->view, path, refusal->column,
      refusal->renderer, TRUE );
  gtk_tree_path_free( path );

  editable = gtk_cell_area_get_edit_widget(
      gtk_cell_layout_get_area(GTK_CELL_LAYOUT(refusal->column)) );
  if( GTK_IS_ENTRY(editable) )
  {
    gtk_entry_set_text( GTK_ENTRY(editable), refusal->text );
    field_mark( GTK_WIDGET(editable), DECK_ERROR, refusal->messages );
  }
  else
  {
    BUG( "refused card list cell editing started no entry\n" );
  }

  return( G_SOURCE_REMOVE );
}

/**
 * cell_refusal_reopen() - reopen a card list cell's editor holding an
 * expression the evaluator refused, once the refused editing ends
 * @view: the card list holding the cell
 * @renderer: the cell's renderer, naming its column
 * @model: the card list's store
 * @iter: the cell's row
 * @text: the refused text
 * @messages: the evaluator's messages, a newline apart
 *
 * The edited signal fires inside the refused editor's editing-done emission,
 * which removes that editor once the signal returns, so the reopen waits for
 * the main loop's next idle turn.
 */
static void
cell_refusal_reopen( GtkTreeView *view, GtkCellRenderer *renderer,
    GtkTreeModel *model, GtkTreeIter *iter, const gchar *text,
    const gchar *messages )
{
  cell_refusal_t *refusal = NULL;
  GtkTreePath *path = gtk_tree_model_get_path( model, iter );

  mem_new( &refusal );
  *refusal = (cell_refusal_t){
    .view     = g_object_ref( view ),
    .column   = g_object_ref( gtk_tree_view_get_column(view,
        GPOINTER_TO_INT(g_object_get_data(G_OBJECT(renderer), "column"))) ),
    .renderer = g_object_ref( renderer ),
    .row      = gtk_tree_row_reference_new( model, path ),
    .text     = mem_strdup( text ),
    .messages = mem_strdup( messages ),
  };
  gtk_tree_path_free( path );

  g_idle_add_full( G_PRIORITY_DEFAULT_IDLE, cell_refusal_show, refusal,
      cell_refusal_free );
}

/*------------------------------------------------------------------------*/

/* cell_edited_callback()
 *
 * Text cell edited callback
 */
  void
cell_edited_callback(
    GtkCellRendererText *cell,
    gchar               *path,
    gchar               *new_text,
    gpointer             user_data )
{
  GtkTreeSelection *selection;
  GtkTreeModel     *model;
  GtkTreeIter       iter;
  guint column;

  column = GPOINTER_TO_UINT(
      g_object_get_data(G_OBJECT(cell), "column") );
  selection = gtk_tree_view_get_selection( GTK_TREE_VIEW(user_data) );
  gtk_tree_selection_get_selected( selection, &model, &iter );

  /* A blank cell takes its column's empty value and holds no expression; a CE
   * card's comment takes its default text */
  if( strcmp(new_text, "") == 0 )
  {
    GtkListStore *store = GTK_LIST_STORE(model);
    gchar *name;

    gtk_tree_model_get( model, &iter, 0, &name, -1 );
    if( (store == cmnt_store) && (column == CMNT_COL_COMMENT) &&
        (strcmp(name, "CE") == 0) )
      gtk_list_store_set( store, &iter, column, _("End Comments"), -1 );
    else
      Zero_Store( store, &iter, gtk_tree_model_get_n_columns(model),
          column, column );
    g_free(name);
  }
  else
  {
    GtkListStore *store = GTK_LIST_STORE(model);

    if( store == cmnt_store )
    {
      gtk_list_store_set(store, &iter, column, new_text, -1);
    }
    else if( (store == geom_store) || (store == cmnd_store) )
    {
      gboolean is_ifield =
          (store == geom_store && (column == GEOM_COL_I1 || column == GEOM_COL_I2)) ||
          (store == cmnd_store && (column >= CMND_COL_I1 && column <= CMND_COL_I4));

      gboolean is_ffield =
          (store == geom_store && (column >= GEOM_COL_F1 && column <= GEOM_COL_F7)) ||
          (store == cmnd_store && (column >= CMND_COL_F1 && column <= CMND_COL_F6));

      if( is_ifield || is_ffield )
      {
        int expr_col = (store == geom_store)
            ? GEOM_EXPR_COL(column)
            : CMND_EXPR_COL(column);

        if( sy_is_expression(new_text) )
        {
          /* Expression: store evaluated numeric value + preserve text in shadow */
          gdouble eval = 0.0;
          gchar *messages = sy_evaluate_collect( new_text, &eval );

          if( messages == NULL )
          {
            if( is_ifield )
              gtk_list_store_set(store, &iter, column, (gint)eval, -1);
            else
              gtk_list_store_set(store, &iter, column, eval, -1);

            gtk_list_store_set(store, &iter, expr_col, new_text, -1);
          }
          else
          {
            /* A refused expression leaves the cell's card as it was, and its
             * cell reopens holding the typed text and the messages */
            cell_refusal_reopen( GTK_TREE_VIEW(user_data),
                GTK_CELL_RENDERER(cell), model, &iter, new_text, messages );
            g_free( messages );
            return;
          }
        }
        else
        {
          /* Plain numeric: store value and clear shadow expression column */
          if( is_ifield )
          {
            gint int_val = (gint)Strtod((char *)new_text, NULL);

            gtk_list_store_set(store, &iter, column, int_val, -1);
          }
          else
          {
            gdouble double_val = Strtod((char *)new_text, NULL);

            gtk_list_store_set(store, &iter, column, double_val, -1);
          }

          gtk_list_store_set(store, &iter, expr_col, "", -1);
        }
      }
      else
      {
        gtk_list_store_set(store, &iter, column, new_text, -1);
      }
    }
  }

  nec2_editor_mark_dirty();

} /* cell_edited_callback() */

/*------------------------------------------------------------------------*/

/* Save_Treeview_Data()
 *
 * Saves tree view data to an open NEC2 input file
 */
  static void
Save_Treeview_Data( GtkTreeView *tree_view, int ncols, FILE *nec2_fp )
{
  GtkTreeModel *list_store;
  GtkTreeIter iter;
  gboolean valid;
  int idx;

  /* Get the first iter in the list */
  list_store = GTK_TREE_MODEL( gtk_tree_view_get_model(tree_view) );
  valid = gtk_tree_model_get_iter_first( list_store, &iter );

  /* Walk through all rows and print data to file */
  while( valid )
  {
    gchar *str_data = NULL;
    gchar *raw_data = NULL;

    /* For geometry/command stores, check for a raw row first */
    if( ncols == GEOM_NUM_VIS_COLS )
      gtk_tree_model_get(list_store, &iter, GEOM_COL_RAW, &raw_data, -1);
    else if( ncols == CMND_NUM_VIS_COLS )
      gtk_tree_model_get(list_store, &iter, CMND_COL_RAW, &raw_data, -1);

    if( raw_data != NULL && raw_data[0] != '\0' )
    {
      /* Raw row: emit the card's mnemonic, one space, then its raw text from
       * its first non-blank character, since that text holds the blanks its
       * card had after the mnemonic */
      gtk_tree_model_get( list_store, &iter, 0, &str_data, -1 );
      fprintf(nec2_fp, "%s %s\n", str_data, g_strchug(raw_data));
      g_free(str_data);
      g_free(raw_data);
      valid = gtk_tree_model_iter_next(list_store, &iter);
      continue;
    }

    g_free(raw_data);
    raw_data = NULL;

    gtk_tree_model_get( list_store, &iter, 0, &str_data, -1 );
    fprintf( nec2_fp, "%s ", str_data );
    g_free( str_data );

    for( idx = 1; idx < ncols; idx++ )
    {
      if( ncols == CMNT_NUM_VIS_COLS )
      {
        gtk_tree_model_get( list_store, &iter, idx, &str_data, -1 );
        fprintf( nec2_fp, "%s", str_data );
        g_free( str_data );
      }
      else if( (ncols == GEOM_NUM_VIS_COLS && idx >= GEOM_COL_I1 && idx <= GEOM_COL_I2) ||
               (ncols == CMND_NUM_VIS_COLS && idx >= CMND_COL_I1 && idx <= CMND_COL_I4) )
      {
        /* Check shadow expression column; write text if present, int otherwise */
        int expr_col = (ncols == GEOM_NUM_VIS_COLS)
            ? GEOM_EXPR_COL(idx) : CMND_EXPR_COL(idx);
        gchar *expr = NULL;

        gtk_tree_model_get(list_store, &iter, expr_col, &expr, -1);

        if( expr != NULL && expr[0] != '\0' )
        {
          fprintf(nec2_fp, "%5s", expr);
          g_free(expr);
        }
        else
        {
          gint int_data = 0;

          g_free(expr);
          gtk_tree_model_get( list_store, &iter, idx, &int_data, -1 );
          fprintf( nec2_fp, "%5d", int_data );
        }
      }
      else if( (ncols == GEOM_NUM_VIS_COLS && idx >= GEOM_COL_F1 && idx <= GEOM_COL_F7) ||
               (ncols == CMND_NUM_VIS_COLS && idx >= CMND_COL_F1 && idx <= CMND_COL_F6) )
      {
        /* Check shadow expression column; write text if present, double otherwise */
        int expr_col = (ncols == GEOM_NUM_VIS_COLS)
            ? GEOM_EXPR_COL(idx) : CMND_EXPR_COL(idx);
        gchar *expr = NULL;

        gtk_tree_model_get(list_store, &iter, expr_col, &expr, -1);

        if( expr != NULL && expr[0] != '\0' )
        {
          fprintf(nec2_fp, "%12s", expr);
          g_free(expr);
        }
        else
        {
          gdouble double_data = 0.0;

          g_free(expr);
          gtk_tree_model_get( list_store, &iter, idx, &double_data, -1 );
          fprintf( nec2_fp, "%12.5E", double_data );
        }
      }

      fprintf( nec2_fp, " " );
    }

    /* Overwrite last space with newline */
    if( fseek(nec2_fp, -1, SEEK_CUR) == 0 )
      fprintf( nec2_fp, "\n" );

    valid = gtk_tree_model_iter_next( list_store, &iter );
  } /* while( valid ) */

} /* Save_Treeview_Data() */

/*------------------------------------------------------------------------*/

/**
 * nec2_editor_deck_text() - compose the deck text of the NEC2 editor's card lists
 * @size: receives the text's length in bytes
 *
 * Return: the text, which the caller releases with free(); NULL when the memory
 * stream holding it fails
 */
  static char *
nec2_editor_deck_text( size_t *size )
{
  char *text = NULL;
  FILE *text_fp = open_memstream( &text, size );

  if( text_fp == NULL )
  {
    BUG( "deck text memory stream failed to open: %s\n", strerror(errno) );
    return( NULL );
  }

  /* Write numbers with the decimal point the deck format requires */
  locale_t prior_locale = numeric_locale_enter(FILE_NUMERIC_LOCALE);

  /* Write the comment cards */
  Save_Treeview_Data( cmnt_treeview, CMNT_NUM_VIS_COLS, text_fp );

  /* Write the geometry cards */
  Save_Treeview_Data( geom_treeview, GEOM_NUM_VIS_COLS, text_fp );

  /* Write the command cards */
  Save_Treeview_Data( cmnd_treeview, CMND_NUM_VIS_COLS, text_fp );

  numeric_locale_leave(prior_locale);

  /* Close the stream on either outcome, which stores the text and its length */
  gboolean composed = (ferror(text_fp) == 0);
  composed = (fclose(text_fp) == 0) && composed;

  if( !composed )
  {
    BUG( "deck text memory stream failed to hold the deck\n" );
    free( text );
    text = NULL;
  }
  else
  {
    /* The text holds every card */
  }

  return( text );
} /* nec2_editor_deck_text() */

/*------------------------------------------------------------------------*/

/**
 * deck_stream_finish() - write a deck's text to its replacement stream and close it
 * @stream: stream opened on the deck file, an existing or a new one
 * @text: the deck file's new contents
 * @size: length of @text in bytes
 * @error: receives the reason a write or the close fails
 *
 * Closing the stream renames the text over an existing deck file. A refused
 * write closes it canceled instead, which leaves that file's previous text.
 *
 * Return: TRUE once the deck file holds @text
 */
  static gboolean
deck_stream_finish( GOutputStream *stream, const char *text, size_t size, GError **error )
{
  gboolean finished;

  if( g_output_stream_write_all(stream, text, size, NULL, NULL, error) )
    finished = g_output_stream_close( stream, NULL, error );
  else
  {
    GCancellable *cancel = g_cancellable_new();

    /* The write's error is the one reported, so the close reports none */
    g_cancellable_cancel( cancel );
    g_output_stream_close( stream, cancel, NULL );
    g_object_unref( cancel );
    finished = FALSE;
  }

  return( finished );
} /* deck_stream_finish() */

/*------------------------------------------------------------------------*/

/**
 * deck_file_replace() - replace a deck file's contents whole
 * @path: deck file to write
 * @text: the file's new contents
 * @size: length of @text in bytes
 *
 * GIO writes the contents beside an existing file and renames them over it, so
 * a failed write leaves the previous deck for every later load, the file
 * watcher's included. GIO writes a new file directly, so a failed write removes
 * it. A failure raises the error dialog, naming the file and the reason.
 *
 * Return: TRUE once the file holds @text
 */
  static gboolean
deck_file_replace( const char *path, const char *text, size_t size )
{
  GError *error = NULL;
  char target[PATH_MAX];

  /* Name the file a symbolic link leads to, since GIO overwrites a link's file
   * in place; a path naming no file yet stands as given */
  gboolean exists = (realpath(path, target) != NULL);
  GFile *file = g_file_new_for_path( exists ? target : path );
  GFileOutputStream *stream = exists ?
    g_file_replace( file, NULL, FALSE, G_FILE_CREATE_NONE, NULL, &error ) :
    g_file_create( file, G_FILE_CREATE_NONE, NULL, &error );
  gboolean replaced = (stream != NULL) &&
    deck_stream_finish( G_OUTPUT_STREAM(stream), text, size, &error );

  /* Remove the partial file this save created; the write's error is the one
   * reported */
  if( (stream != NULL) && !replaced && !exists )
    g_file_delete( file, NULL, NULL );
  else
  {
    /* The file holds the new deck or its previous one, or never opened */
  }

  g_clear_object( &stream );

  if( !replaced )
  {
    g_prefix_error( &error, "%s: ", path );
    Stop( ERR_STOP, "%s", error->message );
    g_error_free( error );
  }
  else
  {
    /* The file holds the new deck */
  }

  g_object_unref( file );

  return( replaced );
} /* deck_file_replace() */

/*------------------------------------------------------------------------*/

/**
 * Save_Nec2_Input_File() - write the NEC2 editor's card lists to a deck file
 * @treeview_window: unread; the card lists belong to nec2_edit_window
 * @nec2_file: path of the deck file to write
 *
 * Ends the NEC2 save request whether or not the file is written, and marks the
 * editor saved once it is. A failed write is reported and keeps the editor
 * unsaved.
 *
 * Return: TRUE once the deck file is written; FALSE when the editor is closed,
 * the path is empty or the file cannot be written
 */
  gboolean
Save_Nec2_Input_File( GtkWidget *treeview_window, char *nec2_file )
{
  /* The save request ends here, written or not */
  ClearFlag( NEC2_SAVE );

  /* Abort if editor window is not opened */
  if( nec2_edit_window == NULL ) return( FALSE );

  /* Abort if no path names the file */
  if( strlen(nec2_file) == 0 ) return( FALSE );

  /* Compose the whole deck before its file changes */
  size_t size = 0;
  char *text = nec2_editor_deck_text( &size );
  gboolean saved = (text != NULL) && deck_file_replace( nec2_file, text, size );
  free( text );

  if( saved )
  {
    ClearFlag( NEC2_EDIT_SAVE );
    canvas_queue_redraw(CANVAS_STRUCTURE, TRUE);
  }
  else
  {
    /* The edits stay in the editor, marked unsaved */
  }

  return( saved );
} /* Save_Nec2_Input_File() */

/*------------------------------------------------------------------------*/

/**
 * nec2_editor_save_apply() - save the NEC2 editor's deck and load the model from it
 * @path: deck file to write; once written it becomes the session's input file
 *
 * Reloads the model from the written deck when the NEC2 editor's Apply box is
 * checked and no quit is pending. A deck that cannot be written leaves the
 * input file and the loaded model as they were; each caller decides what a
 * failed save drops.
 *
 * Return: TRUE once the deck file is written
 */
  gboolean
nec2_editor_save_apply( char *path )
{
  gboolean saved = Save_Nec2_Input_File( nec2_edit_window, path );

  if( saved )
  {
    /* Strlcpy copies byte by byte, so a path naming the input file itself
     * copies onto itself unchanged */
    Strlcpy( rc_config.input_file, path, sizeof(rc_config.input_file) );

    /* Load the written deck unless Apply is unchecked or a quit is pending */
    if( Nec2_Apply_Checkbutton() && isFlagClear(MAIN_QUIT) )
      input_reload_now();
  }

  return( saved );
} /* nec2_editor_save_apply() */

/*------------------------------------------------------------------------*/

/**
 * nec2_editor_apply_due() - tell whether the NEC2 editor's unsaved edits apply now
 *
 * Edits apply from an open editor whose Apply box is checked, to a deck holding
 * a path, while no load, quit or SY optimizer run owns the deck.
 *
 * Return: TRUE when the edits save and reload now
 */
  static gboolean
nec2_editor_apply_due( void )
{
  return( (nec2_edit_window != NULL) && isFlagSet(NEC2_EDIT_SAVE) &&
      Nec2_Apply_Checkbutton() && (strlen(rc_config.input_file) > 0) &&
      isFlagClear(MAIN_QUIT) && isFlagClear(INPUT_PENDING) &&
      !opt_is_running() );
} /* nec2_editor_apply_due() */

/*------------------------------------------------------------------------*/

/**
 * nec2_editor_apply_idle() - save the NEC2 editor's committed edits and load the
 * model from the saved deck
 * @_data: unused; the queued apply carries no data
 *
 * A save that fails keeps the edits unsaved, and Save_Nec2_Input_File() reports
 * the failure.
 */
  static void
nec2_editor_apply_idle( gpointer _data )
{
  nec2_editor_apply_source = 0;

  if( nec2_editor_apply_due() )
    nec2_editor_save_apply( rc_config.input_file );
  else
  {
    /* The edits wait unsaved for Save, or for an edit queuing the next apply */
  }
} /* nec2_editor_apply_idle() */

/*------------------------------------------------------------------------*/

/**
 * nec2_editor_mark_dirty() - mark the NEC2 editor's deck unsaved after a
 * committed edit, and queue the save and apply of its edits
 *
 * Edits committed before the queued apply runs share one save and reload.
 */
  void
nec2_editor_mark_dirty( void )
{
  SetFlag( NEC2_EDIT_SAVE );

  /* Queue the apply after the newest edit, replacing an apply still waiting */
  g_clear_handle_id( &nec2_editor_apply_source, g_source_remove );
  nec2_editor_apply_source = g_idle_add_once( nec2_editor_apply_idle, NULL );
} /* nec2_editor_mark_dirty() */

/*------------------------------------------------------------------------*/
