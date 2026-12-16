/*
 * deck_problem_ui_marks.c - the marks deck problems give card editor fields
 *
 * A card editor field showing a card field a problem names takes its
 * severity's outline and an icon whose tooltip holds the problem texts, as an
 * IDE underlines a diagnostic's source span and shows its text on hover.
 */

#include <string.h>

#include "deck_problem_ui_internal.h"
#include "../shared.h"
#include "../sy_expr.h"

/* Card editor fields showing the card fields of one mnemonic's cards, in the
 * card editor card_editor_of() names for the mnemonic */
typedef struct
{
  const char *mnemonic;

  /* Builder id of the field showing each card field; NULL where the editor
   * shows a card field through no single field, eg a radio button set */
  const char *widget[DECK_FIELD_COUNT];
} card_field_widgets_t;

/* Problems naming one card field: the most severe one's severity and every
 * text, a blank line apart; text is NULL while no problem names the field */
typedef struct
{
  deck_severity_t severity;
  GString        *text;
} field_problems_t;

/* Fields each card editor shows its cards' fields in, NULL-mnemonic
 * terminated */
static const card_field_widgets_t card_field_widgets[] =
{
  { .mnemonic = "GW",
    .widget = {
      [DECK_FIELD_I1] = "wire_tagnum_spinbutton",
      [DECK_FIELD_I2] = "wire_numseg_spinbutton",
      [DECK_FIELD_F1] = "wire_x1_spinbutton",
      [DECK_FIELD_F2] = "wire_y1_spinbutton",
      [DECK_FIELD_F3] = "wire_z1_spinbutton",
      [DECK_FIELD_F4] = "wire_x2_spinbutton",
      [DECK_FIELD_F5] = "wire_y2_spinbutton",
      [DECK_FIELD_F6] = "wire_z2_spinbutton",
      [DECK_FIELD_F7] = "wire_dia_spinbutton" } },

  /* A taper's GC card shows in the wire editor of the GW card it follows */
  { .mnemonic = "GC",
    .widget = {
      [DECK_FIELD_F1] = "wire_rlen_spinbutton",
      [DECK_FIELD_F2] = "wire_dia1_spinbutton",
      [DECK_FIELD_F3] = "wire_dian_spinbutton" } },
  { .mnemonic = "GA",
    .widget = {
      [DECK_FIELD_I1] = "arc_tagnum_spinbutton",
      [DECK_FIELD_I2] = "arc_numseg_spinbutton",
      [DECK_FIELD_F1] = "arc_rad_spinbutton",
      [DECK_FIELD_F2] = "arc_end1_spinbutton",
      [DECK_FIELD_F3] = "arc_end2_spinbutton",
      [DECK_FIELD_F4] = "arc_dia_spinbutton" } },
  { .mnemonic = "GH",
    .widget = {
      [DECK_FIELD_I1] = "helix_tagnum_spinbutton",
      [DECK_FIELD_I2] = "helix_numseg_spinbutton",
      [DECK_FIELD_F1] = "helix_tspace_spinbutton",
      [DECK_FIELD_F2] = "helix_len_spinbutton",
      [DECK_FIELD_F3] = "helix_radxzo_spinbutton",
      [DECK_FIELD_F4] = "helix_radyzo_spinbutton",
      [DECK_FIELD_F5] = "helix_radxzhl_spinbutton",
      [DECK_FIELD_F6] = "helix_radyzhl_spinbutton",
      [DECK_FIELD_F7] = "helix_dia_spinbutton" } },

  /* The patch editor shows an SP or SM card's corners and an SM card's
   * patch counts, and the further corners of the SC card following it */
  { .mnemonic = "SP",
    .widget = {
      [DECK_FIELD_F1] = "patch_x1_spinbutton",
      [DECK_FIELD_F2] = "patch_y1_spinbutton",
      [DECK_FIELD_F3] = "patch_z1_spinbutton",
      [DECK_FIELD_F4] = "patch_x2_spinbutton",
      [DECK_FIELD_F5] = "patch_y2_spinbutton",
      [DECK_FIELD_F6] = "patch_z2_spinbutton" } },
  { .mnemonic = "SM",
    .widget = {
      [DECK_FIELD_I1] = "patch_nx_spinbutton",
      [DECK_FIELD_I2] = "patch_ny_spinbutton",
      [DECK_FIELD_F1] = "patch_x1_spinbutton",
      [DECK_FIELD_F2] = "patch_y1_spinbutton",
      [DECK_FIELD_F3] = "patch_z1_spinbutton",
      [DECK_FIELD_F4] = "patch_x2_spinbutton",
      [DECK_FIELD_F5] = "patch_y2_spinbutton",
      [DECK_FIELD_F6] = "patch_z2_spinbutton" } },
  { .mnemonic = "SC",
    .widget = {
      [DECK_FIELD_F1] = "patch_x3_spinbutton",
      [DECK_FIELD_F2] = "patch_y3_spinbutton",
      [DECK_FIELD_F3] = "patch_z3_spinbutton",
      [DECK_FIELD_F4] = "patch_x4_spinbutton",
      [DECK_FIELD_F5] = "patch_y4_spinbutton",
      [DECK_FIELD_F6] = "patch_z4_spinbutton" } },

  /* The transform editor's start field shows F7, which holds a GM card's
   * first tag */
  { .mnemonic = "GM",
    .widget = {
      [DECK_FIELD_I1] = "transform_taginc_spinbutton",
      [DECK_FIELD_I2] = "transform_new_spinbutton",
      [DECK_FIELD_F1] = "transform_rx_spinbutton",
      [DECK_FIELD_F2] = "transform_ry_spinbutton",
      [DECK_FIELD_F3] = "transform_rz_spinbutton",
      [DECK_FIELD_F4] = "transform_mx_spinbutton",
      [DECK_FIELD_F5] = "transform_my_spinbutton",
      [DECK_FIELD_F6] = "transform_mz_spinbutton",
      [DECK_FIELD_F7] = "transform_start_spinbutton" } },
  { .mnemonic = "GX",
    .widget = {
      [DECK_FIELD_I1] = "reflect_taginc_spinbutton" } },
  { .mnemonic = "GS",
    .widget = {
      [DECK_FIELD_I1] = "scale_from_spinbutton",
      [DECK_FIELD_I2] = "scale_to_spinbutton",
      [DECK_FIELD_F1] = "scale_factor_spinbutton" } },
  { .mnemonic = "GR",
    .widget = {
      [DECK_FIELD_I1] = "cylinder_taginc_spinbutton",
      [DECK_FIELD_I2] = "cylinder_total_spinbutton" } },
  { .mnemonic = "EX",
    .widget = {
      [DECK_FIELD_I2] = "excitation_i2_spinbutton",
      [DECK_FIELD_I3] = "excitation_i3_spinbutton",
      [DECK_FIELD_F1] = "excitation_f1_spinbutton",
      [DECK_FIELD_F2] = "excitation_f2_spinbutton",
      [DECK_FIELD_F3] = "excitation_f3_spinbutton",
      [DECK_FIELD_F4] = "excitation_f4_spinbutton",
      [DECK_FIELD_F5] = "excitation_f5_spinbutton",
      [DECK_FIELD_F6] = "excitation_f6_spinbutton" } },

  /* The frequency editor's end field shows the last frequency F2 states or
   * steps to */
  { .mnemonic = "FR",
    .widget = {
      [DECK_FIELD_F1] = "frequency_start_spinbutton",
      [DECK_FIELD_F2] = "frequency_end_spinbutton" } },
  /* The ground editor's other fields show GN's F3 to F6 or the GD card's
   * fields as the radial count selects, so no fixed field shows them */
  { .mnemonic = "GN",
    .widget = {
      [DECK_FIELD_I2] = "ground_nrad_spinbutton",
      [DECK_FIELD_F1] = "ground_diel1_spinbutton",
      [DECK_FIELD_F2] = "ground_res1_spinbutton" } },
  { .mnemonic = "GD",
    .widget = {
      [DECK_FIELD_F1] = "ground2_diel_spinbutton",
      [DECK_FIELD_F2] = "ground2_res_spinbutton",
      [DECK_FIELD_F3] = "ground2_dist_spinbutton",
      [DECK_FIELD_F4] = "ground2_below_spinbutton" } },
  { .mnemonic = "RP",
    .widget = {
      [DECK_FIELD_I2] = "radiation_i2_spinbutton",
      [DECK_FIELD_I3] = "radiation_i3_spinbutton",
      [DECK_FIELD_F1] = "radiation_f1_spinbutton",
      [DECK_FIELD_F2] = "radiation_f2_spinbutton",
      [DECK_FIELD_F3] = "radiation_f3_spinbutton",
      [DECK_FIELD_F4] = "radiation_f4_spinbutton",
      [DECK_FIELD_F5] = "radiation_f5_spinbutton",
      [DECK_FIELD_F6] = "radiation_f6_spinbutton" } },
  { .mnemonic = "LD",
    .widget = {
      [DECK_FIELD_I2] = "loading_i2_spinbutton",
      [DECK_FIELD_I3] = "loading_i3_spinbutton",
      [DECK_FIELD_I4] = "loading_i4_spinbutton",
      [DECK_FIELD_F1] = "loading_f1_spinbutton",
      [DECK_FIELD_F2] = "loading_f2_spinbutton",
      [DECK_FIELD_F3] = "loading_f3_spinbutton" } },
  { .mnemonic = "NT",
    .widget = {
      [DECK_FIELD_I1] = "network_i1_spinbutton",
      [DECK_FIELD_I2] = "network_i2_spinbutton",
      [DECK_FIELD_I3] = "network_i3_spinbutton",
      [DECK_FIELD_I4] = "network_i4_spinbutton",
      [DECK_FIELD_F1] = "network_f1_spinbutton",
      [DECK_FIELD_F2] = "network_f2_spinbutton",
      [DECK_FIELD_F3] = "network_f3_spinbutton",
      [DECK_FIELD_F4] = "network_f4_spinbutton",
      [DECK_FIELD_F5] = "network_f5_spinbutton",
      [DECK_FIELD_F6] = "network_f6_spinbutton" } },
  { .mnemonic = "TL",
    .widget = {
      [DECK_FIELD_I1] = "txline_i1_spinbutton",
      [DECK_FIELD_I2] = "txline_i2_spinbutton",
      [DECK_FIELD_I3] = "txline_i3_spinbutton",
      [DECK_FIELD_I4] = "txline_i4_spinbutton",
      [DECK_FIELD_F1] = "txline_f1_spinbutton",
      [DECK_FIELD_F2] = "txline_f2_spinbutton",
      [DECK_FIELD_F3] = "txline_f3_spinbutton",
      [DECK_FIELD_F4] = "txline_f4_spinbutton",
      [DECK_FIELD_F5] = "txline_f5_spinbutton",
      [DECK_FIELD_F6] = "txline_f6_spinbutton" } },

  /* The near field editor shows an NE or an NH card in the same fields */
  { .mnemonic = "NE",
    .widget = {
      [DECK_FIELD_I2] = "nearfield_nx_spinbutton",
      [DECK_FIELD_I3] = "nearfield_ny_spinbutton",
      [DECK_FIELD_I4] = "nearfield_nz_spinbutton",
      [DECK_FIELD_F1] = "nearfield_f1_spinbutton",
      [DECK_FIELD_F2] = "nearfield_f2_spinbutton",
      [DECK_FIELD_F3] = "nearfield_f3_spinbutton",
      [DECK_FIELD_F4] = "nearfield_f4_spinbutton",
      [DECK_FIELD_F5] = "nearfield_f5_spinbutton",
      [DECK_FIELD_F6] = "nearfield_f6_spinbutton" } },
  { .mnemonic = "NH",
    .widget = {
      [DECK_FIELD_I2] = "nearfield_nx_spinbutton",
      [DECK_FIELD_I3] = "nearfield_ny_spinbutton",
      [DECK_FIELD_I4] = "nearfield_nz_spinbutton",
      [DECK_FIELD_F1] = "nearfield_f1_spinbutton",
      [DECK_FIELD_F2] = "nearfield_f2_spinbutton",
      [DECK_FIELD_F3] = "nearfield_f3_spinbutton",
      [DECK_FIELD_F4] = "nearfield_f4_spinbutton",
      [DECK_FIELD_F5] = "nearfield_f5_spinbutton",
      [DECK_FIELD_F6] = "nearfield_f6_spinbutton" } },
  { .mnemonic = "KH",
    .widget = {
      [DECK_FIELD_F1] = "intrange_wlen_spinbutton" } },
  { .mnemonic = "Z0",
    .widget = {
      [DECK_FIELD_I1] = "zo_spinbutton" } },
  { .mnemonic = NULL },
};

