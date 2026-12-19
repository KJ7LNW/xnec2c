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

#include "sy_overrides.h"
#include "sy_expr.h"
#include "shared.h"
#include "rc_config.h"
#include "interface.h"
#include "callbacks.h"

#include <gsl/gsl_vector.h>

#include "opt_ui.h"
#include "opt_file.h"
#include "optimizers/opt_session.h"
#include "utils.h"

/* Character width for numeric input fields */
#define SY_NUMERIC_WIDTH_CHARS 12

/* Format string for value display (5 decimal places) */
#define SY_VALUE_FMT "%.5f"


/* Size group collection for column alignment */
typedef struct
{
  GtkSizeGroup *name;
  GtkSizeGroup *value;
  GtkSizeGroup *override;
  GtkSizeGroup *check;
  GtkSizeGroup *opt;
  GtkSizeGroup *min;
  GtkSizeGroup *slider;
  GtkSizeGroup *max;
  GtkSizeGroup *expr;
} sy_size_groups_t;

/* Row widget structure for each symbol */
typedef struct
{
  gchar *name;
  GtkWidget *name_label;
  GtkWidget *value_label;
  GtkWidget *override_entry;
  GtkWidget *override_check;
  GtkWidget *opt_check;
  GtkWidget *min_entry;
  GtkWidget *slider;
  GtkWidget *max_entry;
  GtkWidget *expr_label;
  GtkAdjustment *adjustment;
  gdouble original_value;
  gdouble min_value;
  gdouble max_value;
  gboolean is_calculated;
  gint grid_row;
  gulong slider_handler_id;
} sy_row_t;

/* Window state */
static GPtrArray *rows = NULL;
static GtkWidget *content_grid = NULL;
static GtkWidget *input_expander = NULL;
static GtkWidget *input_col_headers[9] = {NULL};
static GtkWidget *calc_expander = NULL;
static GtkWidget *calc_col_headers[9] = {NULL};
static GtkCssProvider *css_provider = NULL;
static sy_size_groups_t sg = {0};

/* Auto-apply state */
static guint debounce_timer_id = 0;
static _Atomic gboolean auto_apply_enabled = FALSE;
static gboolean pending_apply = FALSE;
static guint last_applied_hash = 0;
static GtkWidget *busy_spinner = NULL;
static GtkWidget *auto_apply_check = NULL;
static GtkWidget *apply_button = NULL;

/* Forward declarations */
static void populate_row_widgets(sy_row_t *row, GtkGrid *grid, gint row_index,
    const gchar *expression, gdouble override_value, gboolean override_active, gboolean show_widgets);
static void sy_row_free(sy_row_t *row);
static void clear_rows(void);
static void update_strikethrough(sy_row_t *row);
static void set_row_visible(sy_row_t *row, gboolean visible);
static gint compare_rows_by_calculated(gconstpointer a, gconstpointer b);
static void create_column_headers(GtkWidget **header_widgets, GtkGrid *grid, gint row_index, gint num_columns);
static void on_expander_notify_expanded(GObject *object, GParamSpec *pspec, gpointer user_data);
static guint compute_override_hash(void);
static void apply_overrides_to_symbols(void);
static void try_auto_apply(void);
static gboolean debounce_expired(gpointer user_data);
static void on_auto_apply_toggled(GtkToggleButton *button, gpointer user_data);
static void on_override_value_changed(GtkWidget *widget, gpointer user_data);
static gboolean on_override_entry_focus_out(GtkWidget *widget, GdkEvent *event, gpointer user_data);
static void set_row_sensitivity(sy_row_t *row, gboolean sensitive);
static void set_entry_value(GtkEntry *entry, gdouble val);
static void on_opt_check_toggled(GtkToggleButton *button, gpointer user_data);

/*------------------------------------------------------------------------*/

/* Temporary structure for collecting data during sy_foreach */
typedef struct
{
  gchar *name;
  gchar *expression;
  gdouble value;
  gdouble min_value;
  gdouble max_value;
  gdouble override_value;
  gboolean override_active;
  gboolean opt_active;
  gboolean is_calculated;
} sy_collect_t;

/* Callback for collecting rows from symbol table */
static void
populate_row_callback(const gchar *name, gdouble value,
    gboolean is_calculated, const gchar *expression,
    gdouble min_value, gdouble max_value,
    gdouble override_value, gboolean override_active,
    gboolean opt_active,
    gpointer user_data)
{
  GPtrArray *collect_array = (GPtrArray *)user_data;
  sy_collect_t *data;

  data = g_new0(sy_collect_t, 1);
  data->name = g_strdup(name);
  data->expression = g_strdup(expression != NULL ? expression : "");
  data->value = value;
  data->min_value = min_value;
  data->max_value = max_value;
  data->override_value = override_value;
  data->override_active = override_active;
  data->opt_active = opt_active;
  data->is_calculated = is_calculated;

  g_ptr_array_add(collect_array, data);
}

/*------------------------------------------------------------------------*/

/* Set sensitivity of row widgets based on override state */
static void
set_row_sensitivity(sy_row_t *row, gboolean sensitive)
{
  gtk_widget_set_sensitive(row->override_entry, sensitive);
  gtk_widget_set_sensitive(row->slider, sensitive);
  gtk_widget_set_sensitive(row->min_entry, sensitive);
  gtk_widget_set_sensitive(row->max_entry, sensitive);
}

/*------------------------------------------------------------------------*/

/* Set entry text to formatted value */
static void
set_entry_value(GtkEntry *entry, gdouble val)
{
  gchar buf[32];

  snprintf(buf, sizeof(buf), SY_VALUE_FMT, val);
  gtk_entry_set_text(entry, buf);
}

/*------------------------------------------------------------------------*/

/* Signal: override checkbox toggled */
static void
on_override_check_toggled(GtkToggleButton *button, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  gboolean active;

  (void)button;

  active = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->override_check));
  set_row_sensitivity(row, active);

  update_strikethrough(row);
}

/*------------------------------------------------------------------------*/

/* Signal: slider value changed */
static void
on_slider_value_changed(GtkRange *range, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  gdouble val;
  gdouble min_val;
  gdouble max_val;

  (void)range;

  val = gtk_adjustment_get_value(row->adjustment);
  min_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->min_entry)), NULL);
  max_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->max_entry)), NULL);

  /* Auto-adjust bounds if value exceeds current limits */
  if( val < min_val )
  {
    /* Recalculate min as half of current value */
    min_val = val * 0.5;
    set_entry_value(GTK_ENTRY(row->min_entry), min_val);
  }
  else if( val > max_val )
  {
    /* Recalculate max as twice current value */
    max_val = val * 2.0;
    set_entry_value(GTK_ENTRY(row->max_entry), max_val);
  }
  else
  {
    /* Value within bounds: no adjustment needed */
  }

  /* Update override entry to match slider */
  set_entry_value(GTK_ENTRY(row->override_entry), val);
}

