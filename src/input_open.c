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

#include "common.h"
#include "callbacks.h"
#include "config/widget/config_widget.h"
#include "deck/deck_problem.h"
#include "deck/deck_problem_ui.h"
#include "deck/deck_text.h"
#include "fork.h"
#include "nec2_model.h"
#include "optimizers/opt_session.h"
#include "shared.h"
#include "sy_overrides.h"
#include "window_lifecycle.h"

/* Set from a failed load until the next load starts; static storage starts
 * it clear */
static gboolean input_failed;

/* Generation of the model in memory, advanced by each load as it invalidates
 * the previous model; written on the GTK main thread under freq_data_lock and
 * read from any thread */
static _Atomic uint32_t load_generation;

/* Deck path the user chose to open during an SY optimizer run, held until the
 * run's completion handler loads it or teardown frees it; NULL while no open
 * is held.  Read and written on the GTK main thread */
static char *open_pending_path;

/* New-file values Open_Input_File() reads through its argument; static so a
 * queued load reads them after the function queuing it has returned */
static const gboolean load_as_new_file = TRUE;
static const gboolean load_as_same_file = FALSE;

/**
 * input_model_ready() - Report whether the loaded model may be drawn or exported
 *
 * Return: FALSE while a load runs and after a load failed, until the next
 * load starts; TRUE otherwise, including before the first load.
 */
  gboolean
input_model_ready( void )
{
  return( isFlagClear(INPUT_PENDING) && !input_failed );
}

/**
 * input_load_generation() - Read the generation of the model in memory
 *
 * Callable from any thread.  Open_Input_File() advances it under
 * freq_data_lock as it invalidates the previous model, before it reads the
 * deck, so a reader holding freq_data_lock pairs it with the step count and
 * results it reads.
 *
 * Return: generation of the most recent load to start
 */
  uint32_t
input_load_generation( void )
{
  return( load_generation );
}

/**
 * is_calculation_busy() - Report whether a load or the sweep it starts is in progress
 *
 * Return: TRUE while a load is pending, and while a sweep runs or is armed to
 * start later in the load that released INPUT_PENDING; FALSE otherwise.
 */
  gboolean
is_calculation_busy( void )
{
  return( isFlagSet(INPUT_PENDING) || freq_sweep_active() || freq_sweep_armed() );
}

/**
 * calculation_idle_announce() - Post the work waiting for an idle calculation
 *
 * Callable from any thread.  Each edge that can end a busy calculation calls
 * this: each exit of Open_Input_File() that releases its load, and every
 * retirement of the frequency sweep.  The waiting work runs on the GTK main
 * thread and rechecks is_calculation_busy() itself, so an announcement made
 * while a load or sweep still runs leaves it waiting for the next edge.
 */
  void
calculation_idle_announce( void )
{
  g_idle_add_once( (GSourceOnceFunc)sy_overrides_apply_pending, NULL );
}

/**
 * input_load_release_failed() - End a load that read no model
 *
 * Draws stay blocked until a load succeeds, while the released INPUT_PENDING
 * lets a later save, open, revert or file change load the deck again.  The
 * NEC2 editor items follow whether the rejected deck stayed open.
 */
  static void
input_load_release_failed( void )
{
  input_failed = TRUE;
  ClearFlag( INPUT_PENDING );
  nec2_editor_items_sync();
  calculation_idle_announce();
}

/**
 * input_deck_close() - Close the open deck and drop its problems
 *
 * A new project holds no deck: the deck's file closes, its load and run
 * problem lists empty, the NEC2 editor items follow the closed file, and the
 * main window indicator and the editor's pane show the emptied lists.
 */
  void
input_deck_close( void )
{
  Close_File( &input_fp );
  deck_problems_clear( deck_load_problems() );
  deck_problems_clear( deck_run_problems() );
  nec2_editor_items_sync();
  deck_problem_ui_refresh();
}

/* Open_Input_File()
 *
 * Opens NEC2 input file
 */
  static gboolean
