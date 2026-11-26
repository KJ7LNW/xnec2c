/*
 *  Optimizer session orchestration.
 *
 *  Connects the Simple optimizer to the fitness function and NEC2
 *  evaluator.  Manages the optimizer pthread lifecycle.
 *
 *  Copyright (C) 2025 eWheeler, Inc. <https://www.linuxglobal.com/>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#include <pthread.h>

#include "opt_session.h"
#include "../shared.h"
#include "opt_nec2_eval.h"

/* Active optimizer session (one at a time) */
static opt_session_t *active_session = NULL;

/* Whether an optimizer run is in progress; written on the GTK main thread
 * and read from any thread through opt_is_running() */
static _Atomic gboolean opt_running = FALSE;

/*------------------------------------------------------------------------*/

/**
 * opt_fitness_callback - fitness function called by simple optimizer
 * @vars: current variable values from optimizer
 * @num_vars: length of vars array
 * @ctx: opaque pointer to opt_session_t
 *
 * Runs a synchronous NEC2 evaluation and computes fitness.
 */
static double opt_fitness_callback(const simple_var_t *vars, int num_vars,
	void *ctx)
{
	opt_session_t *session = (opt_session_t *)ctx;
	int steps;
	double fitness;

	steps = nec2_eval_run(vars, num_vars,
		session->meas, OPT_MAX_FREQ_STEPS);

	if (steps <= 0)
	{
		return INFINITY;
	}

	session->num_steps = steps;
	nec2_eval_get_freq(session->freq, OPT_MAX_FREQ_STEPS);

	fitness = fitness_compute(&session->fitness_cfg,
		session->meas, steps, session->freq);

	/* Snapshot measurements when this evaluation improves on the
	 * best snapshot seen so far.  Uses best_snap_fitness rather
	 * than best_fitness which is only updated by the log callback
	 * once per iteration and would allow worse evals to overwrite. */
	if (fitness < session->best_snap_fitness)
	{
		g_mutex_lock(&session->best_lock);
		memcpy(session->best_meas, session->meas,
			steps * sizeof(measurement_t));
		memcpy(session->best_freq, session->freq,
			steps * sizeof(double));
		session->best_num_steps = steps;
		session->best_snap_fitness = fitness;
		session->has_best_meas = TRUE;
		g_mutex_unlock(&session->best_lock);
	}

	return fitness;
}

/*------------------------------------------------------------------------*/

/**
 * opt_log_callback - log function called by simple optimizer each iteration
 * @vars: current variable values
 * @num_vars: length of vars array
 * @state: iteration state from simple optimizer
 * @ctx: opaque pointer to opt_session_t
 */
static void opt_log_callback(const simple_var_t *vars, int num_vars,
	const simple_log_state_t *state, void *ctx)
{
	opt_session_t *session = (opt_session_t *)ctx;

	(void)vars;
	(void)num_vars;

	/* Publish the iteration under best_lock, through which the GTK main
	 * thread copies it */
	g_mutex_lock(&session->best_lock);
	session->best_fitness = state->best_minima;
	session->last_log = *state;
	session->has_log = TRUE;
	g_mutex_unlock(&session->best_lock);

	pr_notice("opt: pass %d/%d iter %d fitness %.6g best %.6g ssize %.4g "
		"stagnant %d cache %d/%d\n",
		state->optimization_pass, state->num_passes,
		state->iter_count, state->minima, state->best_minima,
		state->ssize, state->prev_minima_count,
		state->cache_hits, state->cache_misses);
}

/*------------------------------------------------------------------------*/

/**
 * opt_session_complete - end the active run on the GTK main thread
 * @_data: unused; the worker posts NULL
 *
 * Posted by the worker as its last act, once its final evaluation ends.
 * Clears opt_running, then fires the completion notifier set at opt_start,
 * so every reader finds the run in progress until this completion runs, and
 * the notifier finds it ended.
 */
static void opt_session_complete(gpointer _data)
{
	(void)_data;

	if (active_session == NULL)
	{
		BUG("optimizer run completion found no active session\n");
		return;
	}

	opt_running = FALSE;
	active_session->on_complete(NULL);
}

/*------------------------------------------------------------------------*/

/**
 * opt_thread_func - optimizer worker thread entry point
 * @arg: pointer to opt_session_t
 */