/* Block slider value-changed signal */
static void
block_slider_signal(sy_row_t *row)
{
  g_signal_handler_block(row->slider, row->slider_handler_id);
}

/* Unblock slider value-changed signal */
static void
unblock_slider_signal(sy_row_t *row)
{
  g_signal_handler_unblock(row->slider, row->slider_handler_id);
}

/*------------------------------------------------------------------------*/

/* Signal: override entry changed */
static void
on_override_entry_changed(GtkEditable *editable, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  const gchar *text;
  gdouble val;
  gchar *endptr;

  (void)editable;

  text = gtk_entry_get_text(GTK_ENTRY(row->override_entry));
  val = g_strtod(text, &endptr);

  if( endptr != text && *endptr == '\0' )
  {
    /* Valid number: update slider position */
    block_slider_signal(row);
    gtk_adjustment_set_value(row->adjustment, val);
    unblock_slider_signal(row);
  }
  else
  {
    /* Invalid or empty input: slider unchanged */
  }
}

/*------------------------------------------------------------------------*/

/* Signal: override entry focus out */
static gboolean
on_override_entry_focus_out(GtkWidget *widget, GdkEvent *event, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  const gchar *text;
  gdouble val;
  gdouble min_val;
  gdouble max_val;
  gchar *endptr;

  (void)widget;
  (void)event;

  text = gtk_entry_get_text(GTK_ENTRY(row->override_entry));
  val = g_strtod(text, &endptr);

  /* Invalid input: no adjustment */
  if( endptr == text || *endptr != '\0' )
  {
    return FALSE;
  }

  min_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->min_entry)), NULL);
  max_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->max_entry)), NULL);

  if( val < min_val )
  {
    set_entry_value(GTK_ENTRY(row->min_entry), val);
  }
  else if( val > max_val )
  {
    set_entry_value(GTK_ENTRY(row->max_entry), val);
  }

  return FALSE;
}

/*------------------------------------------------------------------------*/

/* Signal: min entry changed */
static void
on_min_entry_changed(GtkEditable *editable, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  const gchar *text;
  gdouble min_val;
  gchar *endptr;

  (void)editable;

  text = gtk_entry_get_text(GTK_ENTRY(row->min_entry));
  min_val = g_strtod(text, &endptr);

  if( endptr != text && *endptr == '\0' )
  {
    gtk_adjustment_set_lower(row->adjustment, min_val);
  }
  else
  {
    /* Invalid input: adjustment unchanged */
  }

  /* The min text bounds the range Start checks */
  opt_ui_start_sync();
}

/*------------------------------------------------------------------------*/

/* Signal: max entry changed */
static void
on_max_entry_changed(GtkEditable *editable, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  const gchar *text;
  gdouble max_val;
  gchar *endptr;

  (void)editable;

  text = gtk_entry_get_text(GTK_ENTRY(row->max_entry));
  max_val = g_strtod(text, &endptr);

  if( endptr != text && *endptr == '\0' )
  {
    gtk_adjustment_set_upper(row->adjustment, max_val);
  }
  else
  {
    /* Invalid input: adjustment unchanged */
  }

  /* The max text bounds the range Start checks */
  opt_ui_start_sync();
}

/*------------------------------------------------------------------------*/

/* Set visibility for all widgets in a row */
static void
set_row_visible(sy_row_t *row, gboolean visible)
{
  if( row == NULL )
    return;

  gtk_widget_set_visible(row->name_label, visible);
  gtk_widget_set_visible(row->value_label, visible);
  gtk_widget_set_visible(row->override_entry, visible);
  gtk_widget_set_visible(row->override_check, visible);
  gtk_widget_set_visible(row->min_entry, visible);
  gtk_widget_set_visible(row->slider, visible);
  gtk_widget_set_visible(row->max_entry, visible);

  /* Opt checkbox visible only for input (non-calculated) symbols */
  if( !row->is_calculated )
  {
    gtk_widget_set_visible(row->opt_check, visible);
  }

  if( row->expr_label != NULL )
    gtk_widget_set_visible(row->expr_label, visible);
}

/*------------------------------------------------------------------------*/

/* Compute hash of current override state */
static guint
compute_override_hash(void)
{
  GString *state;
  guint i;
  sy_row_t *row;
  const gchar *text;
  gboolean active;
  guint hash;
  gchar buf[32];

  if( rows == NULL || rows->len == 0 )
    return 0;

  state = g_string_new(NULL);

  for( i = 0; i < rows->len; i++ )
  {
    row = g_ptr_array_index(rows, i);
    active = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->override_check));

    g_string_append(state, row->name);
    g_string_append(state, ":");

    if( active )
    {
      text = gtk_entry_get_text(GTK_ENTRY(row->override_entry));
      g_string_append(state, text);
    }
    else
    {
      snprintf(buf, sizeof(buf), SY_VALUE_FMT, row->original_value);
      g_string_append(state, buf);
    }

    g_string_append(state, ";");
  }

  hash = g_str_hash(state->str);
  g_string_free(state, TRUE);

  return hash;
}

/*------------------------------------------------------------------------*/

/* Apply overrides to symbol table and save */
static void
apply_overrides_to_symbols(void)
{
  guint i;
  sy_row_t *row;
  const gchar *text;
  gdouble override_val;
  gdouble min_val;
  gdouble max_val;
  gboolean active;
  gchar sy_filename[FILENAME_LEN];

  for( i = 0; i < rows->len; i++ )
  {
    row = g_ptr_array_index(rows, i);

    text = gtk_entry_get_text(GTK_ENTRY(row->override_entry));
    override_val = g_strtod(text, NULL);
    active = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->override_check));
    min_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->min_entry)), NULL);
    max_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->max_entry)), NULL);

    sy_set_override(row->name, override_val, active);
    sy_set_bounds(row->name, min_val, max_val);

    /* Save optimization flag */
    if( !row->is_calculated )
    {
      sy_set_opt(row->name,
          gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->opt_check)));
    }
  }

  if( build_companion_path(rc_config.input_file, ".sy",
        sy_filename, sizeof(sy_filename)) )
  {
    sy_save_overrides(sy_filename);
  }
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_save_state - save current UI state to .sy and .opt files
 */
