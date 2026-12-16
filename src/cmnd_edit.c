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

#include "cmnd_edit.h"
#include "shared.h"
#include "expr_edit.h"
#include "sy_expr.h"
#include "input.h"
#include "deck/deck_problem_ui.h"

static gboolean command_row_insert_missing( GtkTreeIter *iter, const gchar *name );

/*------------------------------------------------------------------------*/

/* Insert_EN_Card()
 *
 * Inserts a default EN card if missing
 */

  static void
Insert_EN_Card( GtkListStore *store, GtkTreeIter *iter )
{
  /* Insert default EN card if list is clear */
  if( !gtk_tree_model_iter_n_children(GTK_TREE_MODEL(store), NULL) )
  {
    gtk_list_store_append( store, iter );
    gtk_list_store_set( store, iter, CMND_COL_NAME, "EN", -1 );
    Zero_Store(store, iter, CMND_NUM_COLS, CMND_COL_I1, -1);
  }

} /* Insert_EN_Card() */

/*------------------------------------------------------------------------*/

/* Shadow expression text populated by the most recent Get_Command_Data() call.
 * "" when the corresponding field is plain numeric. */
static char cmnd_edit_iexprs[4][EXPR_FIELD_LEN];
static char cmnd_edit_fexprs[6][EXPR_FIELD_LEN];

/* Separate expression text for the GD card row.
 * The GN and GD rows are separate treeview rows with independent shadow
 * columns; cmnd_edit_fexprs holds GN's expressions only. */
static char gd_fexprs[4][EXPR_FIELD_LEN];

/* GD integer fields are always zero per NEC2 spec;
 * used to clear leaked GN expressions from GD shadow columns. */
static char gd_iexprs[4][EXPR_FIELD_LEN];

/* Get_Command_Data()
 *
 * Gets command data from a treeview row.  Also reads shadow expression
 * columns into cmnd_edit_iexprs/cmnd_edit_fexprs so that card editors
 * can display expressions in
 * spinbuttons via expr_edit_write_field().
 */

  static void
Get_Command_Data(
    GtkListStore *store,
    GtkTreeIter *iter,
    int *iv, double *fv )
{
  gint idc;
  gchar *expr = NULL;

  /* Get data from tree view (I1-I4, F1-F6)*/
  if( gtk_list_store_iter_is_valid(store, iter) )
  {
    for( idc = CMND_COL_I1; idc <= CMND_COL_I4; idc++ )
    {
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter, idc,
                         &iv[idc - CMND_COL_I1], -1);

      /* Read shadow expression column */
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter,
          CMND_EXPR_COL(idc), &expr, -1);
      g_strlcpy(cmnd_edit_iexprs[idc - CMND_COL_I1],
          expr != NULL ? expr : "", EXPR_FIELD_LEN);
      g_free(expr);
      expr = NULL;
    }
    for( idc = CMND_COL_F1; idc <= CMND_COL_F6; idc++ )
    {
      gtk_tree_model_get(
          GTK_TREE_MODEL(store), iter, idc, &fv[idc-CMND_COL_F1], -1);

      /* Read shadow expression column */
      gtk_tree_model_get(GTK_TREE_MODEL(store), iter,
          CMND_EXPR_COL(idc), &expr, -1);
      g_strlcpy(cmnd_edit_fexprs[idc - CMND_COL_F1],
          expr != NULL ? expr : "", EXPR_FIELD_LEN);
      g_free(expr);
      expr = NULL;
    }
  }
  else BUG( "command card list iterator names no row\n" );

} /* Get_Command_Data() */

/*------------------------------------------------------------------------*/

/**
 * command_row_admit() - give a card holding no row its blank row, and check
 * the fields a card editor writes to it
 * @editor: the card editor writing the card
 * @store: the command card list
 * @iter: the card's row, which a card holding none gains
 * @name: the card's mnemonic
 * @fields: the fields the editor writes
 *
 * The editor's fields show what the checks found, and a refused card's
 * inserted row is removed again.
 *
 * Return: TRUE when the row may take the fields
 */
  static gboolean
command_row_admit( const card_editor_t *editor, GtkListStore *store,
    GtkTreeIter *iter, const gchar *name, deck_card_fields_t fields )
{
  gboolean inserted, admitted = FALSE;

  /* Give a card holding no row its blank row before the checks read it */
  inserted = command_row_insert_missing( iter, name );

  /* Check the card the editor writes before it reaches the row */
  if( gtk_list_store_iter_is_valid(store, iter) )
    admitted = deck_problem_ui_check_row( editor, GTK_TREE_MODEL(store), iter,
        fields );
  else BUG( "command card row missing after its insertion\n" );

  if( !admitted && inserted )
  {
    /* A refused card leaves no row of its own behind */
    card_row_discard( store, iter );
  }
  else
  {
    /* An admitted card keeps its row; an invalid row, or a card holding an
     * error, keeps the row as it was */
  }

  return( admitted );
}

/*------------------------------------------------------------------------*/

/**
 * command_card_fields() - gather the fields a command card editor writes
 * @iv: the card's integer fields I1 to I4
 * @fv: the card's float fields F1 to F6
 *
 * Return: the fields, as the card's checks read them
 */
  static deck_card_fields_t
command_card_fields( const int *iv, const double *fv )
{
  deck_card_fields_t fields =
  {
    .iv = { iv[0], iv[1], iv[2], iv[3] },
    .fv = { fv[0], fv[1], fv[2], fv[3], fv[4], fv[5] }
  };

  return( fields );
}

/*------------------------------------------------------------------------*/

/**
 * command_row_write() - write the fields a card's checks admitted to its
 * command row
 * @store: the command card list
 * @iter: the card's row
 * @iv: the card's integer fields I1 to I4
 * @fv: the card's float fields F1 to F6
 *
 * Preserves existing shadow expression columns so that expressions loaded
 * from file are not discarded when the card editor writes back unchanged
 * fields.
 */
  static void
command_row_write( GtkListStore *store, GtkTreeIter *iter, const int *iv,
    const double *fv )
{
  gint idc;

  /* Format and set editor data to treeview (I1-I4 & F1-F6) */
  for( idc = CMND_COL_I1; idc <= CMND_COL_I4; idc++ )
  {
    gtk_list_store_set( store, iter, idc, iv[idc - CMND_COL_I1], -1 );
  }

  for( idc = CMND_COL_F1; idc <= CMND_COL_F6; idc++ )
  {
    gtk_list_store_set( store, iter, idc, fv[idc - CMND_COL_F1], -1 );
  }

  /* Re-write shadow expression columns from last Get_Command_Data() read.
   * Card editors that use expr_edit_save_field() will have updated
   * cmnd_edit_iexprs/cmnd_edit_fexprs before writing their rows. */
  expr_edit_write_exprs(store, iter,
      CMND_COL_EI1, cmnd_edit_iexprs, 4);
  expr_edit_write_exprs(store, iter,
      CMND_COL_EF1, cmnd_edit_fexprs, 6);

  /* The fields now hold the card, replacing an unreadable card's raw text */
  gtk_list_store_set( store, iter, CMND_COL_RAW, "", -1 );

  nec2_editor_mark_dirty();

} /* command_row_write() */

/*------------------------------------------------------------------------*/

/* Set_Command_Data()
 *
 * Sets data into a command row once the card's checks find no error in
 * it; the card editor's fields show what the checks found.  A card
 * holding no row gains a blank row named name first, which a refused
 * write removes again.  Returns TRUE when the row took the data.
 */

  static gboolean
Set_Command_Data(
    GtkListStore *store,
    GtkTreeIter *iter,
    const gchar *name,
    int *iv, double *fv )
{
  gboolean written;

  /* Check the card its own card editor writes before it reaches the row */
  written = command_row_admit( card_editor_of(name), store, iter, name,
      command_card_fields(iv, fv) );
  if( written )
    command_row_write( store, iter, iv, fv );
  else
  {
    /* A refused card left its row as it was, and no row of its own */
  }

  return( written );

} /* Set_Command_Data() */

/*------------------------------------------------------------------------*/

/* Insert_Blank_Command_Row()
 *
 * Inserts a blank row in a tree view with only its name (GW ... )
 */

  static void
Insert_Blank_Command_Row(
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
  retv = gtk_tree_selection_get_selected( selection, NULL, iter );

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
    gtk_tree_model_get(
        GTK_TREE_MODEL(store), iter, CMND_COL_NAME, &str, -1 );
    if( strcmp(str, "EN") == 0 )
      gtk_list_store_insert_before( store, iter, iter );
    else
      gtk_list_store_insert_after( store, iter, iter );
    g_free(str);
  }

  gtk_list_store_set( store, iter, CMND_COL_NAME, name, -1 );
  Zero_Store(store, iter, CMND_NUM_COLS, CMND_COL_I1, -1);
  gtk_tree_selection_select_iter( selection, iter );

} /* Insert_Blank_Command_Row() */

/*------------------------------------------------------------------------*/

/**
 * command_row_insert_missing() - give a card holding no row its blank row
 * @iter: the card's iterator, set to the inserted row
 * @name: the card's mnemonic
 *
 * Inserts a blank command card list row named @name after the selected
 * row, first inserting the default EN card into an empty list.
 *
 * Return: TRUE when it inserted the card's row.
 */

  static gboolean
command_row_insert_missing( GtkTreeIter *iter, const gchar *name )
{
  GtkTreeIter closing;
  gboolean inserted = FALSE;

  if( !gtk_list_store_iter_is_valid(cmnd_store, iter) )
  {
    Insert_EN_Card( cmnd_store, &closing );
    Insert_Blank_Command_Row( cmnd_treeview, cmnd_store, iter, name );
    inserted = gtk_list_store_iter_is_valid( cmnd_store, iter );
  }
  else
  {
    /* A card holding its row keeps it */
  }

  return( inserted );

} /* command_row_insert_missing() */

/*------------------------------------------------------------------------*/

/* Set_Labels()
 *
 * Sets labels in an editor window
 */

  static void
Set_Labels(
    GtkBuilder *builder,
    gchar **labels,
    gchar **text,
    gint num )
{
  int idx;
  GtkLabel *label;

  for( idx = 0; idx < num; idx++ )
  {
    label = GTK_LABEL( Builder_Get_Object(builder, labels[idx]) );
    gtk_label_set_text( label, text[idx] );
  }

} /* Set_Labels() */

/*------------------------------------------------------------------------*/

/* Excitation_Command()
 *
 * Edits the Excitation command (EX card) parameters
 */

  void
Excitation_Command( int action )
{
  /* For looking up spinbuttons/toggles */
  GtkSpinButton   *spin;
  GtkToggleButton *toggle;

  /* Spinbutton labels */
#define EX_LABELS 8
  static gchar *labels[EX_LABELS] =
  {
    "excitation_i2_label",
    "excitation_i3_label",
    "excitation_f1_label",
    "excitation_f2_label",
    "excitation_f3_label",
    "excitation_f4_label",
    "excitation_f5_label",
    "excitation_f6_label"
  };

  /* For reading/writing to EX row */
  static GtkTreeIter iter_ex;

  int idx, idi, idf;

  /* Integer data (I1-I4) */
  static gint iv[4] = { 0, 0, 0, 0 };

  /* Float data (F1-F6) */
  static gdouble fv[6] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };

  /* Command radio buttons */