/**
 * card_field_row() - find the card editor fields showing a mnemonic's cards
 * @mnemonic: card mnemonic
 *
 * Return: the mnemonic's card_field_widgets[] row, NULL for a card no row
 * names
 */
static const card_field_widgets_t *
card_field_row( const char *mnemonic )
{
  const card_field_widgets_t *row = card_field_widgets;

  while( (row->mnemonic != NULL) && (strcmp(row->mnemonic, mnemonic) != 0) )
    row++;

  return( (row->mnemonic != NULL) ? row : NULL );
}

/**
 * card_field_widget_ids() - name the card editor fields showing a mnemonic's
 * card fields
 * @mnemonic: card mnemonic
 *
 * Return: each card field's builder id, indexed by deck_field_t and NULL for
 * a card field no single editor field shows; NULL for a card no row names
 */
const char *const *
card_field_widget_ids( const char *mnemonic )
{
  const card_field_widgets_t *row = card_field_row( mnemonic );

  return( (row != NULL) ? row->widget : NULL );
}

/**
 * field_mark_clear() - remove a card editor field's outline, icon and icon
 * tooltip
 * @field: the field's widget
 */
static void
field_mark_clear( GtkWidget *field )
{
  GtkStyleContext *context = gtk_widget_get_style_context( field );
  int severity;

  for( severity = 0; severity < DECK_SEVERITY_COUNT; severity++ )
  {
    if( severity_styles[severity].field_class == NULL ) continue;
    gtk_style_context_remove_class( context,
        severity_styles[severity].field_class );
  }

  if( GTK_IS_ENTRY(field) )
  {
    gtk_entry_set_icon_from_icon_name( GTK_ENTRY(field),
        GTK_ENTRY_ICON_SECONDARY, NULL );
    gtk_entry_set_icon_tooltip_text( GTK_ENTRY(field),
        GTK_ENTRY_ICON_SECONDARY, NULL );
  }
  else
  {
    /* A field that is no entry carries no icon */
  }
}