void
sy_overrides_save_state(void)
{
  apply_overrides_to_symbols();
  opt_file_save();
}

/*------------------------------------------------------------------------*/

/**
 * apply_overrides_and_reload - apply the overrides, record them as applied and queue the model's reload
 */
static void
apply_overrides_and_reload(void)
{
  apply_overrides_to_symbols();
  last_applied_hash = compute_override_hash();

  input_reload_queue();
}

/*------------------------------------------------------------------------*/

/* Try to auto-apply changes */
static void
try_auto_apply(void)
{
  guint current_hash;

  /* Blocked during optimization to prevent deadlock */
  if( opt_is_running() )
    return;

  current_hash = compute_override_hash();

  if( current_hash == last_applied_hash )
    return;

  if( is_calculation_busy() )
  {
    /* sy_overrides_apply_pending() runs the apply once the calculation is idle */
    pending_apply = TRUE;
    if( busy_spinner != NULL )
    {
      gtk_widget_show(busy_spinner);
      gtk_spinner_start(GTK_SPINNER(busy_spinner));
    }
    else
    {
      /* Spinner not available */
    }
    return;
  }
  else
  {
    /* Not busy: proceed with apply */
  }

  apply_overrides_and_reload();
}

/*------------------------------------------------------------------------*/

/* Debounce timer expired */
static gboolean
debounce_expired(gpointer user_data)
{
  (void)user_data;

  debounce_timer_id = 0;
  try_auto_apply();

  return G_SOURCE_REMOVE;
}

/*------------------------------------------------------------------------*/

/**
 * pending_apply_end - end a pending auto-apply: clear its mark and stop the busy spinner
 */
static void
pending_apply_end(void)
{
  pending_apply = FALSE;

  if( busy_spinner != NULL )
  {
    gtk_spinner_stop(GTK_SPINNER(busy_spinner));
    gtk_widget_hide(busy_spinner);
  }
  else
  {
    /* Spinner not available */
  }
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_apply_pending - run a pending auto-apply once the calculation is idle
 *
 * Runs on the GTK main thread as the idle source calculation_idle_announce()
 * posts at each edge that can end a busy calculation.  An announcement that
 * arrives while a load or sweep still runs leaves the apply pending for the
 * next edge.
 */
void
sy_overrides_apply_pending(void)
{
  if( !pending_apply )
    return;

  if( is_calculation_busy() )
    return;

  pending_apply_end();

  try_auto_apply();
}

/*------------------------------------------------------------------------*/

/**
 * auto_apply_cancel - end auto-apply activity: drop the debounce timer and any pending apply
 */
static void
auto_apply_cancel(void)
{
  if( debounce_timer_id != 0 )
  {
    g_source_remove(debounce_timer_id);
    debounce_timer_id = 0;
  }
  else
  {
    /* No debounce timer running */
  }

  pending_apply_end();
}

/*------------------------------------------------------------------------*/

/**
 * apply_widgets_sync - set Apply and Auto Apply sensitivity from the apply state
 *
 * Apply is usable while no optimizer runs and auto-apply does not apply each
 * edit itself; Auto Apply is usable while no optimizer runs.
 */
static void
apply_widgets_sync(void)
{
  if( apply_button != NULL )
  {
    gtk_widget_set_sensitive(apply_button, !opt_is_running() && !auto_apply_enabled);
  }
  else
  {
    /* Apply button not available */
  }

  if( auto_apply_check != NULL )
  {
    gtk_widget_set_sensitive(auto_apply_check, !opt_is_running());
  }
  else
  {
    /* Auto-apply checkbox not available */
  }
}

/*------------------------------------------------------------------------*/

/**
 * auto_apply_end - end auto-apply: its state and its activity
 */
static void
auto_apply_end(void)
{
  auto_apply_enabled = FALSE;
  auto_apply_cancel();
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_auto_apply_active - report whether auto-apply is on
 *
 * Readable from any thread; auto-apply holds intermediate redraws while on.
 */
gboolean
sy_overrides_auto_apply_active(void)
{
  return( auto_apply_enabled );
}

/*------------------------------------------------------------------------*/

/* Signal handler: auto-apply checkbox toggled */
static void
on_auto_apply_toggled(GtkToggleButton *button, gpointer user_data)
{
  (void)user_data;

  auto_apply_enabled = gtk_toggle_button_get_active(button);

  if( auto_apply_enabled )
  {
    try_auto_apply();
  }
  else
  {
    auto_apply_end();
  }

  apply_widgets_sync();
}

/*------------------------------------------------------------------------*/

/* Signal handler: override value or checkbox changed */
static void
on_override_value_changed(GtkWidget *widget, gpointer user_data)
{
  (void)widget;
  (void)user_data;

  if( !auto_apply_enabled )
    return;

  if( debounce_timer_id != 0 )
  {
    g_source_remove(debounce_timer_id);
  }
  else
  {
    /* No existing timer to remove */
  }

  debounce_timer_id = g_timeout_add(300, debounce_expired, NULL);
}

/*------------------------------------------------------------------------*/

/* Apply visibility filter based on expander state */
static void
apply_visibility_filter(void)
{
  guint i;
  sy_row_t *row;
  gboolean input_expanded;
  gboolean calc_expanded;

  if( rows == NULL )
    return;

  input_expanded = input_expander != NULL && gtk_expander_get_expanded(GTK_EXPANDER(input_expander));
  calc_expanded = calc_expander != NULL && gtk_expander_get_expanded(GTK_EXPANDER(calc_expander));

  for( i = 0; i < rows->len; i++ )
  {
    row = g_ptr_array_index(rows, i);

    if( row->is_calculated )
      set_row_visible(row, calc_expanded);
    else
      set_row_visible(row, input_expanded);
  }

  for( i = 0; i < 9; i++ )
  {
    if( input_col_headers[i] != NULL )
      gtk_widget_set_visible(input_col_headers[i], input_expanded);
  }

  for( i = 0; i < 9; i++ )
  {
    if( calc_col_headers[i] != NULL )
      gtk_widget_set_visible(calc_col_headers[i], calc_expanded);
  }
}

/*------------------------------------------------------------------------*/

/* Signal: expander expanded state changed */
static void
on_expander_notify_expanded(GObject *object, GParamSpec *pspec, gpointer user_data)
{
  (void)object;
  (void)pspec;
  (void)user_data;

  apply_visibility_filter();
}

/*------------------------------------------------------------------------*/

/* Compare function for sorting collected data: inputs first, calculated second, then by name */
static gint
compare_rows_by_calculated(gconstpointer a, gconstpointer b)
{
  const sy_collect_t *data_a = *(const sy_collect_t **)a;
  const sy_collect_t *data_b = *(const sy_collect_t **)b;

  if( data_a->is_calculated != data_b->is_calculated )
  {
    if( data_a->is_calculated )
      return 1;
    else
      return -1;
  }

  return g_strcmp0(data_a->name, data_b->name);
}

/*------------------------------------------------------------------------*/

/* Create column header row and attach to grid */
static void
create_column_headers(GtkWidget **header_widgets, GtkGrid *grid, gint row_index, gint num_columns)
{
  GtkWidget *label;
  GtkStyleContext *context;
  const gchar *labels[] = {_("Symbol"), _("Value"), _("Override"), "✓", _("Opt"), _("Min"), "", _("Max"), _("Expression")};
  GtkSizeGroup *groups[] = {sg.name, sg.value, sg.override, sg.check, sg.opt, sg.min, sg.slider, sg.max, sg.expr};
  gfloat xaligns[] = {0.0, 0.5, 0.5, 0.5, 0.5, 0.5, 0.0, 0.5, 0.0};
  gchar *markup;
  gint i;

  for( i = 0; i < num_columns; i++ )
  {
    label = gtk_label_new(NULL);

    /* Apply markup only to non-empty labels; slider column label is empty */
    if( labels[i][0] != '\0' )
    {
      markup = g_markup_printf_escaped("<b><u>%s</u></b>", labels[i]);
      gtk_label_set_markup(GTK_LABEL(label), markup);
      g_free(markup);
    }

    gtk_label_set_xalign(GTK_LABEL(label), xaligns[i]);
    context = gtk_widget_get_style_context(label);
    gtk_style_context_add_class(context, "header");
    gtk_grid_attach(grid, label, i, row_index, 1, 1);
    gtk_size_group_add_widget(groups[i], label);
    gtk_widget_show_all(label);
    header_widgets[i] = label;
  }
}

/*------------------------------------------------------------------------*/

/* Update strikethrough style on value label */
static void
update_strikethrough(sy_row_t *row)
{
  GtkStyleContext *context;
  gboolean active;

  context = gtk_widget_get_style_context(row->value_label);
  active = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->override_check));

  if( active )
    gtk_style_context_add_class(context, "strikethrough");
  else
    gtk_style_context_remove_class(context, "strikethrough");
}