Open_Input_File( gpointer arg )
{
  static char prev_input_file[PATH_MAX] = "";
  gboolean ok, new;

  /* Reject reentry while a load holds INPUT_PENDING, so a load dispatched
   * from a nested main loop this load runs, eg the event flush inside the
   * Stop_Frequency_Loop() call below, starts no second load inside this one. */
  if( isFlagSet(INPUT_PENDING) )
    return( FALSE );

  /* Suppress activity while input file opened.  Set this before calling
   * Stop_Frequency_Loop() so the Frequency_Loop_Thread() knows not to 
   * make any synchronous GTK calls which would hang waiting for
   * this Open_Input_File() to return, but Open_Input_File() would be
   * waiting for Stop_Frequency_Loop() and deadlock. */
  SetFlag( INPUT_PENDING );

  /* End the previous failure; INPUT_PENDING blocks draws until this load ends */
  input_failed = FALSE;

  /* Invalidate freq loop preconditions before Stop_Frequency_Loop so that
   * the GTK event flush inside Stop_Frequency_Loop cannot re-entrantly
   * start a new freq loop via Start_Frequency_Loop_Greenline.  The
   * existing steps_total < 1 guard in freq_loop_start_internal rejects
   * any call that arrives during the flush. */
  g_rec_mutex_lock(&freq_data_lock);
  calc_data.FR_cards    = 0;
  calc_data.steps_total = 0;

  /* Name this load as the model's generation before any of the model changes */
  load_generation++;
  g_rec_mutex_unlock(&freq_data_lock);

  /* Always call Stop_Frequency_Loop: the thread retires the sweep state
   * on normal exit, so checking that state alone would skip cleanup,
   * leaking pth_freq_loop and floop_state.  Stop_Frequency_Loop is
   * idempotent — it checks pth_freq_loop internally and no-ops safely. */
  Stop_Frequency_Loop();

  /* Close open files if any */
  Close_File( &input_fp );


  /* Open NEC2 input file */
  if( strlen(rc_config.input_file) == 0 )
  {
    input_load_release_failed();
    return( FALSE );
  }

  /* Hold freq_data_lock across data reset and reallocation so draw
   * handlers (which may fire during g_idle_add_once_sync flush loops)
   * cannot access data structures mid-transition. */
  g_rec_mutex_lock(&freq_data_lock);

  calc_data.freq_step = -1;

  mem_array_free(&freqplots_main_view()->fr_plots);

  /* Start the load's problem list empty; this load owns it */
  deck_problems_clear( deck_load_problems() );

  /* Drop the run problems of the model this load replaces */
  deck_problems_clear( deck_run_problems() );

  /* Read input file, record failures; a file that fails to open is not
   * parsed, and a deck whose problem list holds an error is rejected */
  ok = deck_text_open( rc_config.input_file ) &&
    Read_Comments() && Read_Geometry() &&
    Read_Commands() &&
    deck_problems_error_free( deck_load_problems() );

  /* Zero validity flags and invalidate the result set under lock so draw
   * and save handlers cannot observe stale fstep=1 paired with
   * freshly-allocated garbage rad_pattern from Alloc_Rdpattern_Buffers
   * inside Read_Commands. */
  freq_sweep_results_clear();
  if( ok && save.fstep != NULL )
    for( int i = 0; i <= calc_data.steps_total; i++ )
      save.fstep[i] = 0;

  g_rec_mutex_unlock(&freq_data_lock);
  if( !ok )
  {
    /* Close plot/rdpat windows if open */
    Gtk_Widget_Destroy( &rdpattern_window );
    Gtk_Widget_Destroy( &freqplots_window );

    /* A model that failed to load leaves every detached plot window
     * pinned to ports and cards the read never established. */
    freqplots_destroy_all_popups();

    /* A batch run has no operator to read the problems or dismiss the
     * editor, so its failed load ends the run; an interactive session
     * opens the editor on the rejected deck, or relists an open editor's
     * rows in place so its selection and card editors survive; a deck
     * that failed to open leaves the editor holding no row. */
    if( rc_config.batch_mode != 0 )
      xnec2c_queue_quit();
    else if( nec2_edit_window == NULL )
      Open_Nec2_Editor( NEC2_EDITOR_RELOAD );
    else
      Nec2_Input_File_Treeview( NEC2_EDITOR_RELOAD );

    /* Show the rejected deck's problems */
    deck_problem_ui_refresh();

    /* List the symbols the rejected deck defined, so the window holds each
     * symbol an override problem in the pane names */
    sy_overrides_refresh();

    /* Release the load once the editor listing is done */
    input_load_release_failed();
    return( FALSE );
  } /* if( !ok ) */

  /* Populate the freqplots excitation-port selector for the loaded model. */
  freqplots_populate_port_combo();

  /* Rebuild open popup port selectors for the reloaded model's ports. */
  freqplots_reload_port_combos();

  /* Gray feedpoint-dependent widgets when the reloaded model has no
   * feedpoint. */
  freqplots_gate_feedpoint_widgets();

  /* Serialization relies on GTK single-threadedness: inotify dispatches
   * Open_Input_File to the GTK thread via g_idle_add; Stop_Frequency_Loop
   * at entry joins any compute thread before proceeding. */

  gtk_widget_show( Builder_Get_Object(main_window_builder, "optimizer_output") );

  /* Ask child processes to read input file */
  if( FORKED )
  {
    int idx;

    for( idx = 0; idx < num_child_procs; idx++ )
      fork_send_infile( idx );
  } /* if( FORKED ) */

  /* Initialize xnec2c */
  rc_config.freq_apply = 1;
  /* Announce the sweep start this load makes below, so the frequency hook
   * the load runs first leaves the sweep to that start; main() sets the
   * startup option in batch mode */
  if( freq_sweep_starts_automatically() )
    freq_sweep_arm();
  else
  {
    /* Leave the selected frequency to the frequency hook, since no sweep
     * start follows */
  }
  floop_tag = 0;

  /* Scale geometry for current frequency before potential loop start.
   * During forked frequency loop, children scale geometry independently,
   * but parent's data.segments[].bi must be wavelength-normalized for any
   * intermediate renders from children. */
  Frequency_Scale_Geometry();

  /* Allow re-draws on expose events etc */
  ClearFlag( INPUT_PENDING );

  gboolean same_file = (strcmp(rc_config.input_file, prev_input_file) == 0);

  /* Set projection at 45 deg rotation and inclination if NEC2 editor window
   * is not open, not while optimizing, and only when opening a different file */
  if( (nec2_edit_window == NULL) &&
      !intermediate_redraws_suppressed() &&
      !same_file )
  {
    view_set_angles( structure_view,
        VIEW_DEFAULT_WR, VIEW_DEFAULT_WI );
  }

  /* Update tracked filename for next comparison */
  strncpy(prev_input_file, rc_config.input_file, PATH_MAX - 1);
  prev_input_file[PATH_MAX - 1] = '\0';

  /* Show current frequency; prefer fmhz_save (rc_config restored green-line
   * frequency) so the saved position survives startup initialization.  Route
   * through the field so both frequency spins sync and the frequency applies
   * once via hook_frequency. */
  calc_data.fmhz_save = (calc_data.fmhz_save > 0.0)
      ? calc_data.fmhz_save : calc_data.freq_mhz;
  config_widget_field_changed( &calc_data.fmhz_save );

  /* Show main control buttons etc */
  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_hbox1") );
  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_hbox2") );
  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_grid1") );
  gtk_widget_show( Builder_Get_Object(main_window_builder, "structure_frame") );

  gtk_widget_show( Builder_Get_Object(main_window_builder, "main_view_menuitem") );

  /* Set input file to NEC2 editor. It will only
   * happen if the NEC2 editor window is open */
  new = *( (const gboolean *)arg );
  if( new && !intermediate_redraws_suppressed() )
    Nec2_Input_File_Treeview( NEC2_EDITOR_CLEAR );
  else
    Nec2_Input_File_Treeview( NEC2_EDITOR_RELOAD );

  /* Show the loaded deck's problems */
  deck_problem_ui_refresh();

  /* Re-initialize Rad Pattern drawing if window open */
  if( window_is_open(RDPATTERN_WINDOW) )
  {
    // Don't reset the zoom during optimization:
    if( !intermediate_redraws_suppressed() )
      view_set_zoom( rdpattern_view,
          (float)(rc_config.rdpattern_zoom_spinbutton / 100.0) );

    /* Simulate activation of main rdpattern button */
    if( !freq_sweep_starts_automatically() )
      Main_Rdpattern_Activate( FALSE );

    /* Re-apply the persisted radiation-pattern field mode for the reloaded
     * file; the rc_config enum selects far-field gain or near E/H field */
    if( !freq_sweep_starts_automatically() )
      rdpattern_mode_apply();

    GtkWidget *box = Builder_Get_Object( rdpattern_window_builder, "rdpattern_box" );
    gtk_widget_show( box );

#ifdef HAVE_OPENGL
    /* Establish view sharing for common projection on new file load */
    if( !same_file )
    {
      opengl_common_projection_sync();
    }
    /* Preserve existing view when re-opening same file */
#endif

    /* Snap rdpattern pan to match structure on new file load, same
     * condition as projection sync above -- renderer-agnostic, so
     * outside the HAVE_OPENGL guard. */
    if( !same_file )
      Common_Pan_Sync();
  }

  /* Re-initiate frequency plots if window open */
  if( window_is_open(FREQPLOTS_WINDOW) )
  {
    GtkWidget *box = Builder_Get_Object( freqplots_window_builder, "freqplots_box" );
    gtk_widget_show( box );
    if( freq_sweep_starts_automatically() )
      Main_Freqplots_Activate();
  }

  /* Restore main window projection settings */
  if( isFlagSet(XNEC2C_START) )
  {
    view_set_angles( structure_view,
        (double)rc_config.main_rotate_spinbutton,
        (double)rc_config.main_incline_spinbutton );

    view_set_zoom( structure_view,
        (float)(rc_config.main_zoom_spinbutton / 100.0) );

    ClearFlag( XNEC2C_START );
  }

  if( freq_sweep_starts_automatically() )
  {
    if( calc_data.steps_total >= 1 )
      Start_Frequency_Loop();
    else if( rc_config.batch_mode )
      g_idle_add_once( (GSourceOnceFunc)batch_finish_no_steps, NULL );
    else
    {
      /* Read_Commands registers a default FR card, so an accepted deck
       * sweeps at least one step; a non-batch context arriving here with
       * none has no sweep to dispatch and stays interactive. */
    }
  }

  /* Release the pending-start announcement raised for the load's sweep when
   * no sweep consumed it, since it would otherwise stay announced for the
   * rest of the session.  A started sweep keeps the state it reached, a
   * completion its worker reached before this load returned included. */
  if( freq_sweep_armed() )
    freq_sweep_results_clear();
  else
  {
    /* No announcement remains: the sweep's start consumed it, or the load
     * raised none. */
  }

  /* Open NEC2 editor if there is a saved geometry state */
  if( rc_config.nec2_edit_width &&
      rc_config.nec2_edit_height )
    nec2_editor_open();
  else
  {
    /* No saved size: the editor opens when its user asks for it */
  }


  /* Re-apply the persisted structure view for the reloaded geometry; the
   * rc_config enum selects geometry, currents, or charges */
  structure_view_apply();

  /* Redraw structure with updated geometry regardless of overlay state.
   * During optimization freq_step_update_ui_idle_force draws after valid
   * data is ready, so suppress here to prevent expose-driven rebuilds
   * seeing freq_step=-1 (gray flash). */
  if( !intermediate_redraws_suppressed() )
  {
    canvas_queue_redraw(CANVAS_STRUCTURE, TRUE);
  }

  /* Close symbol overrides window if no symbols defined */
  sy_overrides_close_if_empty();

  /* List every symbol the deck defined in an open window, those its command
   * section defines included, as the pane lists their override problems */
  sy_overrides_refresh();

  /* Enable the NEC2 editor items for the loaded deck */
  nec2_editor_items_sync();

  /* A load that started no sweep leaves the calculation idle */
  calculation_idle_announce();

  return( FALSE );
} /* Open_Input_File() */