/**
 * card_row_marks_clear() - clear the marks of every field one
 * card_field_widgets[] row names
 * @row: the row, whose editor is open
 */
static void
card_row_marks_clear( const card_field_widgets_t *row )
{
  GtkBuilder *builder = *card_editor_of( row->mnemonic )->builder;
  int field;

  for( field = 0; field < DECK_FIELD_COUNT; field++ )
  {
    if( row->widget[field] == NULL ) continue;
    field_mark_clear( Builder_Get_Object(builder, row->widget[field]) );
  }
}

/**
 * card_companion_marks_clear() - clear the marks of every field the other
 * cards sharing a card's open editor name
 * @row: the card_field_widgets[] row of the card's mnemonic, whose editor is
 *       open
 *
 * Cards sharing the editor, eg GW and GC, each name some of its fields; the
 * fields of the row's own mnemonic keep their marks.
 */
static void
card_companion_marks_clear( const card_field_widgets_t *row )
{
  const card_field_widgets_t *other;

  for( other = card_field_widgets; other->mnemonic != NULL; other++ )
  {
    if( (card_editor_of(other->mnemonic) != card_editor_of(row->mnemonic)) ||
        (other == row) ) continue;
    card_row_marks_clear( other );
  }
}

/**
 * field_problems_hold() - add a problem to those naming its card field
 * @held: the problems already naming the field
 * @problem: problem naming the field
 */
