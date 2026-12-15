/*
 *  Optimizer UI — fitness goal row management and row signal handlers.
 *
 *  Copyright (C) 2025 eWheeler, Inc. <https://www.linuxglobal.com/>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#include "opt_ui_internal.h"
#include "opt_file.h"

/* Forward declarations for signal callbacks referenced in create_goal_row
 * and build_goals_grid before their definitions. */
static void on_goal_toggled(GtkToggleButton *togglebutton, gpointer user_data);
static void on_goal_param_changed(GtkWidget *widget, gpointer user_data);
static void on_metric_changed(GtkComboBox *combo, gpointer user_data);
static void on_remove_row_clicked(GtkButton *button, gpointer user_data);
static void on_add_metric_clicked(GtkButton *button, gpointer user_data);

/*------------------------------------------------------------------------*/

/**
 * rebuild_grid_rows - remove all rows from grid and re-add from list
 *
 * Row 0 is always the header.  Goal rows start at row 1.
 * The add-metric button is placed after the last row.
 */
static void rebuild_grid_rows(void)
{
	GList *iter;
	int row;
	int col;

	if (goals_grid == NULL)
	{
		return;
	}

	/* Remove all goal row widgets from grid (header stays at row 0) */
	for (iter = goal_row_list; iter != NULL; iter = iter->next)
	{
		opt_goal_row_t *gr = (opt_goal_row_t *)iter->data;

		for (col = 0; col < GR_NUM_COLS; col++)
		{
			g_object_ref(gr->w[col]);
			gtk_container_remove(GTK_CONTAINER(goals_grid), gr->w[col]);
		}
	}

	/* Remove totals row so it can be repositioned */
	if (totals_formula_label != NULL)
	{
		g_object_ref(totals_formula_label);
		gtk_container_remove(GTK_CONTAINER(goals_grid),
			totals_formula_label);
	}
	if (totals_score_label != NULL)
	{
		g_object_ref(totals_score_label);
		gtk_container_remove(GTK_CONTAINER(goals_grid),
			totals_score_label);
	}

	/* Re-attach goal rows in order */
	row = 1;
	for (iter = goal_row_list; iter != NULL; iter = iter->next)
	{
		opt_goal_row_t *gr = (opt_goal_row_t *)iter->data;

		for (col = 0; col < GR_NUM_COLS; col++)
		{
			gtk_grid_attach(GTK_GRID(goals_grid),
				gr->w[col], col, row, 1, 1);
			g_object_unref(gr->w[col]);
		}

		row++;
	}

	/* Totals row always last */
	if (totals_formula_label != NULL)
	{
		gtk_grid_attach(GTK_GRID(goals_grid),
			totals_formula_label, GR_FORMULA, row, 1, 1);
		g_object_unref(totals_formula_label);
	}
	if (totals_score_label != NULL)
	{
		gtk_grid_attach(GTK_GRID(goals_grid),
			totals_score_label, GR_SCORE, row, 1, 1);
		g_object_unref(totals_score_label);
	}

	gtk_widget_show_all(goals_grid);
}

/*------------------------------------------------------------------------*/

/**
 * create_goal_row - allocate and populate a goal row for a measurement
 * @meas_index: MEASUREMENT_INDEXES value
 * @enabled: whether the checkbox starts active
 *
 * Creates all widgets, connects signals, sets defaults from
 * meas_fitness_defaults[].
 */
