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

#include "geom_edit.h"
#include "shared.h"
#include "expr_edit.h"
#include "sy_expr.h"
#include "deck/deck_problem_ui.h"

/* A wire's radius field: its radius and the expression text typing it, ""
 * for a typed number */
typedef struct
{
  gdouble radius;
  gchar   expr[EXPR_FIELD_LEN];
} wire_radius_t;

/* Mnemonics of the geometry cards whose I1 gives a wire its tag, ended by
 * NULL */
static const char *const wire_card_mnemonics[] = { "GW", "GA", "GH", NULL };

static gboolean geometry_row_insert_missing( GtkTreeIter *iter, const gchar *name );

/*------------------------------------------------------------------------*/

/* Insert_GE_Card()
 *
 * Inserts a default GE card if missing
 */

  static void
Insert_GE_Card( GtkListStore *store, GtkTreeIter *iter )
{
  gint idx;

  /* Insert default GE card if list is clear */
  idx = gtk_tree_model_iter_n_children(
      GTK_TREE_MODEL(store), NULL );
  if( !idx )
  {
    gtk_list_store_append( store, iter );
    gtk_list_store_set( store, iter, GEOM_COL_NAME, "GE", -1 );
    Zero_Store(store, iter, GEOM_NUM_COLS, GEOM_COL_I1, -1);
  }

} /* Insert_GE_Card() */

/*------------------------------------------------------------------------*/

/* Shadow expression text of the card a geometry card editor edits, which the
 * editor passes to Get_Geometry_Data() and Set_Geometry_Data():
 * geom_edit_iexprs holds I1-I2 expression text, geom_edit_fexprs F1-F7.
 * "" when the corresponding field is plain numeric. */
static char geom_edit_iexprs[2][EXPR_FIELD_LEN];
static char geom_edit_fexprs[7][EXPR_FIELD_LEN];

/* Separate expression text for the SC card row in the patch editor.
 * The SP and SC rows are separate treeview rows with independent shadow
 * columns; geom_edit_fexprs holds SP's expressions only. */
static char patch_sc_fexprs[7][EXPR_FIELD_LEN];

/* Get_Geometry_Data()
 *
 * Gets geometry data from a treeview row.  Also reads its shadow expression
 * columns into iexprs and fexprs, the expression buffers of the card the
 * caller edits, so that card editors can display expressions in
 * spinbuttons via expr_edit_write_field().
 */

  static void
Get_Geometry_Data(
    GtkListStore *store,
    GtkTreeIter *iter,
    int *iv, double *fv,
    gchar iexprs[][EXPR_FIELD_LEN],
    gchar fexprs[][EXPR_FIELD_LEN] )
{
  gint idi, idf;
  gchar *expr = NULL;

  /* Get data from tree view (I1,I2, F1-F7)*/
  if( gtk_list_store_iter_is_valid(store, iter) )
  {
    for( idi = GEOM_COL_I1; idi <= GEOM_COL_I2; idi++ )
    {
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter, idi,
                         &iv[idi - GEOM_COL_I1], -1);

      /* Read shadow expression column */
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter,
          GEOM_EXPR_COL(idi), &expr, -1);
      g_strlcpy(iexprs[idi - GEOM_COL_I1],
          expr != NULL ? expr : "", EXPR_FIELD_LEN);
      g_free(expr);
      expr = NULL;
    }
    for( idf = GEOM_COL_F1; idf <= GEOM_COL_F7; idf++ )
    {
      gtk_tree_model_get(
          GTK_TREE_MODEL(store), iter, idf, &fv[idf-GEOM_COL_F1], -1);

      /* Read shadow expression column */
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter,
          GEOM_EXPR_COL(idf), &expr, -1);
      g_strlcpy(fexprs[idf - GEOM_COL_F1],
          expr != NULL ? expr : "", EXPR_FIELD_LEN);
      g_free(expr);
      expr = NULL;
    }
  }
  else BUG( "geometry card list iterator names no row\n" );

} /* Get_Geometry_Data() */

/*------------------------------------------------------------------------*/

/**
 * geometry_rows_admit() - admit every geometry card one Apply writes, or none
 * @editor: the card editor writing the cards, NULL for a card no card editor
 *   opens on, eg GE
 * @cards: the cards in deck order, ended by a NULL row
 *
 * Return: TRUE when every row may take its card's fields, as
 * card_rows_admit() returns
 */
  static gboolean
geometry_rows_admit( const card_editor_t *editor, card_write_t *cards )
{
  const card_list_t list =
  {
    .view  = geom_treeview,
    .store = geom_store,
    .row_insert_missing = geometry_row_insert_missing
  };

  return( card_rows_admit( editor, &list, cards ) );
}

/*------------------------------------------------------------------------*/

/**
 * geometry_card_fields() - gather the fields a geometry card editor writes
 * @iv: the card's integer fields I1 and I2
 * @fv: the card's float fields F1 to F7
 *
 * Return: the fields, as the card's checks read them
 */
  static deck_card_fields_t
geometry_card_fields( const int *iv, const double *fv )
{
  deck_card_fields_t fields =
  {
    .iv = { iv[0], iv[1] },
    .fv = { fv[0], fv[1], fv[2], fv[3], fv[4], fv[5], fv[6] }
  };

  return( fields );
}

/*------------------------------------------------------------------------*/

/**
 * geometry_row_write() - write the fields a card's checks admitted to its
 * geometry row
 * @store: the geometry card list
 * @iter: the card's row
 * @iv: the card's integer fields I1 and I2
 * @fv: the card's float fields F1 to F7
 * @iexprs: the card's I1 and I2 expression texts
 * @fexprs: the card's F1 to F7 expression texts
 *
 * The expression buffers, which the card's Get_Geometry_Data() read filled,
 * let expressions loaded from file survive a write of unchanged fields.
 */
  static void
geometry_row_write(
    GtkListStore *store,
    GtkTreeIter *iter,
    const int *iv, const double *fv,
    gchar iexprs[][EXPR_FIELD_LEN],
    gchar fexprs[][EXPR_FIELD_LEN] )
{
  gint idi, idf;

  /* Format and set editor data to treeview (I1, I2 & F1-F7) */
  for( idi = GEOM_COL_I1; idi <= GEOM_COL_I2; idi++ )
  {
    gtk_list_store_set( store, iter, idi, iv[idi - GEOM_COL_I1], -1 );
  }

  for( idf = GEOM_COL_F1; idf <= GEOM_COL_F7; idf++ )
  {
    gtk_list_store_set( store, iter, idf, fv[idf - GEOM_COL_F1], -1 );
  }

  /* Write the card's shadow expression columns from its expression
   * buffers, which its editor's expr_edit_save_field() calls update */
  expr_edit_write_exprs(store, iter,
      GEOM_COL_EI1, iexprs, 2);
  expr_edit_write_exprs(store, iter,
      GEOM_COL_EF1, fexprs, 7);

  /* The fields now hold the card, replacing an unreadable card's raw text */
  gtk_list_store_set( store, iter, GEOM_COL_RAW, "", -1 );

  nec2_editor_mark_dirty();

} /* geometry_row_write() */

/*------------------------------------------------------------------------*/

/* Set_Geometry_Data()
 *
 * Sets data into a geometry row once the card's checks find no error in
 * it; the card editor's fields show what the checks found.  Writes the
 * row's shadow expression columns from iexprs and fexprs, the card's
 * expression buffers.  A card holding no row gains a blank row named name
 * first, which a refused write removes again.  Returns TRUE when the row
 * took the data.
 */

  static gboolean
Set_Geometry_Data(
    GtkListStore *store,
    GtkTreeIter *iter,
    const gchar *name,
    int *iv, double *fv,
    gchar iexprs[][EXPR_FIELD_LEN],
    gchar fexprs[][EXPR_FIELD_LEN] )
{
  card_write_t cards[] =
  {
    { .iter = iter, .name = name, .fields = geometry_card_fields( iv, fv ) },
    { .iter = NULL }
  };
  gboolean written;

  /* Check the card its own card editor writes before it reaches the row */
  written = geometry_rows_admit( card_editor_of(name), cards );
  if( written )
    geometry_row_write( store, iter, iv, fv, iexprs, fexprs );
  else
  {
    /* A refused card left its row as it was, and no row of its own */
  }

  return( written );

} /* Set_Geometry_Data() */

/*------------------------------------------------------------------------*/

/* Set_Geometry_Int_Data()
 *
 * Sets integer (I1, I2) data into a geometry row, clearing its float
 * columns, once the card's checks find no error in it; the card editor's
 * fields show what the checks found.  A card holding no row gains a blank
 * row named name first, which a refused write removes again.  Returns TRUE
 * when the row took the data.
 */

  static gboolean
Set_Geometry_Int_Data(
    GtkListStore *store,
    GtkTreeIter *iter,
    const gchar *name,
    int *iv )
{
  /* The row's float columns clear, so the checks read them as zero */
  card_write_t cards[] =
  {
    { .iter = iter, .name = name, .fields = { .iv = { iv[0], iv[1] } } },
    { .iter = NULL }
  };
  gboolean written;
  gint idi;

  /* Check the card its own card editor writes before it reaches the row */
  written = geometry_rows_admit( card_editor_of(name), cards );

  /* Format and set editor data to treeview (I1, I2) */
  if( written )
  {
    for( idi = GEOM_COL_I1; idi <= GEOM_COL_I2; idi++ )
    {
      gtk_list_store_set( store, iter, idi, iv[idi - GEOM_COL_I1], -1 );
    }

    /* Clear unused float columns */
    Zero_Store(store, iter, GEOM_NUM_COLS, GEOM_COL_F1, GEOM_COL_F7);

    /* The fields now hold the card, replacing an unreadable card's raw text */
    gtk_list_store_set( store, iter, GEOM_COL_RAW, "", -1 );

    nec2_editor_mark_dirty();
  }
  else
  {
    /* A refused card left its row as it was, and no row of its own */
  }

  return( written );

} /* Set_Geometry_Int_Data() */

/*------------------------------------------------------------------------*/

/**
 * wire_card_named() - report whether a mnemonic names a geometry card giving
 * a wire its tag
 * @name: the card's mnemonic
 *
 * Return: TRUE for GW, GA and GH
 */
  gboolean
wire_card_named( const gchar *name )
{
  gboolean named = FALSE;
  gint idx;

  for( idx = 0; (wire_card_mnemonics[idx] != NULL) && !named; idx++ )
    named = (g_strcmp0( name, wire_card_mnemonics[idx] ) == 0);

  return( named );

} /* wire_card_named() */

/*------------------------------------------------------------------------*/

/**
 * wire_rows_tag_count() - count the wire cards of a geometry card list
 * holding a tag
 * @store: the geometry card list
 * @tag: the tag counted
 *
 * Return: the GW, GA and GH rows whose I1 holds @tag
 */
  static int
wire_rows_tag_count( GtkListStore *store, int tag )
{
  GtkTreeIter iter;
  gboolean more;
  gchar *name;
  gint row_tag;
  int count = 0;

  more = gtk_tree_model_get_iter_first( GTK_TREE_MODEL(store), &iter );
  while( more )
  {
    gtk_tree_model_get( GTK_TREE_MODEL(store), &iter,
        GEOM_COL_NAME, &name, GEOM_COL_I1, &row_tag, -1 );

    if( (row_tag == tag) && wire_card_named( name ) )
      count++;
    else
    {
      /* Another tag, or a card giving no wire a tag */
    }

    g_free( name );
    more = gtk_tree_model_iter_next( GTK_TREE_MODEL(store), &iter );
  }

  return( count );

} /* wire_rows_tag_count() */

/*------------------------------------------------------------------------*/

/**
 * wire_tag_rename_free() - report whether a renumbered wire takes the
 * references to its old tag along to its new one
 * @store: the geometry card list, holding the renumbered wire's row
 * @old_tag: the tag the wire held
 * @new_tag: the tag the wire holds
 *
 * The loaded structure's segments carry the tags GX, GR and GM cards give
 * copies of a wire, which no card list row holds.
 *
 * Return: TRUE when both tags are nonzero, no wire row keeps @old_tag, the
 * renumbered wire alone holds @new_tag, and no segment of the loaded
 * structure carries @new_tag
 */
  static gboolean
wire_tag_rename_free( GtkListStore *store, int old_tag, int new_tag )
{
  return( (old_tag != 0) && (new_tag != 0) &&
      (wire_rows_tag_count( store, old_tag ) == 0) &&
      (wire_rows_tag_count( store, new_tag ) == 1) &&
      (segment_of_tag( new_tag, 1 ) < 0) );

} /* wire_tag_rename_free() */

/*------------------------------------------------------------------------*/

/**
 * wire_row_write() - write the fields a GW, GA or GH card's checks admitted to
 * its row, carrying the command cards naming the wire's tag to a free tag it
 * is renumbered to
 * @store: the geometry card list
 * @iter: the wire's row
 * @iv: the card's I1 and I2, I1 its tag
 * @fv: the card's F1 to F7
 * @iexprs: the card's I1 and I2 expression texts
 * @fexprs: the card's F1 to F7 expression texts
 *
 * While another wire keeps the old tag or carries the new one, the command
 * cards keep their tags, and the reload lists the references left unresolved.
 */
  static void
wire_row_write(
    GtkListStore *store,
    GtkTreeIter *iter,
    const int *iv, const double *fv,
    gchar iexprs[][EXPR_FIELD_LEN],
    gchar fexprs[][EXPR_FIELD_LEN] )
{
  gint old_tag;

  /* Read the tag the wire held before the write replaces it; a new wire's
   * blank row holds tag 0, which no reference follows */
  gtk_tree_model_get( GTK_TREE_MODEL(store), iter, GEOM_COL_I1, &old_tag, -1 );

  geometry_row_write( store, iter, iv, fv, iexprs, fexprs );

  /* Carry the references to the free tag the renumbered wire holds alone */
  if( wire_tag_rename_free( store, old_tag, iv[SPIN_COL_I1] ) )
    command_tags_rename( old_tag, iv[SPIN_COL_I1] );
  else
  {
    /* An unchanged tag, or a tag another wire shares, keeps the references
     * as typed */
  }

} /* wire_row_write() */