static void *opt_thread_func(void *arg)
{
	opt_session_t *session = (opt_session_t *)arg;
	double best_fitness;

	nec2_eval_init();

	best_fitness = simple_optimize(session->simple);

	g_mutex_lock(&session->best_lock);
	session->best_fitness = best_fitness;
	g_mutex_unlock(&session->best_lock);

	pr_notice("opt: optimization complete, best fitness: %.6g\n",
		best_fitness);

	/* Final evaluation with best result to update xnec2c display */
	{
		int num_result_vars;
		const simple_var_t *result_vars;

		result_vars = simple_get_result(session->simple, &num_result_vars);
		if (result_vars != NULL)
		{
			nec2_eval_run(result_vars, num_result_vars,
				session->meas, OPT_MAX_FREQ_STEPS);
		}
	}

	nec2_eval_cleanup();

	/* End the run on the GTK main thread, the only thread writing opt_running */
	g_idle_add_once(opt_session_complete, NULL);

	return NULL;
}

/*------------------------------------------------------------------------*/

/**
 * opt_session_free - join the worker thread and release the active session
 *
 * Single source for tearing down active_session: waits for the worker to
 * exit, ends the run record, releases the optimizer, fitness config, simplex
 * step sizes, and the mutex, then frees and clears the session pointer.
 */
static void opt_session_free(void)
{
	if (active_session == NULL)
	{
		return;
	}

	pthread_join(active_session->thread, NULL);
	opt_running = FALSE;
	simple_free(active_session->simple);
	fitness_config_free(&active_session->fitness_cfg);
	if (active_session->simple_cfg.algorithm == OPT_SIMPLEX)
	{
		mem_array_free(&active_session->simple_cfg.opts.simplex.ssize);
	}
	g_mutex_clear(&active_session->best_lock);
	mem_free(&active_session);
}

/*------------------------------------------------------------------------*/

/**
 * opt_start - launch optimizer in background thread
 */
int opt_start(simple_var_t *vars, int num_vars,
	const fitness_config_t *fitness_cfg,
	enum optimizer_algo algo, const opt_algo_params_t *algo_params,
	int max_iter, int stagnant_count, double stagnant_tol,
	GSourceOnceFunc on_complete)
{
	opt_session_t *session = NULL;
	int ret;

	if (active_session != NULL && opt_running)
	{
		pr_err("optimizer already running\n");
		return -1;
	}

	/* The run's completion fires on_complete unconditionally; a NULL
	 * notifier would crash the GTK main thread in opt_session_complete. */
	if (on_complete == NULL)
	{
		BUG("on_complete notifier is NULL\n");
		return -1;
	}

	/* Free previous session */
	opt_session_free();

	mem_new(&session);
	g_mutex_init(&session->best_lock);
	fitness_config_copy(&session->fitness_cfg, fitness_cfg);
	session->on_complete = on_complete;
	session->best_fitness = INFINITY;
	session->best_snap_fitness = INFINITY;

	/* Configure simple optimizer */
	simple_config_init(&session->simple_cfg, algo);

	session->simple_cfg.vars = vars;
	session->simple_cfg.num_vars = num_vars;
	session->simple_cfg.max_iter = max_iter;
	session->simple_cfg.stagnant_minima_count = stagnant_count;
	session->simple_cfg.stagnant_minima_tolerance = stagnant_tol;
	session->simple_cfg.fit_func = opt_fitness_callback;
	session->simple_cfg.fit_func_ctx = session;
	session->simple_cfg.log_func = opt_log_callback;
	session->simple_cfg.log_func_ctx = session;

	/* Copy upstream config structs directly from caller */
	if (algo == OPT_SIMPLEX)
	{
		session->simple_cfg.opts.simplex.cfg = algo_params->simplex.cfg;

		/* Deep-copy ssize array; caller's stack buffer will not persist */
		if (algo_params->simplex.ssize != NULL
			&& algo_params->simplex.num_ssize > 0)
		{
			double *ssize_copy = NULL;

			mem_array_alloc(&ssize_copy,
					algo_params->simplex.num_ssize);
			mem_array_cpy(ssize_copy, algo_params->simplex.ssize,
				      algo_params->simplex.num_ssize);
			session->simple_cfg.opts.simplex.ssize = ssize_copy;
			session->simple_cfg.opts.simplex.num_ssize =
				algo_params->simplex.num_ssize;
		}
	}
	else
	{
		session->simple_cfg.opts.pso_cfg = algo_params->pso_cfg;
	}

	session->simple = simple_new(&session->simple_cfg);
	if (session->simple == NULL)
	{
		pr_err("simple_new failed\n");
		goto cleanup;
	}

	active_session = session;

	ret = pthread_create(&session->thread, NULL, opt_thread_func, session);
	if (ret != 0)
	{
		pr_err("pthread_create failed: %d\n", ret);
		simple_free(session->simple);
		active_session = NULL;
		goto cleanup;
	}

	/* The run is in progress from its worker's creation until opt_session_complete */
	opt_running = TRUE;

	return 0;

cleanup:
	if (algo == OPT_SIMPLEX)
	{
		mem_array_free(&session->simple_cfg.opts.simplex.ssize);
	}
	mem_free(&session);
	return -1;
}