static opt_goal_row_t *create_goal_row(int meas_index, int enabled)
{
	opt_goal_row_t *gr = NULL;
	const meas_fitness_default_t *def;
	gchar buf[32];
	int i;

	mem_new(&gr);
	def = &meas_fitness_defaults[meas_index];

	/* Enabled checkbox */
	gr->w[GR_ENABLED] = gtk_check_button_new();
	gtk_toggle_button_set_active(
		GTK_TOGGLE_BUTTON(gr->w[GR_ENABLED]), enabled);
	g_signal_connect(gr->w[GR_ENABLED], "toggled",
		G_CALLBACK(on_goal_toggled), NULL);

	/* List goal-eligible measurements in the dropdown */
	gr->w[GR_METRIC] = gtk_combo_box_text_new();
	for (i = 0; i < MEAS_COUNT; i++)
	{
		if (meas_fitness_defaults[i].goal_ineligible)
			continue;

		gtk_combo_box_text_append_text(
			GTK_COMBO_BOX_TEXT(gr->w[GR_METRIC]),
			_(meas_display_names[i]));
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_METRIC]),
		meas_to_metric_combo_index(meas_index));
	gtk_widget_set_tooltip_text(gr->w[GR_METRIC],
		_(meas_descriptions[meas_index]));
	g_signal_connect(gr->w[GR_METRIC], "changed",
		G_CALLBACK(on_metric_changed), gr);

	/* Value display (read-only, shows current NEC2 value) */
	gr->w[GR_VALUE] = gtk_label_new(READOUT_PLACEHOLDER);
	gtk_label_set_xalign(GTK_LABEL(gr->w[GR_VALUE]), 1.0);
	gtk_label_set_width_chars(GTK_LABEL(gr->w[GR_VALUE]), OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_VALUE],
		_("Current NEC2 value at the frequency spinner position"));

	/* Transform dropdown */
	gr->w[GR_TRANSFORM] = gtk_combo_box_text_new();
	for (i = 0; i < FIT_DIR_COUNT; i++)
	{
		gtk_combo_box_text_append_text(
			GTK_COMBO_BOX_TEXT(gr->w[GR_TRANSFORM]),
			_(fitness_direction_names[i]));
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_TRANSFORM]),
		def->direction);
	gtk_widget_set_tooltip_markup(gr->w[GR_TRANSFORM],
		_(fitness_direction_tooltips[def->direction]));
	g_signal_connect(gr->w[GR_TRANSFORM], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* Target */
	snprintf(buf, sizeof(buf), "%.4g", def->default_target);
	gr->w[GR_TARGET] = make_entry(buf, OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_TARGET],
		_("Goal value for the measurement"));
	g_signal_connect(gr->w[GR_TARGET], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* Exponent */
	snprintf(buf, sizeof(buf), "%.4g", def->default_exponent);
	gr->w[GR_EXP] = make_entry(buf, OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_EXP],
		_("Exponent applied to the transform result"));
	g_signal_connect(gr->w[GR_EXP], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* Reduce combo */
	gr->w[GR_REDUCE] = gtk_combo_box_text_new();
	for (i = 0; i < FIT_REDUCE_COUNT; i++)
	{
		gtk_combo_box_text_append_text(
			GTK_COMBO_BOX_TEXT(gr->w[GR_REDUCE]),
			fitness_reduce_names[i]);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_REDUCE]),
		def->default_reduce);
	gtk_widget_set_tooltip_markup(gr->w[GR_REDUCE],
		_(fitness_reduce_tooltips[def->default_reduce]));
	g_signal_connect(gr->w[GR_REDUCE], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* Weight */
	snprintf(buf, sizeof(buf), "%.4g", def->default_weight);
	gr->w[GR_WEIGHT] = make_entry(buf, OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_WEIGHT],
		_("Multiplier applied after reduction"));
	g_signal_connect(gr->w[GR_WEIGHT], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* MHz min */
	gr->w[GR_MHZ_MIN] = make_entry("", OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_MHZ_MIN],
		_("Lower frequency bound (empty = all frequencies)"));
	g_signal_connect(gr->w[GR_MHZ_MIN], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* MHz max */
	gr->w[GR_MHZ_MAX] = make_entry("", OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_MHZ_MAX],
		_("Upper frequency bound (empty = all frequencies)"));
	g_signal_connect(gr->w[GR_MHZ_MAX], "changed",
		G_CALLBACK(on_goal_param_changed), gr);

	/* Formula fragment (read-only, Pango markup showing this row's term) */
	gr->w[GR_FORMULA] = gtk_label_new(READOUT_PLACEHOLDER);
	gtk_label_set_use_markup(GTK_LABEL(gr->w[GR_FORMULA]), TRUE);
	gtk_label_set_xalign(GTK_LABEL(gr->w[GR_FORMULA]), 1.0);
	gtk_widget_set_tooltip_text(gr->w[GR_FORMULA],
		_("Formula term for this objective"));

	/* Score display (read-only, shows weight × reduce(transform(...))) */
	gr->w[GR_SCORE] = gtk_label_new(READOUT_PLACEHOLDER);
	gtk_label_set_xalign(GTK_LABEL(gr->w[GR_SCORE]), 1.0);
	gtk_label_set_width_chars(GTK_LABEL(gr->w[GR_SCORE]), OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(gr->w[GR_SCORE],
		_("Computed: weight × reduce(transform(value, target, exp))"));

	/* Remove button */
	gr->w[GR_REMOVE] = gtk_button_new_with_label("−");
	gtk_widget_set_tooltip_text(gr->w[GR_REMOVE], _("Remove this objective"));
	g_signal_connect(gr->w[GR_REMOVE], "clicked",
		G_CALLBACK(on_remove_row_clicked), gr);

	/* Auto-save .opt on goal row changes */
	{
		static const struct
		{
			enum goal_row_col col;
			void (*connect)(GtkWidget *);
		} goal_save_map[] = {
			{ GR_ENABLED,   opt_file_connect_check },
			{ GR_METRIC,    opt_file_connect_combo },
			{ GR_TRANSFORM, opt_file_connect_combo },
			{ GR_TARGET,    opt_file_connect_entry },
			{ GR_EXP,       opt_file_connect_entry },
			{ GR_REDUCE,    opt_file_connect_combo },
			{ GR_WEIGHT,    opt_file_connect_entry },
			{ GR_MHZ_MIN,   opt_file_connect_entry },
			{ GR_MHZ_MAX,   opt_file_connect_entry },
		};
		size_t s;

		for (s = 0; s < sizeof(goal_save_map) / sizeof(goal_save_map[0]); s++)
		{
			goal_save_map[s].connect(gr->w[goal_save_map[s].col]);
		}
	}

	return gr;
}