/*------------------------------------------------------------------------*/

/**
 * wire_row_set() - write a GA or GH card's row once its checks find no error
 * in it
 * @store: the geometry card list
 * @iter: the wire's row, unset for a wire holding no row yet
 * @name: the card's mnemonic
 * @iv: the card's I1 and I2, I1 its tag
 * @fv: the card's F1 to F7
 * @iexprs: the card's I1 and I2 expression texts
 * @fexprs: the card's F1 to F7 expression texts
 *
 * Return: TRUE when the row took the data
 */
  static gboolean
wire_row_set(
    GtkListStore *store,
    GtkTreeIter *iter,
    const gchar *name,
    int *iv, double *fv,
    gchar iexprs[][EXPR_FIELD_LEN],
    gchar fexprs[][EXPR_FIELD_LEN] )
{
  card_write_t cards[] =
  {
    { .iter = iter, .name = name, .fields = geometry_card_fields( iv, fv ) },
    { .iter = NULL }
  };
  gboolean written;

  /* Check the card its own card editor writes before it reaches the row */
  written = geometry_rows_admit( card_editor_of(name), cards );
  if( written )
    wire_row_write( store, iter, iv, fv, iexprs, fexprs );
  else
  {
    /* A refused card left its row as it was, and no row of its own */
  }

  return( written );

} /* wire_row_set() */

/*------------------------------------------------------------------------*/

/* Insert_Blank_Geometry_Row()
 *
 * Inserts a blank row in a tree view with only its name (GW ... )
 */

  static void
Insert_Blank_Geometry_Row(
    GtkTreeView *view, GtkListStore *store,
    GtkTreeIter *iter, const gchar *name )
{
  GtkTreeSelection *selection;
  gboolean retv;
  gint n;
  gchar *str;

  if( nec2_edit_window == NULL )
    return;

  /* Get selected row, if any */
  selection = gtk_tree_view_get_selection( view );
  retv = gtk_tree_selection_get_selected(
      selection, NULL, iter );

  /* If no selected row, insert new row into list
   * store before last row, else after the selected row,
   * but if this is a GE row, then insert before it */
  if( !retv )
  {
    n = gtk_tree_model_iter_n_children(
        GTK_TREE_MODEL(store), NULL );
    gtk_tree_model_iter_nth_child(
        GTK_TREE_MODEL(store), iter, NULL, n-1 );
    gtk_list_store_insert_before( store, iter, iter );
  }
  else
  {
    gtk_tree_model_get( GTK_TREE_MODEL(store),
        iter, GEOM_COL_NAME, &str, -1 );
    if( strcmp(str, "GE") == 0 )
      gtk_list_store_insert_before( store, iter, iter );
    else
      gtk_list_store_insert_after( store, iter, iter );
    g_free(str);
  }

  gtk_list_store_set( store, iter, GEOM_COL_NAME, name, -1 );
  Zero_Store(store, iter, GEOM_NUM_COLS, GEOM_COL_I1, -1);
  gtk_tree_selection_select_iter( selection, iter );

} /* Insert_Blank_Geometry_Row() */

/*------------------------------------------------------------------------*/

/**
 * geometry_row_insert_missing() - give a card holding no row its blank row
 * @iter: the card's iterator, set to the inserted row
 * @name: the card's mnemonic
 *
 * Inserts a blank geometry card list row named @name after the selected
 * row, first inserting the default GE card into an empty list.
 *
 * Return: TRUE when it inserted the card's row.
 */

  static gboolean
geometry_row_insert_missing( GtkTreeIter *iter, const gchar *name )
{
  GtkTreeIter closing;
  gboolean inserted = FALSE;

  if( !gtk_list_store_iter_is_valid(geom_store, iter) )
  {
    Insert_GE_Card( geom_store, &closing );
    Insert_Blank_Geometry_Row( geom_treeview, geom_store, iter, name );
    inserted = gtk_list_store_iter_is_valid( geom_store, iter );
  }
  else
  {
    /* A card holding its row keeps it */
  }

  return( inserted );

} /* geometry_row_insert_missing() */

/*------------------------------------------------------------------------*/

/**
 * geometry_exprs_clear() - empty the field expressions a geometry card
 * editor shows and writes for a card's row
 * @iexprs: the card's I1 and I2 field expressions
 * @fexprs: the card's F1-F7 field expressions
 *
 * A card that gains its row on Apply holds no expressions, while an editor's
 * expression buffers still hold those of the last row read into them.
 */

  static void
geometry_exprs_clear( gchar iexprs[][EXPR_FIELD_LEN], gchar fexprs[][EXPR_FIELD_LEN] )
{
  memset( iexprs, 0, 2 * sizeof(*iexprs) );
  memset( fexprs, 0, 7 * sizeof(*fexprs) );

} /* geometry_exprs_clear() */

/*------------------------------------------------------------------------*/

/* Set_Wire_Conductivity()
 *
 * Sets the wire conductivity specified in a geometry editor
 * (wire, arc, helix) to a loading card (LD row) in commands treview
 */

  static void
Set_Wire_Conductivity( int tag, double s, GtkListStore *store )
{
  int idx, nchld;
  GtkTreeIter iter_ld;
  gchar *str;

  /* Find num of rows and first iter, abort if tree empty */
  nchld = gtk_tree_model_iter_n_children(
      GTK_TREE_MODEL(store), NULL);
  if(!gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), &iter_ld))
    return;

  /* Look for an LD card with tag number = tag */
  for( idx = 0; idx < nchld; )
  {
    gtk_tree_model_get( GTK_TREE_MODEL(store),
        &iter_ld, GEOM_COL_NAME, &str, -1 );

    if( strcmp(str, "LD") == 0 )
    {
      g_free( str );
      gint tag_val;
      gtk_tree_model_get( GTK_TREE_MODEL(store),
          &iter_ld, GEOM_COL_I2, &tag_val, -1 );
      if( tag_val == tag )
        break;
    }
    else g_free( str );

    idx++;
    if( !gtk_tree_model_iter_next(
          GTK_TREE_MODEL(store), &iter_ld) )
      break;

  } /* for( idx = 0; idx < nchld; idx++ ) */

  /* If not found LD card with tagnum = tag, insert new */
  if( idx >= nchld )
  {
    gtk_tree_model_iter_nth_child(
        GTK_TREE_MODEL(store), &iter_ld, NULL, nchld-1 );
    gtk_list_store_insert_before( store, &iter_ld, &iter_ld );
    gtk_list_store_set(
        store, &iter_ld, CMND_COL_NAME, "LD", -1 );

    Zero_Store(store, &iter_ld, CMND_NUM_COLS, CMND_COL_I1, -1);
  }

  /* Set LD card parameters */
  gtk_list_store_set( store, &iter_ld, CMND_COL_I1, 5, -1 );
  gtk_list_store_set( store, &iter_ld, CMND_COL_I2, tag, -1 );
  gtk_list_store_set( store, &iter_ld, CMND_COL_F1, s, -1 );

  /* Scroll tree view to bottom */
  gtk_adjustment_set_value( geom_adjustment,
      gtk_adjustment_get_upper(geom_adjustment) -
      gtk_adjustment_get_page_size(geom_adjustment) );

} /* Set_Wire_Conductivity() */

/*------------------------------------------------------------------------*/

/* Get_Wire_Conductivity()
 *
 * Returns the wire conductivity, S/m, that the commands treeview's
 * loading card (LD row) of loading type 5 sets for wire tag tag,
 * or 0.0 when no such card exists
 */

  static gdouble
Get_Wire_Conductivity( GtkListStore *store, int tag )
{
  GtkTreeIter iter_ld;
  gdouble s = 0.0;
  gboolean found = FALSE;
  gboolean more;

  /* Look for the LD card of loading type 5, wire conductivity,
   * whose tag number = tag */
  more = gtk_tree_model_get_iter_first( GTK_TREE_MODEL(store), &iter_ld );
  while( more && !found )
  {
    gchar *name;
    gint type, tag_val;

    gtk_tree_model_get( GTK_TREE_MODEL(store), &iter_ld, CMND_COL_NAME, &name,
        CMND_COL_I1, &type, CMND_COL_I2, &tag_val, -1 );
    found = (g_strcmp0( name, "LD" ) == 0) && (type == 5) && (tag_val == tag);
    g_free( name );

    if( found )
      gtk_tree_model_get( GTK_TREE_MODEL(store),
          &iter_ld, CMND_COL_F1, &s, -1 );
    else
      more = gtk_tree_model_iter_next( GTK_TREE_MODEL(store), &iter_ld );
  }

  return( s );
} /* Get_Wire_Conductivity() */

/*------------------------------------------------------------------------*/

/*
 * diameter_field_radius() - give the radius a card editor's diameter field
 * holds
 * @value: the field's value, a typed number or its expression's value
 * @expr:  the field's expression text, "" for a typed number
 *
 * A typed number is a diameter.  An expression is the card's radius
 * expression, as the deck types it, so its value is the radius itself.
 */
  static double
diameter_field_radius( double value, const gchar *expr )
{
  double radius;

  if( expr_edit_field_protected(expr) )
    radius = value;
  else
    radius = value / 2.0;

  return( radius );
} /* diameter_field_radius() */

/*------------------------------------------------------------------------*/

/*
 * wire_radius_make() - record a wire's radius field
 * @radius: the wire's radius
 * @expr:   the expression text typing the radius, "" for a typed number
 *
 * Returns a record holding a copy of both.
 */
  static wire_radius_t
wire_radius_make( gdouble radius, const gchar *expr )
{
  wire_radius_t field = { .radius = radius };

  g_strlcpy( field.expr, expr, sizeof(field.expr) );
  return( field );
} /* wire_radius_make() */

/*------------------------------------------------------------------------*/

/*
 * wire_taper_read() - read a tapered wire's GC row into the wire editor
 * @iter_gc:   the GC row
 * @fv:        the wire editor's float fields
 * @gc_iexprs: the GC card's integer field expressions
 * @gc_fexprs: the GC card's float field expressions
 *
 * Fills the taper fields WIRE_RLEN to WIRE_DIAN from the GC card's F1-F3,
 * and the GC card's expression buffers from its row; the GC card's other
 * fields stay out of the wire's fields.
 */
  static void
wire_taper_read( GtkTreeIter *iter_gc, double *fv,
    gchar gc_iexprs[][EXPR_FIELD_LEN], gchar gc_fexprs[][EXPR_FIELD_LEN] )
{
  int gc_iv[2], idx;
  double gc_fv[7];

  Get_Geometry_Data( geom_store, iter_gc, gc_iv, gc_fv, gc_iexprs, gc_fexprs );
  for( idx = WIRE_RLEN; idx <= WIRE_DIAN; idx++ )
    fv[idx] = gc_fv[idx - WIRE_RLEN];
  fv[WIRE_RDIA] = fv[WIRE_RLEN];

} /* wire_taper_read() */

/*------------------------------------------------------------------------*/

/* Wire_Editor()
 *
 * Handles all actions of the wire editor window
 */
  gboolean