/*------------------------------------------------------------------------*/

/* Populate widgets for an existing row structure and attach to grid */
static void
populate_row_widgets(sy_row_t *row, GtkGrid *grid, gint row_index,
    const gchar *expression, gdouble override_value, gboolean override_active, gboolean show_widgets)
{
  gchar buf[64];
  gdouble slider_value;

  row->grid_row = row_index;

  /* Name label (column 0, fixed width) */
  row->name_label = gtk_label_new(row->name);
  gtk_widget_set_size_request(row->name_label, 90, -1);
  gtk_label_set_xalign(GTK_LABEL(row->name_label), 0.0);
  gtk_grid_attach(grid, row->name_label, 0, row_index, 1, 1);
  gtk_size_group_add_widget(sg.name, row->name_label);

  /* Value label (column 1, fixed width, 5 decimal places) */
  snprintf(buf, sizeof(buf), SY_VALUE_FMT, row->original_value);
  row->value_label = gtk_label_new(buf);
  gtk_label_set_width_chars(GTK_LABEL(row->value_label), SY_NUMERIC_WIDTH_CHARS);
  gtk_label_set_max_width_chars(GTK_LABEL(row->value_label), SY_NUMERIC_WIDTH_CHARS);
  gtk_widget_set_hexpand(row->value_label, FALSE);
  gtk_label_set_xalign(GTK_LABEL(row->value_label), 1.0);
  gtk_grid_attach(grid, row->value_label, 1, row_index, 1, 1);
  gtk_size_group_add_widget(sg.value, row->value_label);

  /* Override entry (column 2, fixed width, 5 decimal places, right-justified) */
  row->override_entry = gtk_entry_new();
  gtk_entry_set_width_chars(GTK_ENTRY(row->override_entry), SY_NUMERIC_WIDTH_CHARS);
  gtk_entry_set_max_width_chars(GTK_ENTRY(row->override_entry), SY_NUMERIC_WIDTH_CHARS);
  gtk_widget_set_hexpand(row->override_entry, FALSE);
  gtk_entry_set_alignment(GTK_ENTRY(row->override_entry), 1.0);
  if( !isnan(override_value) )
  {
    set_entry_value(GTK_ENTRY(row->override_entry), override_value);
  }
  else
  {
    set_entry_value(GTK_ENTRY(row->override_entry), row->original_value);
  }
  gtk_grid_attach(grid, row->override_entry, 2, row_index, 1, 1);
  gtk_size_group_add_widget(sg.override, row->override_entry);

  /* Override checkbox (column 3, fixed width) */
  row->override_check = gtk_check_button_new();
  gtk_widget_set_size_request(row->override_check, 30, -1);
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(row->override_check), override_active);
  gtk_widget_set_halign(row->override_check, GTK_ALIGN_CENTER);
  gtk_grid_attach(grid, row->override_check, 3, row_index, 1, 1);
  gtk_size_group_add_widget(sg.check, row->override_check);

  /* Opt checkbox (column 4, fixed width, input symbols only) */
  row->opt_check = gtk_check_button_new();
  gtk_widget_set_size_request(row->opt_check, 30, -1);
  gtk_widget_set_halign(row->opt_check, GTK_ALIGN_CENTER);
  gtk_grid_attach(grid, row->opt_check, 4, row_index, 1, 1);
  gtk_size_group_add_widget(sg.opt, row->opt_check);

  if( row->is_calculated )
  {
    gtk_widget_set_visible(row->opt_check, FALSE);
    gtk_widget_set_sensitive(row->opt_check, FALSE);
  }

  /* Determine effective slider value and adjust bounds if needed */
  slider_value = isnan(override_value) ? row->original_value : override_value;

  if( slider_value < row->min_value )
  {
    row->min_value = slider_value;
  }
  else if( slider_value > row->max_value )
  {
    row->max_value = slider_value;
  }

  /* Min entry (column 5, fixed width, 5 decimal places, right-justified) */
  row->min_entry = gtk_entry_new();
  gtk_entry_set_width_chars(GTK_ENTRY(row->min_entry), SY_NUMERIC_WIDTH_CHARS);
  gtk_entry_set_max_width_chars(GTK_ENTRY(row->min_entry), SY_NUMERIC_WIDTH_CHARS);
  gtk_widget_set_hexpand(row->min_entry, FALSE);
  gtk_entry_set_alignment(GTK_ENTRY(row->min_entry), 1.0);
  set_entry_value(GTK_ENTRY(row->min_entry), row->min_value);
  gtk_grid_attach(grid, row->min_entry, 5, row_index, 1, 1);
  gtk_size_group_add_widget(sg.min, row->min_entry);

  /* Slider adjustment and widget (column 6, fixed width, no expand) */
  row->adjustment = gtk_adjustment_new(slider_value, row->min_value, row->max_value,
      (row->max_value - row->min_value) / 100.0,
      (row->max_value - row->min_value) / 10.0, 0);
  row->slider = gtk_scale_new(GTK_ORIENTATION_HORIZONTAL, row->adjustment);
  gtk_scale_set_draw_value(GTK_SCALE(row->slider), FALSE);
  gtk_widget_set_size_request(row->slider, 200, -1);
  gtk_widget_set_hexpand(row->slider, FALSE);
  gtk_grid_attach(grid, row->slider, 6, row_index, 1, 1);
  gtk_size_group_add_widget(sg.slider, row->slider);

  /* Max entry (column 7, fixed width, 5 decimal places, right-justified) */
  row->max_entry = gtk_entry_new();
  gtk_entry_set_width_chars(GTK_ENTRY(row->max_entry), SY_NUMERIC_WIDTH_CHARS);
  gtk_entry_set_max_width_chars(GTK_ENTRY(row->max_entry), SY_NUMERIC_WIDTH_CHARS);
  gtk_widget_set_hexpand(row->max_entry, FALSE);
  gtk_entry_set_alignment(GTK_ENTRY(row->max_entry), 1.0);
  set_entry_value(GTK_ENTRY(row->max_entry), row->max_value);
  gtk_grid_attach(grid, row->max_entry, 7, row_index, 1, 1);
  gtk_size_group_add_widget(sg.max, row->max_entry);

  /* Set initial sensitivity based on override checkbox state */
  set_row_sensitivity(row, override_active);

  /* Expression label (column 8, expanding) */
  if( row->is_calculated && expression != NULL && expression[0] != '\0' )
  {
    snprintf(buf, sizeof(buf), "= %s", expression);
    row->expr_label = gtk_label_new(buf);
    gtk_label_set_xalign(GTK_LABEL(row->expr_label), 0.0);
    gtk_widget_set_hexpand(row->expr_label, TRUE);
    gtk_grid_attach(grid, row->expr_label, 8, row_index, 1, 1);
    gtk_size_group_add_widget(sg.expr, row->expr_label);
  }
  else
  {
    row->expr_label = NULL;
  }

  /* Connect signals */
  g_signal_connect(row->override_check, "toggled",
      G_CALLBACK(on_override_check_toggled), row);
  row->slider_handler_id = g_signal_connect(row->slider, "value-changed",
      G_CALLBACK(on_slider_value_changed), row);
  g_signal_connect(row->override_entry, "changed",
      G_CALLBACK(on_override_entry_changed), row);
  g_signal_connect(row->override_entry, "focus-out-event",
      G_CALLBACK(on_override_entry_focus_out), row);
  g_signal_connect(row->min_entry, "changed",
      G_CALLBACK(on_min_entry_changed), row);
  g_signal_connect(row->max_entry, "changed",
      G_CALLBACK(on_max_entry_changed), row);

  /* Connect Opt checkbox signal */
  g_signal_connect(row->opt_check, "toggled",
      G_CALLBACK(on_opt_check_toggled), row);

  /* Connect auto-apply signals */
  g_signal_connect(row->override_entry, "changed",
      G_CALLBACK(on_override_value_changed), NULL);
  g_signal_connect(row->override_check, "toggled",
      G_CALLBACK(on_override_value_changed), NULL);

  /* Apply initial strikethrough if override is active */
  update_strikethrough(row);

  if( show_widgets )
  {
    gtk_widget_show_all(row->name_label);
    gtk_widget_show_all(row->value_label);
    gtk_widget_show_all(row->override_entry);
    gtk_widget_show_all(row->override_check);
    gtk_widget_show_all(row->opt_check);
    gtk_widget_show_all(row->min_entry);
    gtk_widget_show_all(row->slider);
    gtk_widget_show_all(row->max_entry);

    if( row->expr_label != NULL )
    {
      gtk_widget_show_all(row->expr_label);
    }
  }
  else
  {
    /* Widgets hidden initially; shown when expander is expanded */
  }
}

