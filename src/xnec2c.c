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

#include <pthread.h>

#include "xnec2c.h"
#include "callbacks.h"
#include "shared.h"
#include "config/widget/config_widget_ops.h"
#include "render/render_canvas.h"
#include "measurements.h"
#include "prerender/prerender_color.h"
#include "prerender/prerender_farfield.h"
#include "validation_dump.h"
#include "mathlib.h"
#include "opt_ui.h"
#include "plot_freqdata.h"
#include "rdpattern_ui.h"
#include "structure_ui.h"
#include "window_lifecycle.h"
#include "args.h"
#include "deck/deck_problem_ui.h"
#include "deck/deck_text.h"

#define BATCH_PNG_DEFAULT_PX 800

typedef struct {
  const char *button_id;
  rdpat_png_format_t format;
  int column;
  int row;
} batch_rdpattern_pane_t;

/* One single-image batch capture: the window whose canvas is drawn and the
 * rc_config field its command-line option sets. */
typedef struct {
  window_t window;
  char **filename;
} batch_png_target_t;

static const batch_rdpattern_pane_t batch_rdpattern_panes[] = {
  { .button_id = "rdpattern_x_axis", .format = RDPAT_PNG_FORMAT_X,
    .column = 0, .row = 0 },
  { .button_id = "rdpattern_y_axis", .format = RDPAT_PNG_FORMAT_Y,
    .column = 1, .row = 0 },
  { .button_id = "rdpattern_z_axis", .format = RDPAT_PNG_FORMAT_Z,
    .column = 0, .row = 1 },
  { .button_id = "rdpattern_default_view", .format = RDPAT_PNG_FORMAT_ISO,
    .column = 1, .row = 1 },
};

_Static_assert(G_N_ELEMENTS(batch_rdpattern_panes) + 1 == RDPAT_PNG_FORMAT_COUNT,
    "quad is the only radiation-pattern PNG format without a single pane");

static const batch_png_target_t batch_png_targets[] = {
  { .window = MAIN_WINDOW, .filename = &rc_config.filename_structure_png },
  { .window = FREQPLOTS_WINDOW, .filename = &rc_config.filename_freqplots_png },
};

/* Only nec2_eval_signal() is called from xnec2c.c; avoid pulling
 * gsl headers (via opt_simple.h) which conflict with openblas cblas. */
extern void nec2_eval_signal(void);

static pthread_t *pth_freq_loop = NULL;

/* Left-overs from fortran code :-( */
static double tmp1, tmp2, tmp3, tmp4, tmp5, tmp6;

/*-----------------------------------------------------------------------*/

/* Set the calc_data.freq_step if it matches calc_data.freq_mhz.
 * Redo radiation pattern for a new frequency.
 *
 * If it doesn't, return 0 so the caller can run New_Frequency() and
 * use the extra buffer (in rad_pattern and other structures). */
int set_freq_step(void)
{
	int fr, step;
	double freq;

	int idx = 0;
	int found = 0;
	for (fr = 0; !found && fr < calc_data.FR_cards && save.fstep[idx]; fr++)
	{
		freq = calc_data.freq_loop_data[fr].min_freq;
		for (step = 0; !found && step < calc_data.freq_loop_data[fr].freq_steps && save.fstep[idx]; step++)
		{
			if( FREQ_EQ(calc_data.freq_mhz, freq) )
			{
				calc_data.freq_step = idx;
				found = 1;
			}
			else
			{
				if (calc_data.freq_loop_data[fr].ifreq == 1)
					freq *= calc_data.freq_loop_data[fr].delta_freq;
				else
					freq += calc_data.freq_loop_data[fr].delta_freq;

				idx++;
			}

		}
	}

	// If we didn't find the frequency, then use the "extra" frequency
	// allocated as +1 at the end of all per-frequency data indexes:
	if (!found)
	{
		calc_data.freq_step = calc_data.steps_total;

		/* save.freq[steps_total] is written only by freq_loop_dispatch;
		 * CRNT_FSTEP_AVAILABLE guards consumers until data is valid. */
	}

	// If we found the index, then no need to re-run New_Frequency because it is
	// in the index.
	return found;
}

/* Forward declaration: defined after the freq-loop helpers below */
void freq_step_update_ui( int new_step, gboolean force );

/**
 * fetch_freq_data - present the cached data of the selected frequency
 *
 * Resolves calc_data.freq_step to the sweep index whose cached FR-card step
 * matches freq_mhz, or to the extra slot when that slot already holds data
 * for this frequency, and refreshes the UI from the slot it resolved.
 *
 * Returns: TRUE when cached data was presented and the caller may redraw;
 *          FALSE when no cached slot holds this frequency.
 */
gboolean
fetch_freq_data( void )
{
  /* No data loaded yet; save.freq is unallocated */
  if( save.freq == NULL )
    return FALSE;

  g_rec_mutex_lock(&freq_data_lock);

  if( set_freq_step() )
  {
    freq_step_update_ui( calc_data.freq_step, TRUE );
    g_rec_mutex_unlock(&freq_data_lock);
    return TRUE;
  }

  if( save.fstep[calc_data.steps_total] &&
      FREQ_EQ(save.freq[calc_data.steps_total], calc_data.freq_mhz) )
  {
    freq_step_update_ui( calc_data.steps_total, TRUE );
    g_rec_mutex_unlock(&freq_data_lock);
    return TRUE;
  }

  g_rec_mutex_unlock(&freq_data_lock);
  return FALSE;
}

/**
 * freq_display_update - record user-selected frequency and refresh display
 * @fmhz: frequency in MHz selected by the user
 *
 * Sets fmhz_save, presents the selected-frequency marker, and refreshes the
 * optimizer Value column alone, since a selection changes no optimizer input.
 * Does not trigger NEC2 computation.  Called by user_set_frequency before
 * dispatching computation, and directly by the spinbutton handler when Apply
 * is unchecked.  Scores follow computed data through freq_step_refresh_ui().
 */
void
freq_display_update( double fmhz )
{
  calc_data.fmhz_save = fmhz;
  freqplots_marker_show();
  opt_ui_update_selected_values();
}

/**
 * user_set_frequency - apply a user-selected frequency and trigger computation
 * @fmhz:  frequency in MHz chosen by the user
 *
 * Updates display state via freq_display_update then dispatches NEC2
 * computation.  On a cache hit, freq_step_update_ui refreshes the UI with
 * computed data.  Apply checkbox logic is handled by the caller — this
 * function always computes.
 */
void
user_set_frequency( double fmhz )
{
  freq_display_update( fmhz );

  g_rec_mutex_lock(&freq_data_lock);
  calc_data.freq_mhz = fmhz;
  gboolean cached = fetch_freq_data();
  g_rec_mutex_unlock(&freq_data_lock);

  if( !cached )
    Start_Frequency_Loop_Greenline();
}

/* Frequency_Scale_Geometry()
 *
 * Scales geometric parameters to frequency
 */
  void
Frequency_Scale_Geometry(void)
{
  double fr;
  int idx;

  /* Calculate wavelength */
  data.wlam= CVEL / calc_data.freq_mhz;

  /* frequency scaling of geometric parameters */
  fr = calc_data.freq_mhz / CVEL;
  if( data.n != 0)
  {
    for( idx = 0; idx < data.n; idx++ )
    {
      data.segments[idx].x = save.xtemp[idx] * fr;
      data.segments[idx].y = save.ytemp[idx] * fr;
      data.segments[idx].z = save.ztemp[idx] * fr;
      data.segments[idx].si = save.sitemp[idx]* fr;
      data.segments[idx].bi = save.bitemp[idx]* fr;
    }
  }

  if( data.m != 0)
  {
    double fr2= fr* fr;
    for( idx = 0; idx < data.m; idx++ )
    {
      int j;

      j = idx + data.n;
      data.patches[idx].px = save.xtemp[j] * fr;
      data.patches[idx].py = save.ytemp[j] * fr;
      data.patches[idx].pz = save.ztemp[j] * fr;
      data.patches[idx].pbi = save.bitemp[j]* fr2;
    }
  }

} /* Frequency_Scale_Geometry() */

/*-----------------------------------------------------------------------*/

/* Struct_Impedance_Loading()
 *
 * Calculates structure (segment) impedance loading
 */
  static void
Structure_Impedance_Loading( void )
{
  /* Calculate some loading parameters */
  if( zload.nload != 0)
    load(
        calc_data.ldtyp,  calc_data.ldtag,
        calc_data.ldtagf, calc_data.ldtagt,
        calc_data.zlr,    calc_data.zli,
        calc_data.zlc );

} /* Struct_Impedance_Loading() */

/*-----------------------------------------------------------------------*/

/* Ground_Parameters()
 *
 * Calculates ground parameters (antenna environment)
 */
  static void
Ground_Parameters( void )
{
  complex double epsc;

  if( gnd.ksymp != 1)
  {
    gnd.frati = CPLX_10;

    if( gnd.iperf != 1)
    {
      if( save.sig < 0.0 )
        save.sig = -save.sig / (59.96 * data.wlam);

      epsc = cmplx( save.epsr, -save.sig * data.wlam * 59.96 );
      gnd.zrati = 1.0 / csqrt( epsc);
      gwav.u = gnd.zrati;
      gwav.u2 = gwav.u * gwav.u;

      if( gnd.nradl > 0 )
      {
        gnd.scrwl = save.scrwlt / data.wlam;
        gnd.scrwr = save.scrwrt / data.wlam;
        gnd.t1 = CPLX_01 * 2367.067/ (double)gnd.nradl;
        gnd.t2 = gnd.scrwr * (double)gnd.nradl;
      } /* if( gnd.nradl > 0 ) */

      if( gnd.iperf == 2)
      {
        somnec( save.epsr, save.sig, calc_data.freq_mhz );
        gnd.frati =( epsc - 1.0) / ( epsc + 1.0);
      } /* if( gnd.iperf == 2) */
    } /* if( gnd.iperf != 1) */
    else
    {
      gnd.scrwl = 0.0;
      gnd.scrwr = 0.0;
      gnd.t1 = 0.0;
      gnd.t2 = 0.0;
    }
  } /* if( gnd.ksymp != 1) */

  return;
} /* Ground_Parameters() */

/*-----------------------------------------------------------------------*/

/**
 * calc_data_free() - Release persistent calculation input and loop storage
 */
  void
calc_data_free( void )
{
  mem_array_free( &calc_data.ldtyp );
  mem_array_free( &calc_data.ldtag );
  mem_array_free( &calc_data.ldtagf );
  mem_array_free( &calc_data.ldtagt );
  mem_array_free( &calc_data.zlr );
  mem_array_free( &calc_data.zli );
  mem_array_free( &calc_data.zlc );
  mem_array_free( &calc_data.freq_loop_data );

} /* calc_data_free() */

/*-----------------------------------------------------------------------*/

/* Set_Interaction_Matrix()
 *
 * Sets and factors the interaction matrix
 */
  static void