Wire_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* Frame of tapered wire data */
  GtkWidget *frame;

  /* For reading/writing to GW & GC rows */
  static GtkTreeIter
    iter_gw,
    iter_gc;

  /* Expression text of the GC row's fields, apart from the GW row's */
  static gchar
    gc_iexprs[2][EXPR_FIELD_LEN],
    gc_fexprs[7][EXPR_FIELD_LEN];

  /* Radius field the wire holds untapered, which a taper check zeroes and an
   * uncheck restores */
  static wire_radius_t untapered;

  int idx, idi;

  static gboolean
    load_wire = FALSE, /* Enable wire loading (conductivity specified) */
    taper     = FALSE, /* Editing a tapered wire */
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE, /* Block callbacks. Must be a better way to do this? */
    newpcl    = TRUE,  /* New percent-of-lambda value */
    newrdm    = TRUE,  /* New diameter ratio value */
    newwln    = TRUE;  /* New wire length value */

  /* Float type data, wire conductivity */
  static gdouble fv[14], s = 0.0;

  /* Integer type data */
  static gint iv[4];

  /* Wire's projection on xyz axes */
  gdouble dx, dy, dz;

  /* Card (row) name */
  gchar name[3];

  /* Spin button names, int & float data */
  gchar *ispin[2] =
  {
    "wire_tagnum_spinbutton",
    "wire_numseg_spinbutton"
  };

  gchar *fspin[14] =
  {
    "wire_x1_spinbutton",
    "wire_y1_spinbutton",
    "wire_z1_spinbutton",
    "wire_x2_spinbutton",
    "wire_y2_spinbutton",
    "wire_z2_spinbutton",
    "wire_dia_spinbutton",
    "wire_rlen_spinbutton",
    "wire_dia1_spinbutton",
    "wire_dian_spinbutton",
    "wire_rdia_spinbutton",
    "wire_pcl_spinbutton",
    "wire_len_spinbutton",
    "wire_res_spinbutton"
  };

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, wire_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &wire_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( ( action == EDITOR_APPLY) ||
      ( action == EDITOR_OK)    ||
      ((action == EDITOR_NEW) && save_data) )
  {
    /* A wire of zero radius continues on a GC card, which this write lands
     * after its GW row */
    if( fv[WIRE_DIA] == 0.0 )
      taper = TRUE;
    else
    {
      /* A wire holding a radius writes the GC row its taper box shows */
    }

    /* Clear data not used in GC card */
    iv[SPIN_COL_I3] = iv[SPIN_COL_I4] = 0;
    for( idx = WIRE_RDIA; idx <= WIRE_RES; idx++ )
      fv[idx] = 0.0;

    /* Admit GW, then the GC card a tapered wire continues on, before writing
     * either */
    card_write_t cards[] =
    {
      { .iter = &iter_gw, .name = "GW",
        .fields = geometry_card_fields( iv, fv ) },
      { .iter = (taper ? &iter_gc : NULL), .name = "GC",
        .fields = geometry_card_fields( &iv[SPIN_COL_I3], &fv[WIRE_RLEN] ) },
      { .iter = NULL }
    };

    /* A refused card keeps the editor open, its edits unapplied */
    if( !geometry_rows_admit( card_editor_of("GW"), cards ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    /* Set GW data to treeview, and GC card data if taper */
    wire_row_write( geom_store, &iter_gw, iv, fv,
        geom_edit_iexprs, geom_edit_fexprs );
    if( taper )
      geometry_row_write( geom_store, &iter_gc,
          &iv[SPIN_COL_I3], &fv[WIRE_RLEN], gc_iexprs, gc_fexprs );
    else
    {
      /* An untapered wire holds no GC card */
    }

    /* Set wire conductivity (loading card) */
    if( load_wire )
      Set_Wire_Conductivity( iv[SPIN_COL_I1], s, cmnd_store );

    /* An untapered wire keeps no GC row */
    if( !taper )
      Remove_Row( geom_store, &iter_gc );
    else
    {
      /* Keep the GC row the write accepted, with the GW row directly ahead
       * of it; a GW row inserted after a GC card lacking one moves there */
      gtk_list_store_move_before( geom_store, &iter_gw, &iter_gc );
    }

    if( action == EDITOR_OK ) taper = FALSE;
    save_data = load_wire = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Read int data from the wire editor; capture expression text if present */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON( Builder_Get_Object(wire_editor_builder, ispin[idi]) );
    expr_edit_save_field(spin, &val, geom_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the wire editor; capture expression text if present.
   * WIRE_X1 to WIRE_DIA show the GW card's F1-F7 and WIRE_RLEN to WIRE_DIAN
   * the GC card's F1-F3; the rest are derived values and the conductivity. */
  for( idx = WIRE_X1; idx <= WIRE_RES; idx++ )
  {
    spin = GTK_SPIN_BUTTON( Builder_Get_Object(wire_editor_builder, fspin[idx]) );

    if( idx <= WIRE_DIA )
      expr_edit_save_field(spin, &fv[idx], geom_edit_fexprs[idx], EXPR_FIELD_LEN);
    else if( idx <= WIRE_DIAN )
      expr_edit_save_field(spin, &fv[idx], gc_fexprs[idx - WIRE_RLEN], EXPR_FIELD_LEN);
    else
      fv[idx] = gtk_spin_button_get_value( spin );
  }

  /* The diameter fields give the cards' radii */
  fv[WIRE_DIA]  = diameter_field_radius( fv[WIRE_DIA], geom_edit_fexprs[WIRE_DIA] );
  fv[WIRE_DIA1] = diameter_field_radius( fv[WIRE_DIA1], gc_fexprs[WIRE_DIA1 - WIRE_RLEN] );
  fv[WIRE_DIAN] = diameter_field_radius( fv[WIRE_DIAN], gc_fexprs[WIRE_DIAN - WIRE_RLEN] );

  /* Respond to user action */
  double max_freq = freq_editor_mhz();
  switch( action )
  {
    case EDITOR_NEW: /* New wire row(s) to create */
      card_editor_title_clear( wire_editor );
      deck_problem_ui_marks_clear( "GW" );

      /* The new wire gains its rows once a write accepts them */
      card_row_forget( &iter_gw );
      card_row_forget( &iter_gc );

      /* Some default values */
      iv[SPIN_COL_I1] = ++tag_num;
      iv[SPIN_COL_I3] = iv[SPIN_COL_I4] = 0;

      /* A tapered wire's radius stays zero */
      if( taper )
        fv[WIRE_DIA] = 0.0;
      else
      {
        /* An untapered wire keeps the radius its editor shows */
      }

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit a wire row (GW/GC) */
      /* Get selected row */
      card_row_open(
          wire_editor, geom_treeview, geom_store, &iter_gw, name );
      iter_gc = iter_gw;

      /*** Editing a GC card ***/
      if( strcmp(name, "GC") == 0 )
      {
        taper = TRUE;

        /* Get tapered wire data from tree view */
        wire_taper_read( &iter_gc, fv, gc_iexprs, gc_fexprs );

        /* Check for a preceding GW card.
         * If card is GW, get wire data */
        if( Check_Card_Name(geom_store, &iter_gw, PREVIOUS, "GW") )
        {
          Get_Geometry_Data( geom_store, &iter_gw, iv, fv,
              geom_edit_iexprs, geom_edit_fexprs );
        } /* if( Check_Card_Name(geom_store, &iter_gw, PREVIOUS, "GW") ) */
        else
        {
          /* The row Check_Card_Name reached belongs to another card, so the
           * GC card's tapered wire gains its own GW row on Apply, of zero
           * radius and holding no expressions */
          card_row_forget( &iter_gw );
          geometry_exprs_clear( geom_edit_iexprs, geom_edit_fexprs );
          fv[WIRE_DIA] = 0.0;
        }
      }
      else /*** Editing a GW card ***/
      {
        /* Get wire data from tree view */
        Get_Geometry_Data( geom_store, &iter_gw, iv, fv,
            geom_edit_iexprs, geom_edit_fexprs );

        /* Get wire conductivity if specified in LD card */
        s = Get_Wire_Conductivity( cmnd_store, iv[SPIN_COL_I1] );
        fv[WIRE_RES] = s;

        /* A wire shows its GC card's expressions once its GC row is read, so
         * a GC row an Apply inserts holds none */
        geometry_exprs_clear( gc_iexprs, gc_fexprs );

        /*** Get tapered wire data if dia = 0 ***/
        if( fv[WIRE_DIA] == 0.0 )
        {
          /* A wire of zero radius is tapered by its GC card */
          taper = TRUE;

          /* If next card is GC, get data */
          if( Check_Card_Name(geom_store, &iter_gc, NEXT, "GC") )
          {
            /* Get wire taper data from tree view */
            wire_taper_read( &iter_gc, fv, gc_iexprs, gc_fexprs );
          }
          else
          {
            /* The row Check_Card_Name reached belongs to another card, so the
             * wire gains its GC row on Apply, holding the taper fields'
             * values */
            card_row_forget( &iter_gc );
          }

        } /* if( fv[WIRE_DIA] == 0.0 ) */
        /* If radius != 0, next card should not be GC */
        else /* If radius != 0, next card should not be GC */
        {
          taper = FALSE;

          /* A wire holding a radius owns no GC row */
          card_row_forget( &iter_gc );
        }

      } /* if( strcmp(name, "GC") == 0 ) */

      /* Keep this wire's radius field for a taper uncheck to restore */
      untapered = wire_radius_make( fv[WIRE_DIA], geom_edit_fexprs[WIRE_DIA] );
      break;

    case WIRE_EDITOR_TAPR: /* Show taper wire data if button checked */
      /* Read tapered wire checkbutton */
      taper = gtk_toggle_button_get_active( GTK_TOGGLE_BUTTON(
            Builder_Get_Object(wire_editor_builder, "wire_taper_checkbutton")) );
      /* The wire's GC row follows the taper once a write accepts it */
      if( taper )
      {
        /* Zero a tapered wire's radius and its expression, keeping both for
         * an uncheck */
        untapered = wire_radius_make( fv[WIRE_DIA], geom_edit_fexprs[WIRE_DIA] );
        fv[WIRE_DIA] = 0.0;
        geom_edit_fexprs[WIRE_DIA][0] = '\0';
      }
      else
      {
        /* Restore the radius field the wire held untapered */
        fv[WIRE_DIA] = untapered.radius;
        g_strlcpy( geom_edit_fexprs[WIRE_DIA], untapered.expr, EXPR_FIELD_LEN );
      } /* if( taper ) */
      save_data = TRUE;
      break;

    case EDITOR_CANCEL: /* Cancel wire editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_gw );
      Remove_Row( geom_store, &iter_gc );
      save_data = busy = taper = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;
      break;

    case EDITOR_LOAD: /* Wire conductivity specified */
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(wire_editor_builder, fspin[WIRE_RES]) );
      s = gtk_spin_button_get_value( spin );
      if( s > 0.0 )
      {
        save_data = TRUE;
        load_wire = TRUE;
      }
      else load_wire = FALSE;
      break;

    case EDITOR_TAGNUM: /* Tag number edited by user */
      tag_num = iv[SPIN_COL_I1];
      save_data = TRUE;
      if( s > 0.0 ) load_wire = TRUE;
      break;

    case EDITOR_SEGPC: /* Segment length as % of smallest wavelength */
      /* Calculate num of segs for given % of lambda */
      if( max_freq != 0.0 )
      {
        if( taper && ( fv[WIRE_RLEN] != 1.0) ) /* Taper ratio < 1 */
        {
          double cnt = 1.0 / (fv[WIRE_PCL]/100.0) * (1.0-fv[WIRE_RLEN]);
          if( cnt < 1.0 )
          {
            double i = ceil( log(1.0-cnt) / log(fv[WIRE_RLEN]) );
            iv[SPIN_COL_I2] = (gint)i;
          }
        }
        else
        {
          double i = ceil( 100.0 * (fv[WIRE_LEN]/fv[WIRE_PCL]) /
              ((double)CVEL / max_freq) );
          iv[SPIN_COL_I2] = (gint)i;
        }
      }
      newpcl = FALSE;
      save_data = TRUE;
      break;

      /* Calculate new wire end points on length change */
    case WIRE_EDITOR_WLEN:
      {
        double l, dl;

        /* Length of wire's projection on axes */
        dx = fv[WIRE_X2]-fv[WIRE_X1];
        dy = fv[WIRE_Y2]-fv[WIRE_Y1];
        dz = fv[WIRE_Z2]-fv[WIRE_Z1];

        /* Wire's length */
        l = (gdouble)sqrt( dx*dx + dy*dy + dz*dz );

        /* 1/2 of change in wire's length / length */
        dl = fv[WIRE_LEN] - l; dl /= 2.0 * l;

        /* Corresponding change in wire end co-ordinates */
        dx *= dl; dy *= dl; dz *= dl;
        fv[WIRE_X1] -= dx; fv[WIRE_X2] += dx;
        fv[WIRE_Y1] -= dy; fv[WIRE_Y2] += dy;
        fv[WIRE_Z1] -= dz; fv[WIRE_Z2] += dz;
      }
      newwln = FALSE;
      save_data = TRUE;
      break;

    case WIRE_EDITOR_RLEN: /* Length taper ratio changed */
      fv[WIRE_DIAN] = fv[WIRE_DIA1] *
        pow(fv[WIRE_RLEN], (double)(iv[SPIN_COL_I2]-1)); /* Nth seg dia */
      break;

    case WIRE_EDITOR_RDIA: /* New diameter taper ratio */
      fv[WIRE_DIAN] = fv[WIRE_DIA1] *
        pow(fv[WIRE_RDIA], (double)(iv[SPIN_COL_I2]-1)); /* Nth seg dia */
      newrdm = FALSE;
      save_data = TRUE;

  } /* switch( action ) */

  /* Frame of tapered wire data */
  frame = Builder_Get_Object(wire_editor_builder, "wire_taperframe");

  /* Show taper data if appropriate */
  if( taper )
  {
    gtk_widget_show( frame );
    gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON(
          Builder_Get_Object(wire_editor_builder, "wire_taper_checkbutton")), TRUE );
  }
  else
  {
    gtk_widget_hide( frame );
    gtk_window_resize( GTK_WINDOW(wire_editor), 10, 10 );
    gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON(
          Builder_Get_Object(wire_editor_builder, "wire_taper_checkbutton")), FALSE );
  }

  /*** Calculate wire length ***/
  if( newwln )
  {
    /* Length of wire's projection on axes */
    dx = fv[WIRE_X2]-fv[WIRE_X1];
    dy = fv[WIRE_Y2]-fv[WIRE_Y1];
    dz = fv[WIRE_Z2]-fv[WIRE_Z1];

    /* Wire's length */
    fv[WIRE_LEN] = (gdouble)sqrt( dx*dx + dy*dy + dz*dz );
  }
  else newwln = TRUE;

  /*** Calculate seg length as % of smallest wavelength ***/
  if( (max_freq != 0.0) && newpcl )
  {
    if( taper && (fv[WIRE_RLEN] != 1.0) )
      fv[WIRE_PCL] =
        100.0 * fv[WIRE_LEN] * (1.0-fv[WIRE_RLEN]) /
        (1.0-(gdouble)pow(fv[WIRE_RLEN], (gdouble)iv[SPIN_COL_I2])) /
        ((gdouble)CVEL / max_freq);
    else
      fv[WIRE_PCL] = 100.0 * (fv[WIRE_LEN] /
          (gdouble)iv[SPIN_COL_I2]) / ((gdouble)CVEL / max_freq);
  }
  else newpcl = TRUE;

  /*** Calculate radius taper ratio ***/
  if( (iv[SPIN_COL_I2] > 1) && newrdm )
    fv[WIRE_RDIA] = pow( fv[WIRE_DIAN]/fv[WIRE_DIA1],
        1.0/(double)(iv[SPIN_COL_I2]-1) );
  else newrdm = TRUE;

  /* Write int data to the wire editor; show expression text when present */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(wire_editor_builder, ispin[idi]) );
    expr_edit_write_field(spin, (gdouble)iv[idi], geom_edit_iexprs[idi]);
  }

  /* Write float data to the wire editor (F1 to F7 and taper); WIRE_X1 to
   * WIRE_DIA show the GW card's expressions, WIRE_RLEN to WIRE_DIAN the GC
   * card's, and the derived values and the conductivity none. */
  fv[WIRE_DIA] *= 2.0; fv[WIRE_DIA1] *= 2.0; fv[WIRE_DIAN] *= 2.0;
  for( idx = WIRE_X1; idx <= WIRE_RES; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(wire_editor_builder, fspin[idx]) );

    if( idx <= WIRE_DIA )
      expr_edit_write_field(spin, fv[idx], geom_edit_fexprs[idx]);
    else if( idx <= WIRE_DIAN )
      expr_edit_write_field(spin, fv[idx], gc_fexprs[idx - WIRE_RLEN]);
    else
      expr_edit_write_field(spin, fv[idx], "");
  }
  fv[WIRE_DIA] /= 2.0; fv[WIRE_DIA1] /= 2.0; fv[WIRE_DIAN] /= 2.0;

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &wire_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Wire_Editor() */