/*------------------------------------------------------------------------*/

/* Free a row widget */
static void
sy_row_free(sy_row_t *row)
{
  if( row == NULL )
    return;

  g_free(row->name);
  g_free(row);
}

/*------------------------------------------------------------------------*/

/* Clear all rows from display */
static void
clear_rows(void)
{
  guint i;
  sy_row_t *row;

  if( rows == NULL )
    return;

  for( i = 0; i < rows->len; i++ )
  {
    row = g_ptr_array_index(rows, i);

    gtk_widget_destroy(row->name_label);
    gtk_widget_destroy(row->value_label);
    gtk_widget_destroy(row->override_entry);
    gtk_widget_destroy(row->override_check);
    gtk_widget_destroy(row->opt_check);
    gtk_widget_destroy(row->min_entry);
    gtk_widget_destroy(row->slider);
    gtk_widget_destroy(row->max_entry);

    if( row->expr_label != NULL )
    {
      gtk_widget_destroy(row->expr_label);
    }
    else
    {
      /* No expression label to destroy for input symbols */
    }

    sy_row_free(row);
  }

  g_ptr_array_set_size(rows, 0);

  if( input_expander != NULL )
  {
    gtk_widget_destroy(input_expander);
    input_expander = NULL;
  }

  for( i = 0; i < 9; i++ )
  {
    if( input_col_headers[i] != NULL )
    {
      gtk_widget_destroy(input_col_headers[i]);
      input_col_headers[i] = NULL;
    }
  }

  if( calc_expander != NULL )
  {
    gtk_widget_destroy(calc_expander);
    calc_expander = NULL;
  }

  for( i = 0; i < 9; i++ )
  {
    if( calc_col_headers[i] != NULL )
    {
      gtk_widget_destroy(calc_col_headers[i]);
      calc_col_headers[i] = NULL;
    }
  }
}

/*------------------------------------------------------------------------*/