static void
field_problems_hold( field_problems_t *held, const deck_problem_t *problem )
{
  if( held->text == NULL )
  {
    held->severity = problem->severity;
    held->text = g_string_new( problem->text );
  }
  else
  {
    /* Keep the most severe problem's severity and append each text a blank
     * line apart */
    if( deck_severity_rank(problem->severity) >
        deck_severity_rank(held->severity) )
      held->severity = problem->severity;
    else
    {
      /* An earlier problem naming the field is at least as severe */
    }

    g_string_append_printf( held->text, "\n\n%s", problem->text );
  }
}

/**
 * field_mark() - outline a card editor field and give it the icon of its
 * problems
 * @field: the field's widget
 * @severity: the most severe problem naming the field
 * @text: every problem text naming the field
 *
 * Information takes the icon alone.  An entry's icon tooltip holds @text,
 * while the widget's own tooltip keeps describing the field.
 */
static void
field_mark( GtkWidget *field, deck_severity_t severity, const char *text )
{
  if( severity_styles[severity].field_class != NULL )
    gtk_style_context_add_class( gtk_widget_get_style_context(field),
        severity_styles[severity].field_class );
  else
  {
    /* Information outlines nothing */
  }

  if( GTK_IS_ENTRY(field) )
  {
    gtk_entry_set_icon_from_icon_name( GTK_ENTRY(field),
        GTK_ENTRY_ICON_SECONDARY, severity_styles[severity].icon );
    gtk_entry_set_icon_tooltip_text( GTK_ENTRY(field),
        GTK_ENTRY_ICON_SECONDARY, text );
  }
  else
  {
    /* A field that is no entry takes the outline alone */
  }
}