/*------------------------------------------------------------------------*/

/**
 * patch_sc_chained - test whether an SC row continues a chain of SC cards
 * @iter_sc: the patch editor's SC row
 *
 * An SC card following another SC card adds a patch of its own, continuing
 * the patch ahead of it, and holds that patch's shape in its I2 field.
 *
 * Return: TRUE when the row directly ahead of @iter_sc is an SC card
 */
  static gboolean
patch_sc_chained( const GtkTreeIter *iter_sc )
{
  /* Check_Card_Name moves the iterator it checks onto the row it reaches */
  GtkTreeIter previous = *iter_sc;

  return( Check_Card_Name(geom_store, &previous, PREVIOUS, "SC") );
}

/*------------------------------------------------------------------------*/

/**
 * patch_sc_row_write - write the fields the patch editor's SC card's checks
 * admitted to its SC row
 * @iter_sc: the SC row
 * @iv: the patch editor's integer fields, the SC card's from SPIN_COL_I3
 * @fv: the patch editor's float fields, the SC card's from PATCH_X3
 */
  static void
patch_sc_row_write( GtkTreeIter *iter_sc, const gint *iv, const gdouble *fv )
{
  /* The editor computes the SC card's integer fields, so they hold no
   * expression */
  gchar sc_iexprs[GEOM_NUM_ICOLS][EXPR_FIELD_LEN] = { { '\0' } };

  geometry_row_write( geom_store, iter_sc,
      &iv[SPIN_COL_I3], &fv[PATCH_X3], sc_iexprs, patch_sc_fexprs );
}

/*------------------------------------------------------------------------*/

/* Patch_Editor()
 *
 * Handles all actions of the patch editor window
 */
  gboolean
Patch_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to SP/SM & SC rows */
  static GtkTreeIter
    iter_sp,
    iter_sc;

  int idx, idi;

  /* Patch type */
  static int ptype = PATCH_ARBT;

  /* Integer type data */
  static gint iv[4];

  /* Float type data */
  static gdouble fv[14];

  /* Card (row) name */
  static gchar name[3] = "SP";

  /* Spin button names, int data */
  gchar *ispin[2] =
  {
    "patch_nx_spinbutton",
    "patch_ny_spinbutton",
  };

  /* Spin button names, float data */
  gchar *fspin[12] =
  {
    "patch_x1_spinbutton",
    "patch_y1_spinbutton",
    "patch_z1_spinbutton",
    "patch_x2_spinbutton",
    "patch_y2_spinbutton",
    "patch_z2_spinbutton",
    "patch_x3_spinbutton",
    "patch_y3_spinbutton",
    "patch_z3_spinbutton",
    "patch_x4_spinbutton",
    "patch_y4_spinbutton",
    "patch_z4_spinbutton",
  };

  gchar *rbutton[5] =
  {
    "patch_arbitrary_radiobutton",
    "patch_rectangular_radiobutton",
    "patch_triangular_radiobutton",
    "patch_quadrilateral_radiobutton",
    "patch_surface_radiobutton"
  };

  static gboolean
    save_data  = FALSE,  /* Enable saving of editor data */
    busy  = FALSE,  /* Block callbacks. Must be a better way to do this? */
    ptset = FALSE;  /* Set patch type radio buttons */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, patch_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &patch_editor );
    return( TRUE );
  }

  /* Set int data from the patch editor (SP card) */
  if( ptype != PATCH_SURF )
  {
    iv[SPIN_COL_I1] = 0;     /* Not used in SP */
    iv[SPIN_COL_I2] = ptype; /* Patch type */

    /* The patch count an SM card held in I1 leaves no expression behind */
    geom_edit_iexprs[SPIN_COL_I1][0] = '\0';
  }
  else /* Set int data from the patch editor (SM card); capture expressions */
  {
    for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
    {
      gdouble val = 0.0;

      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(patch_editor_builder, ispin[idi]) );
      expr_edit_save_field(spin, &val, geom_edit_iexprs[idi], EXPR_FIELD_LEN);
      iv[idi] = (gint)val;
    }
  }

  /* Read float data from the patch editor; capture expression text.
   * SP card: F1-F6 (PATCH_X1-PATCH_Z2) use geom_edit_fexprs.
   * SC card: F1-F6 (PATCH_X3-PATCH_Z4) use patch_sc_fexprs. */
  for( idx = PATCH_X1; idx <= PATCH_Z2; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(patch_editor_builder, fspin[idx]) );
    expr_edit_save_field(spin, &fv[idx], geom_edit_fexprs[idx], EXPR_FIELD_LEN);
  }
  for( idx = PATCH_X3; idx <= PATCH_Z4; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(patch_editor_builder, fspin[idx-1]) );
    expr_edit_save_field(spin, &fv[idx], patch_sc_fexprs[idx-PATCH_X3], EXPR_FIELD_LEN);
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* An SC card following another SC card continues the patch ahead of
     * it, so its own row alone takes the edit, holding its patch shape in
     * I2 */
    gboolean chained = patch_sc_chained( &iter_sc );

    /* Clear data not used in SP and SC cards */
    iv[SPIN_COL_I3] = 0;
    iv[SPIN_COL_I4] = (chained ? ptype : 0);
    fv[UNUSED_F1]   = fv[UNUSED_F2] = 0.0;

    /* An SC card saves only the corners the editor shows: an arbitrary
     * patch shows none of them, and a quadrilateral patch alone its fourth */
    if( ptype != PATCH_QUAD )
    {
      for( idx = ((ptype == PATCH_ARBT) ? PATCH_X3 : PATCH_X4);
          idx <= PATCH_Z4; idx++ )
      {
        fv[idx] = 0.0;
        patch_sc_fexprs[idx - PATCH_X3][0] = '\0';
      }
    }
    else
    {
      /* A quadrilateral patch saves both corners */
    }

    /* Admit the SP or SM card, then the SC card a non-arbitrary patch
     * continues on, before writing either */
    card_write_t cards[] =
    {
      { .iter = &iter_sp, .name = name,
        .fields = geometry_card_fields( iv, fv ) },
      { .iter = ((chained || (ptype != PATCH_ARBT)) ? &iter_sc : NULL),
        .name = "SC",
        .fields = geometry_card_fields( &iv[SPIN_COL_I3], &fv[PATCH_X3] ) },
      { .iter = NULL }
    };

    /* A refused card keeps the editor open, its edits unapplied */
    if( !geometry_rows_admit( card_editor_of("SP"),
          (chained ? &cards[1] : cards) ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    if( chained )
      patch_sc_row_write( &iter_sc, iv, fv );
    else
    {
      /* Set SP data to treeview, the row taking its patch type's card name */
      geometry_row_write( geom_store, &iter_sp, iv, fv,
          geom_edit_iexprs, geom_edit_fexprs );
      gtk_list_store_set( geom_store, &iter_sp, GEOM_COL_NAME, name, -1 );

      /* Set SC card data to treeview if non arbitrary */
      if( ptype == PATCH_ARBT )
        Remove_Row( geom_store, &iter_sc );
      else
      {
        patch_sc_row_write( &iter_sc, iv, fv );

        /* Keep the SP or SM row directly ahead of the SC row; an SP row
         * inserted after an SC card lacking one moves there */
        gtk_list_store_move_before( geom_store, &iter_sp, &iter_sc );
      }
    }

    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New patch to edit, enter some default data */
      card_editor_title_clear( patch_editor );

      /* The new patch gains its rows once a write accepts them */
      card_row_forget( &iter_sp );
      card_row_forget( &iter_sc );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      ptset = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a selected geometry row */
      /* Get selected row */
      card_row_open(
          patch_editor, geom_treeview, geom_store, &iter_sp, name );
      iter_sc = iter_sp;

      /*** Editing an SC card ***/
      if( strcmp(name, "SC") == 0 )
      {
        /* Get patch data from SC row in tree view */
        Get_Geometry_Data( geom_store, &iter_sc,
            &iv[SPIN_COL_I3], &fv[PATCH_X3], geom_edit_iexprs,
            geom_edit_fexprs );

        /* Check for a preceding SP | SM card.
         * If card is SP, get patch data */
        if( Check_Card_Name(geom_store, &iter_sp, PREVIOUS, "SP") )
        {
          Get_Geometry_Data( geom_store, &iter_sp, iv, fv,
              geom_edit_iexprs, geom_edit_fexprs );
          ptype = iv[SPIN_COL_I2];
        } /* if( Check_Card_Name(geom_store, &iter_sp, PREVIOUS, "SP") ) */
        else /* Look for a previous SM card */
        {
          iter_sp = iter_sc;
          if( Check_Card_Name(geom_store, &iter_sp, PREVIOUS, "SM") )
          {
            Get_Geometry_Data( geom_store, &iter_sp, iv, fv,
                geom_edit_iexprs, geom_edit_fexprs );
            ptype = PATCH_SURF;
          }
          else if( patch_sc_chained(&iter_sc) )
          {
            /* An SC card following another SC card adds a patch of its own
             * and claims no SP or SM row; the editor shows the patch type its
             * I2 names, rectangular when I2 names no type an SC card holds */
            card_row_forget( &iter_sp );
            if( (iv[SPIN_COL_I4] >= PATCH_RECT) &&
                (iv[SPIN_COL_I4] <= PATCH_SURF) )
              ptype = iv[SPIN_COL_I4];
            else
              ptype = PATCH_RECT;
          }
          else
          {
            /* The row Check_Card_Name reached belongs to another card, so the
             * SC card's patch gains its own SP row on Apply, of the first
             * patch type an SC card continues */
            card_row_forget( &iter_sp );
            ptype = PATCH_RECT;
          }
        }
      } /* if( strcmp(name, "SC") == 0 ) */
      else /*** Editing an SP|SM card ***/
        if( strcmp(name, "SP") == 0 )
        {
          /* Get patch data from treeview */
          Get_Geometry_Data( geom_store, &iter_sp, iv, fv,
              geom_edit_iexprs, geom_edit_fexprs );
          ptype = iv[SPIN_COL_I2];

          /*** Get SC card data if patch type non-arbitrary ***/
          if( ptype != PATCH_ARBT )
          {
            /* If next card is SC, get data */
            if( Check_Card_Name(geom_store, &iter_sc, NEXT, "SC") )
              Get_Geometry_Data( geom_store, &iter_sc,
                  &iv[SPIN_COL_I3], &fv[PATCH_X3], geom_edit_iexprs,
                  geom_edit_fexprs );
            else
            {
              /* The row Check_Card_Name reached belongs to another card, so
               * the patch gains its SC row on Apply, holding the SC fields
               * its editor shows */
              card_row_forget( &iter_sc );
            }

          } /* if( ptype != PATCH_ARBT ) */
        } /* if( strcmp(name, "SP") == 0 ) */
        else /* SM card */
        {
          /* Get patch data from treeview */
          Get_Geometry_Data( geom_store, &iter_sp, iv, fv,
              geom_edit_iexprs, geom_edit_fexprs );
          ptype = PATCH_SURF;

          /* If next card is SC, get data */
          if( Check_Card_Name(geom_store, &iter_sc, NEXT, "SC") )
            Get_Geometry_Data( geom_store, &iter_sc,
                &iv[SPIN_COL_I3], &fv[PATCH_X3], geom_edit_iexprs,
                geom_edit_fexprs );
          else
          {
            /* The row Check_Card_Name reached belongs to another card, so
             * the surface gains its SC row on Apply, holding the SC fields
             * its editor shows */
            card_row_forget( &iter_sc );
          }

        } /* if( strcmp(name, "SP") == 0 ) */

      /* An arbitrary patch owns no SC row, so the editor writes no row
       * through iter_sc */
      if( ptype == PATCH_ARBT )
        card_row_forget( &iter_sc );
      else
      {
        /* A non-arbitrary patch keeps the SC row its Edit found, if any */
      }

      /* Re-read expression arrays from correct iters after multiple
       * Get_Geometry_Data calls that overwrite module statics. */
      if( gtk_list_store_iter_is_valid(geom_store, &iter_sp) )
      {
        expr_edit_read_exprs(geom_store, &iter_sp,
            GEOM_COL_EI1, geom_edit_iexprs, 2);
        expr_edit_read_exprs(geom_store, &iter_sp,
            GEOM_COL_EF1, geom_edit_fexprs, 7);
      }
      else
      {
        /* The SP row an SC card lacking one gains on Apply holds no
         * expressions */
        geometry_exprs_clear( geom_edit_iexprs, geom_edit_fexprs );
      }
      if( gtk_list_store_iter_is_valid(geom_store, &iter_sc) )
        expr_edit_read_exprs(geom_store, &iter_sc,
            GEOM_COL_EF1, patch_sc_fexprs, 7);
      else
      {
        /* A patch holding no SC row keeps the SC fields its editor shows */
      }

      ptset = TRUE;
      break;

    case EDITOR_CANCEL: /* Cancel patch editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_sp );
      Remove_Row( geom_store, &iter_sc );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some editor data changed */
      save_data = TRUE;
      break;

    case PATCH_EDITOR_ARBT: /* Arbitary-shaped patch */
      ptype = PATCH_ARBT;
      ptset = FALSE;
      save_data  = TRUE;
      for( idx = PATCH_X3; idx <= UNUSED_F2; idx++ )
        fv[idx] = 0.0;
      break;

    case PATCH_EDITOR_RECT: /* Rectangular patch */
      ptype = PATCH_RECT;
      ptset = FALSE;
      save_data  = TRUE;
      for( idx = PATCH_X4; idx <= UNUSED_F2; idx++ )
        fv[idx] = 0.0;
      break;

    case PATCH_EDITOR_TRIA: /* Triangular patch */
      ptype = PATCH_TRIA;
      ptset = FALSE;
      save_data  = TRUE;
      for( idx = PATCH_X4; idx <= UNUSED_F2; idx++ )
        fv[idx] = 0.0;
      break;

    case PATCH_EDITOR_QUAD: /* Quadrilateral patch */
      ptype = PATCH_QUAD;
      ptset = FALSE;
      save_data  = TRUE;
      break;

    case PATCH_EDITOR_SURF: /* Multi-patch surface */
      iv[SPIN_COL_I1] = iv[SPIN_COL_I2] = 8;
      ptype = PATCH_SURF;
      ptset  = FALSE;
      save_data   = TRUE;
      break;

  } /* switch( action ) */

  /* Change labels as needed */
  if( ptype == PATCH_ARBT )
  {
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_x1_label")), _("Center - X") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_y1_label")), _("Center - Y") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_z1_label")), _("Center - Z") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_x2_label")), _("Normal - Elev.") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_y2_label")), _("Normal - Azim.") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_z2_label")), _("Patch Area") );
  }
  else
  {
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_x1_label")), _("Corner 1 - X") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_y1_label")), _("Corner 1 - Y") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_z1_label")), _("Corner 1 - Z") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_x2_label")), _("Corner 2 - X") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_y2_label")), _("Corner 2 - Y") );
    gtk_label_set_text( GTK_LABEL(Builder_Get_Object(
            patch_editor_builder, "patch_z2_label")), _("Corner 2 - Z") );
  }

  /* Hide/Show parts of window as needed */
  switch( ptype )
  {
    case PATCH_ARBT: /* Arbitrary shaped patch */
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sc_frame") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sm_frame") );
      gtk_window_resize( GTK_WINDOW(patch_editor), 10, 10 );
      break;

    case PATCH_RECT: /* Rectangular patch */
      gtk_widget_show( Builder_Get_Object(patch_editor_builder, "patch_sc_frame") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sc_grid") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sm_frame") );
      gtk_window_resize( GTK_WINDOW(patch_editor), 10, 10 );
      break;

    case PATCH_TRIA: /* Triangular patch */
      gtk_widget_show( Builder_Get_Object(patch_editor_builder, "patch_sc_frame") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sc_grid") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sm_frame") );
      gtk_window_resize( GTK_WINDOW(patch_editor), 10, 10 );
      break;

    case PATCH_QUAD: /* Quadrilateral patch */
      gtk_widget_show( Builder_Get_Object(patch_editor_builder, "patch_sc_frame") );
      gtk_widget_show( Builder_Get_Object(patch_editor_builder, "patch_sc_grid") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sm_frame") );
      gtk_window_resize( GTK_WINDOW(patch_editor), 10, 10 );
      break;

    case PATCH_SURF: /* Multi-patch surface */
      gtk_widget_show( Builder_Get_Object(patch_editor_builder, "patch_sm_frame") );
      gtk_widget_show( Builder_Get_Object(patch_editor_builder, "patch_sc_frame") );
      gtk_widget_hide( Builder_Get_Object(patch_editor_builder, "patch_sc_grid") );
      gtk_window_resize( GTK_WINDOW(patch_editor), 10, 10 );

  } /* switch( ptype ) */

  /* Set patch type radio button */
  if( ptset )
  {
    ptset = FALSE;
    card_radio_activate( patch_editor_builder, rbutton,
        (int)G_N_ELEMENTS(rbutton), 0, "SP I2", ptype );
  }

  /* Gray out patch type radio buttons when I2 carries an expression */
  expr_edit_protect_widgets(patch_editor_builder,
      (const char **)rbutton, 5,
      geom_edit_iexprs[SPIN_COL_I2]);

  /* Set the card name a save gives the patch row */
  Strlcpy( name, (ptype == PATCH_SURF ? "SM" : "SP"), sizeof(name) );

  /* Write int data for SM card; show expression text when present */
  if( ptype == PATCH_SURF )
    for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
    {
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(patch_editor_builder, ispin[idi]) );
      expr_edit_write_field(spin, (gdouble)iv[idi], geom_edit_iexprs[idi]);
    }

  /* Write float data to the patch editor; show expression text when present.
   * SP card: F1-F6 (PATCH_X1-PATCH_Z2) have shadow columns.
   * SC card: F1-F6 (PATCH_X3-PATCH_Z4) use patch_sc_fexprs. */
  for( idx = PATCH_X1; idx <= PATCH_Z2; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(patch_editor_builder, fspin[idx]) );
    expr_edit_write_field(spin, fv[idx], geom_edit_fexprs[idx]);
  }
  for( idx = PATCH_X3; idx <= PATCH_Z4; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(patch_editor_builder, fspin[idx-1]) );
    expr_edit_write_field(spin, fv[idx], patch_sc_fexprs[idx-PATCH_X3]);
  }

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &patch_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Patch_Editor() */