/*------------------------------------------------------------------------*/

/**
 * opt_cancel - request early termination of running optimizer
 */
void opt_cancel(void)
{
	if (active_session == NULL || !opt_running)
	{
		return;
	}

	simple_cancel(active_session->simple);
}

/*------------------------------------------------------------------------*/

/**
 * opt_shutdown - cancel the running optimizer, join its thread, free session
 *
 * Exit-path teardown: signals the worker to stop, blocks until it has exited,
 * then releases the session.  Idempotent and safe when no optimizer ever ran.
 */
void opt_shutdown(void)
{
	if (active_session == NULL)
	{
		return;
	}

	opt_cancel();
	opt_session_free();
}

/*------------------------------------------------------------------------*/

/**
 * opt_is_running - report whether an optimizer run is in progress
 *
 * TRUE from the worker's creation in opt_start until the run's completion
 * or the session teardown clears it; written on the GTK main thread and
 * readable from any thread.
 */
gboolean opt_is_running(void)
{
	return opt_running;
}

/*------------------------------------------------------------------------*/

/**
 * opt_get_best_fitness - return best fitness from last or current run
 *
 * Reads under best_lock, which the worker holds only while it publishes.
 */
double opt_get_best_fitness(void)
{
	double best_fitness;

	if (active_session == NULL)
	{
		return INFINITY;
	}

	g_mutex_lock(&active_session->best_lock);
	best_fitness = active_session->best_fitness;
	g_mutex_unlock(&active_session->best_lock);

	return best_fitness;
}

/*------------------------------------------------------------------------*/

/**
 * opt_get_log_state - copy the most recent log state snapshot
 * @log_out: receives the log state
 *
 * Copies under best_lock, which the worker holds only while it publishes.
 * Returns FALSE and leaves @log_out untouched when no log callback has fired.
 */
gboolean opt_get_log_state(simple_log_state_t *log_out)
{
	gboolean logged;

	if (active_session == NULL)
	{
		return FALSE;
	}

	g_mutex_lock(&active_session->best_lock);
	if (active_session->has_log)
	{
		*log_out = active_session->last_log;
		logged = TRUE;
	}
	else
	{
		/* No iteration has logged yet: nothing to copy */
		logged = FALSE;
	}
	g_mutex_unlock(&active_session->best_lock);

	return logged;
}

/*------------------------------------------------------------------------*/

/**
 * opt_get_best_measurements - copy the best-so-far measurement snapshot
 * @meas_out: caller buffer, at least OPT_MAX_FREQ_STEPS entries
 * @freq_out: caller buffer, at least OPT_MAX_FREQ_STEPS entries
 * @num_steps_out: receives number of valid entries copied
 *
 * Copies under best_lock, which the worker holds only while it publishes.
 * Returns FALSE and leaves every output untouched when no evaluation has
 * produced a snapshot.
 */
gboolean opt_get_best_measurements(measurement_t *meas_out,
	double *freq_out, int *num_steps_out)
{
	gboolean copied;

	if (active_session == NULL)
	{
		return FALSE;
	}

	g_mutex_lock(&active_session->best_lock);
	if (active_session->has_best_meas && active_session->best_num_steps > 0)
	{
		memcpy(meas_out, active_session->best_meas,
			active_session->best_num_steps * sizeof(measurement_t));
		memcpy(freq_out, active_session->best_freq,
			active_session->best_num_steps * sizeof(double));
		*num_steps_out = active_session->best_num_steps;
		copied = TRUE;
	}
	else
	{
		/* No evaluation has produced a snapshot yet: nothing to copy */
		copied = FALSE;
	}
	g_mutex_unlock(&active_session->best_lock);

	return copied;
}

/*------------------------------------------------------------------------*/

/**
 * opt_get_result - return result variables from completed optimization
 */
const simple_var_t *opt_get_result(int *num_vars)
{
	if (active_session == NULL || active_session->simple == NULL)
	{
		*num_vars = 0;
		return NULL;
	}

	return simple_get_result(active_session->simple, num_vars);
}

/*------------------------------------------------------------------------*/