gboolean
sy_overrides_init(void)
{
  GError *gerror = NULL;

  if( sy_overrides_window != NULL )
    return TRUE;

  /* Create builder and load glade file */
  sy_overrides_builder = gtk_builder_new();
  if( !gtk_builder_add_from_resource(sy_overrides_builder,
        "/sy_overrides.glade", &gerror) )
  {
    pr_err("failed to load glade: %s\n", gerror->message);
    g_error_free(gerror);
    return FALSE;
  }

  gtk_builder_connect_signals(sy_overrides_builder, NULL);

  sy_overrides_window = GTK_WIDGET(
      gtk_builder_get_object(sy_overrides_builder, "sy_overrides_window"));
  content_grid = GTK_WIDGET(
      gtk_builder_get_object(sy_overrides_builder, "sy_overrides_content"));

  if( sy_overrides_window == NULL || content_grid == NULL )
  {
    pr_err("failed to get widgets from glade\n");
    return FALSE;
  }

  /* Scroll the listing to each widget taking focus, a row's box the problem
   * pane focuses included */
  gtk_container_set_focus_vadjustment(GTK_CONTAINER(content_grid),
      gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(
          Builder_Get_Object(sy_overrides_builder, "sy_overrides_scroll"))));

  /* Initialize rows array */
  rows = g_ptr_array_new();

  /* Load size groups from glade */
  sg.name = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_name"));
  sg.value = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_value"));
  sg.override = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_override"));
  sg.check = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_check"));
  sg.opt = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_opt"));
  sg.min = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_min"));
  sg.slider = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_slider"));
  sg.max = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_max"));
  sg.expr = GTK_SIZE_GROUP(gtk_builder_get_object(sy_overrides_builder, "column_sg_expr"));

  /* Setup CSS provider for strikethrough */
  css_provider = gtk_css_provider_new();
  gtk_css_provider_load_from_resource(css_provider, "/sy_overrides.css");
  gtk_style_context_add_provider_for_screen(
      gdk_screen_get_default(),
      GTK_STYLE_PROVIDER(css_provider),
      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

  /* Get auto-apply widgets */
  auto_apply_check = GTK_WIDGET(
      gtk_builder_get_object(sy_overrides_builder, "sy_overrides_auto_apply"));
  busy_spinner = GTK_WIDGET(
      gtk_builder_get_object(sy_overrides_builder, "sy_overrides_busy_spinner"));
  apply_button = GTK_WIDGET(
      gtk_builder_get_object(sy_overrides_builder, "sy_overrides_apply"));

  if( auto_apply_check != NULL )
  {
    g_signal_connect(auto_apply_check, "toggled",
        G_CALLBACK(on_auto_apply_toggled), NULL);
  }
  else
  {
    /* Auto-apply checkbox not found in glade */
  }

  /* Show the apply suppression of an optimizer run that outlived an earlier window */
  apply_widgets_sync();

  /* Initialize optimizer panel widgets from builder */
  opt_ui_init(sy_overrides_builder);

  return TRUE;
}

/*------------------------------------------------------------------------*/

void
sy_overrides_show(void)
{
  if( sy_overrides_window == NULL )
  {
    if( !sy_overrides_init() )
      return;
  }

  /* Restore window geometry from config */
  Set_Window_Geometry(sy_overrides_window,
      rc_config.sy_overrides_x, rc_config.sy_overrides_y,
      rc_config.sy_overrides_width, rc_config.sy_overrides_height);

  sy_overrides_refresh();
  gtk_widget_show(sy_overrides_window);
  gtk_window_present(GTK_WINDOW(sy_overrides_window));
}

/*------------------------------------------------------------------------*/

void
sy_overrides_hide(void)
{
  if( sy_overrides_window != NULL )
    gtk_widget_hide(sy_overrides_window);
}

/*------------------------------------------------------------------------*/

/**
 * sy_row_of_symbol() - find the row listing a symbol
 * @symbol: symbol name as a card writes it
 *
 * Return: the row listing @symbol, or NULL when the window lists none
 */
static sy_row_t *
sy_row_of_symbol(const gchar *symbol)
{
  gchar key[SY_NAME_LEN];
  sy_row_t *found = NULL;
  guint i;

  /* A window whose build failed holds no rows */
  if( rows == NULL )
    return NULL;

  /* Rows carry the symbol table's keys */
  sy_normalize_name(symbol, key, sizeof(key));

  for( i = 0; (found == NULL) && (i < rows->len); i++ )
  {
    sy_row_t *row = g_ptr_array_index(rows, i);

    if( strcmp(row->name, key) == 0 )
      found = row;
    else
    {
      /* The row lists another symbol */
    }
  }

  return found;
}

/*------------------------------------------------------------------------*/

/**
 * sy_row_section_expand() - expand the section listing a row and show its rows
 * @row: row to show
 *
 * Writes the expander programmatically, so its handler is blocked across the
 * write and the section's rows are shown here.
 */
static void
sy_row_section_expand(const sy_row_t *row)
{
  GtkWidget *expander = row->is_calculated ? calc_expander : input_expander;

  SIGNAL_BLOCK(expander, on_expander_notify_expanded);
  gtk_expander_set_expanded(GTK_EXPANDER(expander), TRUE);
  SIGNAL_UNBLOCK(expander, on_expander_notify_expanded);

  apply_visibility_filter();
}

/*------------------------------------------------------------------------*/

/**
 * sy_row_override_holder() - name the box holding a row's override on
 * @row: row listing the symbol
 *
 * Return: the Opt box while Opt holds the override box checked and
 * insensitive, the override box otherwise
 */
static GtkWidget *
sy_row_override_holder(const sy_row_t *row)
{
  GtkWidget *holder;

  if( gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->opt_check)) )
    holder = row->opt_check;
  else
    holder = row->override_check;

  return holder;
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_open() - open the window as its menu item does
 *
 * Checks the item programmatically, so its handler is blocked across the
 * write; a window already shown keeps its rows and the edits they hold.
 */
static void
sy_overrides_open(void)
{
  GtkWidget *menu_item;

  /* A shown window stays as its user left it */
  if( (sy_overrides_window != NULL) && gtk_widget_get_visible(sy_overrides_window) )
    return;

  menu_item = Builder_Get_Object(main_window_builder, "show_sy_overrides");
  SIGNAL_BLOCK(menu_item, on_show_sy_overrides_activate);
  gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(menu_item), TRUE);
  SIGNAL_UNBLOCK(menu_item, on_show_sy_overrides_activate);

  sy_overrides_show();
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_symbol_focus() - open the window focused on the box holding a
 * symbol's override on
 * @symbol: symbol name as a card writes it
 *
 * Expands the section listing the symbol and focuses its override box, or its
 * Opt box while Opt holds the override on, toggling neither.  The focus
 * outline shows, which a window raised by a pointer press leaves hidden.
 */