/*------------------------------------------------------------------------*/

/**
 * destroy_goal_row - free a goal row and its widgets
 */
void destroy_goal_row(opt_goal_row_t *gr)
{
	int col;

	for (col = 0; col < GR_NUM_COLS; col++)
	{
		gtk_widget_destroy(gr->w[col]);
	}

	mem_free(&gr);
}

/*------------------------------------------------------------------------*/

/**
 * add_goal_row - create a row and append to the dynamic list
 * @meas_index: MEASUREMENT_INDEXES value
 * @enabled: whether the checkbox starts active
 */
static void add_goal_row(int meas_index, int enabled)
{
	opt_goal_row_t *gr;

	gr = create_goal_row(meas_index, enabled);
	goal_row_list = g_list_append(goal_row_list, gr);
	rebuild_grid_rows();
	opt_ui_update_formula_and_values();
	opt_ui_start_sync();
}

/*------------------------------------------------------------------------*/

/**
 * build_goals_grid - create fitness goals grid header and default rows
 */
void build_goals_grid(void)
{
	GtkWidget *label;
	GtkWidget *add_button;

	goals_grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(goals_grid), 2);
	gtk_grid_set_column_spacing(GTK_GRID(goals_grid), 4);

	/* Header row — arrows show the computation pipeline */
	{
		const gchar *headers[GR_NUM_COLS] = {
			[GR_ENABLED]   = "\u2713",
			[GR_METRIC]    = _("Measurement"),
			[GR_VALUE]     = _("Value"),
			[GR_TRANSFORM] = _("Transform →"),
			[GR_TARGET]    = _("Target"),
			[GR_EXP]       = _("Exp →"),
			[GR_REDUCE]    = _("Reduce →"),
			[GR_WEIGHT]    = _("Weight"),
			[GR_MHZ_MIN]   = _("MHz lo"),
			[GR_MHZ_MAX]   = _("MHz hi →"),
			[GR_FORMULA]   = _("Formula →"),
			[GR_SCORE]     = _("Score"),
			[GR_REMOVE]    = "",
		};
		int col;

		for (col = 0; col < GR_NUM_COLS; col++)
		{
			gchar *markup;

			label = gtk_label_new(NULL);
			markup = g_markup_printf_escaped(
				"<b><u>%s</u></b>", headers[col]);
			gtk_label_set_markup(GTK_LABEL(label), markup);
			g_free(markup);
			gtk_grid_attach(GTK_GRID(goals_grid), label, col, 0, 1, 1);
		}
	}

	/* Totals row: formula summary and total score */
	totals_formula_label = gtk_label_new(NULL);
	gtk_label_set_use_markup(GTK_LABEL(totals_formula_label), TRUE);
	gtk_label_set_xalign(GTK_LABEL(totals_formula_label), 1.0);

	totals_score_label = gtk_label_new(READOUT_PLACEHOLDER);
	gtk_label_set_use_markup(GTK_LABEL(totals_score_label), TRUE);
	gtk_label_set_xalign(GTK_LABEL(totals_score_label), 1.0);
	gtk_label_set_width_chars(GTK_LABEL(totals_score_label),
		OPT_UI_ENTRY_WIDTH);
	gtk_widget_set_tooltip_text(totals_score_label,
		_("Optimizer minimizes this value"));

	/* Default rows: VSWR, gain_max */
	add_goal_row(MEAS_VSWR, 1);
	add_goal_row(MEAS_GAIN_MAX, 1);

	/* Add-metric button below the grid */
	add_button = gtk_button_new_with_label(_("+ Add Metric"));
	g_signal_connect(add_button, "clicked",
		G_CALLBACK(on_add_metric_clicked), NULL);

	gtk_box_pack_start(GTK_BOX(goals_container), goals_grid, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(goals_container), add_button, FALSE, FALSE, 4);
	gtk_widget_show_all(goals_container);
}