#define EX_TYPRDBTN 6

  /* Excitation type */
  static gchar *typrdbtn[EX_TYPRDBTN] =
  {
    "excitation_i10_radiobutton",
    "excitation_i11_radiobutton",
    "excitation_i12_radiobutton",
    "excitation_i13_radiobutton",
    "excitation_i14_radiobutton",
    "excitation_i15_radiobutton"
  };

  /* Command data spinbuttons */
  static gchar *ispin[2] =
  {
    "excitation_i2_spinbutton",
    "excitation_i3_spinbutton"
  };

  static gchar *fspin[6] =
  {
    "excitation_f1_spinbutton",
    "excitation_f2_spinbutton",
    "excitation_f3_spinbutton",
    "excitation_f4_spinbutton",
    "excitation_f5_spinbutton",
    "excitation_f6_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    label      = TRUE,  /* Enable setting of spinbutton labels */
    save_data  = FALSE, /* Enable saving of editor data */
    busy       = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, excitation_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &excitation_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_ex, "EX", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New excitation row to create */
      card_editor_title_clear( excitation_command );
      deck_problem_ui_marks_clear( "EX" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_ex );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      break;

    case EDITOR_EDIT: /* Edit a command row (EX card) */
      /* Get selected row */
      card_row_open(
          excitation_command, cmnd_treeview, cmnd_store, &iter_ex, name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_ex, iv, fv );

      /* Write int data to the command editor; show expression text when present */
      for( idi = SPIN_COL_I2; idi <= SPIN_COL_I3; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(excitation_editor_builder, ispin[idi - SPIN_COL_I2]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], cmnd_edit_iexprs[idi]);
      }

      /* Write float data to the command editor; show expression text when present */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(excitation_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }

      /* Set radio buttons */
      card_radio_activate( excitation_editor_builder, typrdbtn,
          EX_TYPRDBTN, 0, "EX I1", iv[SPIN_COL_I1] );

      /* Set check buttons */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            excitation_editor_builder, "excitation_i419_checkbutton") );
      if( iv[SPIN_COL_I4] & 0x0a )
        gtk_toggle_button_set_active( toggle, TRUE );
      else
        gtk_toggle_button_set_active( toggle, FALSE );

      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            excitation_editor_builder, "excitation_i420_checkbutton") );
      if( iv[SPIN_COL_I4] & 0x01 )
        gtk_toggle_button_set_active( toggle, TRUE );
      else
        gtk_toggle_button_set_active( toggle, FALSE );

      /* Gray out excitation type radios when I1 carries an expression */
      expr_edit_protect_widgets(excitation_editor_builder,
          (const char **)typrdbtn, EX_TYPRDBTN,
          cmnd_edit_iexprs[SPIN_COL_I1]);

      /* Gray out print control checkbuttons when I4 carries an expression */
      {
        const char *ex_checks[] = {
          "excitation_i419_checkbutton",
          "excitation_i420_checkbutton"
        };
        expr_edit_protect_widgets(excitation_editor_builder,
            ex_checks, 2, cmnd_edit_iexprs[SPIN_COL_I4]);
      }

      label = TRUE;
      break;

    case EDITOR_CANCEL: /* Cancel excitation editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_ex );
      save_data = busy = FALSE;
      return;

    case COMMAND_RDBUTTON: /* Radio button toggled in editor window */
      /* Find active excitation type radio button */
      for( idx = 0; idx < EX_TYPRDBTN; idx++ )
      {
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(excitation_editor_builder, typrdbtn[idx]) );
        if( gtk_toggle_button_get_active(toggle) )
          break;
      }
      iv[SPIN_COL_I1] = idx;

      label = save_data = TRUE;
      break;

    case COMMAND_CKBUTTON: /* Check button toggled in editor window */
      /* Find active print control check button
       * (matrix asymmetry and segment impedance) */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            excitation_editor_builder, "excitation_i419_checkbutton") );
      if( gtk_toggle_button_get_active(toggle) )
        iv[SPIN_COL_I4] = 10;
      else
        iv[SPIN_COL_I4] = 0;

      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            excitation_editor_builder, "excitation_i420_checkbutton") );
      if( gtk_toggle_button_get_active(toggle) )
        iv[SPIN_COL_I4] += 1;

      save_data = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Read int data from the command editor; capture expression text */
  for( idi = SPIN_COL_I2; idi <= SPIN_COL_I3; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(excitation_editor_builder, ispin[idi - SPIN_COL_I2]) );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(excitation_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  /* Set spin button labels */
  if( label )
  {
    switch( iv[SPIN_COL_I1] ) /* Excitation type */
    {
      case 0: case 5: /* Voltage source */
        {
          gchar *text[EX_LABELS] =
          {
            _("Tag Number"),
            _("Segment Number"),
            _("Voltage Real Part"),
            _("Voltage Imaginary Part"),
            _("Normalization Factor"),
            _("  ** NOT USED **"),
            _("  ** NOT USED **"),
            _("  ** NOT USED **"),
          };

          /* Clear unused spin buttons */
          for( idf = SPIN_COL_F4; idf <= SPIN_COL_F6; idf++ )
          {
            spin = GTK_SPIN_BUTTON(
                Builder_Get_Object(excitation_editor_builder, fspin[idf]) );
            expr_edit_write_field(spin, 0.0, "");
          }
          Set_Labels( excitation_editor_builder, labels, text, EX_LABELS );
        }
        break;

      case 1: case 2: case 3: /* Incident wave */
        {
          gchar *text[EX_LABELS] =
          {
            _("Num of Theta Angles"),
            _("Num of Phi Angles"),
            _("Theta Angle (deg)"),
            _("Phi Angle (deg)"),
            _("Eta Angle (deg)"),
            _("Theta Increment (deg)"),
            _("Phi Increment (deg)"),
            _("Minor/Major Axis")
          };

          Set_Labels( excitation_editor_builder, labels, text, EX_LABELS );
        }
        break;

      case 4: /* Current source */
        {
          gchar *text[EX_LABELS] =
          {
            _("  ** NOT USED **"),
            _("  ** NOT USED **"),
            _("X Position (m)"),
            _("Y Position (m)"),
            _("Z Position (m)"),
            _("alpha Angle (deg)"),
            _("beta Angle (deg)"),
            _("Current Moment (A.m)")
          };

          /* Clear unused spin buttons */
          for( idx = 0; idx < 2; idx++ )
          {
            spin = GTK_SPIN_BUTTON(
                Builder_Get_Object(excitation_editor_builder, ispin[idx]) );
            expr_edit_write_field(spin, 0.0, "");
          }
          Set_Labels( excitation_editor_builder, labels, text, EX_LABELS );
        }

        label = FALSE;
    } /* switch( iv[SPIN_COL_I1] ) */
  } /* if( label ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &excitation_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Excitation_Command() */

/*------------------------------------------------------------------------*/

/* Frequency_Command()
 *
 * Edits the Frequency command (FR card) parameters
 */

  void
Frequency_Command( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to FR row */
  static GtkTreeIter iter_fr;

  int idf;

  /* Integer data (I1-I4) */
  static gint iv[4] = { 0, 0, 0, 0 };

  /* Float data (F1-F6) */
  static gdouble
    fv[6] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };

  /* Command data spinbuttons */
  static gchar *fspin[3] =
  {
    "frequency_start_spinbutton",
    "frequency_step_spinbutton",
    "frequency_end_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data  = FALSE, /* Enable saving of editor data */
    fstep      = FALSE, /* Set frequency step to editor */
    busy       = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, frequency_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &frequency_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_fr, "FR", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Read int data from the command editor; capture expression text */
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON( Builder_Get_Object(
          frequency_editor_builder, "frequency_num_spinbutton") );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[SPIN_COL_I2], EXPR_FIELD_LEN);
    iv[SPIN_COL_I2] = (gint)val;
  }

  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F3; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(frequency_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New frequency row to create */
      card_editor_title_clear( frequency_command );
      deck_problem_ui_marks_clear( "FR" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_fr );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      break;

    case EDITOR_EDIT: /* Edit a command row (FR card) */
      /* Get selected row */
      card_row_open( frequency_command, cmnd_treeview, cmnd_store, &iter_fr,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_fr, iv, fv );

      /* Write int data to the command editor; show expression text when present */
      spin = GTK_SPIN_BUTTON( Builder_Get_Object(
            frequency_editor_builder, "frequency_num_spinbutton") );
      expr_edit_write_field(spin, (gdouble)iv[SPIN_COL_I2],
          cmnd_edit_iexprs[SPIN_COL_I2]);

      /* Write float data to the command editor; F1-F2 have shadow columns;
       * F3 (max freq) is derived and uses plain display. */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F2; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(frequency_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }

      /* Calculate and set end freq to editor */
      if( iv[SPIN_COL_I2] > 1 )
      {
        if( iv[SPIN_COL_I1] == 0 ) /* Additive stepping */
          fv[SPIN_COL_F3] = fv[SPIN_COL_F1] +
            fv[SPIN_COL_F2]*(gdouble)(iv[SPIN_COL_I2]-1);
        else /* Multiplicative stepping */
          fv[SPIN_COL_F3] = fv[SPIN_COL_F1]*pow( fv[SPIN_COL_F2],
              (gdouble)(iv[SPIN_COL_I2]-1) );

        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(frequency_editor_builder, fspin[SPIN_COL_F3]) );
        expr_edit_write_field(spin, fv[SPIN_COL_F3], "");
      } /* if( iv[SPIN_COL_I2] > 1 ) */

      /* Set stepping type radio button */
      if( iv[SPIN_COL_I1] == 0 )
        gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON(Builder_Get_Object(
                frequency_editor_builder, "frequency_add_radiobutton")),
            TRUE );
      else
        gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON(Builder_Get_Object(
                frequency_editor_builder, "frequency_mul_radiobutton")),
            TRUE );

      /* Gray out stepping type radios when I1 carries an expression */
      {
        const char *fr_radios[] = {
          "frequency_add_radiobutton",
          "frequency_mul_radiobutton"
        };
        expr_edit_protect_widgets(frequency_editor_builder,
            fr_radios, 2, cmnd_edit_iexprs[SPIN_COL_I1]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel frequency editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_fr );
      save_data = busy = FALSE;
      return;

    case COMMAND_RDBUTTON: /* Radio button toggled in editor window */
      /* Set frequency stepping type */
      if( gtk_toggle_button_get_active( GTK_TOGGLE_BUTTON(Builder_Get_Object(
                frequency_editor_builder, "frequency_add_radiobutton"))) )
        iv[SPIN_COL_I1] = 0;
      else
        iv[SPIN_COL_I1] = 1;
      save_data = TRUE;
      break;

    case FREQUENCY_EDITOR_FSTEP: /* Frequency step changed */
      fstep = FALSE;

      /* Recalculate I2 only when it has no SY expression */
      if( !expr_edit_field_protected(cmnd_edit_iexprs[SPIN_COL_I2]) )
      {
        if( iv[SPIN_COL_I1] == 0 ) /* Additive stepping */
          iv[SPIN_COL_I2] = (gint)((fv[SPIN_COL_F3] -
                fv[SPIN_COL_F1])/fv[SPIN_COL_F2]) + 1;
        else /* Multiplicative stepping */
          iv[SPIN_COL_I2] = (gint)(log(fv[SPIN_COL_F3] /
                fv[SPIN_COL_F1])/log(fv[SPIN_COL_F2])) + 1;

        spin = GTK_SPIN_BUTTON( Builder_Get_Object(
              frequency_editor_builder, "frequency_num_spinbutton") );
        expr_edit_write_field(spin, (gdouble)iv[SPIN_COL_I2], "");
      }
      save_data = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Calculate and set freq step to editor; skip when F2 has SY expression */
  if( fstep && (iv[SPIN_COL_I2] > 1) &&
      !expr_edit_field_protected(cmnd_edit_fexprs[SPIN_COL_F2]) )
  {
    if( iv[SPIN_COL_I1] == 0 ) /* Additive stepping */
      fv[SPIN_COL_F2] = (fv[SPIN_COL_F3]-fv[SPIN_COL_F1]) /
        (gdouble)(iv[SPIN_COL_I2]-1);
    else /* Multiplicative stepping */
      fv[SPIN_COL_F2] = pow(fv[SPIN_COL_F3]/fv[SPIN_COL_F1],
          1.0/(gdouble)(iv[SPIN_COL_I2]-1));

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(frequency_editor_builder, fspin[SPIN_COL_F2]) );
    expr_edit_write_field(spin, fv[SPIN_COL_F2], "");
  } /* if( fstep ) */
  else fstep = TRUE;

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &frequency_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Frequency_Command() */