/*------------------------------------------------------------------------*/

/* Arc_Editor()
 *
 * Handles all actions of the arc editor window
 */

  gboolean
Arc_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to GA rows */
  static GtkTreeIter iter_ga;

  int idx, idi;

  static gboolean
    load_wire = FALSE, /* Enable wire loading (conductivity specified) */
    newpcl    = TRUE,  /* New percent-of-lambda value  */
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */

  /* Float type data */
  static gdouble fv[7] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };

  /* Wire conductivity */
  static gdouble s = 0.0;

  /* Integer type data */
  static gint iv[2];

  /* Card (row) name */
  gchar name[3];

  /* Spin button names, int & float data */
  gchar *ispin[2] =
  {
    "arc_tagnum_spinbutton",
    "arc_numseg_spinbutton"
  };

  gchar *fspin[6] =
  {
    "arc_rad_spinbutton",
    "arc_end1_spinbutton",
    "arc_end2_spinbutton",
    "arc_dia_spinbutton",
    "arc_pcl_spinbutton",
    "arc_res_spinbutton"
  };

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, arc_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &arc_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !wire_row_set( geom_store, &iter_ga, "GA", iv, fv,
        geom_edit_iexprs, geom_edit_fexprs ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    /* Set wire conductivity (loading card) */
    if( load_wire )
      Set_Wire_Conductivity( iv[SPIN_COL_I1], s, cmnd_store );

    save_data = load_wire = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Read int data from the arc editor; capture expression text */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(arc_editor_builder, ispin[idi]) );
    expr_edit_save_field(spin, &val, geom_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the arc editor; capture expression text */
  for( idx = ARC_RAD; idx <= ARC_PCL; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(arc_editor_builder, fspin[idx]) );
    expr_edit_save_field(spin, &fv[idx], geom_edit_fexprs[idx], EXPR_FIELD_LEN);
  }

  fv[ARC_DIA] /= 2.0;

  /* Get wire conductivity */
  spin = GTK_SPIN_BUTTON(
      Builder_Get_Object(arc_editor_builder, fspin[idx]) );
  s = gtk_spin_button_get_value( spin );

  /* Respond to user action */
  double max_freq = freq_editor_mhz();
  switch( action )
  {
    case EDITOR_NEW: /* New arc row to create */
      card_editor_title_clear( arc_editor );
      deck_problem_ui_marks_clear( "GA" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_ga );

      /* Some default values */
      iv[SPIN_COL_I1] = ++tag_num;
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(arc_editor_builder, ispin[SPIN_COL_I1]));
      gtk_spin_button_set_value( spin, iv[SPIN_COL_I1] );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit an arc row (GA) selected in treeview */
      /* Get selected row */
      card_row_open(
          arc_editor, geom_treeview, geom_store, &iter_ga, name );

      /* Get arc data from tree view */
      Get_Geometry_Data(
          geom_store, &iter_ga, iv, fv, geom_edit_iexprs, geom_edit_fexprs );

      /* Get wire conductivity if specified in LD card */
      s = Get_Wire_Conductivity( cmnd_store, iv[SPIN_COL_I1] );
      break;

    case EDITOR_CANCEL: /* Cancel arc editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_ga );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;
      break;

    case EDITOR_LOAD: /* Wire conductivity specified */
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(arc_editor_builder, fspin[SPIN_COL_F6]) );
      s = gtk_spin_button_get_value( spin );
      if( s > 0.0 )
      {
        save_data = TRUE;
        load_wire = TRUE;
      }
      else load_wire = FALSE;
      break;

    case EDITOR_TAGNUM: /* Tag number edited by user */
      tag_num = iv[SPIN_COL_I1];
      save_data = TRUE;
      if( s > 0.0 ) load_wire = TRUE;
      break;

    case EDITOR_SEGPC: /* Segment length as % of smallest wavelength */
      /* Calculate num of segs for given % of lambda */
      if( max_freq != 0.0 )
      {
        gdouble len = fv[ARC_RAD] *
          (gdouble)fabs( fv[ARC_END1] - fv[ARC_END2] ) * (gdouble)TORAD;
        double i = ceil( 100.0 / fv[ARC_PCL] *
            len / ((gdouble)CVEL / (gdouble)max_freq) );
        iv[SPIN_COL_I2] = (gint)i;
      }
      newpcl = FALSE;
      save_data = TRUE;

  } /* switch( action ) */

  /*** Calculate seg length as % of smallest wavelength ***/
  if( (max_freq != 0.0) && newpcl )
  {
    gdouble len = fv[ARC_RAD] *
      (gdouble)fabs( fv[ARC_END1] - fv[ARC_END2] ) * (gdouble)TORAD;
    fv[ARC_PCL] = 100.0 * (len/(gdouble)iv[SPIN_COL_I2]) /
      ((gdouble)CVEL / (gdouble)max_freq);
  }
  else newpcl = TRUE;

  /* Write int data to the arc editor; show expression text when present */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(arc_editor_builder, ispin[idi]) );
    expr_edit_write_field(spin, (gdouble)iv[idi], geom_edit_iexprs[idi]);
  }

  /* Write float data to the arc editor.
   * F1-F4 (ARC_RAD to ARC_DIA) have shadow columns; ARC_PCL is derived. */
  fv[ARC_DIA] *= 2.0;
  for( idx = ARC_RAD; idx <= ARC_PCL; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(arc_editor_builder, fspin[idx]) );

    if( idx < ARC_PCL )
      expr_edit_write_field(spin, fv[idx], geom_edit_fexprs[idx]);
    else
      expr_edit_write_field(spin, fv[idx], "");
  }
  fv[ARC_DIA] /= 2.0;

  spin = GTK_SPIN_BUTTON(
      Builder_Get_Object(arc_editor_builder, fspin[idx]) );
  gtk_spin_button_set_value( spin, s );

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &arc_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Arc_Editor() */

/*------------------------------------------------------------------------*/

/* Helix_Editor()
 *
 * Handles all actions of the helix editor window
 */

  gboolean