Set_Interaction_Matrix( void )
{
  /* Memory allocation for symmetry array */
  smat.nop = netcx.neq/netcx.npeq;
  mem_array_realloc(&smat.ssx, (smat.nop * smat.nop));

  /* irngf is not used (NGF function not implemented) */
  int iresrv = data.np2m * (data.np + 2 * data.mp);
  if( matpar.imat == 0)
    fblock( netcx.npeq, netcx.neq, iresrv, data.ipsym);

  cmset( netcx.neq, cm, calc_data.rkh, calc_data.iexk );
  solver_cond[calc_data.freq_step] = factrs( netcx.npeq, netcx.neq, cm, save.ip );
  netcx.ntsol = 0;

} /* Set_Interaction_Matrix() */

/*-----------------------------------------------------------------------*/

/* Set_Excitation()
 *
 * Sets the excitation part of the matrix
 */
  static void
Set_Excitation( void )
{
  if( (fpat.ixtyp >= 1) && (fpat.ixtyp <= 4) )
  {
    tmp4= TORAD* calc_data.xpr4;
    tmp5= TORAD* calc_data.xpr5;

    if( fpat.ixtyp == 4)
    {
      tmp1= calc_data.xpr1/ data.wlam;
      tmp2= calc_data.xpr2/ data.wlam;
      tmp3= calc_data.xpr3/ data.wlam;
      tmp6= calc_data.xpr6/( data.wlam* data.wlam);
    }
    else
    {
      tmp1= TORAD* calc_data.xpr1;
      tmp2= TORAD* calc_data.xpr2;
      tmp3= TORAD* calc_data.xpr3;
      tmp6= calc_data.xpr6;
    } /* if( fpat.ixtyp == 4) */

  } /* if( (fpat.ixtyp >= 1) && (fpat.ixtyp <= 4) ) */

  /* fills e field right-hand matrix */
  etmns( tmp1, tmp2, tmp3, tmp4, tmp5, tmp6, fpat.ixtyp,
      crnt_fstep[calc_data.freq_step].cur );

} /* Set_Excitation() */

/*-----------------------------------------------------------------------*/

/* Set_Network_Data()
 *
 * Sets up network data and solves for currents
 */
  static void
Set_Network_Data( void )
{
  if( netcx.nonet != 0 )
  {
    int i, j, itmp1, itmp2, itmp3;

    itmp3=0;
    itmp1= netcx.ntyp[0];
    for( i = 0; i < 2; i++ )
    {
      if( itmp1 == 3) itmp1=2;

      for( j = 0; j < netcx.nonet; j++)
      {
        itmp2= netcx.ntyp[j];

        if( (itmp2/itmp1) != 1 ) itmp3 = itmp2;
        else if( (itmp2 >= 2) && (netcx.x11i[j] <= 0.0) )
        {
          double xx, yy, zz;
          int idx4, idx5;

          idx4 = netcx.iseg1[j]-1;
          idx5 = netcx.iseg2[j]-1;
          xx = data.segments[idx5].x - data.segments[idx4].x;
          yy = data.segments[idx5].y - data.segments[idx4].y;
          zz = data.segments[idx5].z - data.segments[idx4].z;
          netcx.x11i[j] = data.wlam* sqrt( xx*xx + yy*yy + zz*zz );
        }

      } /* for( j = 0; j < netcx.nonet; j++) */

      if( itmp3 == 0) break;

      itmp1= itmp3;

    } /* for( i = 0; i < 2; i++ ) */

  } /* if( netcx.nonet != 0 ) */

  /* Set network data */
  netwk( cm, save.ip, crnt_fstep[calc_data.freq_step].cur );
  netcx.ntsol = 1;

  /* Save impedance data for normalization */
  int fstep = calc_data.freq_step;
  if (fstep < 0 || fstep > calc_data.steps_total)
	return;

  if( ((calc_data.steps_total > 1) &&
        freq_sweep_active()) ||
		CHILD ||
		fstep == calc_data.steps_total)
  {

    int n_ports = Num_Feedpoint_Ports();
    for( int p = 0; p < n_ports; p++ )
    {
      impedance_data[fstep].zreal[p]  = creal( netcx.zped_port[p] );
      impedance_data[fstep].zimag[p]  = cimag( netcx.zped_port[p] );
      impedance_data[fstep].zmagn[p]  = cabs ( netcx.zped_port[p] );
      impedance_data[fstep].zphase[p] = cang ( netcx.zped_port[p] );
    }

    if( (calc_data.iped == 1) && (n_ports > 0) &&
        (impedance_data[fstep].zmagn[calc_data.ex_port] > calc_data.zpnorm) )
      calc_data.zpnorm = impedance_data[fstep].zmagn[calc_data.ex_port];
  }

} /* Set_Network_Data() */

/*-----------------------------------------------------------------------*/

/* free_impedance_step()
 *
 * Releases one frequency step's per-port impedance sub-buffers.
 */
  static void
free_impedance_step( void *elem )
{
  impedance_data_t *ip = elem;
  mem_array_free( &ip->zreal );
  mem_array_free( &ip->zimag );
  mem_array_free( &ip->zmagn );
  mem_array_free( &ip->zphase );
}

/*-----------------------------------------------------------------------*/

/* Alloc_Impedance_Buffers()
 *
 * Sizes the per-fstep impedance array-of-structs, each element carrying one
 * value per feedpoint port.  A zero port count leaves the inner members NULL.
 */
  void
Alloc_Impedance_Buffers( int nfrq, int n_ports )
{
  mem_array_resize( &impedance_data, nfrq, free_impedance_step );

  if( n_ports > 0 )
    for( int idx = 0; idx < nfrq; idx++ )
    {
      mem_array_realloc( &impedance_data[idx].zreal,  n_ports );
      mem_array_realloc( &impedance_data[idx].zimag,  n_ports );
      mem_array_realloc( &impedance_data[idx].zmagn,  n_ports );
      mem_array_realloc( &impedance_data[idx].zphase, n_ports );
    }
}

/*-----------------------------------------------------------------------*/

/* Free_Impedance_Buffers()
 *
 * Releases every fstep's per-port sub-buffers, then the outer array-of-structs,
 * leaving impedance_data NULL so no managed block survives teardown.
 */
  void
Free_Impedance_Buffers( void )
{
  if( impedance_data == NULL )
    return;

  /* Release each fstep's per-port sub-buffers, then the outer array. */
  int nfrq = mem_array_count( impedance_data );
  for( int idx = 0; idx < nfrq; idx++ )
    free_impedance_step( &impedance_data[idx] );

  mem_array_free( &impedance_data );
}

/*-----------------------------------------------------------------------*/

/* Rescan_Zpnorm()
 *
 * Recomputes the VSWR-normalization running maximum impedance magnitude over
 * already-computed frequency steps for the selected excitation port.
 */
  void
Rescan_Zpnorm( void )
{
  if( Num_Feedpoint_Ports() <= 0 )
    return;

  calc_data.zpnorm = 0.0;
  for( int fs = 0; fs <= calc_data.steps_total; fs++ )
    if( save.fstep[fs] &&
        (impedance_data[fs].zmagn[calc_data.ex_port] > calc_data.zpnorm) )
      calc_data.zpnorm = impedance_data[fs].zmagn[calc_data.ex_port];
}

/*-----------------------------------------------------------------------*/

/* Power_Loss()
 *
 * Calculate power loss due to segment loading
 */
  static void
Power_Loss( void )
{
  int i;
  double cmg;
  complex double curi;
  crnt_t *crnt_step = &crnt_fstep[calc_data.freq_step];


  /* No wire/segments in structure */
  if( data.n == 0) return;

  fpat.ploss = 0.0;
  /* Loop over all wire segs */
  for( i = 0; i < data.n; i++ )
  {
    /* Calculate segment current (mag/phase) */
    curi= crnt_step->cur[i]* data.wlam;
    cmg= cabs( curi);

    /* Calculate power loss in segment */
    if( (zload.nload != 0) &&
        (fabs(creal(zload.zarray[i])) >= 1.0e-20) )
      fpat.ploss += 0.5* cmg* cmg* creal( zload.zarray[i])* data.segments[i].si;

  } /* for( i = 0; i < n; i++ ) */

} /* Power_Loss() */

/*-----------------------------------------------------------------------*/

/* Radiation_Pattern()
 *
 * Calculates far field (radiation) pattern
 */
  static void
Radiation_Pattern( void )
{
  if( (gnd.ifar != 1) && isFlagSet(ENABLE_RDPAT) )
  {
    fpat.pinr= netcx.pin;
    fpat.pnlr= netcx.pnls;
    rdpat();

    /* Store radiation efficiency per frequency step */
    int fstep = calc_data.freq_step;
    if (fstep >= 0 && fpat.pinr > 0.0)
    {
      rad_pattern[fstep].efficiency =
        (fpat.pinr - fpat.ploss - fpat.pnlr) / fpat.pinr;
    }
  }

} /* Radiation_Pattern() */

/*-----------------------------------------------------------------------*/

/* Near_Field_Pattern()
 *
 * Calculates near field pattern if enabled
 */
  void
Near_Field_Pattern( void )
{
  if( isFlagClear(ENABLE_NEAREH) )
    return;

  /* Step slots outlive a sweep and each pass writes only its own channel,
   * so clear the whole record first: a channel the NE/NH cards omit reads
   * as zero rather than as the content this slot held for an earlier model.
   * ENABLE_NEAREH carries nrx, nry, and nrz all positive, so every step
   * holds a point array here. */
  mem_array_zero( near_field_fstep[calc_data.freq_step].points );

  if( fpat.nfeh & NEAR_EFIELD )
    nfpat(0);

  if( fpat.nfeh & NEAR_HFIELD )
    nfpat(1);

  /* Local-compute publication point: both field passes have finished
   * writing this step's slot */
  near_field_fstep[calc_data.freq_step].content_generation =
    ++near_field_generation;

} /* Near_Field_Pattern() */

/*-----------------------------------------------------------------------*/

/* Frequency step whose record the diagnostics raised on this thread fill;
 * -1 outside New_Frequency()'s stages */
static _Thread_local int step_diag_slot = -1;

/**
 * freq_step_computing() - report whether this thread computes a frequency step
 *
 * Return: TRUE inside New_Frequency()'s stages on the calling thread
 */
  gboolean
freq_step_computing( void )
{
  return( step_diag_slot >= 0 );
}

// Whether this thread runs the sweep driver's body, Frequency_Loop()
static _Thread_local gboolean sweep_driving;

/**
 * freq_loop_driving() - report whether this thread runs the sweep driver's body
 *
 * The worker thread, the GTK thread's idle source under -P and a synchronous
 * sweep's caller each run Frequency_Loop() as the sweep's driver.
 *
 * Return: TRUE inside Frequency_Loop() on the calling thread
 */
  gboolean
freq_loop_driving( void )
{
  return( sweep_driving );
}

/**
 * freq_step_diag_raise() - raise an error or a warning of the computing step
 * @diag: message, structure location and values, its count unset
 *
 * The one call a core computation site makes.  The diagnostic joins the
 * step's record, which travels with the step's result to the sweep driver and
 * lists at the card holding the location; an error voids the step's result.
 */
  void