/*------------------------------------------------------------------------*/

/**
 * ground_gd_row_remove() - remove the GD row a ground editor's GN card holds
 * @iter_gd: the ground editor's GD row, naming no row when the card holds none
 *
 * The GD editor can hold the same row, so it closes first.
 */
  static void
ground_gd_row_remove( GtkTreeIter *iter_gd )
{
  /* Return when the GN card holds no GD row */
  if( !gtk_list_store_iter_is_valid(cmnd_store, iter_gd) ) return;

  card_editor_quit( ground2_command, Ground2_Command );
  Remove_Row( cmnd_store, iter_gd );

} /* ground_gd_row_remove() */

/*------------------------------------------------------------------------*/

/* Ground_Command()
 *
 * Edits the Ground command (GN card) parameters
 */

  void
Ground_Command( int action )
{
  /* For looking up spinbuttons/togglebuttons */
  GtkSpinButton   *spin;
  GtkToggleButton *toggle;

  /* For showing/hiding frames */
  GtkFrame *frame;

  /* For reading/writing to GN/GD row */
  static GtkTreeIter iter_gn, iter_gd;

  int idx, idf;

  /* Integer data (I1-I4) */
  static gint iv[8] = { 1, 0, 0, 0, 0, 0, 0, 0 };

  /* Float data (F1-F6) */
  static gdouble fv[12];

  /* Command radio buttons */
#define GN_RDBTN 4
  static gchar *rdbutton[GN_RDBTN] =
  {
    "ground_null_radiobutton",
    "ground_refl_radiobutton",
    "ground_perf_radiobutton",
    "ground_smfld_radiobutton"
  };

  /* Command data spinbuttons */
  static gchar *fspin[8] =
  {
    "ground_diel1_spinbutton",
    "ground_res1_spinbutton",
    "ground_diel2_spinbutton",
    "ground_res2_spinbutton",
    "ground_dist2_spinbutton",
    "ground_below_spinbutton",
    "ground_scrnrd_spinbutton",
    "ground_diam_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    radl = FALSE, /* Radial ground screen present  */
         scmd = FALSE, /* Second medium present (cliff) */
         both = FALSE, /* Both above selected */
         save_data = FALSE, /* Enable saving of editor data  */
         show = TRUE,  /* Show/hide frames according to ground type */
         busy = FALSE; /* Block callbacks. Must be a better way to do this? */

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, ground_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &ground_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    const card_editor_t *editor = card_editor_of( "GN" );
    gboolean held_gn, admitted;

    /* Admit GN, then the GD card a ground holding radials and a second
     * medium writes after it, before writing either, so a refused card
     * leaves both unapplied */
    held_gn = gtk_list_store_iter_is_valid( cmnd_store, &iter_gn );
    admitted = command_row_admit( editor, cmnd_store, &iter_gn, "GN",
        command_card_fields(iv, fv) );
    if( admitted && both )
    {
      /* A GD row the ground lacks lands after its GN row */
      card_row_select( cmnd_treeview, &iter_gn );
      admitted = command_row_admit( editor, cmnd_store, &iter_gd, "GD",
          command_card_fields(&iv[CMND_NUM_ICOLS], &fv[CMND_NUM_FCOLS]) );

      /* A refused GD card leaves no row of a new ground's GN card behind */
      if( !admitted && !held_gn )
        card_row_discard( cmnd_store, &iter_gn );
      else
      {
        /* An admitted GD card, or a GN card holding its row, keeps it */
      }
    }
    else
    {
      /* A refused GN card leaves the ground's rows as they were, and a
       * ground lacking radials or a second medium admits no GD card */
    }

    /* A refused card keeps the editor open, its edits unapplied */
    if( !admitted )
    {
      save_data = busy = FALSE;
      return;
    }

    command_row_write( cmnd_store, &iter_gn, iv, fv );
    if( both )
    {
      command_row_write( cmnd_store, &iter_gd, &iv[CMND_NUM_ICOLS],
          &fv[CMND_NUM_FCOLS] );

      /* Overwrite GD shadow columns with GD-specific expressions;
       * command_row_write wrote GN's cmnd_edit_fexprs, which are wrong */
      expr_edit_write_exprs(cmnd_store, &iter_gd,
          CMND_COL_EF1, gd_fexprs, 4);

      /* GD integer fields are always zero per NEC2 spec;
       * clear leaked GN expressions from shadow columns */
      expr_edit_write_exprs(cmnd_store, &iter_gd,
          CMND_COL_EI1, gd_iexprs, 4);
    }
    else
    {
      /* A ground lacking radials or a second medium keeps no GD row */
      ground_gd_row_remove( &iter_gd );
    }

    /* A free-space ground leaves the GE card no ground plane to state */
    if( iv[SPIN_COL_I1] == -1 )
      geometry_ground_flag_clear();
    else
    {
      /* A ground under the antenna keeps the GE card's ground flag */
    }

    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New ground row to create */
      card_editor_title_clear( ground_command );
      deck_problem_ui_marks_clear( "GN" );

      /* Reset to perfect ground */
      radl = scmd = both = FALSE;
      show = TRUE;
      iv[SPIN_COL_I1] = 1;
      iv[SPIN_COL_I2] = 0;
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_perf_radiobutton") );
      gtk_toggle_button_set_active( toggle, TRUE );

      /* The new ground gains its rows once a write accepts them */
      card_row_forget( &iter_gn );
      card_row_forget( &iter_gd );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      save_data = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a command row (GN) selected in treeview */
      /* Reset flags and check buttons */
      radl = scmd = both = FALSE;
      show = TRUE;
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_radl_checkbutton") );
      gtk_toggle_button_set_active( toggle, FALSE );
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_secmd_checkbutton") );
      gtk_toggle_button_set_active( toggle, FALSE );

      /* Get selected row */
      card_row_open( ground_command, cmnd_treeview, cmnd_store, &iter_gn,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_gn, iv, fv );

      /* Preserve GN expressions; a subsequent GD Get_Command_Data
       * will overwrite the module statics with the GD row's values. */
      char gn_iexprs[4][EXPR_FIELD_LEN];
      char gn_fexprs[6][EXPR_FIELD_LEN];
      memcpy(gn_iexprs, cmnd_edit_iexprs, sizeof(gn_iexprs));
      memcpy(gn_fexprs, cmnd_edit_fexprs, sizeof(gn_fexprs));

      /* Set ground type radio buttons */
      card_radio_activate( ground_editor_builder, rdbutton, GN_RDBTN, -1,
          "GN I1", iv[SPIN_COL_I1] );

      /* Write 1st ground data to the command editor; show expressions */
      if( (iv[SPIN_COL_I1] != 1) && (iv[SPIN_COL_I1] != -1) )
        for( idf = SPIN_COL_F1; idf <= SPIN_COL_F2; idf++ )
        {
          spin = GTK_SPIN_BUTTON(
              Builder_Get_Object(ground_editor_builder, fspin[idf]) );
          expr_edit_write_field( spin, fv[idf], gn_fexprs[idf] );
        }

      /* Radial ground screen specified */
      if( iv[SPIN_COL_I2] > 0 )
      {
        radl = TRUE;

        /* Radial ground screen check button */
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              ground_editor_builder, "ground_radl_checkbutton") );
        gtk_toggle_button_set_active( toggle, TRUE );

        /* Write num of radials to the command editor; show expression */
        spin = GTK_SPIN_BUTTON( Builder_Get_Object(
              ground_editor_builder, "ground_nrad_spinbutton") );
        expr_edit_write_field( spin, (gdouble)iv[SPIN_COL_I2],
            gn_iexprs[SPIN_COL_I2] );

        /* Write radial data to the command editor; show expressions */
        for( idf = SPIN_COL_F3; idf <= SPIN_COL_F4; idf++ )
        {
          spin = GTK_SPIN_BUTTON(
              Builder_Get_Object(ground_editor_builder, fspin[idf+4]) );
          expr_edit_write_field( spin, fv[idf], gn_fexprs[idf] );
        }

        /* Check for a following GD card, read data */
        iter_gd = iter_gn;
        if( Check_Card_Name(cmnd_store, &iter_gd, NEXT, "GD") )
        {
          scmd = both = TRUE;

          /* Write GD card data to the command editor; show expressions.
           * Get_Command_Data overwrites cmnd_edit statics with GD values;
           * gn_iexprs/gn_fexprs preserve the GN row's expressions. */
          Get_Command_Data( cmnd_store, &iter_gd,
              &iv[CMND_NUM_ICOLS], &fv[CMND_NUM_FCOLS] );
          for( idf = SPIN_COL_F1; idf <= SPIN_COL_F4; idf++ )
          {
            spin = GTK_SPIN_BUTTON(
                Builder_Get_Object(ground_editor_builder, fspin[idf+2]) );
            expr_edit_write_field(
                spin, fv[idf+CMND_NUM_FCOLS], cmnd_edit_fexprs[idf] );
          }

          /* Restore GN expressions after GD Get_Command_Data overwrote statics */
          memcpy(cmnd_edit_iexprs, gn_iexprs, sizeof(cmnd_edit_iexprs));
          memcpy(cmnd_edit_fexprs, gn_fexprs, sizeof(cmnd_edit_fexprs));

          /* Set 2nd medium check button */
          toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
                ground_editor_builder, "ground_secmd_checkbutton") );
          gtk_toggle_button_set_active( toggle, TRUE );

        } /* if( Check_Card_Name(cmnd_store, &iter_gd, NEXT, "GD") ) */
      } /* if( iv[SPIN_COL_I2] > 0 ) */
      /* 2nd medium data specified */
      else if( (fv[SPIN_COL_F3] > 0) && (fv[SPIN_COL_F4] > 0) )
      {
        scmd = TRUE;

        /* Set 2nd medium check button */
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              ground_editor_builder, "ground_secmd_checkbutton") );
        gtk_toggle_button_set_active( toggle, TRUE );

        /* Write 2nd medium data to command editor; show expressions */
        for( idf = SPIN_COL_F3; idf <= SPIN_COL_F6; idf++ )
        {
          spin = GTK_SPIN_BUTTON(
              Builder_Get_Object(ground_editor_builder, fspin[idf]) );
          expr_edit_write_field( spin, fv[idf], gn_fexprs[idf] );
        }

      } /* if( (fv[SPIN_COL_F3] > 0) && (fv[SPIN_COL_F4] > 0) ) */

      /* A ground whose Edit found no GD card owns no GD row, and the row
       * Check_Card_Name reached belongs to another card */
      if( !both )
        card_row_forget( &iter_gd );
      else
      {
        /* A ground holding radials and a second medium owns its GD row */
      }

      /* Gray out ground type radios and related checkbuttons
       * when I1 carries an expression */
      expr_edit_protect_widgets(ground_editor_builder,
          (const char **)rdbutton, GN_RDBTN,
          cmnd_edit_iexprs[SPIN_COL_I1]);
      {
        const char *gn_checks[] = {
          "ground_radl_checkbutton",
          "ground_secmd_checkbutton"
        };
        expr_edit_protect_widgets(ground_editor_builder,
            gn_checks, 2, cmnd_edit_iexprs[SPIN_COL_I1]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel ground editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_gn );
      ground_gd_row_remove( &iter_gd );
      save_data = busy = FALSE;
      return;

    case COMMAND_RDBUTTON: /* Radio button toggled */
      /* Find active radio button */
      for( idx = 0; idx < GN_RDBTN; idx++ )
      {
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(ground_editor_builder, rdbutton[idx]) );
        if( gtk_toggle_button_get_active(toggle) )
          break;
      }
      iv[SPIN_COL_I1] = idx-1;

      /* A perfect or null ground holds no radials or second medium */
      if( (iv[SPIN_COL_I1] == 1) || (iv[SPIN_COL_I1] == -1) )
      {
        /* Set toggle buttons as needed */
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              ground_editor_builder, "ground_radl_checkbutton") );
        gtk_toggle_button_set_active( toggle, FALSE );
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              ground_editor_builder, "ground_secmd_checkbutton") );
        gtk_toggle_button_set_active( toggle, FALSE );

        both = radl = scmd = FALSE;
        iv[SPIN_COL_I2] = 0;
      }

      save_data = show = TRUE;
      break;

    case COMMAND_CKBUTTON: /* Check button toggled */
      /* Get number of radial wires if enabled */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_radl_checkbutton") );
      if( gtk_toggle_button_get_active(toggle) )
        radl = TRUE;
      else
        radl = FALSE;

      /* Set 2nd medium flag if enabled */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_secmd_checkbutton") );
      if( gtk_toggle_button_get_active(toggle) )
        scmd = TRUE;
      else
        scmd = FALSE;

      /* A ground holding both radials and a second medium writes a GD
       * card once a save accepts it */
      both = radl && scmd;

      save_data = show = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /*** Calculate ground data ***/

  /* Read num of radials from the command editor; capture expression text */
  if( radl )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON( Builder_Get_Object(
          ground_editor_builder, "ground_nrad_spinbutton") );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[SPIN_COL_I2], EXPR_FIELD_LEN);
    iv[SPIN_COL_I2] = (gint)val;
  }
  else
  {
    iv[SPIN_COL_I2] = 0;
    cmnd_edit_iexprs[SPIN_COL_I2][0] = '\0';
  }

  /*** Read float data from the command editor ***/

  /* Perfect or null ground */
  if( (iv[SPIN_COL_I1] == 1) || (iv[SPIN_COL_I1] == -1) )
  {
    for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
    {
      fv[idf] = 0.0;
      cmnd_edit_fexprs[idf][0] = '\0';
    }
    iv[SPIN_COL_I2] = 0;
    cmnd_edit_iexprs[SPIN_COL_I2][0] = '\0';
  }
  else /* Finite ground */
  {
    /* Read 1st medium rel dielec const & conductivity; capture expressions */
    for( idf= SPIN_COL_F1; idf <= SPIN_COL_F2; idf++ )
    {
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(ground_editor_builder, fspin[idf]) );
      expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
    }

    /* If both radial and 2nd medium, GD card is needed */
    if( both )
    {
      /* Read radial screen parameters; capture expressions */
      for( idf = SPIN_COL_F3; idf <= SPIN_COL_F4; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(ground_editor_builder, fspin[idf+4]) );
        expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
      }

      /* Set 1st medium & radial screen parameters to GN card */
      for( idf = SPIN_COL_F5; idf <= SPIN_COL_F6; idf++ )
      {
        fv[idf] = 0.0;
        cmnd_edit_fexprs[idf][0] = '\0';
      }

      /* Set 2nd medium parameters to GD card; capture expressions */
      for( idf = SPIN_COL_F3; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(ground_editor_builder, fspin[idf]) );
        expr_edit_save_field(spin,
            &fv[idf - SPIN_COL_F3 + CMND_NUM_FCOLS],
            gd_fexprs[idf - SPIN_COL_F3], EXPR_FIELD_LEN);
      }

    }
    else /* Only radial screen or 2nd medium */
    {
      if( radl ) /* If radial ground only specified, read params */
      {
        for( idf = SPIN_COL_F3; idf <= SPIN_COL_F4; idf++ )
        {
          spin = GTK_SPIN_BUTTON(
              Builder_Get_Object(ground_editor_builder, fspin[idf+4]) );
          expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
        }
        for( idf = SPIN_COL_F5; idf <= SPIN_COL_F6; idf++ )
        {
          fv[idf] = 0.0;
          cmnd_edit_fexprs[idf][0] = '\0';
        }
      } /* if( radl ) */
      else if( scmd ) /* If second medium only, read parameters */
      {
        for( idf = SPIN_COL_F3; idf <= SPIN_COL_F6; idf++ )
        {
          spin = GTK_SPIN_BUTTON(
              Builder_Get_Object(ground_editor_builder, fspin[idf]) );
          expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
        }
      }
      else for( idf = SPIN_COL_F3; idf <= SPIN_COL_F6; idf++ )
      {
        fv[idf] = 0.0;
        cmnd_edit_fexprs[idf][0] = '\0';
      }

    } /* else of if( both ) */

  } /* else (Finite ground) */

  /* Show/hide parts (frames) of editor as needed */
  if( show )
  {
    /* Perfect or no ground */
    if( (iv[SPIN_COL_I1] == 1) || (iv[SPIN_COL_I1] == -1) )
    {
      /* Show only radio buttons */
      frame = GTK_FRAME( Builder_Get_Object(
            ground_editor_builder, "ground_med1_frame") );
      gtk_widget_hide( GTK_WIDGET(frame) );
      frame = GTK_FRAME( Builder_Get_Object(
            ground_editor_builder, "ground_med2_frame") );
      gtk_widget_hide( GTK_WIDGET(frame) );
      frame = GTK_FRAME( Builder_Get_Object(
            ground_editor_builder, "ground_radial_frame") );
      gtk_widget_hide( GTK_WIDGET(frame) );
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_radl_checkbutton") );
      gtk_widget_hide( GTK_WIDGET(toggle) );
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_secmd_checkbutton") );
      gtk_widget_hide( GTK_WIDGET(toggle) );

    } /* if( (iv[SPIN_COL_I1] == 1) || (iv[SPIN_COL_I1] == -1) ) */

    if( (iv[SPIN_COL_I1] == 0) || (iv[SPIN_COL_I1] == 2) ) /* Finite ground */
    {
      /* Show check buttons */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_radl_checkbutton") );
      gtk_widget_show( GTK_WIDGET(toggle) );
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            ground_editor_builder, "ground_secmd_checkbutton") );
      gtk_widget_show( GTK_WIDGET(toggle) );

      /* Show 1st medium */
      frame = GTK_FRAME(
          Builder_Get_Object(ground_editor_builder, "ground_med1_frame") );
      gtk_widget_show( GTK_WIDGET(frame) );

      if( scmd ) /* Show 2nd medium */
      {
        frame = GTK_FRAME( Builder_Get_Object(
              ground_editor_builder, "ground_med2_frame") );
        gtk_widget_show( GTK_WIDGET(frame) );
      }
      else
      {
        frame = GTK_FRAME( Builder_Get_Object(
              ground_editor_builder, "ground_med2_frame") );
        gtk_widget_hide( GTK_WIDGET(frame) );
      }

      if( radl ) /* Show radial screen */
      {
        frame = GTK_FRAME( Builder_Get_Object(
              ground_editor_builder, "ground_radial_frame") );
        gtk_widget_show( GTK_WIDGET(frame) );
      }
      else
      {
        frame = GTK_FRAME( Builder_Get_Object(
              ground_editor_builder, "ground_radial_frame") );
        gtk_widget_hide( GTK_WIDGET(frame) );
      }
    } /* if( (iv[SPIN_COL_I1] == 0) || (iv[SPIN_COL_I1] == 2) ) */

    gtk_window_resize( GTK_WINDOW(ground_command), 10, 10 );
  } /* if( show ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &ground_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Ground_Command() */

