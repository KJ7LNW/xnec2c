/*
 * deck_problem_ui.c - the NEC2 editor's problem pane and the main window's
 * problem indicator
 *
 * Both show the problem list of the current deck load, as an IDE's problems
 * panel and status bar counts show a build's diagnostics.  A click on a pane
 * row selects its card's row in the card lists, activating the row opens the
 * card's editor, and selecting a card row no problem names clears the pane's
 * selection.  Card list rows take the system theme color of their card's most
 * severe problem as their background.
 */

#include <string.h>

#include "deck_problem_ui.h"
#include "deck_problem.h"
#include "../shared.h"
#include "../editors.h"

/* Columns of the problem pane's store: the texts a row shows, then the
 * severity, section and row its order reads and the card table position its
 * reveal finds the card's row by */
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
  int             number;
} problem_keys_t;

/* NEC2 editor card list holding one deck section's rows */
typedef struct
{
  GtkTreeView **view;

  /* The list's store global */
  GtkListStore **store;

  /* Store column holding each row's card mnemonic */
  int name_column;

  /* Store column holding each row's deck line; negative for a list whose rows
   * hold no deck line */
  int line_column;

  /* Store column holding each row's card table position */
  int card_column;
} section_list_t;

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

/* Presentation of one severity: the icon its pane rows and card editor fields
 * show, the style class outlining a card editor field and the system theme
 * color painting a card list row whose most severe problem has it */
typedef struct
{
  const char *icon;
  const char *field_class;
  const char *row_color;
} severity_style_t;

/* Presentation of each severity; information outlines no field and paints no
 * row, so its class and color stay NULL */
static const severity_style_t severity_styles[DECK_SEVERITY_COUNT] =
{
  [DECK_INFO]    = { .icon = "dialog-information" },
  [DECK_WARNING] = { .icon = "dialog-warning", .field_class = "deck-warning",
                     .row_color = "warning_color" },
  [DECK_ERROR]   = { .icon = "dialog-error", .field_class = "deck-error",
                     .row_color = "error_color" },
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
static const section_list_t section_lists[DECK_SECTION_COUNT] =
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
  { .mnemonic = "GN",
    .widget = {
      [DECK_FIELD_I2] = "ground_nrad_spinbutton" } },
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
  { .mnemonic = NULL },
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
  gint severity, section, row, number;

  gtk_tree_model_get( model, iter,
      PROBLEM_COLUMN_SEVERITY, &severity,
      PROBLEM_COLUMN_SECTION,  &section,
      PROBLEM_COLUMN_ROW,      &row,
      PROBLEM_COLUMN_NUMBER,   &number,
      -1 );

  return( (problem_keys_t){
      .severity = (deck_severity_t)severity,
      .section  = (deck_section_t)section,
      .row      = row,
      .number   = number } );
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
 * @list: problem list read
 * @card: the row's card
 *
 * Return: the first of the card's most severe problems, NULL for a card no
 * problem names
 */
static const deck_problem_t *
card_row_most_severe_problem( const deck_problems_t *list, deck_card_t card )
{
  const deck_problem_t *found = NULL;
  int idx;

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

  return( found );
}

/**
 * card_row_color() - name the system theme color painting a card list row
 * @list: problem list read
 * @card: the row's card
 *
 * Return: the color name of the card's most severe problem, NULL for a card no
 * problem names or whose most severe problem paints no row
 */
static const char *
card_row_color( const deck_problems_t *list, deck_card_t card )
{
  const deck_problem_t *problem = card_row_most_severe_problem( list, card );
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

  color = card_row_color( deck_load_problems(), card );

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
static void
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
 * The fields the found problems name take their marks, and the card's other
 * fields lose theirs.  The load's problem list stays as its load left it.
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
    card_marks_replace( &checked, card, row );
  }
  else
  {
    /* No open editor shows the card's fields, eg a GX or a GE card */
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

/**
 * deck_problem_ui_refresh() - show the current load's problems in the main
 * window's indicator, the NEC2 editor's pane and its card list row colors
 *
 * The indicator shows from the first load on, so its zero counts report a
 * clean deck.  Open card editors keep their marks, which describe the values
 * each editor shows; an editor's opening, Apply or New marks it anew.
 */
void
deck_problem_ui_refresh( void )
{
  const deck_problems_t *list = deck_load_problems();

  problem_count_show( list, DECK_ERROR, "main_problem_error_label" );
  problem_count_show( list, DECK_WARNING, "main_problem_warning_label" );
  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_problem_button") );

  if( nec2_edit_window != NULL )
  {
    problem_pane_refresh( list );
    card_lists_redraw();
  }
  else
  {
    /* The pane and the card lists exist only in an open NEC2 editor, and
     * opening the editor refreshes the pane and draws the lists */
  }
}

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
 * @model: the problem pane's store
 * @iter: the problem's pane row
 *
 * Return: the card list revealing the row, NULL when the problem names no
 * card or its card list lacks the row
 */
static GtkTreeView *
problem_row_reveal( GtkTreeModel *model, GtkTreeIter *iter )
{
  problem_keys_t keys = problem_keys_read( model, iter );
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
    problem_row_reveal( model, &iter );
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

  problem = card_row_most_severe_problem( deck_load_problems(), card );

  if( problem == NULL )
    gtk_tree_selection_unselect_all(
        gtk_tree_view_get_selection(problem_pane_view()) );
  else
  {
    /* The selected card holds a problem the pane can show */
  }
}

/**
 * on_nec2_problem_treeview_row_activated() - open the card editor of the card
 * a problem pane row names
 * @view: the problem pane
 * @path: activated row
 * @_column: unused; every column of a row names the same problem
 * @_data: unused; the row holds the card it names
 *
 * The card's row is revealed first, as one click reveals it.
 */
void
on_nec2_problem_treeview_row_activated( GtkTreeView *view, GtkTreePath *path,
    GtkTreeViewColumn *_column, gpointer _data )
{
  GtkTreeModel *model = gtk_tree_view_get_model( view );
  GtkTreeView *card_list;
  GtkTreeIter iter;

  if( !gtk_tree_model_get_iter(model, &iter, path) )
  {
    BUG( "problem pane activated a row its store lacks\n" );
    return;
  }

  card_list = problem_row_reveal( model, &iter );

  /* Open the revealed card's editor */
  if( card_list != NULL )
    open_card_editor( card_list );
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