void
sy_overrides_symbol_focus(const gchar *symbol)
{
  sy_row_t *row;

  sy_overrides_open();
  row = sy_row_of_symbol(symbol);

  if( row == NULL )
  {
    /* A window listed while a load rebuilds the symbol table can lack it */
    pr_warn("Symbol Overrides lists no symbol %s, so no override box takes focus\n",
        symbol);
  }
  else
  {
    sy_row_section_expand(row);
    gtk_window_present(GTK_WINDOW(sy_overrides_window));
    gtk_window_set_focus_visible(GTK_WINDOW(sy_overrides_window), TRUE);
    gtk_widget_grab_focus(sy_row_override_holder(row));
  }
}

/*------------------------------------------------------------------------*/

void
sy_overrides_refresh(void)
{
  GPtrArray *collect_array;
  guint i;
  sy_collect_t *data;
  sy_row_t *row;
  gint grid_row;

  if( sy_overrides_window == NULL )
    return;

  clear_rows();

  collect_array = g_ptr_array_new();
  sy_foreach(populate_row_callback, collect_array);

  if( collect_array->len == 0 )
  {
    g_ptr_array_free(collect_array, TRUE);

    /* A deck holding no symbol gives Start nothing to optimize */
    opt_ui_start_sync();
    return;
  }

  g_ptr_array_sort(collect_array, compare_rows_by_calculated);

  grid_row = 0;

  for( i = 0; i < collect_array->len; i++ )
  {
    data = g_ptr_array_index(collect_array, i);

    if( !data->is_calculated && input_expander == NULL )
    {
      input_expander = gtk_expander_new(_("Input Symbols"));
      gtk_expander_set_expanded(GTK_EXPANDER(input_expander), TRUE);
      gtk_widget_set_margin_top(input_expander, 6);
      gtk_widget_set_margin_bottom(input_expander, 2);
      gtk_grid_attach(GTK_GRID(content_grid), input_expander, 0, grid_row, 9, 1);
      gtk_widget_show_all(input_expander);

      g_signal_connect(input_expander, "notify::expanded",
          G_CALLBACK(on_expander_notify_expanded), NULL);

      grid_row++;

      create_column_headers(input_col_headers, GTK_GRID(content_grid), grid_row, 9);
      grid_row++;
    }
    else if( data->is_calculated && calc_expander == NULL )
    {
      calc_expander = gtk_expander_new(_("Calculated Symbols"));
      gtk_expander_set_expanded(GTK_EXPANDER(calc_expander), FALSE);
      gtk_widget_set_margin_top(calc_expander, 6);
      gtk_widget_set_margin_bottom(calc_expander, 2);
      gtk_grid_attach(GTK_GRID(content_grid), calc_expander, 0, grid_row, 9, 1);
      gtk_widget_show_all(calc_expander);

      g_signal_connect(calc_expander, "notify::expanded",
          G_CALLBACK(on_expander_notify_expanded), NULL);

      grid_row++;

      create_column_headers(calc_col_headers, GTK_GRID(content_grid), grid_row, 9);
      grid_row++;
    }
    else
    {
      /* Rows within existing section: no header creation needed */
    }

    row = g_new0(sy_row_t, 1);
    row->name = g_strdup(data->name);
    row->original_value = data->value;
    row->min_value = data->min_value;
    row->max_value = data->max_value;
    row->is_calculated = data->is_calculated;

    populate_row_widgets(row, GTK_GRID(content_grid), grid_row,
        data->expression, data->override_value, data->override_active,
        !data->is_calculated);

    /* Restore optimization flag from symbol table */
    if( !data->is_calculated && data->opt_active )
    {
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(row->opt_check), TRUE);
    }

    grid_row++;

    g_ptr_array_add(rows, row);
  }

  for( i = 0; i < collect_array->len; i++ )
  {
    data = g_ptr_array_index(collect_array, i);
    g_free(data->name);
    g_free(data->expression);
    g_free(data);
  }

  g_ptr_array_free(collect_array, TRUE);

  apply_visibility_filter();
  last_applied_hash = compute_override_hash();

  /* The rebuilt rows decide whether Start has a symbol to optimize */
  opt_ui_start_sync();
}

/*------------------------------------------------------------------------*/

/* Uncheck menu item and destroy window */
static void
uncheck_menu_and_destroy_window(void)
{
  GtkWidget *menu_item;

  if( sy_overrides_window == NULL )
    return;

  menu_item = Builder_Get_Object(main_window_builder, "show_sy_overrides");
  if( menu_item != NULL )
  {
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(menu_item), FALSE);
  }
  else
  {
    /* Menu item not available */
  }

  Gtk_Widget_Destroy(&sy_overrides_window);
}

/*------------------------------------------------------------------------*/

void
sy_overrides_close_if_empty(void)
{
  if( sy_overrides_window == NULL )
    return;

  if( sy_get_count() == 0 )
  {
    uncheck_menu_and_destroy_window();
  }
  else
  {
    /* Symbols exist: window remains open */
  }
}

/*------------------------------------------------------------------------*/

void
sy_overrides_cleanup(void)
{
  /* End auto-apply with the window */
  auto_apply_end();

  opt_ui_cleanup();
  clear_rows();

  if( rows != NULL )
  {
    g_ptr_array_free(rows, TRUE);
    rows = NULL;
  }

  if( css_provider != NULL )
  {
    g_object_unref(css_provider);
    css_provider = NULL;
  }

  memset(&sg, 0, sizeof(sg));

  if( sy_overrides_builder != NULL )
  {
    g_object_unref(sy_overrides_builder);
    sy_overrides_builder = NULL;
  }

  sy_overrides_window = NULL;
  content_grid = NULL;
  input_expander = NULL;
  calc_expander = NULL;
  busy_spinner = NULL;
  auto_apply_check = NULL;
  apply_button = NULL;
}

/*------------------------------------------------------------------------*/

/* Signal handler: menu item activate */
void
on_show_sy_overrides_activate(GtkMenuItem *menuitem, gpointer user_data)
{
  (void)user_data;

  if( gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(menuitem)) )
    sy_overrides_show();
  else
    sy_overrides_hide();
}

/*------------------------------------------------------------------------*/

