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

#include "expr_edit.h"
#include "sy_expr.h"
#include "shared.h"
#include <string.h>

/*------------------------------------------------------------------------*/

/* expr_edit_field_protected()
 *
 * Returns TRUE when expr contains active expression text.
 * Empty string "" indicates no expression — field is plain numeric.
 */
gboolean
expr_edit_field_protected( const gchar *expr )
{
  return (expr != NULL) && (expr[0] != '\0');
}

/*------------------------------------------------------------------------*/

/* expr_spin_input_cb()
 *
 * GTK "input" signal handler for expression-aware spinbuttons.
 * Called when GTK converts entry text to a numeric value (e.g. during
 * gtk_spin_button_update).  Evaluates expression text via sy_evaluate
 * so GTK receives the correct numeric value instead of a failed strtod
 * parse.  A refused expression keeps its text and the field's value.
 * An expression evaluating outside the field's range keeps its text and
 * gives the field the nearest value in the range, so the card's checks,
 * which read the text, judge the value typed.  A new expression leaving
 * the field's value as it was still signals a change to the field's editor.
 * Returns FALSE for plain numbers to let GTK handle normally.
 */
static gint
expr_spin_input_cb( GtkSpinButton *spin,
    gdouble *new_val, gpointer data )
{
  const gchar *text = gtk_entry_get_text(GTK_ENTRY(spin));

  if( sy_is_expression(text) )
  {
    gchar *messages = sy_evaluate_collect(text, new_val);
    gboolean unsignaled = FALSE;

    /* A refused expression keeps the field's value, so the field shows
     * what was typed and its card check lists the evaluator's messages */
    if( messages != NULL )
    {
      *new_val = gtk_spin_button_get_value(spin);
      g_free(messages);
    }
    else
    {
      gdouble lower, upper;

      /* GTK answers a value outside the range by signaling a change, and
       * the change handler updates the field, which holds the expression
       * still, so the update would never end */
      gtk_spin_button_get_range(spin, &lower, &upper);
      *new_val = CLAMP(*new_val, lower, upper);

      unsignaled = dl_feq(*new_val, gtk_spin_button_get_value(spin)) &&
        (g_strcmp0(text, g_object_get_data(G_OBJECT(spin), "expr-text")) != 0);
    }

    /* Update stored expression copy to match current entry text,
     * so the output handler displays the latest user-typed expression */
    g_object_set_data_full(G_OBJECT(spin), "expr-text",
        g_strdup(text), g_free);

    /* GTK signals a changed value alone, while the editor has to read a new
     * expression too.  The change handler's own update finds this text
     * stored, which ends the signaling */
    if( unsignaled )
      g_signal_emit_by_name(spin, "value-changed");
    else
    {
      /* GTK signals the changed value, or the field held this text before */
    }

    return TRUE;
  }

  /* Plain number: clear stored expression so the output handler does
   * not restore a stale expression over the newly typed number */
  g_object_set_data(G_OBJECT(spin), "expr-text", NULL);

  return FALSE;
}

/*------------------------------------------------------------------------*/

/* expr_spin_output_cb()
 *
 * GTK "output" signal handler for expression-aware spinbuttons.
 * Called when GTK converts a numeric value to display text.  When an
 * expression is active, sets the entry text to the expression string
 * and returns TRUE to suppress GTK's default numeric formatting.
 */
static gboolean
expr_spin_output_cb( GtkSpinButton *spin, gpointer data )
{
  const gchar *expr =
    (const gchar *)g_object_get_data(G_OBJECT(spin), "expr-text");

  if( (expr != NULL) && (expr[0] != '\0') )
  {
    gtk_entry_set_text(GTK_ENTRY(spin), expr);
    return TRUE;
  }

  return FALSE;
}

/*------------------------------------------------------------------------*/

/**
 * expr_edit_field_attach() - let a spin button hold an SY expression
 * @spin: a card editor field showing a card field
 *
 * Connects the input and output handlers once per widget, so the field
 * evaluates typed expression text and shows it in place of its value, and
 * turns numeric mode off, so the field takes an expression's characters.
 */
void
expr_edit_field_attach( GtkSpinButton *spin )
{
  if( !g_object_get_data(G_OBJECT(spin), "expr-connected") )
  {
    gtk_spin_button_set_numeric(spin, FALSE);
    g_signal_connect(spin, "input",
        G_CALLBACK(expr_spin_input_cb), NULL);
    g_signal_connect(spin, "output",
        G_CALLBACK(expr_spin_output_cb), NULL);
    g_object_set_data(G_OBJECT(spin), "expr-connected",
        GINT_TO_POINTER(TRUE));
  }
  else
  {
    /* An earlier call connected the handlers */
  }
}