freq_step_diag_raise( const step_diag_t *diag )
{
  /* Every core site runs inside New_Frequency()'s stages */
  if( unlikely(!freq_step_computing()) )
  {
    BUG( "step message %d raised outside a frequency step\n", (int)diag->msg );
    return;
  }

  step_diags_add( &step_diags[step_diag_slot], diag );
}

/* New_Frequency()
 *
 * (Re)calculates all frequency-dependent parameters
 */
  void
New_Frequency( void )
{
  struct timespec start, end;
  double elapsed;

  /* Excitation drives every solve below; an absent EX card leaves nothing
   * to solve for */
  if( isFlagClear(ENABLE_EXCITN) )
    return;

  /* Every producer below writes crnt_fstep[freq_step], and under ENABLE_NEAREH
   * near_field_fstep[freq_step]; without a slot there is nowhere to solve into */
  if( calc_data.freq_step < 0 || crnt_fstep == NULL )
  {
    BUG("no destination slot (freq_step=%d)\n", calc_data.freq_step);
    return;
  }

  g_rec_mutex_lock(&freq_data_lock);

  /* Empty this step's record and route the diagnostics the stages below raise
   * on this thread into it; an error among them voids the step's result */
  step_diags[calc_data.freq_step] = (freq_step_diags_t){ 0 };
  step_diag_slot = calc_data.freq_step;

  // Only show this if you manually change frequencies:
  clock_gettime(CLOCK_MONOTONIC, &start);

  /* Frequency scaling of geometric parameters */
  Frequency_Scale_Geometry();

  /* Structure segment loading */
  Structure_Impedance_Loading();

  /* Calculate ground parameters */
  Ground_Parameters();

  /* Fill and factor primary interaction matrix */
  Set_Interaction_Matrix();

  /* Fill excitation part of matrix */
  Set_Excitation();

  /* Matrix solving (netwk calls solves) */
  Set_Network_Data();

  /* Calculate power loss */
  Power_Loss();

  /* Calculate radiation pattern */
  Radiation_Pattern();

  /* Near field calculation */
  Near_Field_Pattern();

  /* Per-fstep noise temperature table: frequency is fixed here, so all
   * sky/earth model × method combinations are deterministic and hoistable. */
  ant_temp_fill_fstep( calc_data.freq_step );

  /* Child-deterministic per-fstep prerender: no user-mutable inputs enter
   * these functions. */
  struct_colors_fill_fstep( calc_data.freq_step );

  step_diag_slot = -1;

  if( !CHILD )
  {
    if( save.fstep != NULL && calc_data.freq_step >= 0 &&
        !step_diags_failed(&step_diags[calc_data.freq_step]) )
      save.fstep[calc_data.freq_step] = 1;
  }

  g_rec_mutex_unlock(&freq_data_lock);

  // Calculate elapsed time
  clock_gettime(CLOCK_MONOTONIC, &end);
  
  elapsed = (end.tv_sec + (double)end.tv_nsec/1e9) - (start.tv_sec + (double)start.tv_nsec/1e9);
  pr_info("%.6f MHz: %f seconds. (%s)\n",
			calc_data.freq_mhz, elapsed, current_mathlib->name);

} /* New_Frequency()  */

/*-----------------------------------------------------------------------*/

typedef struct
{
  int              max_step;     /* Highest dispatchable index (steps_total or steps_total-1) */
  fork_frqdata_t   frq;          /* FRQDATA payload; threads is sweep-constant */
  int              next_scan;    /* Resume point for dispatch step scan */
  int              scan_lo;      /* Lowest step index this sweep may dispatch */
  /* Zeroed by the allocation in freq_loop_begin(); the first Frequency_Loop()
   * call performs the sweep reset and sets it. */
  gboolean         initialized;
  struct timespec  t0;           /* Wall-clock start time */
  child_proc_t   **idle_stack;   /* LIFO stack of idle child pointers */
  int              idle_top;     /* Index of top entry; -1 = empty */
  uint32_t         generation;   /* Model generation this sweep computes */
} freq_loop_state_t;

/* A sweep step's errors and warnings on their way to the GTK main thread */
typedef struct
{
  uint32_t          generation;  /* model generation the sweep computed */
  int               fstep;       /* the step's index */
  double            freq_mhz;    /* the step's frequency */
  freq_step_diags_t diags;       /* the step's record */
} freq_step_report_t;

/* Per-sweep state; released by the idle driver or Stop_Frequency_Loop(). */
static freq_loop_state_t *floop_state = NULL;

/*
 * green_line_class_t - disposition of the green-line frequency relative to the
 * sweep steps and the populated display extent.  Closed enum: every consumer
 * dispatches on it exhaustively.
 */
typedef enum
{
  GREEN_LINE_INACTIVE,  /* fmhz_save <= 0, NaN, or no FR cards */
  GREEN_LINE_ALIAS,     /* coincides with a sweep step within FREQ_EPSILON */
  GREEN_LINE_EXTRA,     /* in FR data range or display extent; compute extra slot */
  GREEN_LINE_STALE      /* outside every FR data range and the display extent */
} green_line_class_t;

/* Classification result; alias_step is meaningful only for GREEN_LINE_ALIAS. */
typedef struct
{
  green_line_class_t cls;
  int                alias_step;
} green_line_eval_t;

/*
 * green_line_eval - classify the green-line frequency against sweep and display
 *
 * Single authority for every judgment of calc_data.fmhz_save relative to the
 * sweep steps, the FR card data ranges, and the populated display extent.
 * Membership is the union of the geometry-free FR data range and the display
 * extent populated by freqplots_update_fscale_extents.  ALIAS precedes the
 * range tests so a sweep-step coincidence deduplicates the extra slot.
 * save.freq[0..steps_total-1] must be populated by freq_populate_steps.
 */
static green_line_eval_t
green_line_eval( void )
{
  green_line_eval_t result = { GREEN_LINE_INACTIVE, -1 };
  double fmhz = calc_data.fmhz_save;

  if( fmhz <= 0.0 || isnan(fmhz) || calc_data.FR_cards < 1 )
    return result;

  for( int i = 0; i < calc_data.steps_total; i++ )
    if( FREQ_EQ(fmhz, save.freq[i]) )
    {
      result.cls        = GREEN_LINE_ALIAS;
      result.alias_step = i;
      return result;
    }

  if( freqloop_card_of_fmhz(fmhz) >= 0 )
    result.cls = GREEN_LINE_EXTRA;
  else
    result.cls = GREEN_LINE_STALE;

  return result;
}

/**
 * freq_loop_display_step - determine the step to show in the UI
 *
 * Scans save.fstep[] for the highest completed sweep entry.  When the green-
 * line slot is active and computed it takes priority; when the green line
 * aliases a computed sweep step it routes to that matching step.
 * Returns the step index, or -1 if no data is available yet.
 */
static int
freq_loop_display_step( void )
{
  int idx, step = -1;

  g_rec_mutex_lock(&freq_data_lock);

  for( idx = 0; idx < calc_data.steps_total; idx++ )
    if( save.fstep[idx] )
      step = idx;

  /* Dispatch the green-line selection on its classification: the extra slot
   * wins when computed, an alias routes to its matching sweep step, and a
   * stale or inactive green line keeps the highest completed sweep step. */
  green_line_eval_t gl = green_line_eval();
  switch( gl.cls )
  {
    case GREEN_LINE_EXTRA:
      if( save.fstep[calc_data.steps_total] )
        step = calc_data.steps_total;
      break;

    case GREEN_LINE_ALIAS:
      if( save.fstep[gl.alias_step] )
        step = gl.alias_step;
      break;

    case GREEN_LINE_STALE:
    case GREEN_LINE_INACTIVE:
      /* Keep the highest completed sweep step found above. */
      break;
  }

  g_rec_mutex_unlock(&freq_data_lock);
  return step;
}

/**
 * freq_step_refresh_ui() - repaint every consumer derived from the active step
 * @force: bypass the intermediate-redraw suppression gate
 *
 * Refreshes the structure and radiation readouts, rebakes the structure
 * colors, and repaints both windows and the frequency plots from the
 * frequency step already in effect.  Selects no step and writes no frequency
 * widget, so a presentation change (theme, color projection, tone family)
 * leaves the frequency the operator entered in place.
 * Must be called on the GTK main thread.
 */
void
freq_step_refresh_ui( gboolean force )
{
  g_rec_mutex_lock(&freq_data_lock);

  freqplots_redraw_all(force);

  Draw_Structure_UI();

  /* Vertex colors are baked per freq_step, so rebuild against crnt_fstep[]. */
  canvas_queue_redraw(CANVAS_STRUCTURE, force);

  Update_Rdpattern_UI();
  canvas_queue_redraw(CANVAS_RDPATTERN, force);

  opt_ui_update_values();

  g_rec_mutex_unlock(&freq_data_lock);
}

/**
 * freq_step_update_ui - apply a frequency step change to all UI consumers
 * @new_step: frequency step index to activate (0..steps_total)
 * @force: bypass the intermediate-redraw suppression gate
 *
 * Sets calc_data.freq_step and the frequency widgets it owns, then refreshes
 * every step-derived consumer.  Unconditional and idempotent.  Must be called
 * on the GTK main thread.  Returns without effect before frequency data
 * loads or when @new_step falls outside the allocated step range.
 */
void
freq_step_update_ui( int new_step, gboolean force )
{
  char txt[16];

  g_rec_mutex_lock(&freq_data_lock);

  if( save.freq == NULL || new_step < 0 || new_step > calc_data.steps_total )
  {
    g_rec_mutex_unlock(&freq_data_lock);
    return;
  }

  calc_data.freq_step = new_step;
  calc_data.freq_mhz  = save.freq[new_step];

  /* The spin buttons show the step the sweep reached, while fmhz_save keeps
   * the frequency the user asked for */
  config_widget_readout( &calc_data.fmhz_save );

  if( window_is_open(FREQPLOTS_WINDOW) )
  {
    snprintf( txt, sizeof(txt), "%.3f", calc_data.freq_mhz );
    gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
        freqplots_window_builder, "freqplots_fmhz_entry")), txt );
  }

  freq_step_refresh_ui( force );

  g_rec_mutex_unlock(&freq_data_lock);
}

/* Idle wrapper: intermediate loop step — draws suppressed during optimizer */
static gboolean
freq_step_update_ui_idle( gpointer p )
{
  freq_step_update_ui( GPOINTER_TO_INT(p), FALSE );
  return G_SOURCE_REMOVE;
}

/* Idle wrapper: terminal step — draws forced past the redraw suppression gate.
 * Do not flush GTK events here — _callback_g_idle_add_once flushes
 * after we return for sync paths; flushing here would process arbitrary
 * idle sources (e.g. eval_apply_and_reload) and deadlock on pthread_join. */
static gboolean
freq_step_update_ui_idle_force( gpointer p )
{
  freq_step_update_ui( GPOINTER_TO_INT(p), TRUE );
  return G_SOURCE_REMOVE;
}

/**
 * freq_step_card - name the FR card sweeping a step
 * @fstep: 0-based sweep step
 *
 * Each card's steps stand together, in card order, as freq_populate_steps()
 * lays them out.
 *
 * Return: 0-based index of the card among the deck's FR cards
 */