/*------------------------------------------------------------------------*/

/**
 * command_free_space_grounds_remove() - remove every GN card stating free
 * space, as a ground plane the GE card states needs
 *
 * A GN card whose ground type is held as an SY expression stays as typed, so
 * the reload lists any disagreement with the GE card.  An open ground editor
 * closes unapplied before a GN card's row vanishes, since it can hold that
 * row.
 */
  void
command_free_space_grounds_remove( void )
{
  GtkTreeIter iter, iter_gn;
  gchar gn_iexprs[1][EXPR_FIELD_LEN];
  gint type;
  gboolean more;

  more = gtk_tree_model_get_iter_first( GTK_TREE_MODEL(cmnd_store), &iter ) &&
    card_row_seek( cmnd_store, &iter, "GN" );
  while( more )
  {
    /* Step to the next GN row before this one's removal */
    iter_gn = iter;
    more = gtk_tree_model_iter_next( GTK_TREE_MODEL(cmnd_store), &iter ) &&
      card_row_seek( cmnd_store, &iter, "GN" );

    gtk_tree_model_get( GTK_TREE_MODEL(cmnd_store), &iter_gn,
        CMND_COL_I1, &type, -1 );
    expr_edit_read_exprs( cmnd_store, &iter_gn, CMND_COL_EI1, gn_iexprs, 1 );

    /* A free-space type held as a value goes; one held as an SY expression
     * stays as typed */
    if( (type == -1) && !expr_edit_field_protected(gn_iexprs[0]) )
    {
      card_editor_quit( ground_command, Ground_Command );
      Remove_Row( cmnd_store, &iter_gn );
    }
    else
    {
      /* A ground under the antenna, or a type held as an expression, stays */
    }
  }

} /* command_free_space_grounds_remove() */

/*------------------------------------------------------------------------*/

/**
 * command_card_editor_quit() - close the card editor of a command card,
 * discarding its unapplied edits
 * @mnemonic: the card's mnemonic
 *
 * A card holding no card editor, eg CP, PQ or PT, closes nothing.
 */
  static void
command_card_editor_quit( const gchar *mnemonic )
{
  const card_editor_t *editor = card_editor_of( mnemonic );

  if( editor != NULL )
    card_editor_quit( *editor->window, editor->edit );
  else
  {
    /* The card has no card editor to close */
  }

} /* command_card_editor_quit() */

/*------------------------------------------------------------------------*/

/**
 * command_row_tags_rename() - carry the tag fields of one command card row
 * from one tag to another
 * @iter: a row of cmnd_store
 * @old_tag: the tag the fields name
 * @new_tag: the tag they name instead
 *
 * A field naming @old_tag through an SY expression stays as typed.  The card's
 * open editor closes unapplied once a field changes, since it shows the tag
 * the row lost.
 *
 * Return: TRUE when a field of the row changed
 */
  static gboolean
command_row_tags_rename( GtkTreeIter *iter, int old_tag, int new_tag )
{
  deck_card_fields_t fields = { 0 };
  gchar iexprs[4][EXPR_FIELD_LEN];
  gchar *name, *raw;
  deck_field_t field;
  gboolean renamed = FALSE;
  gint idx;

  gtk_tree_model_get( GTK_TREE_MODEL(cmnd_store), iter,
      CMND_COL_NAME, &name, CMND_COL_RAW, &raw,
      CMND_COL_I1, &fields.iv[0], CMND_COL_I2, &fields.iv[1],
      CMND_COL_I3, &fields.iv[2], CMND_COL_I4, &fields.iv[3], -1 );
  expr_edit_read_exprs( cmnd_store, iter, CMND_COL_EI1, iexprs, 4 );

  /* A row holding an unreadable card's raw text, which a save writes as
   * typed, holds no fields */
  if( (raw == NULL) || (raw[0] == '\0') )
  {
    for( field = DECK_FIELD_I1; field <= DECK_FIELD_I4; field++ )
    {
      idx = field - DECK_FIELD_I1;

      /* Carry a field the card's references name as the old tag's value */
      if( deck_field_names_tag( name, &fields, field ) &&
          (fields.iv[idx] == old_tag) && !expr_edit_field_protected( iexprs[idx] ) )
      {
        gtk_list_store_set( cmnd_store, iter, CMND_COL_I1 + idx, new_tag, -1 );
        renamed = TRUE;
      }
      else
      {
        /* A field naming no tag, naming another tag, or holding its tag as
         * an SY expression stays as typed */
      }
    }
  }
  else
  {
    /* An unreadable card keeps its raw text as typed */
  }

  /* Close the card's editor, which shows the tag the row lost */
  if( renamed )
    command_card_editor_quit( name );
  else
  {
    /* An unchanged card's editor stays open */
  }

  g_free( name );
  g_free( raw );

  return( renamed );

} /* command_row_tags_rename() */

