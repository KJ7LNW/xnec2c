/*
 *  Synchronous NEC2 frequency loop evaluation for optimizer.
 *
 *  Copyright (C) 2025 eWheeler, Inc. <https://www.linuxglobal.com/>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 3 of the License, or
 *  (at your option) any later version.
 */

#include <string.h>

#include "opt_nec2_eval.h"
#include "../shared.h"
#include "../sy_expr.h"
#include "../console.h"
#include "../utils.h"

/* Synchronization for blocking the optimizer thread until freq loop completes */
static GMutex eval_mutex;
static GCond eval_cond;
static gboolean eval_initialized = FALSE;

/* Context passed to the GTK callback for override-and-reload, which records
 * the load generation before and after its reload */
typedef struct
{
	const simple_var_t *vars;
	int num_vars;
	uint32_t generation_before;
	uint32_t generation_after;
} eval_apply_ctx_t;

/*------------------------------------------------------------------------*/

/**
 * nec2_eval_init - initialize evaluation synchronization primitives
 */
void nec2_eval_init(void)
{
	if (eval_initialized)
	{
		return;
	}

	g_mutex_init(&eval_mutex);
	g_cond_init(&eval_cond);
	eval_initialized = TRUE;
}

/*------------------------------------------------------------------------*/

/**
 * nec2_eval_cleanup - release synchronization primitives
 */
void nec2_eval_cleanup(void)
{
	if (!eval_initialized)
	{
		return;
	}

	g_cond_clear(&eval_cond);
	g_mutex_clear(&eval_mutex);
	eval_initialized = FALSE;
}

/*------------------------------------------------------------------------*/

/**
 * nec2_eval_signal - signal that the frequency loop has completed
 */
void nec2_eval_signal(void)
{
	if (!eval_initialized)
	{
		return;
	}

	if (!g_mutex_trylock(&eval_mutex))
	{
		pr_warn("eval_mutex contention, blocking (thr=%lu)\n",
			(unsigned long)pthread_self());
		g_mutex_lock(&eval_mutex);
	}
	g_cond_signal(&eval_cond);
	g_mutex_unlock(&eval_mutex);
}

/*------------------------------------------------------------------------*/

/**
 * apply_vars_as_overrides - set SY symbol overrides from optimizer variables
 * @vars: simple_var_t array
 * @num_vars: length
 *
 * Each var's name maps to an SY symbol.  The first element of var->values
 * is applied as the override value.
 */
static void apply_vars_as_overrides(const simple_var_t *vars, int num_vars)
{
	int i;
	int j;

	for (i = 0; i < num_vars; i++)
	{
		if (vars[i].name == NULL || vars[i].values == NULL)
		{
			continue;
		}

		/* For single-valued variables, set element 0 */
		if (vars[i].values->size == 1)
		{
			sy_set_override(vars[i].name,
				gsl_vector_get(vars[i].values, 0), TRUE);
		}
		else
		{
			/* Multi-element: set indexed overrides (name_0, name_1, ...) */
			char indexed_name[128];

			for (j = 0; (size_t)j < vars[i].values->size; j++)
			{
				snprintf(indexed_name, sizeof(indexed_name),
					"%s_%d", vars[i].name, j);
				sy_set_override(indexed_name,
					gsl_vector_get(vars[i].values, j), TRUE);
			}
		}
	}
}

/*------------------------------------------------------------------------*/

/**
 * gtk_drain_pending - GTK main-thread callback: flush pending draw events
 *
 * Called via g_idle_add_once_sync after the frequency loop completes so
 * that all queued redraws are processed before the optimizer schedules
 * the next evaluation, reducing graph flicker.
 */
static void gtk_drain_pending(gpointer user_data)
{
	(void)user_data;

	while (gtk_events_pending())
	{
		gtk_main_iteration_do(FALSE);
	}
}

/*------------------------------------------------------------------------*/

/**
 * eval_apply_and_reload - GTK callback: set overrides, save .sy, reload
 * @user_data: pointer to eval_apply_ctx_t
 *
 * Runs on the GTK main thread via g_idle_add_once_sync.  Sets optimizer
 * variable overrides in the symbol table, persists all overrides to the
 * .sy file, and triggers Open_Input_File to re-read and run the freq loop.
 * Records the load generation around the reload, from which
 * eval_load_current() tells whether the model is this reload's own load.
 */
static void eval_apply_and_reload(gpointer user_data)
{
	eval_apply_ctx_t *ctx = (eval_apply_ctx_t *)user_data;
	char sy_filename[FILENAME_LEN];

	apply_vars_as_overrides(ctx->vars, ctx->num_vars);

	/* Persist overrides to .sy so sy_init + sy_load_overrides restores them */
	if (build_companion_path(rc_config.input_file, ".sy",
		sy_filename, sizeof(sy_filename)))
	{
		sy_save_overrides(sy_filename);
	}

	/* The reentry guard refuses a reload dispatched inside another load's
	 * nested main loop, leaving the load generation unchanged */
	ctx->generation_before = input_load_generation();
	input_reload_now();
	ctx->generation_after = input_load_generation();
}