/**
 * card_fields_mark() - mark each field of a card's editor that a listed
 * problem names
 * @list: problem list read
 * @card: the card, by section and card table position
 * @row: the card_field_widgets[] row of the card's mnemonic, whose editor is
 *       open
 */
static void
card_fields_mark( const deck_problems_t *list, deck_card_t card,
    const card_field_widgets_t *row )
{
  field_problems_t held[DECK_FIELD_COUNT] = { 0 };
  GtkBuilder *builder = *card_editor_of( row->mnemonic )->builder;
  int idx, field;

  for( idx = 0; idx < mem_array_count(list->items); idx++ )
  {
    const deck_problem_t *problem = &list->items[idx];

    /* Gather only the problems naming a field the card's editor shows */
    if( !deck_card_same(problem->card, card) ||
        (problem->field == DECK_FIELD_NONE) ||
        (row->widget[problem->field] == NULL) )
      continue;

    field_problems_hold( &held[problem->field], problem );
  }

  for( field = 0; field < DECK_FIELD_COUNT; field++ )
  {
    if( held[field].text == NULL ) continue;

    field_mark( Builder_Get_Object(builder, row->widget[field]),
        held[field].severity, held[field].text->str );
    g_string_free( held[field].text, TRUE );
  }
}

/**
 * card_field_exprs_check() - list each expression the evaluator refuses in
 * the card editor fields showing a card's fields
 * @list: problem list taking each refusal as an error at its field
 * @card: the card, by section and card table position
 * @row: the card_field_widgets[] row of the card's mnemonic, whose editor is
 *       open
 *
 * A field keeps a refused expression's text, so the check reads what each
 * field shows.
 */
static void
card_field_exprs_check( deck_problems_t *list, deck_card_t card,
    const card_field_widgets_t *row )
{
  GtkBuilder *builder = *card_editor_of( row->mnemonic )->builder;
  deck_field_t field;

  for( field = DECK_FIELD_I1; field < DECK_FIELD_COUNT; field++ )
  {
    const gchar *text;

    if( row->widget[field] == NULL ) continue;

    /* Only an expression's text holds what the evaluator can refuse */
    text = gtk_entry_get_text(
        GTK_ENTRY(Builder_Get_Object(builder, row->widget[field])) );
    if( sy_is_expression(text) )
    {
      gdouble value;
      gchar *messages = sy_evaluate_collect( text, &value );

      if( messages != NULL )
      {
        deck_problem_add( list, card, DECK_ERROR, field, "%s", messages );
        g_free( messages );
      }
      else
      {
        /* The field's expression evaluates */
      }
    }
    else
    {
      /* GTK's numeric parse reads a field holding no expression */
    }
  }
}

/**
 * card_field_row_shown() - find the open card editor fields showing a
 * mnemonic's cards
 * @mnemonic: card mnemonic
 *
 * Return: the mnemonic's card_field_widgets[] row, NULL when no row names the
 * mnemonic or its card editor is closed
 */