/*------------------------------------------------------------------------*/

/**
 * command_tags_rename() - carry every command card field naming a tag to
 * another tag
 * @old_tag: the tag a renumbered wire held
 * @new_tag: the tag the wire holds instead, which no other wire carries
 *
 * The fields renamed are those the deck checks read as tag references, so the
 * reload finds each reference the wire held on its new tag.
 */
  void
command_tags_rename( int old_tag, int new_tag )
{
  GtkTreeIter iter;
  gboolean more, renamed = FALSE;

  more = gtk_tree_model_get_iter_first( GTK_TREE_MODEL(cmnd_store), &iter );
  while( more )
  {
    renamed = command_row_tags_rename( &iter, old_tag, new_tag ) || renamed;
    more = gtk_tree_model_iter_next( GTK_TREE_MODEL(cmnd_store), &iter );
  }

  /* Queue the save and apply of the rewritten command cards */
  if( renamed )
    nec2_editor_mark_dirty();
  else
  {
    /* No command card named the old tag */
  }

} /* command_tags_rename() */

/*------------------------------------------------------------------------*/

/* Ground2_Command()
 *
 * Edits the 2nd medium Ground command (GD card) parameters
 */

  void
Ground2_Command( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to GD row */
  static GtkTreeIter iter_gd;

  int idf;

  /* Integer data (I1-I4) */
  static gint iv[4] = { 0, 0, 0, 0 };

  /* Float data (F1-F6) */
  static gdouble fv[6];

  /* Command data spinbuttons */
  static gchar *fspin[4] =
  {
    "ground2_diel_spinbutton",
    "ground2_res_spinbutton",
    "ground2_dist_spinbutton",
    "ground2_below_spinbutton",
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data  */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, ground2_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &ground2_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_gd, "GD", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New GD row to create */
      card_editor_title_clear( ground2_command );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_gd );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit a command row (GD) */
      /* Get selected row */
      card_row_open( ground2_command, cmnd_treeview, cmnd_store, &iter_gd,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_gd, iv, fv );

      /* GD integer fields are always zero; clear any leaked expressions */
      for( idf = 0; idf < 4; idf++ )
        cmnd_edit_iexprs[idf][0] = '\0';

      /* Write float data to the command editor; F1-F4 have shadow columns */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F4; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(ground2_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel GD ground editor */
      /* Remove card(s); the ground editor of the GD row's GN card holds the
       * row too, so it closes first */
      card_editor_quit( ground_command, Ground_Command );
      Remove_Row( cmnd_store, &iter_gd );
      save_data = busy = FALSE;
      return;

    case EDITOR_DATA: /* Some data changed in editor window */
      /* Read float data from the command editor; capture expression text */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F4; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(ground2_editor_builder, fspin[idf]) );
        expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
      }

      save_data = TRUE;

  } /* switch( action ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &ground2_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Ground2_Command() */

/*------------------------------------------------------------------------*/

/* Radiation_Command()
 *
 * Edits the Radiation command (RP card) parameters
 */

  void
Radiation_Command( int action )
{
  /* For looking up spin/togle buttons */
  GtkSpinButton *spin;
  GtkToggleButton *toggle;

  /* For reading/writing to RP row */
  static GtkTreeIter iter_rp;

  int idx, idi, idf, xnda;

  /* Integer data (I1-I4) */
  static gint iv[4];

  /* Float data (F1-F6) */
  static gdouble fv[6];

  /* Wave/ground type radio buttons */
#define RP_WRDBTN 7
  static gchar *wrdbtn[RP_WRDBTN] =
  {
    "radiation_i10_radiobutton",
    "radiation_i11_radiobutton",
    "radiation_i12_radiobutton",
    "radiation_i13_radiobutton",
    "radiation_i14_radiobutton",
    "radiation_i15_radiobutton",
    "radiation_i16_radiobutton"
  };

  /* XNDA radio buttons */
#define RP_XRDBTN 2
  static gchar *xrdbtn[RP_XRDBTN] =
  {
    "radiation_x0_radiobutton",
    "radiation_x1_radiobutton"
  };

#define RP_NRDBTN 6
  static gchar *nrdbtn[RP_NRDBTN] =
  {
    "radiation_n0_radiobutton",
    "radiation_n1_radiobutton",
    "radiation_n2_radiobutton",
    "radiation_n3_radiobutton",
    "radiation_n4_radiobutton",
    "radiation_n5_radiobutton"
  };

#define RP_DRDBTN 2
  static gchar *drdbtn[RP_DRDBTN] =
  {
    "radiation_d0_radiobutton",
    "radiation_d1_radiobutton"
  };

#define RP_ARDBTN 3
  static gchar *ardbtn[RP_ARDBTN] =
  {
    "radiation_a0_radiobutton",
    "radiation_a1_radiobutton",
    "radiation_a2_radiobutton"
  };

  /* Command data spinbuttons */
  static gchar *ispin[2] =
  {
    "radiation_i2_spinbutton",
    "radiation_i3_spinbutton"
  };

  static gchar *fspin[6] =
  {
    "radiation_f1_spinbutton",
    "radiation_f2_spinbutton",
    "radiation_f3_spinbutton",
    "radiation_f4_spinbutton",
    "radiation_f5_spinbutton",
    "radiation_f6_spinbutton"
  };

  /* Labels for I1, F1-F3 & F5 spinuttons */
#define RP_LABELS 4
  static gchar *labels[RP_LABELS] =
  {
    "radiation_i1_label",
    "radiation_f1_label",
    "radiation_f3_label",
    "radiation_f5_label"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    norm  = FALSE, /* Indicates normalization is specified */
          label = TRUE,  /* Enable setting of labels */
          save_data  = FALSE, /* Enable saving of editor data */
          busy  = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, radiation_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &radiation_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_rp, "RP", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New rad pattern row to create */
      card_editor_title_clear( radiation_command );
      deck_problem_ui_marks_clear( "RP" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_rp );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      label = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a command row (RP) */
      /* Get selected row */
      card_row_open( radiation_command, cmnd_treeview, cmnd_store, &iter_rp,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_rp, iv, fv );

      /* Set wave type radio buttons */
      card_radio_activate( radiation_editor_builder, wrdbtn, RP_WRDBTN, 0,
          "RP I1", iv[SPIN_COL_I1] );

      /* Set X radio buttons, the parser reading any nonzero X digit as 1 */
      xnda = iv[SPIN_COL_I4];
      idx = xnda/1000;
      builder_radio_activate( radiation_editor_builder, xrdbtn, RP_XRDBTN,
          (idx != 0) );

      /* Set N type radio buttons */
      xnda -= idx*1000;
      idx = xnda/100;
      card_radio_activate( radiation_editor_builder, nrdbtn, RP_NRDBTN, 0,
          "RP XNDA N", idx );

      /* Set D type radio buttons, the parser reading any nonzero D digit as 1 */
      xnda -= idx*100;
      idx = xnda/10;
      builder_radio_activate( radiation_editor_builder, drdbtn, RP_DRDBTN,
          (idx != 0) );

      /* Set A type radio buttons */
      xnda -= idx*10;
      card_radio_activate( radiation_editor_builder, ardbtn, RP_ARDBTN, 0,
          "RP XNDA A", xnda );

      /* Write int data to the command editor (I2 & I3); show expressions */
      for( idi = SPIN_COL_I2; idi <= SPIN_COL_I3; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(radiation_editor_builder, ispin[idi-SPIN_COL_I2]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], cmnd_edit_iexprs[idi]);
      }

      /* Write float data to the command editor; F1-F6 have shadow columns */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(radiation_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }
      /* Gray out wave type radios when I1 carries an expression */
      expr_edit_protect_widgets(radiation_editor_builder,
          (const char **)wrdbtn, RP_WRDBTN,
          cmnd_edit_iexprs[SPIN_COL_I1]);

      /* Gray out XNDA radios when I4 carries an expression */
      expr_edit_protect_widgets(radiation_editor_builder,
          (const char **)xrdbtn, RP_XRDBTN,
          cmnd_edit_iexprs[SPIN_COL_I4]);
      expr_edit_protect_widgets(radiation_editor_builder,
          (const char **)nrdbtn, RP_NRDBTN,
          cmnd_edit_iexprs[SPIN_COL_I4]);
      expr_edit_protect_widgets(radiation_editor_builder,
          (const char **)drdbtn, RP_DRDBTN,
          cmnd_edit_iexprs[SPIN_COL_I4]);
      expr_edit_protect_widgets(radiation_editor_builder,
          (const char **)ardbtn, RP_ARDBTN,
          cmnd_edit_iexprs[SPIN_COL_I4]);

      label = TRUE;
      break;

    case EDITOR_CANCEL: /* Cancel rad pattern editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_rp );
      save_data = busy = FALSE;
      return;

    case COMMAND_RDBUTTON: /* Radio button toggled */
      /* Test wave/ground type radio buttons */
      for( idx = 0; idx < RP_WRDBTN; idx++ )
      {
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(radiation_editor_builder, wrdbtn[idx]) );
        if( gtk_toggle_button_get_active(toggle) )
          break;
      }
      iv[SPIN_COL_I1] = idx;

      /* Test XNDA radio buttons */
      xnda = 0;
      if( iv[SPIN_COL_I1] != 1 ) /* Surface wave, XNDA not used */
      {
        /* X radio buttons */
        for( idx = 0; idx < RP_XRDBTN; idx++ )
        {
          toggle = GTK_TOGGLE_BUTTON(
              Builder_Get_Object(radiation_editor_builder, xrdbtn[idx]) );
          if( gtk_toggle_button_get_active(toggle) )
            break;
        }
        xnda += 1000*idx;

        /* N radio buttons */
        for( idx = 0; idx < RP_NRDBTN; idx++ )
        {
          toggle = GTK_TOGGLE_BUTTON(
              Builder_Get_Object(radiation_editor_builder, nrdbtn[idx]) );
          if( gtk_toggle_button_get_active(toggle) )
            break;
        }
        xnda += 100*idx;
        if( idx )
          norm = TRUE;
        else
          norm = FALSE;

        /* D radio buttons */
        for( idx = 0; idx < RP_DRDBTN; idx++ )
        {
          toggle = GTK_TOGGLE_BUTTON(
              Builder_Get_Object(radiation_editor_builder, drdbtn[idx]) );
          if( gtk_toggle_button_get_active(toggle) )
            break;
        }
        xnda += 10*idx;

        /* A radio buttons */
        for( idx = 0; idx < RP_ARDBTN; idx++ )
        {
          toggle = GTK_TOGGLE_BUTTON(
              Builder_Get_Object(radiation_editor_builder, ardbtn[idx]) );
          if( gtk_toggle_button_get_active(toggle) )
            break;
        }
        xnda += idx;
      }

      iv[SPIN_COL_I4] = xnda;
      save_data = label = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Read int data from the command editor; capture expression text */
  for( idi = SPIN_COL_I2; idi <= SPIN_COL_I3; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(radiation_editor_builder, ispin[idi-SPIN_COL_I2]) );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }
  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(radiation_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  /* Set labels according to wave/ground type */
  if( label )
  {
    if( iv[SPIN_COL_I1] == 1 ) /* Space + ground wave case */
    {
      gchar *text[RP_LABELS] =
      {
        _("Points in Z"),
        _("Initial Z (m)"),
        _("Increment in Z"),
        _("Field Point R (m)")
      };
      Set_Labels( radiation_editor_builder, labels, text, RP_LABELS );
    }
    else /* All other wave/ground cases */
    {
      gchar *text[RP_LABELS] =
      {
        _("Points in Phi"),
        _("Initial Theta (deg)"),
        _("Increment in Theta"),
        _("R (m) (Optional)")
      };
      Set_Labels( radiation_editor_builder, labels, text, RP_LABELS );
    }

    /* Set normalization factor label */
    if( norm )
      gtk_label_set_text( GTK_LABEL(
            Builder_Get_Object(radiation_editor_builder, "radiation_f6_label")),
          _("Normalization Factor") );
    else
      gtk_label_set_text( GTK_LABEL(
            Builder_Get_Object(radiation_editor_builder, "radiation_f6_label")),
          _("** NOT USED **") );

    label = FALSE;
  } /* if( label ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &radiation_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Radiation_Command() */

/*------------------------------------------------------------------------*/

/* Loading_Command()
 *
 * Edits the Loading command (LD card) parameters
 */

  void
Loading_Command( int action )
{
  /* For looking up spinbuttons/togglebuttons */
  GtkSpinButton *spin;
  GtkToggleButton *toggle;

  /* For reading/writing to LD row */
  static GtkTreeIter iter_ld;

  int idx, idi, idf;

  /* Integer data (I1-I4) */
  static gint iv[4];

  /* Float data (F1-F6) */
  static gdouble fv[6];

  /* Labels for F1-F3 spinuttons */
#define LD_LABELS 3
  static gchar *labels[LD_LABELS] =
  {
    "loading_f1_label",
    "loading_f2_label",
    "loading_f3_label"
  };

  /* Command radio buttons */
#define LD_RDBTN 7
  static gchar *rdbutton[7] =
  {
    "loading_null_radiobutton",
    "loading_slrlc_radiobutton",
    "loading_plrlc_radiobutton",
    "loading_sdrlc_radiobutton",
    "loading_pdrlc_radiobutton",
    "loading_rr_radiobutton",
    "loading_wcon_radiobutton"
  };

  /* Command data spinbuttons */
  static gchar *ispin[3] =
  {
    "loading_i2_spinbutton",
    "loading_i3_spinbutton",
    "loading_i4_spinbutton"
  };

  static gchar *fspin[3] =
  {
    "loading_f1_spinbutton",
    "loading_f2_spinbutton",
    "loading_f3_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data  = FALSE, /* Enable saving of editor data */
    label      = TRUE,  /* Show/hide frames according to loading type */
    busy       = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, loading_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &loading_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_ld, "LD", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New loading row to create */
      card_editor_title_clear( loading_command );
      deck_problem_ui_marks_clear( "LD" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_ld );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      label = TRUE;
      break;

    case EDITOR_EDIT: /* Edit a command row (LD) selected in treeview */
      /* Clear buffers */
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I4; idi++ )
        iv[idi] = 0;
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F3; idf++ )
        fv[idf] = 0.0;

      /* Get selected row */
      card_row_open( loading_command, cmnd_treeview, cmnd_store, &iter_ld,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_ld, iv, fv );

      /* Lumped/Distributed loading, convert parameters to right units */
      if( (iv[SPIN_COL_I1] >= 0) && (iv[SPIN_COL_I1] <= 3) )
      {
        fv[SPIN_COL_F2] /= 1.0E-6;  /* Convert H to uH */
        fv[SPIN_COL_F3] /= 1.0E-12; /* Convert F to pF */
      }

      /* Write int data to the command editor (I2-I4); show expressions */
      for( idi = SPIN_COL_I2; idi <= SPIN_COL_I4; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(loading_editor_builder, ispin[idi-SPIN_COL_I2]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], cmnd_edit_iexprs[idi]);
      }

      /* Write float data to the command editor; F1-F3 have shadow columns */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F3; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(loading_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }

      /* Set active radio button */
      card_radio_activate( loading_editor_builder, rdbutton, LD_RDBTN, -1,
          "LD I1", iv[SPIN_COL_I1] );

      /* Gray out loading type radios when I1 carries an expression */
      expr_edit_protect_widgets(loading_editor_builder,
          (const char **)rdbutton, LD_RDBTN,
          cmnd_edit_iexprs[SPIN_COL_I1]);

      label = TRUE;
      break;

    case EDITOR_CANCEL: /* Cancel loading editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_ld );
      save_data = busy = FALSE;
      return;

    case COMMAND_RDBUTTON: /* Radio button toggled */
      /* Find active radio button */
      for( idx = 0; idx < LD_RDBTN; idx++ )
      {
        toggle = GTK_TOGGLE_BUTTON(
            Builder_Get_Object(loading_editor_builder, rdbutton[idx]) );
        if( gtk_toggle_button_get_active(toggle) )
          break;
      }
      iv[SPIN_COL_I1] = idx-1;
      save_data = label = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Change labels and calculate loading
   * values according to loading type */
  if( label )
  {
    gtk_widget_show( GTK_WIDGET(Builder_Get_Object(
            loading_editor_builder, "loading_frame")) );

    switch( iv[SPIN_COL_I1] ) /* Loading type */
    {
      case -1: /* Short all loads */
        gtk_widget_hide( GTK_WIDGET(Builder_Get_Object(
                loading_editor_builder, "loading_frame")) );
        gtk_window_resize( GTK_WINDOW(loading_command), 10, 10 );
        break;

      case 0: case 1: /* Lumped loading */
        {
          gchar *text[LD_LABELS] =
          {
            _("Resistance Ohm"),
            _("Inductance uH"),
            _("Capacitance pF")
          };
          Set_Labels( loading_editor_builder, labels, text, LD_LABELS );
        }
        break;

      case 2: case 3: /* Distributed loading */
        {
          gchar *text[LD_LABELS] =
          {
            _("Resistance Ohm/m"),
            _("Inductance uH/m"),
            _("Capacitance pF/m")
          };
          Set_Labels( loading_editor_builder, labels, text, LD_LABELS );
        }
        break;

      case 4: /* Impedance */
        {
          gchar *text[LD_LABELS] =
          {
            _("Resistance Ohm"),
            _("Reactance Ohm"),
            _("  ** NOT USED **")
          };
          Set_Labels( loading_editor_builder, labels, text, LD_LABELS );
        }
        break;

      case 5: /* Wire conductivity */
        {
          gchar *text[LD_LABELS] =
          {
            _("Conductivity S/m"),
            _("  ** NOT USED **"),
            _("  ** NOT USED **")
          };
          Set_Labels( loading_editor_builder, labels, text, LD_LABELS );
        }

    } /* switch( iv[SPIN_COL_I1] ) */

    label = FALSE;
  } /* if( label ) */

  /* Read int data from the command editor; capture expression text */
  for( idi = SPIN_COL_I2; idi <= SPIN_COL_I4; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(loading_editor_builder, ispin[idi-SPIN_COL_I2]) );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F3; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(loading_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  /* Clear or convert parameters to right units for NEC2 */
  switch( iv[SPIN_COL_I1] ) /* Loading type */
  {
    case -1: /* Short all loads */
      for( idi = SPIN_COL_I2; idi <= SPIN_COL_I4; idi++ )
      {
        iv[idi] = 0;
        cmnd_edit_iexprs[idi][0] = '\0';
      }
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F3; idf++ )
      {
        fv[idf] = 0.0;
        cmnd_edit_fexprs[idf][0] = '\0';
      }
      break;

    case 0: case 1: case 2: case 3: /* Lumped/Distributed loading */
      fv[SPIN_COL_F2] *= 1.0E-6;  /* Convert uH to H */
      fv[SPIN_COL_F3] *= 1.0E-12; /* Convert pF to F */
      break;

    case 4: /* Impedance R+X, clear F3 */
      fv[ SPIN_COL_F3] = 0.0;
      break;

    case 5: /* Wire conductivity, clear F2 & F3 */
      fv[SPIN_COL_F2] = 0.0;
      fv[SPIN_COL_F3] = 0.0;

  } /* switch( iv[SPIN_COL_I1] ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &loading_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Loading_Command() */