/*------------------------------------------------------------------------*/

/**
 * on_goal_toggled - handle fitness goal checkbox toggle
 */
static void on_goal_toggled(GtkToggleButton *togglebutton, gpointer user_data)
{
	(void)togglebutton;
	(void)user_data;

	opt_ui_update_formula_and_values();
	opt_ui_start_sync();
}

/*------------------------------------------------------------------------*/

/**
 * on_goal_param_changed - handle any goal parameter widget change
 *
 * Triggers formula display refresh when weight, exponent, target,
 * direction, reduce, or MHz range entries are modified.
 */
static void on_goal_param_changed(GtkWidget *widget, gpointer user_data)
{
	opt_goal_row_t *gr = (opt_goal_row_t *)user_data;
	int dir_idx;
	int red_idx;

	(void)widget;

	/* Update direction and reduce tooltips from current selection */
	if (gr != NULL)
	{
		dir_idx = gtk_combo_box_get_active(
			GTK_COMBO_BOX(gr->w[GR_TRANSFORM]));
		if (dir_idx >= 0 && dir_idx < FIT_DIR_COUNT)
		{
			gtk_widget_set_tooltip_markup(gr->w[GR_TRANSFORM],
				_(fitness_direction_tooltips[dir_idx]));
		}

		red_idx = gtk_combo_box_get_active(
			GTK_COMBO_BOX(gr->w[GR_REDUCE]));
		if (red_idx >= 0 && red_idx < FIT_REDUCE_COUNT)
		{
			gtk_widget_set_tooltip_markup(gr->w[GR_REDUCE],
				_(fitness_reduce_tooltips[red_idx]));
		}
	}

	opt_ui_update_formula_and_values();
}

/*------------------------------------------------------------------------*/

/**
 * on_metric_changed - handle metric dropdown selection change
 *
 * Updates tooltip and auto-fills defaults from meas_fitness_defaults[].
 */
static void on_metric_changed(GtkComboBox *combo, gpointer user_data)
{
	opt_goal_row_t *gr = (opt_goal_row_t *)user_data;
	int combo_idx;
	int meas_index;
	const meas_fitness_default_t *def;
	gchar buf[32];

	combo_idx = gtk_combo_box_get_active(combo);
	if (combo_idx < 0)
	{
		return;
	}

	meas_index = metric_combo_index_to_meas(combo_idx);
	def = &meas_fitness_defaults[meas_index];

	/* Update tooltip to show measurement description */
	gtk_widget_set_tooltip_text(GTK_WIDGET(combo),
		_(meas_descriptions[meas_index]));

	/* Auto-fill defaults */
	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_TRANSFORM]),
		def->direction);
	gtk_widget_set_tooltip_markup(gr->w[GR_TRANSFORM],
		_(fitness_direction_tooltips[def->direction]));

	snprintf(buf, sizeof(buf), "%.4g", def->default_weight);
	gtk_entry_set_text(GTK_ENTRY(gr->w[GR_WEIGHT]), buf);

	snprintf(buf, sizeof(buf), "%.4g", def->default_exponent);
	gtk_entry_set_text(GTK_ENTRY(gr->w[GR_EXP]), buf);

	snprintf(buf, sizeof(buf), "%.4g", def->default_target);
	gtk_entry_set_text(GTK_ENTRY(gr->w[GR_TARGET]), buf);

	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_REDUCE]),
		def->default_reduce);
	gtk_widget_set_tooltip_markup(gr->w[GR_REDUCE],
		_(fitness_reduce_tooltips[def->default_reduce]));
}