int
freq_step_card( int fstep )
{
  int card = 0;
  int end = calc_data.freq_loop_data[0].freq_steps;

  while( (card + 1 < calc_data.FR_cards) && (fstep >= end) )
  {
    card++;
    end += calc_data.freq_loop_data[card].freq_steps;
  }

  return( card );
}

/**
 * freq_populate_steps - pre-compute save.freq[] from FR card parameters
 *
 * Fills save.freq[0..steps_total-1] with frequencies derived from each
 * FR card's min_freq, delta_freq, and ifreq (linear vs multiplicative).
 * If fmhz_save is valid, also sets save.freq[steps_total] for the green
 * line slot.  Returns the highest dispatchable step index (max_step).
 */
static int
freq_populate_steps( void )
{
  int step = 0, fr, card_start;
  double freq;
  freq_loop_data_t *fld;

  for( fr = 0; fr < calc_data.FR_cards; fr++ )
  {
    fld = &calc_data.freq_loop_data[fr];
    freq = fld->min_freq;
    card_start = step;

    for( ; step < card_start + fld->freq_steps && step < calc_data.steps_total; step++ )
    {
      if( step > card_start )
      {
        freq = (fld->ifreq == 1)
            ? freq * fld->delta_freq
            : freq + fld->delta_freq;
      }
      save.freq[step] = freq;
    }
  }

  /* Admit the extra green-line slot only when its frequency is in range or
   * visible; alias, stale, and inactive green lines exclude the slot from the
   * scan range so an out-of-range frequency is never dispatched. */
  green_line_eval_t gl = green_line_eval();
  switch( gl.cls )
  {
    case GREEN_LINE_EXTRA:
      save.freq[calc_data.steps_total] = calc_data.fmhz_save;
      return calc_data.steps_total;

    case GREEN_LINE_ALIAS:
    case GREEN_LINE_STALE:
    case GREEN_LINE_INACTIVE:
      save.fstep[calc_data.steps_total] = 0;
      return calc_data.steps_total - 1;
  }

  BUG("green_line_eval returned unknown class %d\n", gl.cls);
  return calc_data.steps_total - 1;
}

static inline gboolean
idle_stack_empty( const freq_loop_state_t *state )
{ return state->idle_top < 0; }

static inline gboolean
idle_stack_full( const freq_loop_state_t *state )
{ return state->idle_top == calc_data.num_jobs - 1; }

/* Returns TRUE if any child has an assigned step not yet collected */
static gboolean
children_dispatched( void )
{
  int i;

  for( i = 0; i < calc_data.num_jobs; i++ )
    if( child_procs[i]->assigned_step != -1 )
      return TRUE;

  return FALSE;
}

/* Returns TRUE if step is already dispatched to a child (in-flight) */
static gboolean
step_in_flight( int step )
{
  int i;

  for( i = 0; i < calc_data.num_jobs; i++ )
    if( child_procs[i]->assigned_step == step )
      return TRUE;

  return FALSE;
}

static inline child_proc_t *
idle_stack_pop( freq_loop_state_t *state )
{ return state->idle_stack[state->idle_top--]; }

static inline void
idle_stack_push( freq_loop_state_t *state, child_proc_t *child )
{ state->idle_stack[++state->idle_top] = child; }

/**
 * freq_loop_validate_result - check if a child's result is still current
 * @state: loop state; child pushed back to idle stack on stale result
 * @child: child that finished computing
 *
 * Compares the frequency dispatched to the child against the current
 * value in save.freq[].  If they differ (external invalidation raced
 * the computation), logs a notice, discards the result, and returns
 * the child to the idle stack.
 *
 * Returns TRUE if the result is valid; FALSE if stale (caller skips collect).
 * Called under freq_data_lock.
 */
static gboolean
freq_loop_validate_result( freq_loop_state_t *state, child_proc_t *child )
{
  if( FREQ_EQ(save.freq[child->assigned_step], child->assigned_freq) )
    return TRUE;

  pr_notice("step %d raced: dispatched %.6f MHz, current %.6f MHz; will recalculate\n",
      child->assigned_step, child->assigned_freq,
      save.freq[child->assigned_step]);
  child->assigned_step = -1;
  idle_stack_push( state, child );
  return FALSE;
}

/**
 * freq_step_diags_list() - list a sweep step's errors and warnings as run
 * problems
 * @data: the freq_step_report_t freq_step_diags_post() queued; freed here
 *
 * Runs on the GTK main thread, which owns every problem list.  Each one lists
 * at the card holding the structure part it names, which the card table of
 * the current model's load resolves.  Those of a model a later load replaced
 * name nothing the deck holds now, so they reach the log alone.  A batch run
 * has no operator to read the list, so its run error ends the run.
 */
static void
freq_step_diags_list( gpointer data )
{
  freq_step_report_t *report = data;

  if( report->generation != input_load_generation() )
    step_diags_log( &report->diags, report->freq_mhz );
  else
  {
    step_diags_report( deck_run_problems(), &report->diags, report->fstep,
        report->freq_mhz );
    deck_problem_ui_refresh();

    if( (rc_config.batch_mode != 0) && step_diags_failed(&report->diags) )
    {
      /* The quit can precede the sweep's end, which prints the changed rows */
      step_ranges_print( deck_run_problems() );
      xnec2c_queue_quit();
    }
    else
    {
      /* An operator reads the listed problems, and warnings leave a batch run
       * computing */
    }
  }

  mem_free( &report );
}

/**
 * freq_step_diags_post() - hand a sweep step's errors and warnings to the GTK
 * main thread
 * @state: loop state naming the model generation its sweep computes
 * @fstep: collected sweep step
 *
 * Copies the step's record, which is rewritten when the step computes again.
 */
static void
freq_step_diags_post( const freq_loop_state_t *state, int fstep )
{
  freq_step_report_t *report = NULL;

  /* Most steps raise nothing */
  if( likely(step_diags_empty(&step_diags[fstep])) )
    return;

  mem_new( &report );
  report->generation = state->generation;
  report->fstep = fstep;
  report->freq_mhz = save.freq[fstep];
  report->diags = step_diags[fstep];
  g_idle_add_once( freq_step_diags_list, report );
}

/**
 * freq_run_rows_print() - print the run problem rows an ended sweep changed
 * @_data: unused; one run problem list exists
 *
 * Runs on the GTK main thread, which owns every problem list, from an idle
 * source queued behind those listing the sweep's last steps.
 */
static void
freq_run_rows_print( gpointer _data )
{
  step_ranges_print( deck_run_problems() );
}

/*
 * freq_loop_accept_result - take one collected step result into the sweep
 * @state: loop state; idle_stack updated
 * @child: child whose step result was collected
 *
 * A raced result returns the child through freq_loop_validate_result and
 * leaves its step for recalculation.  A result whose computation raised an
 * error leaves its step uncomputed and stops the sweep so the dispatch scan
 * never sends the step again; every other result marks its step computed.  The
 * errors and warnings of either go to the GTK main thread, which lists them as
 * run problems.
 */
static void
freq_loop_accept_result( freq_loop_state_t *state, child_proc_t *child )
{
  int fstep = child->assigned_step;

  if( !freq_loop_validate_result( state, child ) )
    return;

  if( step_diags_failed(&step_diags[fstep]) )
    freq_sweep_stop_request();
  else
    save.fstep[fstep] = 1;

  freq_step_diags_post( state, fstep );

  child->assigned_step = -1;
  idle_stack_push( state, child );
}

/*
 * freq_loop_derive_workers - resolve the concurrency of one sweep
 * @max_step: highest dispatchable step index of this sweep
 *
 * A zero validity marker is what the dispatch scan looks for, so the steps
 * carrying one are the work this sweep places on workers.  A sweep occupies
 * no more workers than it has such steps nor more than the job count grants,
 * and the no-fork configuration resolves to the single in-process worker.
 *
 * Returns the number of computations the sweep runs at the same time.
 */
static int
freq_loop_derive_workers( int max_step )
{
  int workers = 0;

  for( int idx = 0; idx <= max_step; idx++ )
    if( save.fstep[idx] == 0 )
      workers++;

  if( workers > calc_data.num_jobs )
    workers = calc_data.num_jobs;

  if( workers < 1 )
    workers = 1;

  return workers;
}

/*
 * freq_loop_dispatch - send one frequency step to a child or compute inline
 * @state: loop state; idle_stack updated for non-forked path
 * @child: child process descriptor
 * @fstep: step index being dispatched
 * @freq:  frequency in MHz to compute
 * @batch: TRUE for batch mathlib, FALSE for interactive mathlib
 *
 * Forked: sets child->assigned_step and sends FRQDATA to pipe.
 * Non-forked: computes inline under freq_data_lock, collects, resets
 * child->assigned_step to -1, and pushes child back onto the idle stack.
 * The COMPUTE loop detects synchronous completion via child->assigned_step == -1.
 * Non-forked path: New_Frequency acquires freq_data_lock internally.
 */
static void
freq_loop_dispatch( freq_loop_state_t *state, child_proc_t *child,
                    int fstep, double freq, gboolean batch )
{
  child->assigned_step = fstep;
  child->assigned_freq = freq;

  /* Record dispatched frequency so freq_loop_validate_result and the
   * dispatch scan can compare stored vs desired for the extra slot. */
  save.freq[fstep] = freq;

  if( FORKED )
  {
    const char *mathlib_id = batch
        ? rc_config.mathlib_batch_id
        : current_mathlib->id;

    if( batch )
      mathlib_lock_intel_batch( mathlib_id );
    else
      mathlib_lock_intel_interactive( mathlib_id );

    /* The budget travels with the library it configures, so the child holds
     * both before it computes.  See FRQDATA in Child_Process().  The budget
     * member is sweep-constant; only these two vary per dispatch. */
    strncpy( state->frq.mathlib_id, mathlib_id, MATHLIB_ID_LEN - 1 );
    state->frq.mathlib_id[MATHLIB_ID_LEN - 1] = '\0';
    state->frq.freq_mhz = freq;

    fork_send_frqdata( child->idx, &state->frq );
    return;
  }

  /* Non-forked: this process is the worker, so it applies its own budget
   * where a child would have applied the relayed one. */
  mathlib_set_num_threads( current_mathlib, state->frq.threads );

  /* Non-forked: write freq_mhz and freq_step for the NEC engine here;
   * freq_step_update_ui overwrites both on the GTK thread for display.
   * New_Frequency acquires freq_data_lock internally. */
  g_rec_mutex_lock(&freq_data_lock);
  calc_data.freq_mhz  = freq;
  calc_data.freq_step = fstep;
  New_Frequency();
  g_rec_mutex_unlock(&freq_data_lock);

  /* Non-forked: computation is synchronous.  Child stays off the idle stack
   * with assigned_step set; freq_loop_collect_pending() handles collect
   * and push-back so the COMPUTE loop needs no forked/non-forked branch. */
}

/*
 * freq_loop_collect_pending - collect one round of finished forked children
 * @state: loop state; idle_stack updated in place
 *
 * Blocks in select() until at least one child pipe is readable, then
 * processes all ready children.  Forked path acquires freq_data_lock
 * internally; non-forked path is lock-free (saves done in New_Frequency).
 *
 * Returns FALSE and requests a sweep stop if a pipe read fails; TRUE otherwise.
 */