/*------------------------------------------------------------------------*/

/* expr_edit_write_field()
 *
 * Populates a spin button for display.  Attaches its expression handlers
 * through expr_edit_field_attach() to prevent gtk_spin_button_update from
 * destroying expression text via strtod.  When an expression is active,
 * shows the expression text.  When plain numeric, sets the value normally.
 */
void
expr_edit_write_field( GtkSpinButton *spin,
    gdouble value, const gchar *expr )
{
  expr_edit_field_attach(spin);

  if( expr_edit_field_protected(expr) )
  {
    /* Store a copy of expression text for the output handler */
    g_object_set_data_full(G_OBJECT(spin), "expr-text",
        g_strdup(expr), g_free);
    gtk_entry_set_text(GTK_ENTRY(spin), expr);
  }
  else
  {
    /* Clear stored expression; output handler will return FALSE
     * and let GTK format the numeric value normally */
    g_object_set_data(G_OBJECT(spin), "expr-text", NULL);
    gtk_spin_button_set_value(spin, value);
  }
}

/*------------------------------------------------------------------------*/

/* expr_edit_save_field()
 *
 * Reads the spin button text on apply.  Detects whether the user typed
 * a plain number or an expression, evaluates accordingly, and reports
 * both the numeric value and the expression text (or "" for plain).
 * A refused expression reports the value the field kept.
 */
gboolean
expr_edit_save_field( GtkSpinButton *spin,
    gdouble *value, gchar *expr_out, gsize sz )
{
  const gchar *text = gtk_entry_get_text(GTK_ENTRY(spin));

  if( sy_is_expression(text) )
  {
    gchar *messages = sy_evaluate_collect(text, value);

    if( messages != NULL )
    {
      /* Preserve the failed expression text so the user can see and fix it.
       * Report the value the field kept, so the card's checks judge no
       * number the user never typed; the card check lists the evaluator's
       * messages at the field. */
      g_free(messages);
      g_strlcpy(expr_out, text, sz);
      *value = gtk_spin_button_get_value(spin);
      return FALSE;
    }
    g_strlcpy(expr_out, text, sz);
  }
  else
  {
    *value = Strtod((char *)text, NULL);
    expr_out[0] = '\0';
  }

  return TRUE;
}

/*------------------------------------------------------------------------*/

/* expr_edit_read_exprs()
 *
 * Loads shadow expression column text into a caller-allocated array.
 * Empty string in a column means the corresponding field is plain numeric.
 */
void
expr_edit_read_exprs( GtkListStore *store, GtkTreeIter *iter,
    gint first_ecol, gchar exprs[][EXPR_FIELD_LEN], gint count )
{
  gint col, idx;
  gchar *text = NULL;

  for( idx = 0; idx < count; idx++ )
  {
    col = first_ecol + idx;
    gtk_tree_model_get(GTK_TREE_MODEL(store), iter, col, &text, -1);

    if( text != NULL )
    {
      g_strlcpy(exprs[idx], text, EXPR_FIELD_LEN);
      g_free(text);
      text = NULL;
    }
    else
    {
      exprs[idx][0] = '\0';
    }
  }
}

/*------------------------------------------------------------------------*/

/* expr_edit_write_exprs()
 *
 * Persists the expression text array back to shadow columns.
 * Writes "" to clear a column when the field reverted to plain numeric.
 */
void
expr_edit_write_exprs( GtkListStore *store, GtkTreeIter *iter,
    gint first_ecol, gchar exprs[][EXPR_FIELD_LEN], gint count )
{
  gint col, idx;

  for( idx = 0; idx < count; idx++ )
  {
    col = first_ecol + idx;
    gtk_list_store_set(store, iter, col, exprs[idx], -1);
  }
}

/*------------------------------------------------------------------------*/

/* expr_edit_protect_widgets()
 *
 * Grays out a group of widgets when the controlling field carries an
 * expression.  Sets tooltip to EXPR_TOOLTIP when protected, clears it
 * when plain numeric.
 */
void
expr_edit_protect_widgets( GtkBuilder *builder,
    const char *names[], int count, const char *expr )
{
  gboolean sens = !expr_edit_field_protected(expr);
  int i;

  for( i = 0; i < count; i++ )
  {
    GtkWidget *w = Builder_Get_Object(builder, (gchar *)names[i]);
    gtk_widget_set_sensitive(w, sens);
    gtk_widget_set_tooltip_text(w, sens ? NULL : EXPR_TOOLTIP);
  }
}

/*------------------------------------------------------------------------*/