/*------------------------------------------------------------------------*/

/**
 * eval_load_current - report whether the model is the evaluation's own load
 * @ctx: evaluation context its reload filled
 *
 * The reload's own Open_Input_File() advanced the load generation during the
 * call unless the reentry guard refused it; the model stays that load's until
 * a later load advances the generation again.
 *
 * Return: TRUE while the load the evaluation's reload started holds the model
 */
static gboolean eval_load_current(const eval_apply_ctx_t *ctx)
{
	return (ctx->generation_after != ctx->generation_before)
		&& (input_load_generation() == ctx->generation_after);
}

/*------------------------------------------------------------------------*/

/**
 * eval_wait_own_sweep - block until the evaluation's own sweep completes
 * @ctx: evaluation context its reload filled
 *
 * Returns at once when the evaluation's own load never ran or no longer
 * holds the model, so the caller reloads again, and once neither a load nor
 * a sweep is left to complete the result set: a rejected load leaves the
 * sweep idle and a stop request leaves it paused.
 */
static void eval_wait_own_sweep(const eval_apply_ctx_t *ctx)
{
	/* Lock after the sync callback returns; the loop condition rechecks
	 * the sweep at each timed wake, so a completion signalled before the
	 * lock is not lost, and a reload the reentry guard refused skips the
	 * wait */
	g_mutex_lock(&eval_mutex);

	/* Wait for the completion signal of the evaluation's own sweep while a
	 * load or a sweep can still deliver it */
	while (eval_load_current(ctx) && !freq_sweep_complete()
		&& is_calculation_busy())
	{
		/* Timed wait: 100ms to allow periodic flag checks */
		gint64 end_time = g_get_monotonic_time() + 100 * G_TIME_SPAN_MILLISECOND;
		g_cond_wait_until(&eval_cond, &eval_mutex, end_time);
	}

	g_mutex_unlock(&eval_mutex);
}

/*------------------------------------------------------------------------*/

/**
 * eval_collect - collect the measurements of the evaluation's own sweep
 * @ctx: evaluation context its reload filled
 * @meas_out: measurement array to fill
 * @max_steps: capacity of meas_out
 *
 * Reads under freq_data_lock, so the load generation, the step count and the
 * results come from one model.
 *
 * Return: steps collected, or -1 when the evaluation's own load no longer
 * holds the model or its sweep is incomplete
 */
static int eval_collect(const eval_apply_ctx_t *ctx, measurement_t *meas_out,
	int max_steps)
{
	int steps;
	int count;

	g_rec_mutex_lock(&freq_data_lock);

	if (eval_load_current(ctx) && freq_sweep_complete())
	{
		steps = calc_data.steps_total;
		count = (steps < max_steps) ? steps : max_steps;

		meas_calc_steps(meas_out, count, calc_data.ex_port);
	}
	else
	{
		/* Another load replaced the evaluation's own, which the caller
		 * reloads, or its sweep holds no full result set, which the caller
		 * scores infeasible */
		count = -1;
	}

	g_rec_mutex_unlock(&freq_data_lock);

	return count;
}

/*------------------------------------------------------------------------*/

/**
 * nec2_eval_run - synchronously evaluate antenna with given variables
 */
int nec2_eval_run(const simple_var_t *vars, int num_vars,
	measurement_t *meas_out, int max_steps)
{
	eval_apply_ctx_t ctx;
	int count;

	if (!eval_initialized)
	{
		pr_err("not initialized\n");
		return -1;
	}

	ctx.vars = vars;
	ctx.num_vars = num_vars;

	/* Suppress inotify reloads while the SY optimizer owns the cycle:
	 * sy_save_overrides writes .sy which inotify watches, and without
	 * this flag the inotify thread can trigger a competing reload
	 * after the freq loop completes but before the next eval cycle. */
	SetFlag( SY_OPTIMIZER_ACTIVE );

	/* Reload until the evaluation's own load holds the model it collects
	 * from: a load the GTK main loop dispatches first replaces the model the
	 * evaluation's overrides produced.  An own load the deck load rejects, or
	 * whose sweep stops before completing, collects -1, an infeasible point */
	do
	{
		/* Apply overrides, save .sy, reload via GTK main loop.
		 * eval_mutex must NOT be held here: the callback calls
		 * Open_Input_File → Stop_Frequency_Loop → pthread_join, and the
		 * freq thread needs eval_mutex in nec2_eval_signal to exit. */
		g_idle_add_once_sync(eval_apply_and_reload, &ctx);

		eval_wait_own_sweep(&ctx);

		/* Flush pending GTK draw events before the next evaluation to reduce
		 * graph flicker caused by back-to-back frequency loop triggers */
		g_idle_add_once_sync(gtk_drain_pending, NULL);

		count = eval_collect(&ctx, meas_out, max_steps);
	} while ((count < 0) && !eval_load_current(&ctx));

	ClearFlag( SY_OPTIMIZER_ACTIVE );

	return count;
}