/*------------------------------------------------------------------------*/

/**
 * clear_goal_rows - remove all goal rows from the grid and list
 *
 * Destroys every goal row widget and empties goal_row_list.
 * The grid header (row 0) and add-metric button are preserved.
 */
void clear_goal_rows(void)
{
	GList *iter;

	for (iter = goal_row_list; iter != NULL; iter = iter->next)
	{
		opt_goal_row_t *gr = (opt_goal_row_t *)iter->data;

		destroy_goal_row(gr);
	}

	g_list_free(goal_row_list);
	goal_row_list = NULL;
}

/*------------------------------------------------------------------------*/

/**
 * add_goal_from_obj - create a goal row pre-populated from an objective
 * @obj: fitness objective with all fields set
 *
 * Creates the row with the objective's metric and enabled state,
 * then overwrites direction, target, exponent, reduce, weight,
 * and MHz range widgets to match the objective.
 */
void add_goal_from_obj(const fitness_objective_t *obj)
{
	opt_goal_row_t *gr;
	gchar buf[32];

	gr = create_goal_row(obj->meas_index, obj->enabled);

	/* Set direction */
	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_TRANSFORM]),
		obj->direction);

	/* Set target */
	snprintf(buf, sizeof(buf), "%.4g", obj->target);
	gtk_entry_set_text(GTK_ENTRY(gr->w[GR_TARGET]), buf);

	/* Set exponent */
	snprintf(buf, sizeof(buf), "%.4g", obj->exponent);
	gtk_entry_set_text(GTK_ENTRY(gr->w[GR_EXP]), buf);

	/* Set reduce */
	gtk_combo_box_set_active(GTK_COMBO_BOX(gr->w[GR_REDUCE]),
		obj->reduce);

	/* Set weight */
	snprintf(buf, sizeof(buf), "%.4g", obj->weight);
	gtk_entry_set_text(GTK_ENTRY(gr->w[GR_WEIGHT]), buf);

	/* Set MHz range (empty string for NAN = all frequencies) */
	if (!isnan(obj->mhz_min))
	{
		snprintf(buf, sizeof(buf), "%.4g", obj->mhz_min);
		gtk_entry_set_text(GTK_ENTRY(gr->w[GR_MHZ_MIN]), buf);
	}

	if (!isnan(obj->mhz_max))
	{
		snprintf(buf, sizeof(buf), "%.4g", obj->mhz_max);
		gtk_entry_set_text(GTK_ENTRY(gr->w[GR_MHZ_MAX]), buf);
	}

	goal_row_list = g_list_append(goal_row_list, gr);
	rebuild_grid_rows();
}

/*------------------------------------------------------------------------*/

/**
 * on_add_metric_clicked - add a new metric row with VSWR defaults
 */
static void on_add_metric_clicked(GtkButton *button, gpointer user_data)
{
	(void)button;
	(void)user_data;

	add_goal_row(MEAS_VSWR, 1);
	opt_file_save();
}

/*------------------------------------------------------------------------*/

/**
 * on_remove_row_clicked - remove the row associated with this button
 */
static void on_remove_row_clicked(GtkButton *button, gpointer user_data)
{
	opt_goal_row_t *gr = (opt_goal_row_t *)user_data;
	GList *link;

	(void)button;

	link = g_list_find(goal_row_list, gr);
	if (link == NULL)
	{
		return;
	}

	goal_row_list = g_list_delete_link(goal_row_list, link);
	destroy_goal_row(gr);
	rebuild_grid_rows();
	opt_ui_update_formula_and_values();
	opt_ui_start_sync();
	opt_file_save();
}