static const card_field_widgets_t *
card_field_row_shown( const char *mnemonic )
{
  const card_field_widgets_t *row = card_field_row( mnemonic );
  const card_editor_t *editor;

  /* A mnemonic no row names has no fields to show */
  if( row == NULL )
    return( NULL );

  editor = card_editor_of( row->mnemonic );
  if( editor == NULL )
  {
    BUG( "card field row %s names no card editor\n", row->mnemonic );
    return( NULL );
  }

  return( (*editor->window != NULL) ? row : NULL );
}

/**
 * card_marks_replace() - replace the marks of a card's fields in its open card
 * editor with the marks of the problems a list names there
 * @list: problem list read
 * @card: the card, by section, row and mnemonic
 * @row: the card_field_widgets[] row of the card's mnemonic, whose editor is
 *       open
 *
 * Only the fields of the card's own mnemonic change, so a GC card's marks
 * leave those of the GW card sharing its editor standing.
 */
static void
card_marks_replace( const deck_problems_t *list, deck_card_t card,
    const card_field_widgets_t *row )
{
  card_row_marks_clear( row );
  card_fields_mark( list, card, row );
}

/**
 * deck_problem_ui_mark_selected() - mark the fields of the card editor a card
 * list's selected row opened
 * @view: NEC2 editor card list whose selected row names the card
 *
 * The editor's fields lose the marks of the card it showed before; each field
 * showing a card field the load's problems name then takes their outline and
 * icon.
 */
void
deck_problem_ui_mark_selected( GtkTreeView *view )
{
  deck_card_t card = card_of_selected_row( view );
  const card_field_widgets_t *row;

  /* A list selecting no row opened no card editor */
  if( card.section == DECK_SECTION_NONE )
    return;

  row = card_field_row_shown( card.mnemonic );

  /* Mark only an open editor showing fields of the card's mnemonic */
  if( row != NULL )
  {
    card_companion_marks_clear( row );
    card_marks_replace( deck_load_problems(), card, row );
  }
  else
  {
    /* No field shows the card, eg a GE or an SY card */
  }
}

/**
 * deck_problem_ui_check_row() - check the fields a card editor writes to a
 * NEC2 editor card list row, and show what the checks found in the editor's
 * fields of the card
 * @model: the list's store, which names the row's deck section
 * @iter: the row, whose mnemonic names the card
 * @fields: the fields the editor writes; a check's repair stays in this copy,
 *          so the row keeps the values typed
 *
 * An open editor field showing an expression the evaluator refuses holds an
 * error.  The fields the found problems name take their marks, and the card's
 * other fields lose theirs.  The load's problem list stays as its load left
 * it.
 *
 * Return: TRUE when no check finds an error, so the row may take the fields
 */
gboolean
deck_problem_ui_check_row( GtkTreeModel *model, GtkTreeIter *iter,
    deck_card_fields_t fields )
{
  deck_card_t card = card_of_row( model, iter );
  deck_problems_t checked = { .items = NULL };
  const card_field_widgets_t *row;
  gboolean accepted;

  /* A row of no card list names no card to check */
  if( card.section == DECK_SECTION_NONE )
    return( FALSE );

  deck_check_card( &checked, card, &fields );
  row = card_field_row_shown( card.mnemonic );

  /* Mark only an open editor showing fields of the card's mnemonic */
  if( row != NULL )
  {
    card_field_exprs_check( &checked, card, row );
    card_marks_replace( &checked, card, row );
  }
  else
  {
    /* No open editor shows the card's fields, eg a GE card */
  }
  accepted = deck_problems_error_free( &checked );
  deck_problems_clear( &checked );

  return( accepted );
}

/**
 * deck_problem_ui_marks_clear() - clear the marks of the open card editor
 * showing a mnemonic's cards
 * @mnemonic: card mnemonic the editor shows
 *
 * An editor starting a new card calls this, since the new card holds none of
 * the problems its fields showed.
 */
void
deck_problem_ui_marks_clear( const char *mnemonic )
{
  const card_field_widgets_t *row = card_field_row_shown( mnemonic );

  if( row == NULL )
  {
    BUG( "no open card editor shows the fields of %s cards\n", mnemonic );
    return;
  }

  card_companion_marks_clear( row );
  card_row_marks_clear( row );
}