/* Signal handler: window delete event */
gboolean
on_sy_overrides_window_delete_event(GtkWidget *widget, GdkEvent *event, gpointer user_data)
{
  (void)widget;
  (void)event;
  (void)user_data;

  uncheck_menu_and_destroy_window();
  return TRUE;
}

/*------------------------------------------------------------------------*/

/* Signal handler: window destroy event */
void
on_sy_overrides_window_destroy(GObject *object, gpointer user_data)
{
  (void)object;
  (void)user_data;

  sy_overrides_cleanup();
}

/*------------------------------------------------------------------------*/

/* Signal handler: Apply button clicked */
void
on_sy_overrides_apply_clicked(GtkButton *button, gpointer user_data)
{
  (void)button;
  (void)user_data;

  /* Blocked during optimization to prevent deadlock */
  if( opt_is_running() )
    return;

  apply_overrides_and_reload();
}

/*------------------------------------------------------------------------*/

/* Signal handler: Cancel button clicked */
void
on_sy_overrides_cancel_clicked(GtkButton *button, gpointer user_data)
{
  (void)button;
  (void)user_data;

  sy_overrides_refresh();
}

/*------------------------------------------------------------------------*/

/* Signal handler: Close button clicked */
void
on_sy_overrides_close_clicked(GtkButton *button, gpointer user_data)
{
  GtkWidget *menu_item;

  (void)button;
  (void)user_data;

  /* Uncheck menu item */
  menu_item = Builder_Get_Object(main_window_builder, "show_sy_overrides");
  gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(menu_item), FALSE);

  sy_overrides_hide();
}

/*------------------------------------------------------------------------*/

/* Signal handler: Opt checkbox toggled.
 * When Opt is checked, force override checked and insensitive.
 * When Opt is unchecked, restore override sensitivity. */
static void
on_opt_check_toggled(GtkToggleButton *button, gpointer user_data)
{
  sy_row_t *row = (sy_row_t *)user_data;
  gboolean opt_active;

  (void)button;

  opt_active = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->opt_check));

  if( opt_active )
  {
    /* Force override on and lock it */
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(row->override_check), TRUE);
    gtk_widget_set_sensitive(row->override_check, FALSE);
    gtk_widget_set_tooltip_text(row->override_check,
        _("Controls whether this parameter overrides the NEC model value.\n"
          "Uncheck Opt to control independently."));
    set_row_sensitivity(row, TRUE);
  }
  else
  {
    /* Restore override checkbox to user control */
    gtk_widget_set_sensitive(row->override_check, TRUE);
    gtk_widget_set_tooltip_text(row->override_check, NULL);
    set_row_sensitivity(row,
        gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->override_check)));
  }

  /* The Opt flags decide whether Start has a symbol to optimize */
  opt_ui_start_sync();
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_get_opt_vars - build simple_var_t array from Opt-checked rows
 */
int
sy_overrides_get_opt_vars(simple_var_t **vars_out)
{
  guint i;
  int count;
  int idx;
  sy_row_t *row;
  simple_var_t *vars;
  const gchar *text;
  gdouble val;
  gdouble min_val;
  gdouble max_val;

  *vars_out = NULL;

  if( rows == NULL || rows->len == 0 )
  {
    return 0;
  }

  /* Count Opt-checked input rows */
  count = 0;
  for( i = 0; i < rows->len; i++ )
  {
    row = g_ptr_array_index(rows, i);
    if( !row->is_calculated &&
        gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->opt_check)) )
    {
      count++;
    }
  }

  if( count == 0 )
  {
    return 0;
  }

  vars = g_new0(simple_var_t, count);
  idx = 0;

  for( i = 0; i < rows->len; i++ )
  {
    row = g_ptr_array_index(rows, i);
    if( row->is_calculated ||
        !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(row->opt_check)) )
    {
      continue;
    }

    text = gtk_entry_get_text(GTK_ENTRY(row->override_entry));
    val = g_strtod(text, NULL);
    min_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->min_entry)), NULL);
    max_val = g_strtod(gtk_entry_get_text(GTK_ENTRY(row->max_entry)), NULL);

    vars[idx].name = row->name;
    vars[idx].values = gsl_vector_alloc(1);
    gsl_vector_set(vars[idx].values, 0, val);

    vars[idx].min = gsl_vector_alloc(1);
    gsl_vector_set(vars[idx].min, 0, min_val);

    vars[idx].max = gsl_vector_alloc(1);
    gsl_vector_set(vars[idx].max, 0, max_val);

    vars[idx].enabled = NULL;
    vars[idx].perturb_scale = NULL;
    vars[idx].round_each = NULL;
    vars[idx].round_result = NULL;

    idx++;
  }

  *vars_out = vars;
  return count;
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_free_opt_vars - free array returned by sy_overrides_get_opt_vars
 */
void
sy_overrides_free_opt_vars(simple_var_t *vars, int num_vars)
{
  int i;

  if( vars == NULL )
  {
    return;
  }

  for( i = 0; i < num_vars; i++ )
  {
    if( vars[i].values != NULL )
    {
      gsl_vector_free(vars[i].values);
    }

    if( vars[i].min != NULL )
    {
      gsl_vector_free(vars[i].min);
    }

    if( vars[i].max != NULL )
    {
      gsl_vector_free(vars[i].max);
    }
  }

  g_free(vars);
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_apply_suspend - end auto-apply activity and disable Apply and Auto Apply for an optimizer run
 */
void
sy_overrides_apply_suspend(void)
{
  auto_apply_cancel();
  apply_widgets_sync();
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_apply_resume - enable Apply and Auto Apply after an optimizer run
 *
 * Interface entry for the optimizer's completion handler, which reaches the
 * private widget state only through it; applies resume with the next
 * override edit.
 */
void
sy_overrides_apply_resume(void)
{
  apply_widgets_sync();
}

/*------------------------------------------------------------------------*/

/**
 * sy_overrides_set_opt_results - update override entries from optimizer results
 */
void
sy_overrides_set_opt_results(const simple_var_t *vars, int num_vars)
{
  int v;
  sy_row_t *row;

  if( rows == NULL || vars == NULL )
  {
    return;
  }

  for( v = 0; v < num_vars; v++ )
  {
    if( vars[v].name == NULL || vars[v].values == NULL )
    {
      continue;
    }

    row = sy_row_of_symbol(vars[v].name);
    if( row != NULL )
      set_entry_value(GTK_ENTRY(row->override_entry),
          gsl_vector_get(vars[v].values, 0));
    else
    {
      /* The window no longer lists the result's symbol */
    }
  }
}