/*------------------------------------------------------------------------*/

/* Network_Command()
 *
 * Edits the Network command (NT card) parameters
 */

  void
Network_Command( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to NT row */
  static GtkTreeIter iter_nt;

  int idi, idf;

  /* Integer data (I1-I4) */
  static gint iv[4];

  /* Float data (F1-F6) */
  static gdouble fv[6];

  /* Command data spinbuttons */
  static gchar *ispin[4] =
  {
    "network_i1_spinbutton",
    "network_i2_spinbutton",
    "network_i3_spinbutton",
    "network_i4_spinbutton"
  };

  static gchar *fspin[6] =
  {
    "network_f1_spinbutton",
    "network_f2_spinbutton",
    "network_f3_spinbutton",
    "network_f4_spinbutton",
    "network_f5_spinbutton",
    "network_f6_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, network_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &network_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_nt, "NT", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data  = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New network row to create */
      card_editor_title_clear( network_command );
      deck_problem_ui_marks_clear( "NT" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_nt );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit a command row (NT) selected in treeview */
      /* Get selected row */
      card_row_open( network_command, cmnd_treeview, cmnd_store, &iter_nt,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_nt, iv, fv );

      /* Write int data to the command editor; I1-I4 have shadow columns */
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I4; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(network_editor_builder, ispin[idi]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], cmnd_edit_iexprs[idi]);
      }

      /* Write float data to the command editor; F1-F6 have shadow columns */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(network_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }
      break;

    case EDITOR_CANCEL: /* Cancel Network editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_nt );
      save_data = busy = FALSE;
      return;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Read int data from the command editor; capture expression text */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I4; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(network_editor_builder, ispin[idi]) );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(network_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &network_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Network_Command() */

/*------------------------------------------------------------------------*/

/* Txline_Command()
 *
 * Edits the Transmission Line command (TL card) parameters
 */

  void
Txline_Command( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to TL row */
  static GtkTreeIter iter_tl;

  int idi, idf;

  /* Integer data (I1-I4) */
  static gint iv[4];

  /* Float data (F1-F6) */
  static gdouble fv[6];

  /* Command data spinbuttons */
  static gchar *ispin[4] =
  {
    "txline_i1_spinbutton",
    "txline_i2_spinbutton",
    "txline_i3_spinbutton",
    "txline_i4_spinbutton"
  };

  static gchar *fspin[6] =
  {
    "txline_f1_spinbutton",
    "txline_f2_spinbutton",
    "txline_f3_spinbutton",
    "txline_f4_spinbutton",
    "txline_f5_spinbutton",
    "txline_f6_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    crossed   = FALSE, /* Crossed transmission line */
    save_data = FALSE,    /* Enable saving of editor data */
    busy      = FALSE;    /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, txline_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &txline_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* A refused card keeps the editor open, its edits unapplied */
    if( !Set_Command_Data( cmnd_store, &iter_tl, "TL", iv, fv ) )
    {
      save_data = busy = FALSE;
      return;
    }
    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New transmission line row to create */
      card_editor_title_clear( txline_command );
      deck_problem_ui_marks_clear( "TL" );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_tl );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      break;

    case EDITOR_EDIT:  /* Edit a command row (TL) selected in treeview */
      /* Get selected row */
      card_row_open( txline_command, cmnd_treeview, cmnd_store, &iter_tl,
                    name );

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_tl, iv, fv );

      /* Set crossed txline checkbutton */
      if( fv[SPIN_COL_F1] < 0.0 )
      {
        fv[SPIN_COL_F1] = -fv[SPIN_COL_F1];
        crossed = TRUE;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(Builder_Get_Object(
                txline_editor_builder, "txline_crossed_checkbutton")),
            TRUE);
      }
      else
      {
        crossed = FALSE;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(Builder_Get_Object(
                txline_editor_builder, "txline_crossed_checkbutton")),
            FALSE);
      }

      /* Write int data to the command editor; I1-I4 have shadow columns */
      for( idi = SPIN_COL_I1; idi <= SPIN_COL_I4; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(txline_editor_builder, ispin[idi]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], cmnd_edit_iexprs[idi]);
      }

      /* Write float data to the command editor; F1-F6 have shadow columns */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(txline_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }

      break;

    case EDITOR_CANCEL: /* Cancel transmission line editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_tl );
      save_data = busy = FALSE;
      return;

    case COMMAND_CKBUTTON: /* Check button toggled */
      if( gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(Builder_Get_Object(
                txline_editor_builder,  "txline_crossed_checkbutton"))) )
        crossed = TRUE;
      else
        crossed = FALSE;
      save_data = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Read int data from the command editor; capture expression text */
  for( idi = SPIN_COL_I1; idi <= SPIN_COL_I4; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(txline_editor_builder, ispin[idi]) );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(txline_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  /* Crossed line negates F1; clear expression since sign is modified */
  if( crossed )
  {
    fv[SPIN_COL_F1] = -fv[SPIN_COL_F1];
    cmnd_edit_fexprs[0][0] = '\0';
  }

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &txline_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Txline_Command() */

/*------------------------------------------------------------------------*/

/* Nearfield_Command()
 *
 * Edits the Nearfield command (NE/NF card) parameters
 */

  void
Nearfield_Command( int action )
{
  /* For looking up spin/toggle buttons */
  GtkSpinButton   *spin;
  GtkToggleButton *toggle;

  /* For reading/writing to NE/NH row */
  static GtkTreeIter
    iter_ne,
    iter_nh;

  int idi, idf;

  /* Integer data (I1-I4) */
  static gint iv[4];

  /* Float data (F1-F6) */
  static gdouble fv[6];

  /* Near field editor labels */
#define NF_LABELS 9
  static gchar *labels[NF_LABELS] =
  {
    "nearfield_i1_label",
    "nearfield_i2_label",
    "nearfield_i3_label",
    "nearfield_f1_label",
    "nearfield_f2_label",
    "nearfield_f3_label",
    "nearfield_f4_label",
    "nearfield_f5_label",
    "nearfield_f6_label"
  };

  /* Command data spinbuttons */
  static gchar *ispin[3] =
  {
    "nearfield_nx_spinbutton",
    "nearfield_ny_spinbutton",
    "nearfield_nz_spinbutton"
  };

  static gchar *fspin[6] =
  {
    "nearfield_f1_spinbutton",
    "nearfield_f2_spinbutton",
    "nearfield_f3_spinbutton",
    "nearfield_f4_spinbutton",
    "nearfield_f5_spinbutton",
    "nearfield_f6_spinbutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    label      = TRUE,  /* Change spin button labels */
    nref       = TRUE,  /* Near E field enabled */
    nrhf       = FALSE, /* Near H field enabled */
    save_data  = FALSE, /* Enable saving of editor data */
    busy       = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up(&busy, nearfield_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &nearfield_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    gboolean written = TRUE;

    if( nref )
      written = Set_Command_Data( cmnd_store, &iter_ne, "NE", iv, fv );
    else
    {
      /* No electric near field requested */
    }
    if( nrhf )
    {
      /* An NH row the editor lacks lands after the NE row it holds */
      if( gtk_list_store_iter_is_valid(cmnd_store, &iter_ne) )
        card_row_select( cmnd_treeview, &iter_ne );
      else
      {
        /* With no NE row, the NH row lands after the selected row */
      }
      written = Set_Command_Data( cmnd_store, &iter_nh, "NH", iv, fv ) && written;
    }
    else
    {
      /* No magnetic near field requested */
    }

    /* A refused card keeps the editor open, its edits unapplied */
    if( !written )
    {
      save_data = busy = FALSE;
      return;
    }

    /* A near field the editor no longer requests keeps no row */
    if( !nref )
      Remove_Row( cmnd_store, &iter_ne );
    else
    {
      /* A requested electric near field keeps its NE row */
    }
    if( !nrhf )
      Remove_Row( cmnd_store, &iter_nh );
    else
    {
      /* A requested magnetic near field keeps its NH row */
    }

    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New near field row to create */
      card_editor_title_clear( nearfield_command );

      /* The new near field gains its rows once a write accepts them */
      card_row_forget( &iter_ne );
      card_row_forget( &iter_nh );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );
      label = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a command row (NE/NH) */
      /* Get selected row */
      card_row_open( nearfield_command, cmnd_treeview, cmnd_store, &iter_ne,
                    name );
      iter_nh = iter_ne;

      /* Get data from command editor */
      Get_Command_Data( cmnd_store, &iter_ne, iv, fv );

      /* Write int data to the command editor (I2-I4); show expressions */
      for( idi = SPIN_COL_I2; idi <= SPIN_COL_I4; idi++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(nearfield_editor_builder, ispin[idi-SPIN_COL_I2]) );
        expr_edit_write_field(spin, (gdouble)iv[idi], cmnd_edit_iexprs[idi]);
      }

      /* Write float data to the command editor; F1-F6 have shadow columns */
      for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
      {
        spin = GTK_SPIN_BUTTON(
            Builder_Get_Object(nearfield_editor_builder, fspin[idf]) );
        expr_edit_write_field(spin, fv[idf], cmnd_edit_fexprs[idf]);
      }

      /* Set radio buttons */
      if( iv[SPIN_COL_I1] == 0 ) /* Rectangular coordinates */
      {
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              nearfield_editor_builder, "nearfield_rect_radiobutton") );
        gtk_toggle_button_set_active( toggle, TRUE );
      }
      else
      {
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              nearfield_editor_builder, "nearfield_sph_radiobutton") );
        gtk_toggle_button_set_active( toggle, TRUE );
      }

      /* Set check buttons */
      if( strcmp(name, "NE") == 0 )
      {
        nref = TRUE; nrhf = FALSE;

        /* An edited NE card owns no NH row */
        card_row_forget( &iter_nh );
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              nearfield_editor_builder, "nearfield_ne_checkbutton") );
        gtk_toggle_button_set_active( toggle, TRUE );

        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              nearfield_editor_builder, "nearfield_nh_checkbutton") );
        gtk_toggle_button_set_active( toggle, FALSE );
      }

      if( strcmp(name, "NH") == 0 )
      {
        nrhf = TRUE; nref = FALSE;

        /* An edited NH card owns no NE row */
        card_row_forget( &iter_ne );
        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              nearfield_editor_builder, "nearfield_nh_checkbutton") );
        gtk_toggle_button_set_active( toggle, TRUE );

        toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
              nearfield_editor_builder, "nearfield_ne_checkbutton") );
        gtk_toggle_button_set_active( toggle, FALSE );
      }

      label = TRUE;
      break;

    case EDITOR_CANCEL: /* Cancel near field editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_ne );
      Remove_Row( cmnd_store, &iter_nh );
      save_data = busy = FALSE;
      return;

    case NEARFIELD_NE_CKBUTTON: /* E-field check button toggled */
      /* The NE row follows the E field check button once a save accepts it */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            nearfield_editor_builder, "nearfield_ne_checkbutton") );
      nref = gtk_toggle_button_get_active( toggle );
      save_data = TRUE;
      break;

    case NEARFIELD_NH_CKBUTTON: /* H-field check button toggled */
      /* The NH row follows the H field check button once a save accepts it */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            nearfield_editor_builder, "nearfield_nh_checkbutton") );
      nrhf = gtk_toggle_button_get_active( toggle );
      save_data = TRUE;
      break;

    case COMMAND_RDBUTTON: /* Radio button toggled */
      /* Test rectangular coordinates radio button */
      toggle = GTK_TOGGLE_BUTTON( Builder_Get_Object(
            nearfield_editor_builder, "nearfield_rect_radiobutton") );
      if( gtk_toggle_button_get_active(toggle) )
        iv[SPIN_COL_I1] = 0; /* Rectangular */
      else
        iv[SPIN_COL_I1] = 1; /* Spherical */
      save_data = label = TRUE;
      break;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Set labels according to coordinate type */
  if( label )
  {
    if( iv[SPIN_COL_I1] == 0 ) /* Rectangular coordinates */
    {
      gchar *text[NF_LABELS] =
      {
        _("Points in X-axis"),
        _("Points in Y-axis"),
        _("Points in Z-axis"),
        _("First Point X (m)"),
        _("First Point Y (m)"),
        _("First Point Z (m)"),
        _("Increment in X (m)"),
        _("Increment in Y (m)"),
        _("Increment in Z (m)")
      };
      Set_Labels( nearfield_editor_builder, labels, text, NF_LABELS );
    }
    else /* Spherical coordinates */
    {
      gchar *text[NF_LABELS] =
      {
        _("Points along R"),
        _("Points along Phi"),
        _("Points along Theta"),
        _("First Point R (m)"),
        _("First Point Phi"),
        _("First Point Theta"),
        _("Increment in R (m)"),
        _("Increment in Phi"),
        _("Increment in Theta")
      };
      Set_Labels( nearfield_editor_builder, labels, text, NF_LABELS );
      label = FALSE;
    }

  } /* if( label ) */

  /* Read int data from the command editor; capture expression text */
  for( idi = SPIN_COL_I2; idi <= SPIN_COL_I4; idi++ )
  {
    gdouble val = 0.0;

    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(nearfield_editor_builder, ispin[idi-SPIN_COL_I2]) );
    expr_edit_save_field(spin, &val, cmnd_edit_iexprs[idi], EXPR_FIELD_LEN);
    iv[idi] = (gint)val;
  }

  /* Read float data from the command editor; capture expression text */
  for( idf = SPIN_COL_F1; idf <= SPIN_COL_F6; idf++ )
  {
    spin = GTK_SPIN_BUTTON(
        Builder_Get_Object(nearfield_editor_builder, fspin[idf]) );
    expr_edit_save_field(spin, &fv[idf], cmnd_edit_fexprs[idf], EXPR_FIELD_LEN);
  }

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &nearfield_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Nearfield_Command() */