Helix_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;
  GtkToggleButton *toggle = NULL;
  GtkImage *img;

  /* For reading/writing to GH rows */
  static GtkTreeIter iter_gh;

  gint idx;
  gdouble ftmp;

  static gboolean
    load_wire = FALSE, /* Enable wire loading (conductivity specified) */
    helix_rh  = TRUE,  /* Specify a right hand helix */
    helix_lh  = FALSE, /* Specify a left hand helix */
    spiral_rh = FALSE, /* Specify a right hand helix */
    spiral_lh = FALSE, /* Specify a left hand helix */
    newpcl    = TRUE,  /* New percent-of-lambda value  */
    newtsp    = FALSE, /* New turns space value */
    link_a1b1 = TRUE,  /* Link values of a1-b1 radii */
    link_b1a2 = TRUE,  /* Link values of b1-a2 radii */
    link_a2b2 = TRUE,  /* Link values of a2-b2 radii */
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */

  /* Float type data, wire conductivity */
  static
    gdouble fv[10],
    s = 0.0,
    helix_len = HELIX_LENGTH;

  /* Integer type data */
  static gint
    iv[2],
    seg_turn = HELIX_SEG_TURN;

  /* Card (row) name */
  gchar name[3];

  /* Spin button names, int & float data */
  gchar *ispin[2] =
  {
    "helix_tagnum_spinbutton",
    "helix_numseg_spinbutton"
  };

  gchar *fspin[10] =
  {
    "helix_tspace_spinbutton",
    "helix_len_spinbutton",
    "helix_radxzo_spinbutton",
    "helix_radyzo_spinbutton",
    "helix_radxzhl_spinbutton",
    "helix_radyzhl_spinbutton",
    "helix_dia_spinbutton",
    "helix_pcl_spinbutton",
    "helix_nturns_spinbutton",
    "helix_res_spinbutton"
  };

  /* File names to link and unlink icons */
  gchar link[FILENAME_LEN], unlink[FILENAME_LEN];
  strncpy( link,   "/link.svg", sizeof(link));
  strncpy( unlink, "/unlink.svg", sizeof(unlink));

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, helix_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &helix_editor );
    return( TRUE );
  }

  /*** Pass data to nec2 editor if appropriate ***/
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* Change seg/turn to total number of segs */
    gdouble n = ceil( (gdouble)seg_turn * fv[HELIX_NTURN] );
    iv[SPIN_COL_I2] = (gint)n;

    /* Change to left/right hand helix */
    if( helix_lh )
      fv[HELIX_LEN] = -helix_len;
    else if( helix_rh )
      fv[HELIX_LEN] = helix_len;
    else /* Its a spiral */
    {
      fv[HELIX_LEN] = 0.0;
      if( spiral_rh )
        fv[HELIX_TSPACE] = (gdouble)seg_turn;
      else if( spiral_lh )
        fv[HELIX_TSPACE] = -(gdouble)seg_turn;
    }

    /* Save data to NEC2 editor treeview; a refused card keeps the editor
     * open, its edits unapplied */
    if( !wire_row_set( geom_store, &iter_gh, "GH", iv, fv,
        geom_edit_iexprs, geom_edit_fexprs ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    /* Set wire conductivity (loading card) */
    if( load_wire ) Set_Wire_Conductivity( iv[SPIN_COL_I1], s, cmnd_store );

    save_data = load_wire = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /*** Read int data from the helix editor; capture expression text ***/
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object( helix_editor_builder, ispin[SPIN_COL_I1]) );
    expr_edit_save_field(spin, &val, geom_edit_iexprs[SPIN_COL_I1], EXPR_FIELD_LEN);
    iv[SPIN_COL_I1] = (gint)val;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object( helix_editor_builder, ispin[SPIN_COL_I2]) );
    expr_edit_save_field(spin, &val, geom_edit_iexprs[SPIN_COL_I2], EXPR_FIELD_LEN);
    seg_turn = (gint)val;
  }

  /*** Read float data from the helix editor; capture expression text ***/
  for( idx = HELIX_TSPACE; idx <= HELIX_RES; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(helix_editor_builder, fspin[idx]) );

    if( idx <= HELIX_DIA )
      expr_edit_save_field(spin, &fv[idx], geom_edit_fexprs[idx], EXPR_FIELD_LEN);
    else
      fv[idx] = gtk_spin_button_get_value( spin );
  }

  fv[HELIX_DIA] /= 2.0;
  helix_len = fv[SPIN_COL_F2];

  /* Link a1-b1 radius spinbuttons; skip if target carries an expression */
  if( link_a1b1 && !expr_edit_field_protected(geom_edit_fexprs[HELIX_RYZO]) )
    fv[HELIX_RYZO] = fv[HELIX_RXZO];

  /* Link b1-a2 radius spinbuttons */
  if( link_b1a2 && !expr_edit_field_protected(geom_edit_fexprs[HELIX_RXZHL]) )
    fv[HELIX_RXZHL] = fv[HELIX_RYZO];

  /* Link a2-b2 radius spinbuttons */
  if( link_a2b2 && !expr_edit_field_protected(geom_edit_fexprs[HELIX_RYZHL]) )
    fv[HELIX_RYZHL] = fv[HELIX_RXZHL];

  /*** Respond to user action ***/
  double max_freq = freq_editor_mhz();
  switch( action )
  {
    case EDITOR_NEW: /* New helix row to create */
      card_editor_title_clear( helix_editor );
      deck_problem_ui_marks_clear( "GH" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_gh );

      /* Some default values */
      iv[SPIN_COL_I1] = ++tag_num;
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(helix_editor_builder, ispin[SPIN_COL_I1]) );
      gtk_spin_button_set_value( spin, iv[SPIN_COL_I1] );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit a helix row (GH) */
      /* Get selected row */
      card_row_open( helix_editor, geom_treeview, geom_store, &iter_gh, name );

      /* Get helix data from tree view */
      Get_Geometry_Data( geom_store, &iter_gh, iv, fv,
          geom_edit_iexprs, geom_edit_fexprs );

      /* Get wire conductivity if specified in LD card */
      s = Get_Wire_Conductivity( cmnd_store, iv[SPIN_COL_I1] );
      fv[HELIX_RES] = s;

      /* Set Right hand or Left hand helix or spiral */
      helix_len = fv[HELIX_LEN];
      if( helix_len > 0.0 ) /* Right hand helix */
      {
        helix_rh  = TRUE;
        helix_lh  = FALSE;
        spiral_rh = FALSE;
        spiral_lh = FALSE;
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(helix_editor_builder, "helix_right_hand_radiobutton") );
      }
      else if( helix_len < 0.0 ) /* Left hand helix */
      {
        helix_rh  = FALSE;
        helix_lh  = TRUE;
        spiral_rh = FALSE;
        spiral_lh = FALSE;
        helix_len = -helix_len;
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(helix_editor_builder, "helix_left_hand_radiobutton") );
      }
      else if( fv[HELIX_TSPACE] > 0.0 ) /* Right hand spiral */
      {
        spiral_rh = TRUE;
        spiral_lh = FALSE;
        helix_rh  = FALSE;
        helix_lh  = FALSE;
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(helix_editor_builder, "spiral_right_hand_radiobutton") );
      }
      else if( fv[HELIX_TSPACE] < 0.0 ) /* Left hand spiral */
      {
        spiral_rh = FALSE;
        spiral_lh = TRUE;
        helix_rh  = FALSE;
        helix_lh  = FALSE;
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(helix_editor_builder, "spiral_left_hand_radiobutton") );
      }
      if( toggle ) gtk_toggle_button_set_active( toggle, TRUE );

      /* Change to number of segs/turn */
      if( helix_rh || helix_lh )
      {
        fv[HELIX_NTURN] = helix_len / fv[HELIX_TSPACE];
        seg_turn = (gint)((gdouble)iv[SPIN_COL_I2] / fv[HELIX_NTURN]);
      }
      else if( spiral_rh || spiral_lh )
      {
        seg_turn = (gint)( fabs(fv[SPIN_COL_F1]) );
        fv[HELIX_NTURN] = (gdouble)iv[SPIN_COL_I2] / (gdouble)seg_turn;
      }
      break;

    case EDITOR_CANCEL: /* Cancel helix editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_gh );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;
      break;

    case EDITOR_LOAD: /* Wire conductivity specified */
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(helix_editor_builder, fspin[HELIX_RES]));
      s = gtk_spin_button_get_value( spin );
      if( s > 0.0 )
      {
        save_data = TRUE;
        load_wire = TRUE;
      }
      else load_wire = FALSE;
      break;

    case EDITOR_TAGNUM: /* Tag number edited by user */
      tag_num = iv[SPIN_COL_I1];
      save_data = TRUE;
      if( s > 0.0 ) load_wire = TRUE;
      break;

    case HELIX_EDITOR_RH_HELIX: /* Right hand helix */
      helix_rh  = TRUE;
      helix_lh  = FALSE;
      spiral_rh = FALSE;
      spiral_lh = FALSE;
      save_data = TRUE;
      break;

    case HELIX_EDITOR_LH_HELIX: /* Left hand helix */
      helix_rh  = FALSE;
      helix_lh  = TRUE;
      spiral_rh = FALSE;
      spiral_lh = FALSE;
      save_data = TRUE;
      break;

    case HELIX_EDITOR_RH_SPIRAL: /* Right hand spiral */
      spiral_rh = TRUE;
      spiral_lh = FALSE;
      helix_rh  = FALSE;
      helix_lh  = FALSE;
      save_data = TRUE;
      break;

    case HELIX_EDITOR_LH_SPIRAL: /* Left hand spiral */
      spiral_rh = FALSE;
      spiral_lh = TRUE;
      helix_rh  = FALSE;
      helix_lh  = FALSE;
      save_data = TRUE;
      break;

    case HELIX_EDITOR_LINK_A1B1: /* Link a1-b1 radius spinbuttons */
      link_a1b1 = !link_a1b1;
      img = GTK_IMAGE(
          Builder_Get_Object(helix_editor_builder, "helix_link_a1b1") );
      if( link_a1b1 )
        gtk_image_set_from_resource( img, link );
      else
        gtk_image_set_from_resource( img, unlink );
      break;

    case HELIX_EDITOR_LINK_B1A2: /* Link b1-a2 radius spinbuttons _for_helix_ */
      if( helix_rh || helix_lh )
      {
        link_b1a2 = !link_b1a2;
        img = GTK_IMAGE(
            Builder_Get_Object(helix_editor_builder, "helix_link_b1a2") );
        if( link_b1a2 )
          gtk_image_set_from_resource( img, link );
        else
          gtk_image_set_from_resource( img, unlink );
      }
      break;

    case HELIX_EDITOR_LINK_A2B2: /* Link a2-b2 radius spinbuttons */
      link_a2b2 = !link_a2b2;
      img = GTK_IMAGE(
          Builder_Get_Object(helix_editor_builder, "helix_link_a2b2") );
      if( link_a2b2 )
        gtk_image_set_from_resource( img, link );
      else
        gtk_image_set_from_resource( img, unlink );
      break;

    case HELIX_EDITOR_NTURN: /* New number of turns _for_helix_ */
      if( helix_rh || helix_lh )
        fv[HELIX_TSPACE] = helix_len / fv[HELIX_NTURN];
      save_data = TRUE;
      break;

    case HELIX_EDITOR_TSPACE: /* New turns spacing _for_helix_ */
      if( helix_rh || helix_lh )
      {
        helix_len = fv[HELIX_TSPACE] * fv[HELIX_NTURN];
        newtsp = TRUE;
      }
      save_data = TRUE;
      break;

    case EDITOR_SEGPC: /* Segment length as % of smallest wavelength */
      /* Calculate num of segs for given % of lambda */
      if( max_freq != 0.0 )
      {
        gdouble len, f, ave_rad, n;

        /* Average radius of helix or spiral (approximate) */
        ave_rad =
          ( fv[HELIX_RXZO]  + fv[HELIX_RYZO] +
            fv[HELIX_RXZHL] + fv[HELIX_RYZHL] ) / 4.0;

        /* Pitch angle of helix, assumes untapered helix */
        if( helix_rh || helix_lh )
          f = atan( fv[HELIX_TSPACE] / (gdouble)M_2PI / ave_rad );
        else f = 0.0;

        /* Helix turn length */
        len = (gdouble)M_2PI * ave_rad / (gdouble)cos( f );

        /* New number of segments */
        n = ceil(100.0 / fv[HELIX_PCL] * len /
            ((gdouble)CVEL / (gdouble)max_freq) );
        seg_turn = (gint)n;
      }
      newpcl = FALSE;
      save_data = TRUE;

  } /* switch( action ) */

  /* Separate inner and outer radii of spiral */
  if( spiral_rh || spiral_lh )
  {
    link_b1a2 = FALSE;
    img = GTK_IMAGE( Builder_Get_Object(helix_editor_builder, "helix_link_b1a2") );
    gtk_image_set_from_resource( img, unlink );
  }

  /*** Calculate seg length as % of smallest wavelength ***/
  if( (max_freq != 0.0) && newpcl )
  {
    gdouble len, f, ave_rad;

    /* Average radius of helix or spiral (approximate) */
    ave_rad =
      ( fv[HELIX_RXZO]  + fv[HELIX_RYZO] +
        fv[HELIX_RXZHL] + fv[HELIX_RYZHL] ) / 4.0;

    /* Pitch angle of helix, assumes untapered helix */
    if( helix_rh || helix_lh )
      f = atan( fv[HELIX_TSPACE]/(gdouble)M_2PI / ave_rad );
    else f = 0.0;

    /* Helix turn length */
    len = (gdouble)M_2PI * ave_rad / (gdouble)cos( f );

    fv[HELIX_PCL] = 100.0 * (len / (gdouble)seg_turn) /
      ((gdouble)CVEL / (gdouble)max_freq);
  }
  else newpcl = TRUE;

  /* Calculate new turn spacing for helix */
  if( helix_rh || helix_lh )
  {
    if( !newtsp )
      fv[HELIX_TSPACE] = helix_len / fv[HELIX_NTURN];
    else newtsp = FALSE;
  }

  /* Write int data to the helix editor; show expression text when present */
  spin = GTK_SPIN_BUTTON(
      Builder_Get_Object(helix_editor_builder, ispin[SPIN_COL_I1]) );
  expr_edit_write_field(spin, (gdouble)iv[SPIN_COL_I1],
      geom_edit_iexprs[SPIN_COL_I1]);
  spin = GTK_SPIN_BUTTON(
      Builder_Get_Object(helix_editor_builder, ispin[SPIN_COL_I2]) );
  expr_edit_write_field(spin, seg_turn, geom_edit_iexprs[SPIN_COL_I2]);

  /* Write float data to the helix editor.
   * F1-F7 (HELIX_TSPACE to HELIX_DIA, indices 0-6) have shadow columns;
   * HELIX_PCL(7), HELIX_NTURN(8), HELIX_RES(9) are derived. */
  ftmp = fv[HELIX_DIA];
  fv[HELIX_DIA] *= 2.0;
  fv[HELIX_LEN]  = helix_len;
  if( spiral_rh || spiral_lh )
    fv[HELIX_TSPACE] = 0.0;
  for( idx = HELIX_TSPACE; idx <= HELIX_RES; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(helix_editor_builder, fspin[idx]) );

    if( idx <= HELIX_DIA )
      expr_edit_write_field(spin, fv[idx], geom_edit_fexprs[idx]);
    else
      expr_edit_write_field(spin, fv[idx], "");
  }
  fv[HELIX_DIA] = ftmp;

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &helix_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Helix_Editor() */

/*------------------------------------------------------------------------*/

/* Get_Geometry_Int_Data()
 *
 * Gets integer (I1, I2) geometry data from a treeview row
 */

  static void
Get_Geometry_Int_Data( GtkListStore *store, GtkTreeIter *iter, int *iv )
{
  gint idi;

  /* Get data from tree view (I1, I2) */
  if( gtk_list_store_iter_is_valid(store, iter) )
  {
    for( idi = GEOM_COL_I1; idi <= GEOM_COL_I2; idi++ )
    {
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter, idi,
                         &iv[idi - GEOM_COL_I1], -1);
    }
  }
  else BUG( "geometry card list iterator names no row\n" );

} /* Get_Geometry_Int_Data() */

/*------------------------------------------------------------------------*/

/* Reflect_Editor()
 *
 * Handles all actions of the reflect editor window
 */
  gboolean