static gboolean
freq_loop_collect_pending( freq_loop_state_t *state )
{
  fd_set read_fds;
  int    n = 0, sel_ret, idx;

  FD_ZERO( &read_fds );
  for( idx = 0; idx < calc_data.num_jobs; idx++ )
  {
    if( child_procs[idx]->assigned_step == -1 )
      continue;

    int rfd = child_procs[idx]->from_child[READ];
    if( rfd < 0 )
    {
      if( FORKED )
        pr_warn("child %d has invalid pipe fd during forked collect\n", idx);
      continue;
    }

    FD_SET( rfd, &read_fds );
    if( n < rfd )
      n = rfd;
  }

  /* Non-forked path: no pipe fds (n==0); dispatch() computed synchronously
   * under freq_data_lock but left the child off the idle stack with
   * assigned_step set.  Collect results and return children to it. */
  if( n == 0 )
  {
    for( idx = 0; idx < calc_data.num_jobs; idx++ )
    {
      if( child_procs[idx]->assigned_step == -1 )
        continue;

      freq_loop_accept_result( state, child_procs[idx] );
    }
    return TRUE;
  }

  do
  {
    sel_ret = select( n + 1, &read_fds, NULL, NULL, NULL );
  } while( sel_ret == -1 && errno == EINTR );

  if( sel_ret == -1 )
  {
    perror( "select()" );
    _exit(0);
  }

  g_rec_mutex_lock(&freq_data_lock);
  for( idx = 0; idx < calc_data.num_jobs; idx++ )
  {
    if( child_procs[idx]->assigned_step == -1 )
      continue;

    if( !FD_ISSET(child_procs[idx]->from_child[READ], &read_fds) )
      continue;

    int child_fstep = child_procs[idx]->assigned_step;

    if( !Get_Freq_Data( idx, child_fstep ) )
    {
      pr_err("Failed to read data from forked child\n");
      freq_sweep_stop_request();
      g_rec_mutex_unlock(&freq_data_lock);
      return FALSE;
    }

    freq_loop_accept_result( state, child_procs[idx] );
  }
  g_rec_mutex_unlock(&freq_data_lock);

  return TRUE;
}


/**
 * fmhz_save_apply_idle - GTK idle callback to apply reset fmhz_save via
 *     user_set_frequency (the single point of truth for frequency selection).
 */
static void
fmhz_save_apply_idle(gpointer data)
{
  (void)data;
  user_set_frequency(calc_data.fmhz_save);
}

/* Cost of a populated sweep step for selection; return NAN to exclude idx.
 * The runner minimizes cost, so a maximized measure returns its negation. */
typedef double (*step_cost_fn)(int idx, double target);

/**
 * freq_best_step() - Scan populated steps and return the lowest-cost one
 * @cost:   per-step cost; NAN excludes the step from selection
 * @target: target MHz passed to @cost; ignored by costs that need none
 *
 * Caller holds freq_data_lock when concurrent sweep updates are possible.
 * Returns -1 when no populated step yields a finite cost.
 */
  static int
freq_best_step(step_cost_fn cost, double target)
{
  double best_cost = G_MAXDOUBLE;
  int best_step = -1;
  int idx;

  for( idx = 0; idx < calc_data.steps_total; idx++ )
  {
    if( !save.fstep[idx] )
      continue;

    double step_cost = cost(idx, target);
    if( isnan(step_cost) )
      continue;

    if( step_cost < best_cost )
    {
      best_cost = step_cost;
      best_step = idx;
    }
  }

  return best_step;

} /* freq_best_step() */

/*-----------------------------------------------------------------------*/

/* Selection cost: VSWR at idx; a negative or NaN VSWR excludes the step.
 * target is unused; the uniform step_cost_fn signature carries it. */
  static double
step_vswr_cost(int idx, double _target)
{
  measurement_t measurement;

  meas_calc(&measurement, idx, calc_data.ex_port);
  return (measurement.vswr >= 0.0) ? measurement.vswr : NAN;

} /* step_vswr_cost() */

/*-----------------------------------------------------------------------*/

/* Selection cost: negated maximum gain at idx so the minimizer maximizes gain.
 * target is unused; the uniform step_cost_fn signature carries it. */
  static double
step_gain_cost(int idx, double _target)
{
  measurement_t measurement;

  meas_calc(&measurement, idx, calc_data.ex_port);
  return -measurement.gain_max;

} /* step_gain_cost() */

/*-----------------------------------------------------------------------*/

/* Selection cost: distance from the target MHz. */
  static double
step_freq_distance_cost(int idx, double target)
{
  return fabs(save.freq[idx] - target);

} /* step_freq_distance_cost() */

/*-----------------------------------------------------------------------*/

/**
 * sweep_center_mhz() - Midpoint frequency of the populated sweep range
 *
 * Caller holds freq_data_lock when concurrent sweep updates are possible.
 * Returns NAN when no step is populated.
 */
  static double
sweep_center_mhz(void)
{
  double lo = G_MAXDOUBLE;
  double hi = -G_MAXDOUBLE;
  gboolean found = FALSE;
  int idx;

  for( idx = 0; idx < calc_data.steps_total; idx++ )
  {
    if( !save.fstep[idx] )
      continue;

    found = TRUE;
    if( save.freq[idx] < lo )
      lo = save.freq[idx];
    if( save.freq[idx] > hi )
      hi = save.freq[idx];
  }

  if( !found )
    return NAN;

  return (lo + hi) / 2.0;

} /* sweep_center_mhz() */

/*-----------------------------------------------------------------------*/

/* Target source: the explicit --freq-select MHz value. */
  static double
config_select_mhz(void)
{
  return rc_config.freq_select_mhz;

} /* config_select_mhz() */

/*-----------------------------------------------------------------------*/

/*
 * A post-sweep frequency selection is one argopt over the populated steps:
 * minimize a per-step cost, optionally toward a target frequency.  A NULL
 * cost is the empty selection that keeps the previous slot.
 */
typedef struct
{
  step_cost_fn cost;             /* per-step cost; NAN excludes a step */
  double     (*target)(void);    /* NULL unless the cost needs a target MHz */
} freq_select_spec_t;

/* One row per freq_select_mode_t; FREQ_SELECT_NONE is the empty policy row. */
static const freq_select_spec_t freq_select_specs[FREQ_SELECT_COUNT] = {
  [FREQ_SELECT_MIN_SWR]  = { step_vswr_cost,          NULL             },
  [FREQ_SELECT_MAX_GAIN] = { step_gain_cost,          NULL             },
  [FREQ_SELECT_CENTER]   = { step_freq_distance_cost, sweep_center_mhz  },
  [FREQ_SELECT_MHZ]      = { step_freq_distance_cost, config_select_mhz },
};

/**
 * freq_run_spec() - Resolve one selection spec to a sweep step
 * @spec: selection criterion; a NULL cost keeps the previous slot
 *
 * Resolves the optional target source, then returns the lowest-cost populated
 * step.  Caller holds freq_data_lock when concurrent sweep updates are
 * possible.  Returns -1 to keep the previous frequency slot.
 */
  static int
freq_run_spec(const freq_select_spec_t *spec)
{
  double target = 0.0;

  if( spec->cost == NULL )
    return -1;

  if( spec->target != NULL )
  {
    target = spec->target();
    if( isnan(target) )
      return -1;
  }

  return freq_best_step(spec->cost, target);

} /* freq_run_spec() */

/*-----------------------------------------------------------------------*/

/**
 * freq_default_spec() - Green-line-keyed default selection (FREQ_SELECT_NONE)
 *
 * An unusable green line defaults to the neutral sweep center: an inactive line
 * was never chosen, and a stale line fell out of range with no evidence of a
 * prior VSWR preference.  A usable alias or in-range line keeps the previous
 * slot.  Caller holds freq_data_lock when concurrent sweep updates are
 * possible.
 */
  static const freq_select_spec_t *
freq_default_spec(void)
{
  green_line_eval_t gl = green_line_eval();

  switch( gl.cls )
  {
    case GREEN_LINE_INACTIVE:
    case GREEN_LINE_STALE:
      return &freq_select_specs[FREQ_SELECT_CENTER];

    case GREEN_LINE_ALIAS:
    case GREEN_LINE_EXTRA:
      return &freq_select_specs[FREQ_SELECT_NONE];
  }

  BUG("green_line_eval returned unknown class %d\n", gl.cls);
  return &freq_select_specs[FREQ_SELECT_NONE];

} /* freq_default_spec() */

/*-----------------------------------------------------------------------*/

/**
 * fmhz_save_apply_selection - position the post-sweep selected frequency
 *
 * Resolves rc_config.freq_select_mode to a selection spec: an explicit
 * --freq-select target (minimum VSWR, sweep center, maximum gain, or the step
 * nearest a requested MHz), else the green-line-keyed default.  Sets fmhz_save
 * and queues the frequency change on the GTK main thread.  Shared by
 * interactive loads and batch capture.
 *
 * Returns TRUE when fmhz_save was set, signalling the caller to skip its
 * default display-step logic; FALSE keeps the previous frequency slot.
 */
static gboolean
fmhz_save_apply_selection(void)
{
  measurement_t measurement;
  freq_select_mode_t mode = rc_config.freq_select_mode;
  const freq_select_spec_t *spec;
  int step;

  if( mode < 0 || mode >= FREQ_SELECT_COUNT )
  {
    BUG("invalid frequency selection mode %d\n", mode);
    return FALSE;
  }

  spec = (mode == FREQ_SELECT_NONE)
      ? freq_default_spec()
      : &freq_select_specs[mode];

  step = freq_run_spec(spec);

  /* No populated step resolved; leave fmhz_save unchanged. */
  if( step < 0 )
    return FALSE;

  /* An explicit --freq-select MHz target warns when the nearest populated step
     misses it; a derived target has no user expectation to violate. */
  if( mode == FREQ_SELECT_MHZ
      && !FREQ_EQ(save.freq[step], rc_config.freq_select_mhz) )
    pr_warn("nearest step %g MHz differs from requested %g MHz\n",
        save.freq[step], rc_config.freq_select_mhz);

  meas_calc(&measurement, step, calc_data.ex_port);
  pr_notice("post-sweep frequency set to %.4f MHz (VSWR %.2f)\n",
      save.freq[step], measurement.vswr);

  calc_data.fmhz_save = save.freq[step];
  /* Queue the full UI update on the GTK main thread; the idle handler applies
     the user-selected frequency change. */
  g_idle_add_once((GSourceOnceFunc)fmhz_save_apply_idle, NULL);
  return TRUE;
}

/*
 * freq_loop_finalize - complete a finished sweep
 * @state: loop state (for elapsed-time calculation)
 *
 * Publishes the result set and dumps its validation data tree when the sweep
 * covered every step, logs elapsed
 * time, wakes the optimizer, and queues final UI updates.  No locks held on
 * entry.
 */