/*------------------------------------------------------------------------*/

/* Kernel_Command()
 *
 * Edits the Kernel command (EK card) parameters
 */

  void
Kernel_Command( int action )
{
  /* For testing check button */
  GtkCheckButton *ckbutton;

  /* For reading/writing to EK row */
  static GtkTreeIter iter_ek;

  /* Thin wire kernel status */
  static int ek = 0;

  /* Expression the EK field carries, "" when plain numeric */
  static gchar ek_expr[1][EXPR_FIELD_LEN];

  /* Check button writing the EK field */
  static const char *ek_buttons[] = { "kernel_checkbutton" };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, kernel_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &kernel_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* Set EK card data, inserting its row when it holds none */
    command_row_insert_missing( &iter_ek, "EK" );
    if( gtk_list_store_iter_is_valid(cmnd_store, &iter_ek) )
    {
      /* Clear the row, an unreadable card's raw text included */
      Zero_Store(cmnd_store, &iter_ek, CMND_NUM_COLS, CMND_COL_I1, -1);

      /* Set extended kernel data and the expression it carries */
      gtk_list_store_set(
          cmnd_store, &iter_ek, CMND_COL_I1, ek, -1 );
      expr_edit_write_exprs( cmnd_store, &iter_ek, CMND_COL_EI1, ek_expr, 1 );
      nec2_editor_mark_dirty();
    }
    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New kernel row to create */
      card_editor_title_clear( kernel_command );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_ek );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );

      /* A new card starts with a plain field */
      ek_expr[0][0] = '\0';
      expr_edit_protect_widgets( kernel_editor_builder, ek_buttons, 1, ek_expr[0] );
      save_data = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a command row (EK) */
      /* Get selected row */
      card_row_open(
          kernel_command, cmnd_treeview, cmnd_store, &iter_ek, name );

      /* Get data from command editor */
      if( gtk_list_store_iter_is_valid(cmnd_store, &iter_ek) )
      {
        gtk_tree_model_get(GTK_TREE_MODEL(cmnd_store), &iter_ek, CMND_COL_I1,
                           &ek, -1);
        expr_edit_read_exprs( cmnd_store, &iter_ek, CMND_COL_EI1, ek_expr, 1 );
      }

      /* Set the kernel check button */
      ckbutton = GTK_CHECK_BUTTON( Builder_Get_Object(
            kernel_editor_builder, "kernel_checkbutton") );
      if( ek == 0 )
        gtk_toggle_button_set_active(
            GTK_TOGGLE_BUTTON(ckbutton), TRUE );
      else
        gtk_toggle_button_set_active(
            GTK_TOGGLE_BUTTON(ckbutton), FALSE );

      /* Gray out the check button while the EK field carries an expression */
      expr_edit_protect_widgets( kernel_editor_builder, ek_buttons, 1, ek_expr[0] );

      break;

    case EDITOR_CANCEL: /* Cancel kernel editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_ek );
      save_data = busy = FALSE;
      return;

    case COMMAND_CKBUTTON: /* Some check button changed in editor window */
      /* Set kernel status according to checkbutton */
      ckbutton = GTK_CHECK_BUTTON( Builder_Get_Object(
            kernel_editor_builder, "kernel_checkbutton") );
      if( gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ckbutton)) )
        ek = 0;
      else
        ek = -1;
      save_data = TRUE;

  } /* switch( action ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &kernel_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Kernel_Command() */

