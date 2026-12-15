/*
 *  Optimizer configuration UI panel.
 *
 *  Looks up widgets from the sy_overrides GtkBuilder and populates
 *  the fitness goals grid programmatically from meas_fitness_defaults[].
 *  Provides Start/Cancel buttons and status display.
 *
 *  Copyright (C) 2025 eWheeler, Inc. <https://www.linuxglobal.com/>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef OPT_UI_H
#define OPT_UI_H 1

#include "common.h"
#include "optimizers/opt_fitness.h"

/**
 * opt_ui_init - initialize optimizer panel from Glade builder
 * @builder: GtkBuilder containing opt_* widget IDs
 *
 * Looks up all optimizer widgets from the builder, builds the
 * fitness goals grid programmatically, and connects signals.
 */
void opt_ui_init(GtkBuilder *builder);

/**
 * opt_ui_cleanup - release references to optimizer panel widgets
 *
 * NULLs all static widget pointers.  Widgets are owned by the
 * builder and destroyed with the window.
 */
void opt_ui_cleanup(void);

/**
 * opt_ui_start_sync - show whether Start can begin an optimization, naming why not
 *
 * Derives the Start button's sensitivity and tooltip from the optimizer's
 * run state, the Opt-flagged symbols and the enabled fitness goals; each
 * edge changing one of them calls it.  Does nothing while the panel is not
 * built.
 */
void opt_ui_start_sync(void);

/**
 * opt_ui_get_fitness_config - read current UI state into fitness config
 * @cfg: output config to populate
 */
void opt_ui_get_fitness_config(fitness_config_t *cfg);

/**
 * opt_ui_update_status - refresh status label from optimizer log state
 *
 * Reads opt_get_log_state() and formats into the status label.
 * Safe to call when no optimizer is running (displays idle state).
 */
void opt_ui_update_status(void);

/**
 * opt_ui_update_selected_values - refresh Value from the selected frequency
 *
 * Writes the Value column alone and leaves every Score and the formula
 * total standing, because moving the displayed frequency changes no
 * optimizer input.  Value reads the best-so-far snapshot entry nearest the
 * selection while the optimizer runs, and the computed sweep step the
 * selection resolves to otherwise.
 *
 * Called on the GTK main thread.  Safe to call when no goals exist
 * or when frequency data is unavailable.
 */
void opt_ui_update_selected_values(void);

/**
 * opt_ui_update_values - refresh Value, Score, and formula total from NEC2 data
 *
 * Value follows the selected frequency as in
 * opt_ui_update_selected_values(), while each Score and the total reduce the
 * ordinary sweep band alone, so an extra slot computed for an off-grid
 * selection never enters a score.
 *
 * When the optimizer is running, refreshes from the best-so-far
 * measurement snapshot copied through opt_get_best_measurements.  If no
 * snapshot exists yet, leaves the row labels untouched to avoid flashing
 * dashes and shows the total from opt_get_best_fitness().
 *
 * When idle, computes the sweep's measurements via meas_calc_steps(), updates
 * each goal row's Value/Score labels, and shows the total fitness score in
 * the formula display as "F = ... = Score".
 *
 * Called on the GTK main thread.  Safe to call when no goals exist
 * or when frequency data is unavailable.
 */
void opt_ui_update_values(void);

#endif