static void
freq_loop_finalize( freq_loop_state_t *state )
{
  struct timespec end;

  /* Only a sweep free to dispatch the whole range may claim a full result
   * set; a green-line start covers its own slot alone. */
  if( state->scan_lo == 0 )
  {
    freq_sweep_results_publish();

    /* Dump the validation data tree of the published result set when
     * --write-validation-dir is set; no-op otherwise. */
    Save_Validation_Tree();
  }
  else
  {
    /* A narrowed sweep leaves the result condition it inherited, so a paused
     * sweep stays resumable across a green-line selection. */
  }

  clock_gettime(CLOCK_MONOTONIC, &end);
  pr_notice("Frequency loop elapsed time: %f seconds. (%s)\n",
    (end.tv_sec  + (double)end.tv_nsec  / 1e9) -
    (state->t0.tv_sec + (double)state->t0.tv_nsec / 1e9),
    (FORKED ? get_mathlib_by_id(rc_config.mathlib_batch_id)->name
            : current_mathlib->name));

  /* Wake optimizer thread waiting on eval_cond */
  nec2_eval_signal();

  /* Position the post-sweep selected frequency: an explicit --freq-select
   * target, else the green-line default (center when unavailable, lowest-VSWR
   * when stale).  When it applies, fmhz_save_apply_selection queues
   * user_set_frequency on the GTK main thread which handles all UI updates;
   * otherwise keep the previous frequency slot and show the highest completed
   * sweep step. */
  if( !fmhz_save_apply_selection() )
  {
    int display = freq_loop_display_step();
    if( display >= 0 )
      g_idle_add_once( (GSourceOnceFunc)freq_step_update_ui_idle_force,
                            GINT_TO_POINTER(display) );
  }

  if( (rc_config.batch_mode || intermediate_redraws_suppressed()) &&
      opt_have_files_to_save() )
    /* Async: sync would deadlock if the optimizer queues
     * eval_apply_and_reload before this idle source is processed. */
    g_idle_add_once((GSourceOnceFunc)Write_Optimizer_Data, NULL);

  /* List the antenna temperature cautions of the completed sweep's model on
   * the GTK main thread, after the display step the idles above select */
  g_idle_add_once((GSourceOnceFunc)gain_style_check_warnings, NULL);

  /* List at the RP card the steps whose average gain exceeds its lossless
   * bound, on the GTK main thread ahead of a batch run's capture and quit */
  g_idle_add_once((GSourceOnceFunc)average_gain_check_warnings, NULL);
}

/*-----------------------------------------------------------------------*/

/**
 * batch_force_render() - Render a batch canvas synchronously
 * @id: canvas to render
 * @size: drawing dimensions in pixels
 *
 * Batch completion has no frame-clock iteration before teardown, so the bound
 * engine produces its capture frame synchronously at capture size, from
 * current geometry.
 */
  static void
batch_force_render(canvas_id_t id, const batch_capture_size_t *size)
{
  if( !canvas_draw_sync(id, size->width, size->height) )
    pr_err("batch canvas %d drew no frame at %dx%d\n", (int)id,
        size->width, size->height);

} /* batch_force_render() */

/*-----------------------------------------------------------------------*/

/**
 * batch_capture_size() - Resolve native dimensions for a window capture
 * @type: window whose stored size serves when --png-size is absent
 *
 * Returns the --png-size dimensions when given, else the stored dimensions
 * of the window, falling back to the established batch default when the
 * configuration has no usable size.
 */
  static batch_capture_size_t
batch_capture_size(window_t type)
{
  batch_capture_size_t size;

  if( rc_config.png_size.width > 0 )
    size = rc_config.png_size;
  else if( window_geom_size(type).width > 1
      && window_geom_size(type).height > 1 )
    size = (batch_capture_size_t){ .width = window_geom_size(type).width,
      .height = window_geom_size(type).height };
  else
    size = (batch_capture_size_t){ .width = BATCH_PNG_DEFAULT_PX,
      .height = BATCH_PNG_DEFAULT_PX };

  return size;

} /* batch_capture_size() */

/*-----------------------------------------------------------------------*/

/**
 * batch_apply_view_fit() - Apply the fitted state of a view
 * @view: view to fit, or NULL for a window presenting none
 *
 * canvas_fit_view() declines a NULL view, so no fit applies to it.
 */
  static void
batch_apply_view_fit(view_t *view)
{
  view_fit_t fit = {0};

  if( !canvas_fit_view(view, &fit) )
    return;

  view_apply_fit(view, &fit);

} /* batch_apply_view_fit() */

/*-----------------------------------------------------------------------*/

/**
 * batch_capture_pane() - Capture the fitted view of a window canvas
 * @type: window whose canvas is captured
 * @size: capture image dimensions
 *
 * Fits the view of the window between two frames so the fit reads geometry
 * drawn at capture size; a window presenting no view captures unfitted.
 * Returns an owned pixbuf, or NULL when the active renderer cannot capture it.
 */
  static GdkPixbuf *
batch_capture_pane(window_t type, const batch_capture_size_t *size)
{
  batch_force_render(window_canvas(type), size);
  batch_apply_view_fit(window_view(type));
  batch_force_render(window_canvas(type), size);

  return canvas_capture(window_canvas(type), size->width, size->height);

} /* batch_capture_pane() */

/*-----------------------------------------------------------------------*/

/**
 * batch_capture_rdpattern_preset_pane() - Capture a fitted preset view
 * @button_id: builder ID for the required radiation-pattern preset button
 * @size: capture image dimensions
 *
 * Returns an owned pixbuf, or NULL when the radiation-pattern view or active
 * renderer cannot capture the selected preset.
 */
  static GdkPixbuf *
batch_capture_rdpattern_preset_pane(const char *button_id,
    const batch_capture_size_t *size)
{
  GtkWidget *button;

  if( !window_build(RDPATTERN_WINDOW) )
    return NULL;

  button = Builder_Get_Object(rdpattern_window_builder, button_id);
  if( button == NULL )
    return NULL;

  gtk_button_clicked(GTK_BUTTON(button));

  return batch_capture_pane(RDPATTERN_WINDOW, size);

} /* batch_capture_rdpattern_preset_pane() */

/*-----------------------------------------------------------------------*/

/**
 * batch_prepare_rdpattern_capture() - Resolve capture size at the selected step
 * @filename: destination PNG filename for diagnostics
 * @size: destination for the resolved capture dimensions
 *
 * Reads calc_data.freq_step, the single post-sweep selection applied by
 * freq_loop_finalize; performs no reselection.  Returns TRUE when that step
 * holds computed data for the radiation-pattern view.
 */
  static gboolean
batch_prepare_rdpattern_capture(const char *filename, batch_capture_size_t *size)
{
  int step;

  g_rec_mutex_lock(&freq_data_lock);
  step = calc_data.freq_step;
  if( save.fstep == NULL || step < 0 || !save.fstep[step] )
    step = -1;
  g_rec_mutex_unlock(&freq_data_lock);

  if( step < 0 )
  {
    pr_err("radiation pattern PNG capture: no computed step for %s\n",
        filename);
    return FALSE;
  }

  *size = batch_capture_size(RDPATTERN_WINDOW);

  return TRUE;

} /* batch_prepare_rdpattern_capture() */

/*-----------------------------------------------------------------------*/

/**
 * batch_write_rdpat_png() - Write one radiation-pattern PNG target
 * @format: selected radiation-pattern view format
 * @filename: destination PNG filename
 * @size: capture image dimensions
 *
 * Runs on the GTK main thread before batch teardown.  The active renderer
 * owns capture through canvas_capture().
 */
  static void
batch_write_rdpat_png(rdpat_png_format_t format, const char *filename,
    const batch_capture_size_t *size)
{
  GdkPixbuf *captures[G_N_ELEMENTS(batch_rdpattern_panes)] = { NULL };
  GdkPixbuf *pixbuf = NULL;
  GError *error = NULL;
  gsize idx;

  if( format == RDPAT_PNG_FORMAT_QUAD )
  {
    for( idx = 0; idx < G_N_ELEMENTS(batch_rdpattern_panes); idx++ )
    {
      const batch_rdpattern_pane_t *pane = &batch_rdpattern_panes[idx];

      captures[idx] = batch_capture_rdpattern_preset_pane(pane->button_id,
          size);
      if( captures[idx] == NULL )
        goto out_unref;
    }

    pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8,
        size->width * 2, size->height * 2);
    if( pixbuf == NULL )
      goto out_unref;

    for( idx = 0; idx < G_N_ELEMENTS(batch_rdpattern_panes); idx++ )
    {
      const batch_rdpattern_pane_t *pane = &batch_rdpattern_panes[idx];

      gdk_pixbuf_copy_area(captures[idx], 0, 0, size->width, size->height,
          pixbuf, pane->column * size->width, pane->row * size->height);
    }
  }
  else
  {
    for( idx = 0; idx < G_N_ELEMENTS(batch_rdpattern_panes); idx++ )
    {
      const batch_rdpattern_pane_t *pane = &batch_rdpattern_panes[idx];

      if( pane->format == format )
      {
        pixbuf = batch_capture_rdpattern_preset_pane(pane->button_id, size);
      }
    }
  }

  if( pixbuf == NULL )
  {
    pr_err("radiation pattern PNG capture failed for %s\n", filename);
    goto out_unref;
  }

  if( !gdk_pixbuf_save(pixbuf, filename, "png", &error, NULL) )
  {
    pr_err("radiation pattern PNG save failed for %s: %s\n", filename,
        error->message);
    g_error_free(error);
  }
  else
    pr_notice("wrote radiation pattern PNG: %s\n", filename);

out_unref:
  if( pixbuf != NULL )
    g_object_unref(pixbuf);

  for( idx = 0; idx < G_N_ELEMENTS(captures); idx++ )
  {
    if( captures[idx] != NULL )
      g_object_unref(captures[idx]);
  }

} /* batch_write_rdpat_png() */

/*-----------------------------------------------------------------------*/

/**
 * batch_write_rdpat_pngs() - Write every requested radiation-pattern PNG
 *
 * A multi-format request derives one filename per canonical format name.
 */
  static void
batch_write_rdpat_pngs(void)
{
  const rdpat_png_format_spec_t *formats;
  batch_capture_size_t size;
  gsize count;
  gsize idx;

  if( rc_config.filename_rdpat_png == NULL )
    return;

  formats = rc_config.rdpat_png_formats;
  count = mem_array_count(rc_config.rdpat_png_formats);

  if( count != 1 && !g_str_has_suffix(rc_config.filename_rdpat_png, ".png") )
  {
    pr_err("multiple radiation pattern PNG formats require a .png filename: %s\n",
        rc_config.filename_rdpat_png);
    return;
  }

  if( !batch_prepare_rdpattern_capture(rc_config.filename_rdpat_png, &size) )
    return;

  if( count == 1 )
  {
    batch_write_rdpat_png(formats[0].format, rc_config.filename_rdpat_png,
        &size);
  }
  else
  {
    for( idx = 0; idx < count; idx++ )
    {
      char *stem = NULL;
      char *filename = NULL;

      stem = g_strndup(rc_config.filename_rdpat_png,
          strlen(rc_config.filename_rdpat_png) - strlen(".png"));
      filename = g_strdup_printf("%s-%s.png", stem, formats[idx].name);
      g_free(stem);

      batch_write_rdpat_png(formats[idx].format, filename, &size);
      g_free(filename);
    }
  }

} /* batch_write_rdpat_pngs() */