/**
 * input_open_now() - Load the deck at a path as a new project
 * @path: deck file to load
 *
 * Makes @path the input file and loads it with the new-file reset.
 */
  static void
input_open_now( const char *path )
{
  Strlcpy( rc_config.input_file, path, sizeof(rc_config.input_file) );
  Open_Input_File( (gpointer)&load_as_new_file );
}

/**
 * input_open_queue() - Queue a load of the input file as a new project
 *
 * Queues Open_Input_File() on the GTK main loop with the new-file reset, for
 * a load requested before the main loop runs.
 */
  void
input_open_queue( void )
{
  g_idle_add( Open_Input_File, (gpointer)&load_as_new_file );
}

/**
 * input_reload_now() - Reload the input file into the current project
 *
 * Runs Open_Input_File() on the GTK main thread without the new-file reset.
 */
  void
input_reload_now( void )
{
  Open_Input_File( (gpointer)&load_as_same_file );
}

/**
 * input_reload_queue() - Queue a reload of the input file into the current project
 *
 * Queues Open_Input_File() on the GTK main loop without the new-file reset.
 * Callable from any thread.
 */
  void
input_reload_queue( void )
{
  g_idle_add( Open_Input_File, (gpointer)&load_as_same_file );
}

/**
 * input_open_request() - Load the deck the user chose to open
 * @path: deck file the user chose
 *
 * An SY optimizer run evaluates the deck it started on and writes its
 * overrides into that deck's companion files.  During a run this holds @path
 * and cancels the run; input_open_pending(), called from the run's completion
 * handler, then loads it.  The latest choice replaces a held one.  With no run
 * in progress it loads @path at once.
 */
  void
input_open_request( const char *path )
{
  if( opt_is_running() )
  {
    mem_free( &open_pending_path );
    open_pending_path = mem_strdup( path );
    opt_cancel();
  }
  else
  {
    input_open_now( path );
  }
}

/**
 * input_open_pending() - Load the deck held by an open during an optimizer run
 *
 * Called from the SY optimizer's completion handler once opt_is_running() no
 * longer holds; returns at its top when no open is held.  It takes the held
 * path before loading, so the held open runs once.
 */
  void
input_open_pending( void )
{
  char *path;

  if( open_pending_path == NULL )
    return;

  path = open_pending_path;
  open_pending_path = NULL;
  input_open_now( path );
  mem_free( &path );
}

/**
 * input_open_pending_free() - Release the deck path an open holds for an optimizer run's end
 *
 * Called from parent_cleanup(): a quit during the run returns from the run's
 * completion handler before input_open_pending(), so the held path, never
 * loaded, is freed here.
 */
  void
input_open_pending_free( void )
{
  mem_free( &open_pending_path );
}