Reflect_Editor( int action )
{
  /* For looking up spinbuttons/checkbuttons */
  GtkSpinButton *spin;
  GtkToggleButton *toggle;

  /* For reading/writing to GX row */
  static GtkTreeIter iter_gx;

  int idx, ck;

  /* Integer type data */
  static gint iv[2];

  /* Check button names */
  gchar *ckbutton[3] =
  {
    "reflect_z_checkbutton",
    "reflect_y_checkbutton",
    "reflect_x_checkbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, reflect_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &reflect_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Geometry_Int_Data( geom_store, &iter_gx, "GX", iv ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    /* Write shadow expression columns for I1 (I2 from checkbuttons) */
    expr_edit_write_exprs(geom_store, &iter_gx,
        GEOM_COL_EI1, geom_edit_iexprs, 2);

    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New reflect row to create */
      card_editor_title_clear( reflect_editor );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_gx );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit a reflect row (GX) selected in treeview */
      /* Get selected row */
      card_row_open(
          reflect_editor, geom_treeview, geom_store, &iter_gx, name );

      /* Get reflect data from tree view */
      Get_Geometry_Int_Data( geom_store, &iter_gx, iv );

      /* Read shadow expression columns */
      expr_edit_read_exprs(geom_store, &iter_gx,
          GEOM_COL_EI1, geom_edit_iexprs, 2);

      /* Set reflection axes check buttons */
      {
        ck = iv[SPIN_COL_I2];

        for( idx = 0; idx < 3; idx++ )
        {
          toggle = GTK_TOGGLE_BUTTON(
              Builder_Get_Object(reflect_editor_builder, ckbutton[idx]) );
          if( ck & 1 )
            gtk_toggle_button_set_active( toggle, TRUE );
          else
            gtk_toggle_button_set_active( toggle, FALSE );
          ck /= 10;
        }
      }

      /* Set tag num increment; show expression text when present */
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(reflect_editor_builder, "reflect_taginc_spinbutton") );
      expr_edit_write_field(spin, (gdouble)iv[SPIN_COL_I1], geom_edit_iexprs[SPIN_COL_I1]);

      /* Gray out reflection axis checkbuttons when I2 carries an expression */
      expr_edit_protect_widgets(reflect_editor_builder,
          (const char **)ckbutton, 3,
          geom_edit_iexprs[SPIN_COL_I2]);
      break;

    case EDITOR_CANCEL: /* Cancel reflect editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_gx );
      save_data = busy = FALSE;
      return( TRUE );

    case REFLECT_EDITOR_TOGGLE: /* Reflect button toggled */
      save_data = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Work out the I2 value needed by GX card */
  ck = 1;  iv[SPIN_COL_I2] = 0;
  for( idx = 0; idx < 3; idx++ )
  {
    toggle = GTK_TOGGLE_BUTTON(
        Builder_Get_Object(reflect_editor_builder, ckbutton[idx]) );
    if( gtk_toggle_button_get_active(toggle) )
      iv[SPIN_COL_I2] += ck;
    ck *= 10;
  }

  /* Read tag inc from the reflect editor; capture expression text */
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(reflect_editor_builder, "reflect_taginc_spinbutton") );
    expr_edit_save_field(spin, &val, geom_edit_iexprs[SPIN_COL_I1], EXPR_FIELD_LEN);
    iv[SPIN_COL_I1] = (gint)val;
  }

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &reflect_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Reflection_Editor() */

/*------------------------------------------------------------------------*/

/* Scale_Editor()
 *
 * Handles all actions of the scale editor window
 */
  gboolean
Scale_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to GS row */
  static GtkTreeIter iter_gs;

  /* Integer type data */
  static gint iv[2];

  /* Spin button names, int data */
  gchar *ispin[2] =
  {
    "scale_from_spinbutton",
    "scale_to_spinbutton"
  };

  int idi;

  /* Scale factor */
  static gdouble scale = 1.0;

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, scale_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &scale_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    Zero_Store(geom_store, &iter_gs, GEOM_NUM_COLS, GEOM_COL_I1, GEOM_COL_F7);

    /* Enter tag from-to data; a refused card keeps the editor open, its
     * edits unapplied */
    if( !Set_Geometry_Int_Data( geom_store, &iter_gs, "GS", iv ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    /* Enter scale factor */
    gtk_list_store_set(
        geom_store, &iter_gs, GEOM_COL_F1, scale, -1 );

    /* Write shadow expression columns */
    expr_edit_write_exprs(geom_store, &iter_gs,
        GEOM_COL_EI1, geom_edit_iexprs, 2);
    expr_edit_write_exprs(geom_store, &iter_gs,
        GEOM_COL_EF1, geom_edit_fexprs, 7);

    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New scale row to create */
      card_editor_title_clear( scale_editor );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_gs );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      save_data = FALSE;
      break;

    case EDITOR_EDIT:  /* Edit a scale row (GS) selected in treeview */
      /* Get selected row */
      card_row_open(
          scale_editor, geom_treeview, geom_store, &iter_gs, name );

      /* Get tag from-to data from tree view */
      Get_Geometry_Int_Data( geom_store, &iter_gs, iv );

      /* Get scale data from tree view */
      if( gtk_list_store_iter_is_valid(geom_store, &iter_gs) )
      {
        gtk_tree_model_get( GTK_TREE_MODEL(geom_store),
            &iter_gs, GEOM_COL_F1, &scale, -1);
      }
      else
        BUG( "GS card list iterator names no row\n" );

      /* Read shadow expression columns */
      expr_edit_read_exprs(geom_store, &iter_gs,
          GEOM_COL_EI1, geom_edit_iexprs, 2);
      expr_edit_read_exprs(geom_store, &iter_gs,
          GEOM_COL_EF1, geom_edit_fexprs, 7);

      /* Enter tag from-to data to scale editor; show expressions */
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(scale_editor_builder, ispin[idi]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], geom_edit_iexprs[idi]);
      }

      /* Set scale factor to scale editor; show expression */
      spin = GTK_SPIN_BUTTON( Builder_Get_Object(
            scale_editor_builder, "scale_factor_spinbutton") );
      expr_edit_write_field(spin, scale, geom_edit_fexprs[0]);
      break;

    case EDITOR_CANCEL: /* Cancel scale editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_gs );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some data changed in editor window */
      /* Read int data from the scale editor; capture expression text */
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
      {
        gdouble val = 0.0;

        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(scale_editor_builder, ispin[idi]) );
        expr_edit_save_field(spin, &val, geom_edit_iexprs[idi], EXPR_FIELD_LEN);
        iv[idi] = (gint)val;
      }

      /* Read scale from the scale editor; capture expression text */
      spin = GTK_SPIN_BUTTON( Builder_Get_Object(
            scale_editor_builder, "scale_factor_spinbutton") );
      expr_edit_save_field(spin, &scale, geom_edit_fexprs[0], EXPR_FIELD_LEN);

      save_data = TRUE;

  } /* switch( action ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &scale_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Scale_Editor() */

/*------------------------------------------------------------------------*/

/* Cylinder_Editor()
 *
 * Handles all actions of the cylinder editor window
 */
  gboolean
Cylinder_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to GR row */
  static GtkTreeIter iter_gr;

  int idi;

  /* Integer data (I1 & I2) */
  static gint iv[2];

  /* Cylinder data spinbuttons */
  static gchar *ispin[2] =
  {
    "cylinder_taginc_spinbutton",
    "cylinder_total_spinbutton"
  };

  /* Card (row) name, strings for conversions */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, cylinder_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &cylinder_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Geometry_Int_Data( geom_store, &iter_gr, "GR", iv ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }

    /* Write shadow expression columns */
    expr_edit_write_exprs(geom_store, &iter_gr,
        GEOM_COL_EI1, geom_edit_iexprs, 2);

    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New cylinder row to create */
      card_editor_title_clear( cylinder_editor );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_gr );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      save_data = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a cylinder row (GR) selected in treeview */
      /* Get selected row */
      card_row_open(
          cylinder_editor, geom_treeview, geom_store, &iter_gr, name);

      /* Get integer data from cylinder editor */
      Get_Geometry_Int_Data( geom_store, &iter_gr, iv );

      /* Read shadow expression columns */
      expr_edit_read_exprs(geom_store, &iter_gr,
          GEOM_COL_EI1, geom_edit_iexprs, 2);

      /* Write int data to the cylinder editor; show expressions */
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(cylinder_editor_builder, ispin[idi]));
        expr_edit_write_field(spin, (gdouble)iv[idi], geom_edit_iexprs[idi]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel cylinder editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_gr );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Read int data from the cylinder editor; capture expression text */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I2; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(cylinder_editor_builder, ispin[idi]));
    expr_edit_save_field(spin, &val, geom_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &cylinder_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Cylinder_Editor() */

/*------------------------------------------------------------------------*/

/* Transform_Editor()
 *
 * Handles all actions of the transform editor window
 */
  gboolean
Transform_Editor( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to GM row */
  static GtkTreeIter iter_gm;

  int idx, idi, idf;

  /* Integer data (I1 to I3) */
  static gint iv[3];

  /* Float data (F1 to F7) */
  static gdouble fv[7];

  /* Transform int data spinbuttons */
  static gchar *ispin[3] =
  {
    "transform_taginc_spinbutton",
    "transform_new_spinbutton",
    "transform_start_spinbutton"
  };

  /* Transform float data spinbuttons */
  static gchar *fspin[6] =
  {
    "transform_rx_spinbutton",
    "transform_ry_spinbutton",
    "transform_rz_spinbutton",
    "transform_mx_spinbutton",
    "transform_my_spinbutton",
    "transform_mz_spinbutton"
  };

  /* Card (row) name, strings for conversions */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, transform_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &transform_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Geometry_Data( geom_store, &iter_gm, "GM", iv, fv,
        geom_edit_iexprs, geom_edit_fexprs ) )
    {
      save_data = TRUE;
      busy = FALSE;
      return( FALSE );
    }
    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New transform row to create */
      card_editor_title_clear( transform_editor );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_gm );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( geom_adjustment,
          gtk_adjustment_get_upper(geom_adjustment) -
          gtk_adjustment_get_page_size(geom_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit transform row (GM) selected in treeview */
      /* Get selected row */
      card_row_open(transform_editor, geom_treeview, geom_store, &iter_gm,
                    name);

      /* Get integer data from transform editor */
      Get_Geometry_Data( geom_store, &iter_gm, iv, fv,
          geom_edit_iexprs, geom_edit_fexprs );

      /* Write int data to the transform editor; show expressions when present.
       * I1-I2 have shadow cols; I3 is stored in F7, no shadow col. */
      iv[SPIN_COL_I3] = (gint)fv[SPIN_COL_F7];
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I3; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(transform_editor_builder, ispin[idi]));

        if( idi < SPIN_COL_I3 )
          expr_edit_write_field(spin, (gdouble)iv[idi], geom_edit_iexprs[idi]);
        else
          expr_edit_write_field(spin, (gdouble)iv[idi], "");
      }
      /* Write float data to the transform editor; F1-F6 have shadow cols */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(transform_editor_builder, fspin[idf]));
        expr_edit_write_field(spin, fv[idf], geom_edit_fexprs[idf]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel transform editor */
      /* Remove cards */
      Remove_Row( geom_store, &iter_gm );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Read int data from the transform editor; capture expression text.
   * I1-I2 have shadow columns; I3 is stored in F7, no shadow column. */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I3; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(transform_editor_builder, ispin[idi]));

    if( idi < SPIN_COL_I3 )
      expr_edit_save_field(spin, &val, geom_edit_iexprs[idi], EXPR_FIELD_LEN);
    else
      val = gtk_spin_button_get_value( spin );
    iv[idi] = (gint)val;
  }

  /* Read float data from the transform editor; capture expression text */
  for( idx = 0; idx < 6; idx++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(transform_editor_builder, fspin[idx]));
    expr_edit_save_field(spin, &fv[idx], geom_edit_fexprs[idx], EXPR_FIELD_LEN);
  }

  fv[SPIN_COL_F7] = (gdouble)iv[SPIN_COL_I3];

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &transform_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Transform_Editor() */

/*------------------------------------------------------------------------*/

/* Gend_Editor()
 *
 * Edits the GE card
 */

  gboolean
Gend_Editor( int action )
{
  /* For reading/writing to GE row */
  static GtkTreeIter iter_ge;

  /* For checking radio buttons */
  GtkToggleButton *toggle;

  /* Ground type radio buttons */
#define GE_RDBTN 3
  static gchar *rdbutton[GE_RDBTN] =
  {
    "gend_noimg_radiobutton",
    "gend_nognd_radiobutton",
    "gend_img_radiobutton"
  };

  /* Card (row) name */
  gchar name[3];

  /* Ground flag the editor writes to the GE row */
  static int si;

  int idx;

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, gend_editor) ) return( FALSE );

  /* Quit if forced quit flag set (treeview row removed or rewritten) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &gend_editor );
    return( TRUE );
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    if( gtk_list_store_iter_is_valid(geom_store, &iter_ge) )
    {
      /* Set the ground flag, replacing an unreadable card's raw text */
      gtk_list_store_set( geom_store, &iter_ge,
          GEOM_COL_I1, si, GEOM_COL_RAW, "", -1 );
      nec2_editor_mark_dirty();
      save_data = FALSE;

      /* A ground plane leaves no use for a GN card stating free space */
      if( si != 0 )
        command_free_space_grounds_remove();
      else
      {
        /* A flag stating no ground plane leaves the GN cards as they are */
      }
    }
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_EDIT:  /* Edit geom end row (GE) */
      /* Open GE Editor */
      if( gend_editor == NULL )
      {
        gend_editor = create_gend_editor( &gend_editor_builder );
        gtk_widget_show( gend_editor );
      }

      /* Get selected row */
      card_row_open( gend_editor, geom_treeview, geom_store, &iter_ge, name );

      /* Get integer data from transform editor */
      if( gtk_list_store_iter_is_valid(geom_store, &iter_ge) )
      {
        gtk_tree_model_get( GTK_TREE_MODEL(geom_store),
            &iter_ge, GEOM_COL_I1, &si, -1 );

        /* Check the button of the ground conect() computes, which takes
         * every negative flag as -1 and every positive flag as 1 */
        builder_radio_activate( gend_editor_builder, rdbutton, GE_RDBTN,
            ((si > 0) - (si < 0)) + 1 );
      }
      else BUG( "GE card list iterator names no row\n" );

      /* Gray out ground-end radios when I1 carries an expression.
       * Gend_Editor does not use Get_Geometry_Data (which populates
       * the geom_edit_iexprs module statics), so read shadow columns
       * directly from the store into a local array. */
      {
        char ge_iexprs[1][EXPR_FIELD_LEN];

        ge_iexprs[0][0] = '\0';
        expr_edit_read_exprs(geom_store, &iter_ge,
            GEOM_COL_EI1, ge_iexprs, 1);

        expr_edit_protect_widgets(gend_editor_builder,
            (const char **)rdbutton, GE_RDBTN, ge_iexprs[0]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel transform editor */
      /* Remove card */
      Remove_Row( geom_store, &iter_ge );
      save_data = busy = FALSE;
      return( TRUE );

    case EDITOR_RDBUTTON: /* Radio button toggled in editor window */
      /* Test radio buttons */
      for( idx = 0; idx < GE_RDBTN; idx++ )
      {
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(gend_editor_builder, rdbutton[idx]) );
        if( gtk_toggle_button_get_active(toggle) )
          break;
      }
      si = idx - 1;
      save_data = TRUE;

  } /* switch( action ) */

  busy = FALSE;

  /* Close the editor on OK */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &gend_editor );
  else
  {
    /* Other actions leave the editor open */
  }

  return( TRUE );
} /* Gend_Editor() */