/*-----------------------------------------------------------------------*/

/**
 * batch_write_png_target() - Write the PNG one batch target requests
 * @target: row naming the captured window and its filename field
 *
 * Builds the window without presenting it and captures its fitted canvas at
 * the batch capture size.  A target whose option is absent writes nothing.
 */
  static void
batch_write_png_target(const batch_png_target_t *target)
{
  const char *filename = *target->filename;
  batch_capture_size_t size;
  GdkPixbuf *pixbuf;
  GError *error = NULL;

  if( filename == NULL )
    return;

  size = batch_capture_size(target->window);
  pixbuf = window_build(target->window)
      ? batch_capture_pane(target->window, &size) : NULL;

  if( pixbuf == NULL )
    pr_err("--%s capture failed for %s\n",
        args_option_name(target->filename), filename);
  else if( !gdk_pixbuf_save(pixbuf, filename, "png", &error, NULL) )
  {
    pr_err("--%s save failed for %s: %s\n",
        args_option_name(target->filename), filename, error->message);
    g_error_free(error);
  }
  else
    pr_notice("--%s wrote %s\n", args_option_name(target->filename), filename);

  g_clear_object(&pixbuf);

} /* batch_write_png_target() */

/*-----------------------------------------------------------------------*/

/**
 * batch_write_pngs() - Write every PNG the batch command line requests
 */
  static void
batch_write_pngs(void)
{
  gsize idx;

  batch_write_rdpat_pngs();

  for( idx = 0; idx < G_N_ELEMENTS(batch_png_targets); idx++ )
    batch_write_png_target(&batch_png_targets[idx]);

} /* batch_write_pngs() */

/*-----------------------------------------------------------------------*/

/**
 * batch_png_require_batch() - Reject PNG options given without --batch
 *
 * PNG targets are written only on batch teardown, so a target set without
 * --batch is a false contract; exits with status 1 naming the option.
 */
void
batch_png_require_batch(void)
{
  gsize idx;

  if( rc_config.batch_mode == TRUE )
    return;

  if( rc_config.filename_rdpat_png != NULL )
  {
    pr_crit("--write-rdpat-png requires --batch\n");
    exit(1);
  }

  for( idx = 0; idx < G_N_ELEMENTS(batch_png_targets); idx++ )
  {
    if( *batch_png_targets[idx].filename == NULL )
      continue;

    pr_crit("--%s requires --batch\n",
        args_option_name(batch_png_targets[idx].filename));
    exit(1);
  }

} /* batch_png_require_batch() */

/*-----------------------------------------------------------------------*/

/**
 * batch_capture_and_quit() - Write the requested batch PNGs before teardown
 * @user_data: unused idle source data
 */
  static void
batch_capture_and_quit(gpointer user_data)
{
  (void)user_data;

  batch_write_pngs();
  xnec2c_quit(NULL);

} /* batch_capture_and_quit() */

/**
 * batch_finish_no_steps - gracefully complete a zero-step batch deck
 *
 * Runs on the GTK main thread from a g_idle_add_once source scheduled by
 * Open_Input_File when a batch deck carries no dispatchable frequency step
 * (no FR card).  Mirrors the write-and-quit tail of freq_loop_finalize for a
 * zero-step object: the write primitives are bounded by steps_total and
 * yield header-only output at zero steps.  Deferral runs it after
 * Open_Input_File returns, so no widget is touched after xnec2c_quit
 * destroys main_window.
 */
void
batch_finish_no_steps( void )
{
  /* Publish the zero-step sweep's trivially full result set the outputs
   * below write. */
  freq_sweep_results_publish();

  Save_Validation_Tree();

  if( opt_have_files_to_save() )
    Write_Optimizer_Data();

  batch_write_pngs();
  xnec2c_quit( NULL );
}

/**
 * Frequency_Loop - single iteration of the frequency sweep state machine
 * @udata: per-sweep freq_loop_state_t* allocated by Start_Frequency_Loop()
 *
 * States: INIT -> COMPUTE -> PUBLISH -> [FINALIZE | COMPUTE]
 *
 * Returns: TRUE to request another call; FALSE when the sweep is complete
 * or has been stopped and all pending children have been drained.
 */
gboolean
Frequency_Loop( gpointer udata )
{
  freq_loop_state_t *state = (freq_loop_state_t *)udata;
  int idx;

  /* INIT: reset all iteration state for a new sweep */
  if( !state->initialized )
  {
    state->initialized  = TRUE;

    state->idle_top     = -1;
    state->next_scan    = state->scan_lo;
    state->max_step     = freq_populate_steps();

    /* Steps are marked valid or invalid before the sweep starts, so the work
     * this sweep places, and the share of the processors each of its workers
     * receives, are known once the step extent is. */
    int workers         = freq_loop_derive_workers( state->max_step );

    state->frq.threads  = xnec2c_threads_per_worker( workers );

    pr_info("sweep runs %d workers of %d threads each\n", workers, state->frq.threads);

    /* Per-step validity is managed by Start_Frequency_Loop;
     * INIT resets the loop infrastructure. */

    /* Push all children onto the idle stack; mark each as idle */
    for( idx = 0; idx < calc_data.num_jobs; idx++ )
    {
      child_procs[idx]->assigned_step = -1;
      idle_stack_push( state, child_procs[idx] );
    }

    /* freq_step is a display field owned by the GTK thread; do not reset
     * it here — stale data remains visible during the recomputation cycle
     * and freq_step_update_ui sets it on completion. */
    if( calc_data.zpnorm > 0.0 ) calc_data.iped = 2;

    clock_gettime(CLOCK_MONOTONIC, &state->t0);

    return TRUE;
  }

  /* COMPUTE: producer-consumer loop.
   *
   * Dispatch to all idle children, then block for one collect round when
   * all workers are busy.  Repeat until every step is dispatched and every
   * result collected, or until a stop request reaches the sweep.
   *
   * Non-forked path: dispatch() is synchronous; one step per Frequency_Loop()
   * call so async redraws can reach the GTK main thread between steps.
   */
  /* Dispatch phase: scan for invalid steps and dispatch to idle children */
  gboolean found_work = FALSE;
  while( !idle_stack_empty(state) && !freq_sweep_stopping() )
  {
    int next = -1;
    for( idx = state->next_scan; idx <= state->max_step; idx++ )
    {
      if( save.fstep[idx] != 0 || step_in_flight(idx) )
        continue;
      next = idx;
      break;
    }

    /* Wrap to catch externally invalidated steps behind next_scan */
    if( next == -1 && state->next_scan > state->scan_lo )
    {
      state->next_scan = state->scan_lo;
      continue;
    }

    if( next == -1 )
      break;

    found_work = TRUE;
    state->next_scan = next + 1;
    child_proc_t *child = idle_stack_pop( state );
    gboolean batch = (next < calc_data.steps_total);
    freq_loop_dispatch( state, child, next, save.freq[next], batch );
  }


  /* Collect phase: always invoked; handles forked (select+reap) and
   * non-forked (n==0: scan dispatched children, collect, push back). */
  if( !freq_loop_collect_pending(state) )
    return FALSE;

  /* STOP: drain remaining children before exiting */
  if( freq_sweep_stopping() )
  {
    while( children_dispatched() )
    {
      if( !freq_loop_collect_pending( state ) )
        break;
    }
    return FALSE;
  }

  /* Dispatch found nothing and all children have returned */
  if( !found_work && idle_stack_full(state) )
  {
    freq_loop_finalize( state );
    return FALSE;
  }

  if( !intermediate_redraws_suppressed() )
  {
    int display = freq_loop_display_step();
    if( display >= 0 )
      g_idle_add_once( (GSourceOnceFunc)freq_step_update_ui_idle,
                       GINT_TO_POINTER(display) );
  }
  return TRUE;
} /* Frequency_Loop() */

/*-----------------------------------------------------------------------*/


/**
 * freq_loop_state_free - release the current sweep state
 * @state: address of the authoritative state pointer
 *
 * Releases the managed idle stack before releasing and nulling its owning
 * state pointer.
 */
static void
freq_loop_state_free( freq_loop_state_t **state )
{
  if( *state == NULL )
    return;

  mem_array_free( &(*state)->idle_stack );
  mem_free( state );
}

/**
 * freq_loop_begin - construct per-sweep state and publish sweep start
 * @scan_lo: lowest step index this sweep may dispatch
 *
 * Sizes the idle stack for the current job count and populates the display
 * extent on the GTK thread before the sweep worker runs freq_populate_steps;
 * green-line classification reads the extent via freqloop_card_of_fmhz
 * and the worker must only read these fields.
 *
 * Return: the new sweep state, owned by the caller
 */
static freq_loop_state_t *
freq_loop_begin( int scan_lo )
{
  freq_loop_state_t *state = NULL;

  mem_new(&state);
  state->idle_top   = -1;
  state->scan_lo    = scan_lo;
  state->generation = input_load_generation();
  mem_array_alloc(&state->idle_stack, calc_data.num_jobs);

  freqplots_update_fscale_extents();

  freq_sweep_run_begin();

  return state;
}

/**
 * freq_loop_complete - publish frequency-loop driver completion
 *
 * Clear the running state after either driver finishes, then announce that
 * the calculation may be idle.  A successful batch sweep posts its
 * capture-and-quit endpoint to the GTK main thread.
 */
static void
freq_loop_complete( void )
{
  gboolean stopped = freq_sweep_stopping();

  /* Print the changed run problem rows ahead of a batch run's quit */
  g_idle_add_once( freq_run_rows_print, NULL );

  switch( stopped )
  {
    case TRUE:
      break;

    case FALSE:
      switch( rc_config.batch_mode )
      {
        case TRUE:
          g_idle_add_once( (GSourceOnceFunc)batch_capture_and_quit, NULL );
          break;

        case FALSE:
          break;

        default:
          BUG("invalid batch_mode=%d\n", rc_config.batch_mode);
          break;
      }
      break;

    default:
      BUG("invalid stopped=%d\n", stopped);
      break;
  }

  freq_sweep_run_end();

  freq_sweep_controls_refresh();
  calculation_idle_announce();
}

/*-----------------------------------------------------------------------*/

/**
 * freq_loop_advance - run one pass of the sweep driver's body, marking the
 * calling thread as the sweep's driver for that pass
 * @state: sweep state the driver owns
 *
 * Return: Frequency_Loop()'s verdict, TRUE to request another pass
 */
static gboolean
freq_loop_advance( freq_loop_state_t *state )
{
  gboolean more;

  sweep_driving = TRUE;
  more = Frequency_Loop( state );
  sweep_driving = FALSE;

  return( more );
}

/**
 * freq_loop_drive - iterate a sweep to completion and publish the outcome
 * @state: sweep state owned by the caller
 *
 * Frequency_Loop() returns FALSE once the sweep is done or stopped.
 */
static void
freq_loop_drive( freq_loop_state_t *state )
{
  while( freq_loop_advance(state) );

  freq_loop_complete();
}