/*------------------------------------------------------------------------*/

/* Intrange_Command()
 *
 * Edits the Interaction Approx Range command (KH card) parameters
 */

  void
Intrange_Command( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to KH row */
  static GtkTreeIter iter_kh;

  /* Interaction Approx range */
  static gdouble kh;

  /* Expression the KH range carries, "" when plain numeric */
  static gchar kh_expr[1][EXPR_FIELD_LEN];

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, intrange_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &intrange_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    deck_card_fields_t fields = { .fv = { kh } };

    /* Set KH card data, inserting its row when it holds none; a refused
     * card keeps the editor open, its edits unapplied */
    if( !command_row_admit(card_editor_of("KH"), cmnd_store, &iter_kh, "KH",
          fields) )
    {
      save_data = busy = FALSE;
      return;
    }

    /* Clear the row, an unreadable card's raw text included */
    Zero_Store(cmnd_store, &iter_kh, CMND_NUM_COLS, CMND_COL_I1, -1);

    /* Set range data and the expression it carries */
    gtk_list_store_set(
        cmnd_store, &iter_kh, CMND_COL_F1, kh, -1 );
    expr_edit_write_exprs( cmnd_store, &iter_kh, CMND_COL_EF1, kh_expr, 1 );
    nec2_editor_mark_dirty();
    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New inter approx range row to create */
      card_editor_title_clear( intrange_command );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_kh );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );

      /* A new card starts with a plain range */
      spin = GTK_SPIN_BUTTON( Builder_Get_Object(
            intrange_editor_builder, "intrange_wlen_spinbutton") );
      expr_edit_write_field( spin, kh, "" );
      break;

    case EDITOR_EDIT:  /* Edit a command row (KH) */
      /* Get selected row */
      card_row_open( intrange_command, cmnd_treeview, cmnd_store, &iter_kh,
                    name );

      /* Get data from command editor */
      if( gtk_list_store_iter_is_valid(cmnd_store, &iter_kh) )
      {
        gtk_tree_model_get(
            GTK_TREE_MODEL(cmnd_store),
            &iter_kh, CMND_COL_F1, &kh, -1 );
        expr_edit_read_exprs( cmnd_store, &iter_kh, CMND_COL_EF1, kh_expr, 1 );
      }

      /* Set range data to command editor, showing its expression if any */
      spin = GTK_SPIN_BUTTON( Builder_Get_Object(
            intrange_editor_builder, "intrange_wlen_spinbutton") );
      expr_edit_write_field( spin, kh, kh_expr[0] );

      break;

    case EDITOR_CANCEL: /* Cancel inter range editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_kh );
      save_data = busy = FALSE;
      return;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Get range data and its expression from editor */
  spin = GTK_SPIN_BUTTON( Builder_Get_Object
      (intrange_editor_builder, "intrange_wlen_spinbutton") );
  expr_edit_save_field( spin, &kh, kh_expr[0], EXPR_FIELD_LEN );

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &intrange_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Intrange_Command() */

/*------------------------------------------------------------------------*/

/* Execute_Command()
 *
 * Edits the Execute command (XQ card) parameters
 */

  void
Execute_Command( int action )
{
  /* For reading/writing to XQ row */
  static GtkTreeIter iter_xq;
  int idx;

  /* Execute command status */
  static int xq = 0;

  /* Expression the XQ field carries, "" when plain numeric */
  static gchar xq_expr[1][EXPR_FIELD_LEN];

  /* Command data radio buttons */
#define XQ_RDBTN 4
  static gchar *rdbutton[XQ_RDBTN] =
  {
    "execute_none_radiobutton",
    "execute_xz_radiobutton",
    "execute_yz_radiobutton",
    "execute_both_radiobutton"
  };

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */


  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, execute_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &execute_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    /* Set XQ card data, inserting its row when it holds none */
    command_row_insert_missing( &iter_xq, "XQ" );
    if( gtk_list_store_iter_is_valid(cmnd_store, &iter_xq) )
    {
      /* Clear the row, an unreadable card's raw text included */
      Zero_Store(cmnd_store, &iter_xq, CMND_NUM_COLS, CMND_COL_I1, -1);

      /* Set execute data and the expression it carries */
      gtk_list_store_set(
          cmnd_store, &iter_xq, CMND_COL_I1, xq, -1 );
      expr_edit_write_exprs( cmnd_store, &iter_xq, CMND_COL_EI1, xq_expr, 1 );
      nec2_editor_mark_dirty();
    }
    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New execute row to create */
      card_editor_title_clear( execute_command );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_xq );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );

      /* A new card starts with a plain field */
      xq_expr[0][0] = '\0';
      expr_edit_protect_widgets( execute_editor_builder,
          (const char **)rdbutton, XQ_RDBTN, xq_expr[0] );
      save_data = TRUE;
      break;

    case EDITOR_EDIT:  /* Edit a command row (XQ) */
      /* Get selected row */
      card_row_open(
          execute_command, cmnd_treeview, cmnd_store, &iter_xq, name );

      /* Get data from command editor */
      if( gtk_list_store_iter_is_valid(cmnd_store, &iter_xq) )
      {
        gtk_tree_model_get(GTK_TREE_MODEL(cmnd_store), &iter_xq, CMND_COL_I1,
                           &xq, -1);
        expr_edit_read_exprs( cmnd_store, &iter_xq, CMND_COL_EI1, xq_expr, 1 );
      }

      /* Set radio button in command editor */
      card_radio_activate( execute_editor_builder, rdbutton, XQ_RDBTN, 0,
          "XQ I1", xq );

      /* Gray out the radio buttons while the XQ field carries an expression */
      expr_edit_protect_widgets( execute_editor_builder,
          (const char **)rdbutton, XQ_RDBTN, xq_expr[0] );
      break;

    case EDITOR_CANCEL: /* Cancel execute editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_xq );
      save_data = busy = FALSE;
      return;

    case COMMAND_RDBUTTON: /* Radio button toggled */
      /* Get active radio button in command editor */
      for( idx = 0; idx < XQ_RDBTN; idx++ )
        if( gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(
                Builder_Get_Object(execute_editor_builder, rdbutton[idx]))) )
          break;
      xq = idx;
      save_data = TRUE;

  } /* switch( action ) */

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &execute_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Execute_Command() */

/*------------------------------------------------------------------------*/

/* Zo_Command()
 *
 * Edits the Transmission Line Zo Command (ZO card) parameters
 */

  void
Zo_Command( int action )
{
  /* For looking up spinbuttons */
  GtkSpinButton *spin;

  /* For reading/writing to ZO row */
  static GtkTreeIter iter_zo;

  /* Tx Line Impedance */
  static gint zo;

  /* Expression the Z0 impedance carries, "" when plain numeric */
  static gchar zo_expr[1][EXPR_FIELD_LEN];

  /* Impedance the spin button holds */
  gdouble impedance;

  /* Card (row) name */
  gchar name[3];

  static gboolean
    save_data = FALSE, /* Enable saving of editor data */
    busy      = FALSE; /* Block callbacks. Must be a better way to do this? */

  /* Block callbacks. (Should be a better way to do this) */
  if( Give_Up( &busy, zo_command) ) return;

  /* Quit if forced quit flag set (treeview row removed) */
  if( isFlagSet(EDITOR_QUIT) )
  {
    ClearFlag( EDITOR_QUIT );
    save_data = busy = FALSE;
    Gtk_Widget_Destroy( &zo_command );
    return;
  }

  /* Save data to nec2 editor if appropriate */
  if( (action == EDITOR_APPLY) || ((action == EDITOR_NEW) && save_data) ||
      (action == EDITOR_OK) )
  {
    deck_card_fields_t fields = { .iv = { zo } };

    /* Set Z0 card data, inserting its row when it holds none; a refused
     * card keeps the editor open, its edits unapplied */
    if( !command_row_admit(card_editor_of(cmnd_mnemonic(Z0)), cmnd_store,
          &iter_zo, cmnd_mnemonic(Z0), fields) )
    {
      save_data = busy = FALSE;
      return;
    }

    /* Clear the row, an unreadable card's raw text included */
    Zero_Store(cmnd_store, &iter_zo, CMND_NUM_COLS, CMND_COL_I1, -1);

    /* Set impedance data and the expression it carries */
    gtk_list_store_set(
        cmnd_store, &iter_zo, CMND_COL_I1, zo, -1 );
    expr_edit_write_exprs( cmnd_store, &iter_zo, CMND_COL_EI1, zo_expr, 1 );
    nec2_editor_mark_dirty();
    save_data = FALSE;
  } /* Save on Apply, OK, or New with unapplied edits */

  /* Respond to user action */
  switch( action )
  {
    case EDITOR_NEW: /* New Z0 row to create */
      card_editor_title_clear( zo_command );

      /* The new card gains its row once a write accepts it */
      card_row_forget( &iter_zo );

      /* Scroll tree view to bottom */
      gtk_adjustment_set_value( cmnd_adjustment,
          gtk_adjustment_get_upper(cmnd_adjustment) -
          gtk_adjustment_get_page_size(cmnd_adjustment) );

      /* A new card starts with a plain impedance */
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(zo_editor_builder, "zo_spinbutton") );
      expr_edit_write_field( spin, (gdouble)zo, "" );
      break;

    case EDITOR_EDIT:  /* Edit a command row (Z0) */
      /* Get selected row */
      card_row_open( zo_command, cmnd_treeview, cmnd_store, &iter_zo, name );

      /* Get data from command editor */
      if( gtk_list_store_iter_is_valid(cmnd_store, &iter_zo) )
      {
        gtk_tree_model_get(GTK_TREE_MODEL(cmnd_store), &iter_zo, CMND_COL_I1, &zo, -1);
        expr_edit_read_exprs( cmnd_store, &iter_zo, CMND_COL_EI1, zo_expr, 1 );
      }

      /* Set impedance data to command editor, showing its expression if any */
      spin = GTK_SPIN_BUTTON(
          Builder_Get_Object(zo_editor_builder, "zo_spinbutton") );
      expr_edit_write_field( spin, (gdouble)zo, zo_expr[0] );

      break;

    case EDITOR_CANCEL: /* Cancel inter range editor */
      /* Remove card(s) */
      Remove_Row( cmnd_store, &iter_zo );
      save_data = busy = FALSE;
      return;

    case EDITOR_DATA: /* Some data changed in editor window */
      save_data = TRUE;

  } /* switch( action ) */

  /* Get impedance data and its expression from editor */
  spin = GTK_SPIN_BUTTON(
      Builder_Get_Object(zo_editor_builder, "zo_spinbutton") );
  expr_edit_save_field( spin, &impedance, zo_expr[0], EXPR_FIELD_LEN );
  zo = (gint)impedance;

  busy = FALSE;

  /* Close the editor once OK has written its rows */
  if( action == EDITOR_OK )
    Gtk_Widget_Destroy( &zo_command );
  else
  {
    /* Other actions leave the editor open */
  }

} /* Zo_Command() */

/*------------------------------------------------------------------------*/