/*------------------------------------------------------------------------*/

/**
 * geometry_ground_flag_clear() - clear the GE card's ground flag, as a GN card
 * stating free space needs
 *
 * A ground flag held as an SY expression stays as typed, as the GE editor
 * keeps it, so the reload lists any disagreement with the GN card.  A GE
 * editor open on the card closes unapplied first, since it shows the flag the
 * card loses.
 */
  void
geometry_ground_flag_clear( void )
{
  GtkTreeIter iter_ge = { 0 };
  gchar ge_iexprs[1][EXPR_FIELD_LEN] = { "" };
  gint iv[2] = { 0, 0 };

  /* Read the ground flag of the GE card ending the geometry cards */
  if( gtk_tree_model_get_iter_first(GTK_TREE_MODEL(geom_store), &iter_ge) &&
      card_row_seek(geom_store, &iter_ge, "GE") )
  {
    gtk_tree_model_get( GTK_TREE_MODEL(geom_store), &iter_ge,
        GEOM_COL_I1, &iv[0], GEOM_COL_I2, &iv[1], -1 );
    expr_edit_read_exprs( geom_store, &iter_ge, GEOM_COL_EI1, ge_iexprs, 1 );
  }
  else
  {
    /* A geometry card list lacking its GE card holds no ground flag */
  }

  if( (iv[0] != 0) && !expr_edit_field_protected(ge_iexprs[0]) )
  {
    card_editor_quit( gend_editor, Gend_Editor );
    iv[0] = 0;
    Set_Geometry_Int_Data( geom_store, &iter_ge, "GE", iv );
  }
  else
  {
    /* No ground flag to clear, or one held as an expression */
  }

} /* geometry_ground_flag_clear() */

/*------------------------------------------------------------------------*/

/**
 * Sy_Card_Editor() - edit an SY card's definition text in a modal dialog
 * @view: the geometry or command card list holding the SY card, since an SY
 *        card can stand in either section
 * @action: EDITOR_EDIT edits @view's selected row; EDITOR_NEW inserts an SY
 *          row after @view's leading SY rows and edits it, removing it again
 *          when the dialog is cancelled
 */
  void
Sy_Card_Editor( GtkTreeView *view, int action )
{
  GtkTreeSelection *selection;
  GtkTreeIter iter, sibling;
  GtkListStore *store = NULL;
  gchar *raw = NULL;
  gint raw_col, name_col;
  gboolean new_row = FALSE;

  if( action != EDITOR_EDIT && action != EDITOR_NEW )
  {
    BUG( "Sy_Card_Editor(): the action is neither EDITOR_EDIT nor EDITOR_NEW\n" );
    return;
  }

  /* Resolve the store and columns of the card list holding the SY card */
  if( view == geom_treeview )
  {
    store    = geom_store;
    raw_col  = GEOM_COL_RAW;
    name_col = GEOM_COL_NAME;
  }
  else if( view == cmnd_treeview )
  {
    store    = cmnd_store;
    raw_col  = CMND_COL_RAW;
    name_col = CMND_COL_NAME;
  }
  else
  {
    BUG( "Sy_Card_Editor(): the card list holds no geometry or command cards\n" );
    return;
  }
  selection = gtk_tree_view_get_selection( view );

  /* An edit opens on the card list's selected row, which holds its SY card */
  if( (action == EDITOR_EDIT) &&
      !gtk_tree_selection_get_selected(selection, NULL, &iter) )
  {
    BUG( "Sy_Card_Editor(): the SY card's list selects no row\n" );
    return;
  }

  /* For EDITOR_NEW, insert a new SY row in the card list's store */
  if( action == EDITOR_NEW )
  {
    /* Insert after last consecutive SY row at top of section,
     * or prepend if no SY rows exist */
    {
      GtkTreeIter scan;
      gboolean have_sy = FALSE;

      if( gtk_tree_model_get_iter_first(
            GTK_TREE_MODEL(store), &scan) )
      {
        gchar *name = NULL;
        do
        {
          gtk_tree_model_get( GTK_TREE_MODEL(store),
              &scan, name_col, &name, -1 );
          if( name != NULL && strcmp(name, "SY") == 0 )
          {
            sibling = scan;
            have_sy = TRUE;
            g_free(name);
          }
          else
          {
            g_free(name);
            break;
          }
        }
        while( gtk_tree_model_iter_next(
              GTK_TREE_MODEL(store), &scan) );
      }

      if( have_sy )
        gtk_list_store_insert_after( store, &iter, &sibling );
      else
        gtk_list_store_prepend( store, &iter );
    }

    /* Zero all columns and set card name */
    Zero_Store( store, &iter,
        store == geom_store ? GEOM_NUM_COLS : CMND_NUM_COLS,
        0, -1 );
    gtk_list_store_set( store, &iter, name_col, "SY", -1 );
    gtk_tree_selection_select_iter( selection, &iter );
    new_row = TRUE;
  }
  else
  {
    /* EDITOR_EDIT edits the selected row the precondition above read */
  }

  /* Read current SY definition text */
  gtk_tree_model_get(GTK_TREE_MODEL(store), &iter, raw_col, &raw, -1);

  /* Build a dialog with a text entry for the SY definition */
  GtkWidget *dialog = gtk_dialog_new_with_buttons(
      _("SY Card Editor"),
      GTK_WINDOW(gtk_widget_get_toplevel(GTK_WIDGET(view))),
      GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
      _("_Cancel"), GTK_RESPONSE_CANCEL,
      _("_Apply"), GTK_RESPONSE_ACCEPT,
      NULL);

  /* Name the SY card the dialog edits in its title */
  card_editor_title_set( dialog, store, &iter );

  GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
  GtkWidget *label = gtk_label_new(
      _("SY definition (e.g. FREQ=146, LAMBDA=300/FREQ):"));
  gtk_box_pack_start(GTK_BOX(content), label, FALSE, FALSE, 4);

  GtkWidget *entry = gtk_entry_new();
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 60);

  /* Enter key in entry commits the dialog */
  gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
  gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
  if( raw != NULL && raw[0] != '\0' )
    gtk_entry_set_text(GTK_ENTRY(entry), raw);
  gtk_box_pack_start(GTK_BOX(content), entry, FALSE, FALSE, 4);
  gtk_widget_show_all(content);

  g_free(raw);

  /* Run the dialog */
  gint response = gtk_dialog_run(GTK_DIALOG(dialog));

  if( response == GTK_RESPONSE_ACCEPT )
  {
    const gchar *text = gtk_entry_get_text(GTK_ENTRY(entry));

    gtk_list_store_set(store, &iter, raw_col, text, -1);
    nec2_editor_mark_dirty();
  }
  else if( new_row )
  {
    /* Cancel on a newly inserted row: remove it */
    gtk_list_store_remove(store, &iter);
  }

  gtk_widget_destroy(dialog);

} /* Sy_Card_Editor() */

/*------------------------------------------------------------------------*/

/* Check_Card_Name()
 *
 * Checks previous or next card's name, returns TRUE on match
 */

  gboolean
Check_Card_Name(
    GtkListStore *store,
    GtkTreeIter *iter,
    gboolean next,
    const gchar *name )
{
  gboolean retv;
  char *str;

  retv = FALSE;
  if( gtk_list_store_iter_is_valid(store, iter) )
  {
    if( next )
    {
      if( gtk_tree_model_iter_next(GTK_TREE_MODEL(store), iter) )
      {
        gtk_tree_model_get( GTK_TREE_MODEL(store),
            iter, GEOM_COL_NAME, &str, -1);
        if( strcmp(name, str) == 0 ) retv = TRUE;
        g_free(str);
      }
    }
    else
    {
      if( gtk_tree_model_iter_previous(GTK_TREE_MODEL(store), iter) )
      {
        gtk_tree_model_get( GTK_TREE_MODEL(store), iter,
            GEOM_COL_NAME, &str, -1);
        if( strcmp(name, str) == 0 ) retv = TRUE;
        g_free(str);
      }
    }
  }

  return( retv );

} /* Check_Card_Name() */

/*------------------------------------------------------------------------*/

/**
 * card_row_seek() - move a card list iterator to the first row, at or after
 * the one it names, holding a card
 * @store: the card list
 * @iter: a row of @store; left on the row found
 * @name: the card's mnemonic
 *
 * The geometry and command card lists hold a card's mnemonic in the same
 * column, as Check_Card_Name() reads it.
 *
 * Return: TRUE when a row at or after @iter holds the card @name
 */
  gboolean
card_row_seek( GtkListStore *store, GtkTreeIter *iter, const gchar *name )
{
  gboolean found = FALSE, more = TRUE;
  gchar *str;

  while( more && !found )
  {
    gtk_tree_model_get( GTK_TREE_MODEL(store), iter, GEOM_COL_NAME, &str, -1 );
    found = (g_strcmp0( str, name ) == 0);
    g_free( str );
    if( !found )
      more = gtk_tree_model_iter_next( GTK_TREE_MODEL(store), iter );
    else
    {
      /* The iterator stays on the row holding the card */
    }
  }

  return( found );

} /* card_row_seek() */

/*------------------------------------------------------------------------*/

/* Give_Up()
 *
 * Signals function to abort if busy or no NEC2 editor window
 */

  gboolean
Give_Up( gboolean *busy, GtkWidget *widget )
{
  /* Block callbacks. (Should be a better way to do this) */
  if( *busy ) return( TRUE );
  *busy = TRUE;

  /* Abort if NEC2 editor window is closed, which on_nec2_editor_destroy()
   * rules out by closing every card editor before it clears the window */
  if( nec2_edit_window == NULL )
  {
    BUG( "Give_Up(): a card editor ran while the NEC2 editor window is closed\n" );
    Gtk_Widget_Destroy( &widget );
    *busy = FALSE;
    return( TRUE );
  }

  return( FALSE );

} /* Give_Up() */

/*------------------------------------------------------------------------*/

/**
 * card_row_discard() - remove a card list row, leaving its iterator naming
 * no row
 * @store: the card list holding the row
 * @iter: the row to remove; names a row of @store
 *
 * The deck's unsaved mark stays as it was, as the blank row a refused card
 * write inserted needs, since the deck never held its card.
 */
  void
card_row_discard( GtkListStore *store, GtkTreeIter *iter )
{
  gtk_list_store_remove( store, iter );

  /* The store points iter at the next row, a row the card does not own */
  card_row_forget( iter );

} /* card_row_discard() */

/*------------------------------------------------------------------------*/

/* Remove_Row()
 *
 * Removes a card's row from a card list, leaving its iterator naming no row,
 * and marks the deck unsaved once the card lost its row
 */

  void
Remove_Row( GtkListStore *store, GtkTreeIter *iter )
{
  if( gtk_list_store_iter_is_valid(store, iter) )
  {
    card_row_discard( store, iter );
    nec2_editor_mark_dirty();
  }
  else
  {
    /* A card holding no row has none to remove, and its iterator names none */
    card_row_forget( iter );
  }

} /* Remove_Row() */

/*------------------------------------------------------------------------*/

/**
 * card_row_forget() - leave a card's iterator naming no card list row
 * @iter: the card's iterator
 */

  void
card_row_forget( GtkTreeIter *iter )
{
  *iter = (GtkTreeIter){ 0 };

} /* card_row_forget() */

/*------------------------------------------------------------------------*/

/**
 * card_row_select() - select a card's row in its card list
 * @view: the card list
 * @iter: the card's row
 *
 * A row a card editor inserts next lands after the selected row.
 */

  void
card_row_select( GtkTreeView *view, GtkTreeIter *iter )
{
  gtk_tree_selection_select_iter( gtk_tree_view_get_selection(view), iter );

} /* card_row_select() */

/*------------------------------------------------------------------------*/

/**
 * card_rows_admit() - admit every card one Apply writes, or none
 * @editor: the card editor writing the cards, NULL for a card no card editor
 *   opens on, eg GE
 * @list: the card list holding the cards
 * @cards: the cards in deck order, ended by a NULL row
 *
 * A card holding no row gains a blank one, the first card's after the
 * selected row and each later card's after the card ahead of it.  Every card
 * is checked, a refused one ahead of it included, so the editor's fields show
 * what the checks found in each.  A refusal removes the rows inserted here.
 *
 * Return: TRUE when every row may take its card's fields
 */
  gboolean
card_rows_admit( const card_editor_t *editor, const card_list_t *list,
    card_write_t *cards )
{
  card_write_t *card;
  gboolean admitted = TRUE;

  for( card = cards; card->iter != NULL; card++ )
  {
    /* Select the card ahead, whose row the next inserted one follows */
    if( (card > cards) &&
        gtk_list_store_iter_is_valid(list->store, card[-1].iter) )
      card_row_select( list->view, card[-1].iter );
    else
    {
      /* The first card's row follows the selected row */
    }
    card->inserted = list->row_insert_missing( card->iter, card->name );

    /* Check the card the editor writes before it reaches the row */
    if( gtk_list_store_iter_is_valid(list->store, card->iter) )
      admitted = deck_problem_ui_check_row( editor, GTK_TREE_MODEL(list->store),
          card->iter, card->name, card->fields ) && admitted;
    else
    {
      BUG( "%s card row missing after its insertion\n", card->name );
      admitted = FALSE;
    }
  }

  /* Refused cards leave no row of their own behind */
  for( card = cards; !admitted && (card->iter != NULL); card++ )
  {
    if( card->inserted )
      card_row_discard( list->store, card->iter );
    else
    {
      /* A card that held its row keeps it as it was */
    }
  }

  return( admitted );

} /* card_rows_admit() */

/*------------------------------------------------------------------------*/