void *Frequency_Loop_Thread(void *p)
{
	freq_loop_state_t *state = (freq_loop_state_t *)p;

	// Don't draw the green line if in batch mode
	if (rc_config.batch_mode)
		calc_data.fmhz_save = 0.0;

	freq_loop_drive( state );

	return NULL;
}


/*-----------------------------------------------------------------------*/

/**
 * freq_loop_idle - drive a frequency sweep from the GTK main loop
 * @udata: address of the module-owned current sweep state
 *
 * Return: G_SOURCE_CONTINUE while the sweep runs, G_SOURCE_REMOVE after
 * natural completion releases the authoritative state slot.
 */
static gboolean
freq_loop_idle( gpointer udata )
{
  freq_loop_state_t **state = udata;
  gboolean source_status;

  if( freq_loop_advance(*state) )
  {
    source_status = G_SOURCE_CONTINUE;
  }
  else
  {
    floop_tag = 0;
    freq_loop_complete();
    freq_loop_state_free( state );
    source_status = G_SOURCE_REMOVE;
  }

  return source_status;
}

/**
 * freq_loop_deck_ready - report whether the loaded deck carries a sweep
 *
 * Return: TRUE when frequency loop data, an FR card, and steps are present
 */
static gboolean
freq_loop_deck_ready( void )
{
  return calc_data.freq_loop_data != NULL &&
         calc_data.FR_cards > 0           &&
         calc_data.steps_total > 0;
}

/**
 * freq_loop_start_internal - allocate state and launch the loop driver
 * @scan_lo: lowest step index this sweep may dispatch
 *
 * Caller has already invalidated the desired save.fstep[] entries.
 * Returns TRUE on success, FALSE if preconditions are not met.
 */
static gboolean
freq_loop_start_internal( int scan_lo )
{
  if( !freq_loop_deck_ready() || freq_sweep_active())
    return FALSE;

  /* Join previous thread if it exited naturally but was never joined.
   * Stop_Frequency_Loop is idempotent and no-ops when pth_freq_loop is NULL. */
  Stop_Frequency_Loop();

  /* Re-check: the GTK event flush inside Stop_Frequency_Loop may have
   * re-entrantly started a new sweep via eval_apply_and_reload. */
  if(freq_sweep_active())
    return FALSE;

  floop_state = freq_loop_begin( scan_lo );

  /* Intermediate-step draws use force=FALSE and are gated by
   * intermediate_redraws_suppressed() inside redraw_schedule(). */

  if( !rc_config.disable_pthread_freqloop )
  {
    mem_new(&pth_freq_loop);
    int ret = pthread_create( pth_freq_loop, NULL, Frequency_Loop_Thread, floop_state );
    if( ret != 0 )
    {
      mem_free(&pth_freq_loop);
      pr_crit("failed to start Frequency_Loop_Thread\n");
      perror( "pthread_create()" );
      exit( -1 );
    }
  }
  else
  {
    floop_tag = g_idle_add( freq_loop_idle, &floop_state );
  }

  freq_sweep_controls_refresh();

  return TRUE;
}

/**
 * freq_steps_invalidate_all - mark every sweep step for recomputation
 *
 * Emptying the step array is the one event that leaves no result retained,
 * so the sweep state is announced, and the run problems of the dropped results
 * cleared, here rather than at each caller.  A sweep a driver owns keeps its
 * steps and state, since its driver alone writes them until it retires.
 *
 * Return: TRUE when the step array is present, carries steps and no driver
 * owns the sweep
 */
static gboolean
freq_steps_invalidate_all( void )
{
  if( save.fstep == NULL || calc_data.steps_total < 1 || freq_sweep_active() )
    return FALSE;

  g_rec_mutex_lock(&freq_data_lock);
  for( int i = 0; i <= calc_data.steps_total; i++ )
    save.fstep[i] = 0;
  g_rec_mutex_unlock(&freq_data_lock);

  freq_sweep_results_clear();
  deck_problem_ui_run_clear();

  return TRUE;
}

/**
 * Start_Frequency_Loop - invalidate all steps and start a full sweep
 *
 * Return: TRUE when the sweep started, FALSE when the deck carries no sweep
 * or a driver owns the running one
 */
gboolean
Start_Frequency_Loop( void )
{
  if( !freq_steps_invalidate_all() )
    return FALSE;

  return freq_loop_start_internal( 0 );
}

/**
 * freq_loop_run_sync - run a full sweep to completion on the calling thread
 *
 * The sweep runs inline rather than through the thread or idle driver, so the
 * call returns only once the sweep has finished and its state is released.
 *
 * Return: TRUE when a sweep ran, FALSE when the deck carries no sweep or a
 * start the retirement's event flush dispatched owns the sweep
 */
gboolean
freq_loop_run_sync( void )
{
  freq_loop_state_t *state = NULL;

  if( !freq_loop_deck_ready() )
    return FALSE;

  /* Retire a driver-owned sweep so this call owns the only sweep state; the
   * GTK flush inside Stop_Frequency_Loop stays out of the sync sweep's own
   * start and end transitions. */
  if(freq_sweep_active())
    Stop_Frequency_Loop();
  else
  {
    /* No driver owns the sweep. */
  }

  if( !freq_steps_invalidate_all() )
    return FALSE;

  state = freq_loop_begin( 0 );

  freq_loop_drive( state );
  freq_loop_state_free( &state );

  return TRUE;
}

/**
 * Start_Frequency_Loop_Greenline - recompute only the green-line step
 *
 * Invalidates save.fstep[steps_total] so the dispatch loop recomputes
 * that slot.  Sweep steps 0..steps_total-1 remain valid.
 */
gboolean
Start_Frequency_Loop_Greenline( void )
{
  if( calc_data.fmhz_save <= 0.0 || save.fstep == NULL || calc_data.steps_total < 1 )
    return FALSE;

  g_rec_mutex_lock(&freq_data_lock);
  save.fstep[calc_data.steps_total] = 0;
  g_rec_mutex_unlock(&freq_data_lock);

  return freq_loop_start_internal( calc_data.steps_total );
}

/*-----------------------------------------------------------------------*/

/* Stop_Frequency_Loop()
 *
 * Stops and resets freq loop
 */
  void
Stop_Frequency_Loop( void )
{
  freq_sweep_stop_request();

  if( !rc_config.disable_pthread_freqloop )
  {
    if( pth_freq_loop != NULL )
    {
      pthread_join(*pth_freq_loop, NULL);
      mem_free(&pth_freq_loop);
    }

    freq_loop_state_free(&floop_state);

    /* Commit the retirement before flushing pending GTK work so a sweep
     * started re-entrantly during that flush retains its state. */
    freq_sweep_run_end();

    while( g_main_context_iteration(NULL, FALSE) ) {}
  }
  else
  {
    if( floop_tag > 0 )
    {
      g_source_remove(floop_tag);
      floop_tag = 0;
    }

    /* The idle driver stops between iterations, so the drain the threaded
     * driver runs inside Frequency_Loop() happens here instead; a child left
     * dispatched holds an unread FRQDATA that the next sweep would collect
     * against a different step. */
    gboolean draining = (floop_state != NULL);
    while( draining && children_dispatched() )
      draining = freq_loop_collect_pending( floop_state );

    /* A stopped idle driver never reaches freq_loop_complete() */
    g_idle_add_once( freq_run_rows_print, NULL );

    freq_loop_state_free(&floop_state);
    freq_sweep_run_end();
  }

  freq_sweep_controls_refresh();
  calculation_idle_announce();
} /* Stop_Frequency_Loop() */

/**
 * freq_loop_pause - retire the sweep and present the steps it computed
 *
 * Closes the pause on the work freq_loop_begin() performs at a start: the
 * display extent that green-line classification and the plot axes read is
 * repopulated from the finished steps, so the next frequency selection
 * redraws against that extent.
 */
static void
freq_loop_pause( void )
{
  Stop_Frequency_Loop();
  freqplots_update_fscale_extents();
  freq_step_refresh_ui( TRUE );
}

/**
 * freq_loop_recalculate - run a sweep whose results are already complete
 *
 * The restart drops every calculated step, so the press carries a question
 * before the sweep begins.
 */
static void
freq_loop_recalculate( void )
{
  int response = Notice_Question( GTK_BUTTONS_YES_NO,
      _("Frequency Sweep"),
      _("Recalculate the frequency sweep?"),
      _("The sweep is calculated in full.  Running it again discards every "
        "calculated step and computes the sweep from its first step.") );

  if( response == GTK_RESPONSE_YES )
    Start_Frequency_Loop();
  else
  {
    /* The sweep keeps the results it holds. */
  }
}

/**
 * freq_loop_toggle - run, pause or resume the frequency sweep
 *
 * The transport's single decision point: a sweep under way retires and keeps
 * the steps it computed, a paused sweep resumes the steps it has left, a
 * calculated sweep asks before it is recomputed, and any other state starts
 * a full sweep.
 */
void
freq_loop_toggle( void )
{
  if( freq_sweep_active() )
    freq_loop_pause();
  else if( freq_sweep_paused() )
    freq_loop_start_internal( 0 );
  else if( freq_sweep_complete() )
    freq_loop_recalculate();
  else
    Start_Frequency_Loop();
}

/**
 * freq_loop_rewind - return the frequency sweep to its first step
 *
 * Retires any driver, drops every computed step and refreshes the windows so
 * the session presents an uncalculated sweep.
 */
void
freq_loop_rewind( void )
{
  if( freq_sweep_active() )
    Stop_Frequency_Loop();
  else
  {
    /* No driver owns the sweep. */
  }

  freq_steps_invalidate_all();
  freq_step_refresh_ui( TRUE );
  freq_sweep_controls_refresh();
}

/*-----------------------------------------------------------------------*/

/* Incident_Field_Loop()
 *
 * Loops over incident field directions if
 * receiving pattern calculations are requested
 */
  void
Incident_Field_Loop( void )
{
  int phi_step, theta_step;

  /* Frequency scaling of geometric parameters */
  Frequency_Scale_Geometry();

  /* Structure segment loading */
  Structure_Impedance_Loading();

  /* Calculate ground parameters */
  Ground_Parameters();

  /* Fill and factor primary interaction matrix */
  Set_Interaction_Matrix();

  /* Loop over incident field angles */
  netcx.nprint=0;
  /* Loop over phi */
  for( phi_step = 0; phi_step < calc_data.nphi; phi_step++ )
  {
    /* Loop over theta */
    for( theta_step = 0; theta_step < calc_data.nthi; theta_step++ )
    {
      /* Fill excitation part of matrix */
      Set_Excitation();

      /* Matrix solving (netwk calls solves) */
      Set_Network_Data();

      /* Calculate power loss */
      Power_Loss();

      calc_data.xpr1 += calc_data.xpr4;

    } /* for( theta_step = 0; theta_step < calc_data.nthi.. */

    calc_data.xpr1= calc_data.thetis;
    calc_data.xpr2= calc_data.xpr2+ calc_data.xpr5;

  } /* for( phi_step = 0; phi_step < calc_data.nphi.. */

  calc_data.xpr2  = calc_data.phiss;

} /* Incident_Field_Loop() */

/*-----------------------------------------------------------------------*/

