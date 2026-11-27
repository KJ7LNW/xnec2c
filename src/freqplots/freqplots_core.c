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

/*
 * Net gain added by Mark Whitis http://www.freelabs.com/~whitis/
 * References:
 *   http://www.digitalhome.ca/forum/showpost.php?p=744018&postcount=47
 *      NetGain = RawGain+10*log(Feed-pointGain)
 *      where Feed-point Gain = 4*Zr*Zo/((Zr+Zo)^2+Zi^2)
 *   http://www.avsforum.com/avs-vb/showthread.php?p=14086104#post14086104
 *      NetGain = RawGain+10*log(4*Zr*Zo/((Zr+Zo)^2+Zi^2)
 *   Where log is log10.
 */

/*
 * freqplots_core: Frequency-plots data orchestration.
 *
 * Owns the fr_plot panel table, gathers per-frequency measurements, and
 * drives the per-type plot renderers.  Each frame resets the depth-buffered
 * render state, deposits all geometry and deferred text through the plot
 * types, then flushes so labels overlay every segment layer.
 */

#include "freqplots_internal.h"
#include "freqplots_locus.h"
#include "../cairo/cairo_fit.h"
#include "../shared.h"
#include "../window_lifecycle.h"
#include "../opt_ui.h"
#include "../config/widget/config_widget.h"
#include "../config/widget/config_widget_ops.h"

#include <string.h>

/* Selected-frequency marker presentation, shared by every plot family so the
 * marker leaves and returns on all of them at once. */
static gboolean marker_visible = TRUE;

/* The primary frequency-plots window is the sole persistent view; popups are
 * heap views registered one per graph type and cleared to NULL when closed. */
static freqplots_view_t  fpv_main;
static freqplots_view_t *fpv_popups[FP_PANEL_COUNT];

/* Window-title text per popup graph type, indexed by fp_panel_t. */
static const char *fp_panel_names[FP_PANEL_COUNT] = {
  [FP_PANEL_GAIN]     = N_("Gain"),
  [FP_PANEL_GAIN_DIR] = N_("Gain Direction"),
  [FP_PANEL_VIEWER]   = N_("Viewer Gain"),
  [FP_PANEL_VSWR]     = N_("VSWR"),
  [FP_PANEL_ZRLZIM]   = N_("Impedance (real/imag)"),
  [FP_PANEL_ZMGZPH]   = N_("Impedance (mag/phase)"),
  [FP_PANEL_SMITH]    = N_("Smith Chart"),
  [FP_PANEL_ANT_TEMP] = N_("Antenna Temperature"),
  [FP_PANEL_AGT]      = N_("Average Gain"),
  [FP_PANEL_COND]     = N_("Solver Conditioning"),
};

/* Per-panel selection and data-availability descriptor.  select_field points
 * to the rc_config toggle that chooses the panel, the key its plot-select
 * button resolves through; require_flag is a data precondition that must
 * hold for the panel to carry meaningful values, or 0 when the panel has
 * none.  port_aware marks a panel whose values ever track the excitation
 * port; port_gate names a predicate that must also hold for the port
 * pull-down to accept input, or NULL when the panel follows the port
 * unconditionally.  Gain and viewer follow the port only through their
 * net-gain trace, so they gate on fp_net_gain_shown().  needs_feedpoint marks
 * a panel whose values are undefined for feedpoint-less excitations. */
typedef struct {
  int               *select_field;
  unsigned long long require_flag;
  gboolean           port_aware;
  gboolean           needs_feedpoint;
  gboolean         (*port_gate)(void);
} fp_panel_desc_t;

static const fp_panel_desc_t fp_panel_desc[FP_PANEL_COUNT] = {
  [FP_PANEL_GAIN]     = { &rc_config.freqplots_gmax_togglebutton,     ENABLE_RDPAT, TRUE,  FALSE, fp_net_gain_shown            },
  [FP_PANEL_GAIN_DIR] = { &rc_config.freqplots_gdir_togglebutton,     ENABLE_RDPAT, FALSE, FALSE, NULL                         },
  [FP_PANEL_VIEWER]   = { &rc_config.freqplots_gviewer_togglebutton,  ENABLE_RDPAT, TRUE,  FALSE, fp_net_gain_shown            },
  [FP_PANEL_VSWR]     = { &rc_config.freqplots_vswr_togglebutton,     0,            TRUE,  TRUE,  NULL                         },
  [FP_PANEL_ZRLZIM]   = { &rc_config.freqplots_zrlzim_togglebutton,   0,            TRUE,  TRUE,  NULL                         },
  [FP_PANEL_ZMGZPH]   = { &rc_config.freqplots_zmgzph_togglebutton,   0,            TRUE,  TRUE,  NULL                         },
  [FP_PANEL_SMITH]    = { &rc_config.freqplots_smith_togglebutton,    0,            TRUE,  TRUE,  NULL                         },
  [FP_PANEL_ANT_TEMP] = { &rc_config.freqplots_ant_temp_togglebutton, ENABLE_RDPAT, FALSE, FALSE, NULL                         },
  [FP_PANEL_AGT]      = { &rc_config.freqplots_agt_togglebutton,      ENABLE_RDPAT, FALSE, FALSE, NULL                         },
  [FP_PANEL_COND]     = { &rc_config.freqplots_cond_togglebutton,     0,            FALSE, FALSE, NULL                         },
};

/* freqplots_panel_select_field()
 *
 * Address of @panel's plot-select configuration field, the key its bound
 * button resolves through.
 */
  int *
freqplots_panel_select_field( fp_panel_t panel )
{
  return fp_panel_desc[panel].select_field;

} /* freqplots_panel_select_field() */

/* fp_panel_available()
 *
 * True when @panel's values are defined for the loaded model; a
 * feedpoint-dependent panel goes unavailable for feedpoint-less excitations.
 */
  int
fp_panel_available( fp_panel_t panel )
{
  return !fp_panel_desc[panel].needs_feedpoint || fpat_has_feedpoint();

} /* fp_panel_available() */

/* Resolve where a view's excitation-port selection lives: the primary window
 * drives the authoritative calc_data.ex_port; a popup owns its own field. */
  static int *
fp_port_storage( freqplots_view_t *v )
{
  return (v->filter == FP_PANEL_ALL) ? &calc_data.ex_port : &v->ex_port;
}

/* Resolve the excitation port a view renders. */
  static int
fp_view_port( freqplots_view_t *v )
{
  return *fp_port_storage( v );
}

/* Setting that gates one selected-frequency readout column.  Each value names
 * the same condition the matching graph renderer evaluates, so the popup bar
 * shows exactly the traces the graph draws. */
typedef enum {
  FP_FIELD_ALWAYS,
  FP_FIELD_IF_NETGAIN,
  FP_FIELD_IF_FB_TRACE,
  FP_FIELD_IF_FR_TRACE,
  FP_FIELD_IF_S11,
  FP_FIELD_IF_ANT_TEMP_VIEW,
  FP_FIELD_IF_NO_ANT_TEMP_VIEW,
} fp_field_cond_t;

/* One readout column: a measurement field, its display gate, its numeric
 * format, and a trailing unit.  A value below invalid_min, or NAN, renders as
 * an em dash so sentinel results (-1, -999, NAN) read as unavailable, not as
 * numbers. */
typedef struct {
  int             meas_idx;
  fp_field_cond_t cond;
  const char     *fmt;
  const char     *unit;
  double          invalid_min;
} fp_readout_field_t;

/* Leading column shared by every popup bar: the selected frequency. */
static const fp_readout_field_t fp_readout_freq =
  { MEAS_MHZ, FP_FIELD_ALWAYS, "%.3f", "", -1e30 };

static const fp_readout_field_t fp_rf_gain[] = {
  { MEAS_GAIN_MAX,    FP_FIELD_ALWAYS,      "%.2f", " dBi", -1e30 },
  { MEAS_GAIN_NET,    FP_FIELD_IF_NETGAIN,  "%.2f", " dBi", -1e30 },
  { MEAS_FB_RATIO,    FP_FIELD_IF_FB_TRACE, "%.2f", " dB",  0.0   },
  { MEAS_FR_RATIO_AZ, FP_FIELD_IF_FR_TRACE, "%.2f", " dB",  -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_gain_dir[] = {
  { MEAS_GAIN_THETA, FP_FIELD_ALWAYS, "%.1f", "°", -1e30 },
  { MEAS_GAIN_PHI,   FP_FIELD_ALWAYS, "%.1f", "°", -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_viewer[] = {
  { MEAS_GAIN_VIEWER,     FP_FIELD_ALWAYS,     "%.2f", " dBi", -1e30 },
  { MEAS_GAIN_VIEWER_NET, FP_FIELD_IF_NETGAIN, "%.2f", " dBi", -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_vswr[] = {
  { MEAS_VSWR, FP_FIELD_ALWAYS, "%.2f", "",    -1e30 },
  { MEAS_S11,  FP_FIELD_IF_S11, "%.2f", " dB", -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_zrlzim[] = {
  { MEAS_ZREAL, FP_FIELD_ALWAYS, "%.1f", " Ω", -1e30 },
  { MEAS_ZIMAG, FP_FIELD_ALWAYS, "%.1f", " Ω", -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_zmgzph[] = {
  { MEAS_ZMAG,   FP_FIELD_ALWAYS, "%.1f", " Ω", -1e30 },
  { MEAS_ZPHASE, FP_FIELD_ALWAYS, "%.1f", "°",  -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_smith[] = {
  { MEAS_ZREAL, FP_FIELD_ALWAYS, "%.1f", " Ω", -1e30 },
  { MEAS_ZIMAG, FP_FIELD_ALWAYS, "%.1f", " Ω", -1e30 },
  { MEAS_VSWR,  FP_FIELD_ALWAYS, "%.2f", "",    -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_ant_temp[] = {
  { MEAS_GT,           FP_FIELD_ALWAYS,               "%.1f", " dB", -998.0 },
  { MEAS_ANT_TEMP,     FP_FIELD_IF_ANT_TEMP_VIEW,     "%.0f", " K",  0.0    },
  { MEAS_ANT_TEMP_TOT, FP_FIELD_IF_NO_ANT_TEMP_VIEW,  "%.0f", " K",  0.0    },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_agt[] = {
  { MEAS_AGT,            FP_FIELD_ALWAYS, "%.3f", "",   -1e30 },
  { MEAS_AGT_EFFICIENCY, FP_FIELD_ALWAYS, "%.1f", " %", -1e30 },
  { MEAS_AGT_COVERAGE,   FP_FIELD_ALWAYS, "%.3f", "",   -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

static const fp_readout_field_t fp_rf_cond[] = {
  { MEAS_PRECISION_LOST, FP_FIELD_ALWAYS, "%.1f", "", -1e30 },
  { -1, FP_FIELD_ALWAYS, NULL, NULL, 0.0 },
};

/* Per-graph readout field set, indexed by fp_panel_t.  This is the one place
 * naming which measurement values each popup graph displays. */
static const fp_readout_field_t *const fp_panel_readout[FP_PANEL_COUNT] = {
  [FP_PANEL_GAIN]     = fp_rf_gain,
  [FP_PANEL_GAIN_DIR] = fp_rf_gain_dir,
  [FP_PANEL_VIEWER]   = fp_rf_viewer,
  [FP_PANEL_VSWR]     = fp_rf_vswr,
  [FP_PANEL_ZRLZIM]   = fp_rf_zrlzim,
  [FP_PANEL_ZMGZPH]   = fp_rf_zmgzph,
  [FP_PANEL_SMITH]    = fp_rf_smith,
  [FP_PANEL_ANT_TEMP] = fp_rf_ant_temp,
  [FP_PANEL_AGT]      = fp_rf_agt,
  [FP_PANEL_COND]     = fp_rf_cond,
};

/* True when the setting gating @cond currently selects its column.  Each arm
 * mirrors the condition its graph renderer reads so bar and graph agree. */
  static gboolean
fp_field_cond_active(fp_field_cond_t cond)
{
  switch( cond )
  {
    case FP_FIELD_ALWAYS:              return TRUE;
    case FP_FIELD_IF_NETGAIN:          return fp_net_gain_shown();
    case FP_FIELD_IF_FB_TRACE:         return fp_gain_second_trace() == FP_GAIN_TRACE_FB;
    case FP_FIELD_IF_FR_TRACE:         return fp_gain_second_trace() == FP_GAIN_TRACE_FR;
    case FP_FIELD_IF_S11:              return rc_config.freqplots_s11 != 0;
    case FP_FIELD_IF_ANT_TEMP_VIEW:    return rc_config.freqplots_show_ant_temp != 0;
    case FP_FIELD_IF_NO_ANT_TEMP_VIEW: return rc_config.freqplots_show_ant_temp == 0;
  }

  BUG("unhandled cond %d\n", cond);
  return FALSE;
}

/* Number of readout columns a popup of @filter shows: a leading frequency
 * column plus its per-graph field set. */
  static int
fp_readout_field_count(fp_panel_t filter)
{
  const fp_readout_field_t *f = fp_panel_readout[filter];
  int n = 1;

  while( f != NULL && f->meas_idx >= 0 ) { n++; f++; }

  return n;
}

/* Resolve combined readout column @i for a popup of @filter: column 0 is the
 * frequency, the rest follow the per-graph field set. */
  static const fp_readout_field_t *
fp_readout_field_at(fp_panel_t filter, int i)
{
  if( i == 0 )
    return &fp_readout_freq;

  return &fp_panel_readout[filter][i - 1];
}

/* True when @panel should emit for @v: its data precondition holds and either
 * the view pins this single graph (popup) or the main-window toggle selects it
 * (primary).  A popup thus renders its graph even when the matching toggle is
 * off in the main window, while data preconditions still gate both views. */
  static gboolean
fp_panel_active(freqplots_view_t *v, fp_panel_t panel)
{
  const fp_panel_desc_t *d = &fp_panel_desc[panel];

  if( d->require_flag && isFlagClear(d->require_flag) )
    return FALSE;

  if( v->filter != FP_PANEL_ALL )
    return v->filter == panel;

  return *d->select_field ? TRUE : FALSE;
}

/* True when @v has at least one panel its user wants drawn: any panel for a
 * popup, or any selected toggle for the primary all-panels view. */
  static gboolean
fp_view_any_selected(freqplots_view_t *v)
{
  if( v->filter != FP_PANEL_ALL )
    return TRUE;

  return (freqplots_count_selected() > 0) ? TRUE : FALSE;
}

/**
 * freqplots_count_selected() - count panels the user has toggled on and whose
 * values are available, so unavailable panels claim no plot rows.
 *
 * Iterates the panel descriptor table, the single source of truth for the
 * panel select toggles, so callers never re-list the per-panel fields.
 */
  int
freqplots_count_selected(void)
{
  int p, n = 0;

  for( p = 0; p < FP_PANEL_COUNT; p++ )
    if( *fp_panel_desc[p].select_field && fp_panel_available( p ) )
      n++;

  return n;
}

static void Display_Frequency_Data( void );

/* One plot-type dispatch row: a guard predicate gating an accumulating
 * renderer.  fp_run_dispatch() invokes render only when enabled is true;
 * render deposits segments and defers text, returning FALSE to abort the
 * frame (e.g. on allocation failure). */
typedef struct
{
  int      (*enabled)(void);
  gboolean (*render)(fp_plot_ctx_t *ctx);
} fp_plot_dispatch_t;

/* Dispatch order fixes the top-to-bottom panel layout of the plots window. */
static const fp_plot_dispatch_t fp_plot_dispatch[] = {
  { fp_gain_enabled,      fp_gain_render      },
  { fp_viewer_enabled,    fp_viewer_render    },
  { fp_vswr_enabled,      fp_vswr_render      },
  { fp_agt_enabled,       fp_agt_render       },
  { fp_cond_enabled,      fp_cond_render      },
  { fp_impedance_enabled, fp_impedance_render },
  { fp_ant_temp_enabled,  fp_ant_temp_render  },
};

/* Copy each bound column out of the shared per-frame measurement rows so all
 * plot types draw their per-frequency values from the one measurement source.
 * Each column reads meas_rows[i].a[meas_idx]. */
  void
fp_fill_meas_columns(fp_plot_ctx_t *ctx,
    const fp_meas_column_t *cols, int ncols)
{
  int i, c;

  for( i = 0; i < ctx->num_fsteps; i++ )
    for( c = 0; c < ncols; c++ )
      cols[c].dst[i] = ctx->meas_rows[i].a[cols[c].meas_idx];
}

void fr_plots_init(freqplots_view_t *v)
{
  int idx;

  /* 2d array of plot rectangles popluated by the Plot_Graph function */
  if (v->ngraph > 0 && calc_data.FR_cards > 0)
	  mem_array_realloc(&v->fr_plots, v->ngraph * calc_data.FR_cards);
  else
  {
	  mem_array_free(&v->fr_plots);
	  return;
  }

  for (idx = 0; idx < v->ngraph * calc_data.FR_cards; idx++)
  {
	  if (FR_PLOT_T_IS_VALID(&v->fr_plots[idx]))
		  continue;

	  // Set the plot position
	  v->fr_plots[idx].posn = idx / calc_data.FR_cards;

	  // Point to the freq loop data
	  v->fr_plots[idx].fr = idx % calc_data.FR_cards;
	  v->fr_plots[idx].freq_loop_data = &calc_data.freq_loop_data[v->fr_plots[idx].fr];

	  // zero the plot_rect, Plot_Graph() will fill it in.
	  memset(&v->fr_plots[idx].plot_rect, 0, sizeof(GdkRectangle));

	  // Set it as valid:
	  v->fr_plots[idx].valid = FR_PLOT_T_MAGIC;
  }
}

fr_plot_t *get_fr_plot(freqplots_view_t *v, int posn, int fr)
{
	if (posn < 0 || posn >= v->ngraph || fr < 0 || fr >= calc_data.FR_cards)
		return NULL;

	return &v->fr_plots[posn*calc_data.FR_cards + fr];
}

GdkRectangle *get_plot_rect(freqplots_view_t *v, int posn, int fr)
{
	fr_plot_t *p = get_fr_plot(v, posn, fr);

	if (p == NULL)
		return NULL;

	return &p->plot_rect;
}

/* Hit-test: return the valid plot row whose rectangle contains (px,py), or
 * NULL when the pixel falls in no panel.  Shared by the click-to-frequency
 * and double-click-to-popout input paths. */
fr_plot_t *fr_plot_at(freqplots_view_t *v, double px, double py)
{
	int i, n;

	if (v->fr_plots == NULL)
		return NULL;

	n = v->ngraph * calc_data.FR_cards;
	for (i = 0; i < n; i++)
	{
		fr_plot_t *p = &v->fr_plots[i];

		if (!FR_PLOT_T_IS_VALID(p))
			continue;

		if (   px >= p->plot_rect.x
			&& px <= p->plot_rect.x + p->plot_rect.width
			&& py >= p->plot_rect.y
			&& py <= p->plot_rect.y + p->plot_rect.height)
			return p;
	}

	return NULL;
}

void fr_plot_sync_widths(freqplots_view_t *v, fr_plot_t *fr_plot)
{
	GdkRectangle *current, *r;
	int posn, fr;

	if (fr_plot == NULL || v->fr_plots == NULL)
		return;

	// Update all plot widths so they re the same as fr_plot's width.
	for (posn = 0; posn < v->ngraph; posn++)
	{
		// Skip the current one the mouse adjusted:
		if (posn == fr_plot->posn)
			continue;

		for (fr = 0; fr < calc_data.FR_cards; fr++)
		{
			current = get_plot_rect(v, fr_plot->posn, fr);
			if (current == NULL)
			{
				BUG("current == NULL: calc_data.FR_cards=%d v->ngraph=%d fr=%d posn=%d valid=%d\n",
					calc_data.FR_cards, v->ngraph,
					fr, fr_plot->posn,
					FR_PLOT_T_IS_VALID(fr_plot));
				return;
			}
			r = get_plot_rect(v, posn, fr);

			r->width = current->width;
		}
	}

}

void print_fr_plot(fr_plot_t *p)
{
	pr_debug("fr_plot[posn=%d fr=%d] rect[x=%d y=%d, w=%d h=%d] freq[min=%4.2f max=%4.2f n=%d]\n",
		p->posn, p->fr, p->plot_rect.x, p->plot_rect.y,
		p->plot_rect.width, p->plot_rect.height,
		p->freq_loop_data->min_freq, p->freq_loop_data->max_freq,
		p->freq_loop_data->freq_steps);
}

/*
 * freqplots_update_fscale_extents - populate main-view panel display extents
 *
 * Stores each valid panel's display extent into fr_plot->min_fscale/max_fscale
 * via the single extent derivation.  Geometry-free: passes nval = 0 so
 * Fit_to_Scale applies only the degenerate single-point expansion, yielding a
 * baseline independent of rendered plot width; a later paint refines each
 * extent with real geometry.  Runs on the GTK thread before a sweep starts so
 * green-line classification reads a populated extent while the sweep worker
 * only reads these fields.
 */
void
freqplots_update_fscale_extents( void )
{
  freqplots_view_t *v = freqplots_main_view();
  int i, n;

  if (v->fr_plots == NULL || v->ngraph < 1 || calc_data.FR_cards < 1)
    return;

  n = v->ngraph * calc_data.FR_cards;
  for (i = 0; i < n; i++)
  {
    int nval = 0;

    if (!FR_PLOT_T_IS_VALID(&v->fr_plots[i]))
      continue;

    fscale_extent_fit( v->fr_plots[i].freq_loop_data,
        rc_config.freqplots_round_x_axis,
        &v->fr_plots[i].min_fscale, &v->fr_plots[i].max_fscale, &nval );
  }
}

/*-----------------------------------------------------------------------*/

/* Step index the green frequency line marks: calc_data.freq_step, clamped to
 * the extra custom-frequency slot at steps_total (xnec2.c user_set_frequency).
 * Returns -1 when no step is selected, so callers skip their readout. */
  static int
fp_selected_fstep( void )
{
  int fstep = calc_data.freq_step;

  if( fstep < 0 )
    return -1;

  if( fstep >= calc_data.steps_total )
    fstep = calc_data.steps_total;

  return fstep;
}

/* Display_Frequency_Data()
 *
 * Displays freq dependent data (gain, impedance etc)
 * in the entry widgets in the freq plots window
 */
  static void
Display_Frequency_Data( void )
{
  int fstep;
  double vswr, zreal, zimag;
  char txt[16];

  measurement_t meas;

  if( !window_is_open(FREQPLOTS_WINDOW) ) return;

  fstep = fp_selected_fstep();

  if( fstep < 0 )
    return;

  meas_calc(&meas, fstep, calc_data.ex_port);

  /* Display max gain */
  snprintf( txt, sizeof(txt)-1, "%.2f", meas.gain_max );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_maxgain_entry")), txt );

  /* Display frequency */
  snprintf( txt, sizeof(txt)-1, "%.3f", (double)calc_data.freq_mhz );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_fmhz_entry")), txt );

  // Prevent UI overflows that cause beeps:
  vswr = meas.vswr;
  if( vswr > 999.0 )
    vswr = 999.0;

  zreal = meas.zreal;
  if (zreal > 1e6)
	  zreal = 999999;

  zimag = meas.zimag;
  if (zimag > 1e6)
	  zimag = 999999;

  /* Feedpoint scalars are undefined without a driving segment; render an em
   * dash for incident-field and elementary-current-source excitations. */
  gboolean fed = fpat_has_feedpoint();

  /* Display VSWR */
  if( fed )
    snprintf( txt, sizeof(txt)-1, "%.2f", vswr );
  else
    snprintf( txt, sizeof(txt)-1, READOUT_PLACEHOLDER );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_vswr_entry")), txt );

  /* Display Z real */
  if( fed )
    snprintf( txt, sizeof(txt)-1, "%.1f", zreal);
  else
    snprintf( txt, sizeof(txt)-1, READOUT_PLACEHOLDER );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_zreal_entry")), txt );

  /* Display Z imaginary */
  if( fed )
    snprintf( txt, sizeof(txt)-1, "%.1f", zimag);
  else
    snprintf( txt, sizeof(txt)-1, READOUT_PLACEHOLDER );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_zimag_entry")), txt );

  /* Display antenna temperature values */
  if (meas.ant_temp_tot >= 0.0)
    snprintf( txt, sizeof(txt)-1, "%.0f K", meas.ant_temp_tot );
  else
    snprintf( txt, sizeof(txt)-1, READOUT_PLACEHOLDER " K" );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_ant_temp_tot_entry")), txt );

  if (meas.ant_temp >= 0.0)
    snprintf( txt, sizeof(txt)-1, "%.0f K", meas.ant_temp );
  else
    snprintf( txt, sizeof(txt)-1, READOUT_PLACEHOLDER " K" );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_ant_temp_entry")), txt );

  if (meas.gt > -999.0)
    snprintf( txt, sizeof(txt)-1, "%.1f", meas.gt );
  else
    snprintf( txt, sizeof(txt)-1, READOUT_PLACEHOLDER " dB" );
  gtk_entry_set_text( GTK_ENTRY(Builder_Get_Object(
          freqplots_window_builder, "freqplots_gt_entry")), txt );

} /* Display_Frequency_Data() */

/*-----------------------------------------------------------------------*/

/* Return a newly allocated terse identity "P<n>: T<tag>/S<seg>" for port @p;
 * the caller releases it with g_free. */
  static char *
fp_port_label( int p )
{
  return g_strdup_printf( "P%d: T%d/S%d",
      p + 1, Feedpoint_Port_Tag(p), Feedpoint_Port_Seg(p) );
}

/* Show port @p's terse identity on view @v's port menu button. */
  static void
fp_port_button_label( freqplots_view_t *v, int p )
{
  char *label = fp_port_label( p );
  gtk_button_set_label( GTK_BUTTON(v->port_button), label );
  g_free( label );
}

/* Refresh view @v's output after its port selection changed.  The primary
 * window rescans the impedance normalization and redraws every view; a popup
 * redraws only its own window. */
  static void
fp_port_refresh( void *context )
{
  freqplots_view_t *v = context;

  if( v->filter == FP_PANEL_ALL )
  {
    /* Impedance normalization tracks the authoritative port. */
    if( calc_data.iped == 1 )
      Rescan_Zpnorm();

    freq_step_refresh_ui( TRUE );
  }
  else
    canvas_queue_redraw( v->canvas, TRUE );
}

/* Carry a committed port selection to view @v's output and to its collapsed
 * button, which names the port in effect rather than the one last hovered. */
  static void
fp_port_commit( void *context )
{
  freqplots_view_t *v = context;

  fp_port_refresh( v );
  fp_port_button_label( v, fp_view_port(v) );
}

/* Resolve whether view @v's port pull-down accepts input.  A multiport model
 * is required; a panel that follows the port only through its net-gain trace
 * additionally requires its gate predicate to hold. */
  static gboolean
fp_port_combo_sensitive( freqplots_view_t *v )
{
  gboolean (*gate)(void) =
    (v->filter == FP_PANEL_ALL) ? NULL : fp_panel_desc[v->filter].port_gate;

  if( Num_Feedpoint_Ports() <= 1 )
    return FALSE;

  return (gate == NULL) || gate();
}

/* Descriptive help shown on an enabled port pull-down. */
static const char *fp_port_combo_help = N_(
"Excitation-port selector: models with more than one EX excitation list every port here.\n"
"\n"
"Entry P<n>: T<tag>/S<seg>\n"
"    n = port number, tag = NEC tag, seg = segment.\n"
"\n"
"Hover an entry to preview that port, click to\n"
"select it, or click away to keep the current one.\n"
"\n"
"Charts that follow the selected port:\n"
"    • Z real / imag\n"
"    • Z magnitude / phase\n"
"    • Smith\n"
"    • VSWR / S11\n"
"    • Net-gain traces (Gain and Viewer gain)\n"
"\n"
"Whole-antenna charts, unaffected by the port:\n"
"    • raw Max gain, Gain direction, F/B\n"
"    • Antenna temperature, G/T");

/* Apply view @v's port pull-down gate: set the button sensitivity and a
 * tooltip that, when the control is disabled, states why it is unavailable so
 * the reason is always discoverable. */
  static void
fp_port_combo_gate( freqplots_view_t *v )
{
  gboolean sensitive = fp_port_combo_sensitive( v );
  const char *tip;

  gtk_widget_set_sensitive( v->port_button, sensitive );

  if( sensitive )
    tip = _(fp_port_combo_help);
  else if( Num_Feedpoint_Ports() <= 1 )
    tip = _("Only one feedpoint port is defined. Define additional EX "
        "excitation cards in the model to select among multiple ports here.");
  else
    tip = _("Enable the Net Gain plot setting to select a port; "
        "without it this graph does not follow the port.");

  gtk_widget_set_tooltip_text( v->port_button, tip );
}

/* Build view @v's excitation-port menu on @button from the current model's
 * feedpoint ports and store the button on the view.  Hovering an entry
 * previews its port, clicking commits it, and dismissing the menu without a
 * click reverts to the port in effect when the menu opened. */
  static void
fp_build_port_combo( freqplots_view_t *v, GtkMenuButton *button )
{
  int n_ports = Num_Feedpoint_Ports();
  GtkWidget *menu = gtk_menu_new();

  /* Filled before the first row binds and living as long as the view, so no
   * row dispatches through capabilities that outlive it */
  v->port_scope.dest.storage = fp_port_storage( v );
  v->port_scope.dest.size    = sizeof(int);
  v->port_scope.dest.refresh = fp_port_refresh;
  v->port_scope.dest.context = v;
  v->port_scope.commit       = fp_port_commit;
  v->port_scope.cls          = REFRESH_HOVER_SAFE;

  for( int p = 0; p < n_ports; p++ )
  {
    char *label = fp_port_label( p );
    GtkWidget *item = gtk_menu_item_new_with_label( label );
    g_free( label );
    gtk_widget_show( item );
    gtk_menu_shell_append( GTK_MENU_SHELL(menu), item );

    /* Appended first, so the row reaches the shell that ends its hover */
    config_widget_bind_scoped( item, &v->port_scope, &p );
  }

  /* GtkMenuButton sinks the floating menu and releases any prior popup. */
  gtk_menu_button_set_popup( button, menu );

  v->port_button = GTK_WIDGET( button );
  if( n_ports > 0 )
    fp_port_button_label( v, fp_view_port(v) );
  fp_port_combo_gate( v );
}

/* freqplots_populate_port_combo()
 *
 * Binds the primary window's glade port button to the main view and seeds it
 * to the authoritative selected port.  A no-op when the freqplots window is
 * closed.  The button is insensitive for a single-port model.
 */
  void
freqplots_populate_port_combo( void )
{
  if( !freqplots_window_builder )
    return;

  GtkMenuButton *button = GTK_MENU_BUTTON( Builder_Get_Object(
        freqplots_window_builder, "freqplots_port_combo" ) );

  fp_build_port_combo( freqplots_main_view(), button );

} /* freqplots_populate_port_combo() */

/* freqplots_port_combo_new()
 *
 * Build a popup view's excitation-port pull-down, or return NULL when the
 * graph never follows the port or the model has a single port.  A port-aware
 * panel gated only through net gain returns a grayed button rather than none,
 * so the control appears the moment net gain turns on.
 */
  GtkWidget *
freqplots_port_combo_new( freqplots_view_t *v )
{
  if( !fp_panel_desc[v->filter].port_aware || Num_Feedpoint_Ports() <= 1 )
    return NULL;

  GtkWidget *button = gtk_menu_button_new();
  fp_build_port_combo( v, GTK_MENU_BUTTON(button) );
  return button;

} /* freqplots_port_combo_new() */

/* Re-gate every open view's port pull-down after a global setting governing
 * port dependence changes, so a net-gain toggle enables or grays the gain and
 * viewer popup selectors. */
  void
freqplots_refresh_port_combos( void )
{
  int p;

  if( fpv_main.port_button != NULL )
    fp_port_combo_gate( &fpv_main );

  for( p = 0; p < FP_PANEL_COUNT; p++ )
    if( fpv_popups[p] != NULL && fpv_popups[p]->port_button != NULL )
      fp_port_combo_gate( fpv_popups[p] );

} /* freqplots_refresh_port_combos() */

/*-----------------------------------------------------------------------*/

/* freqplots_gate_feedpoint_widgets()
 *
 * Grays the net-gain menu item and every feedpoint-dependent plot-select
 * button when the excitation defines no feedpoint, tooltipping the reason;
 * selection state persists for the next model with a feedpoint.
 */
  void
freqplots_gate_feedpoint_widgets( void )
{
  int p;

  if( freqplots_window_builder == NULL )
    return;

  const char *reason = fpat_has_feedpoint() ? NULL :
    _("Not available: excitation defines no feedpoint");

  /* Only the Net Gain item of the second-trace radio group needs a feedpoint */
  GtkWidget *net_gain_item =
    Builder_Get_Object( freqplots_window_builder, "freqplots_net_gain" );
  gtk_widget_set_sensitive( net_gain_item, fpat_has_feedpoint() );
  gtk_widget_set_tooltip_text( net_gain_item, reason );

  for( p = 0; p < FP_PANEL_COUNT; p++ )
  {
    if( !fp_panel_desc[p].needs_feedpoint )
      continue;

    config_widget_set_sensitive( fp_panel_desc[p].select_field,
        fp_panel_available( p ) );
    config_widget_set_tooltip( fp_panel_desc[p].select_field, reason );
  }

} /* freqplots_gate_feedpoint_widgets() */

/*-----------------------------------------------------------------------*/

/* freqplots_reload_port_combos()
 *
 * Rebuilds every open popup view's port pull-down after a model reload so each
 * selector lists the reloaded model's ports and resets to the first port,
 * keeping a popup from retaining a port index past the new model's port span.
 * A popup with no selector under the prior model gains one only when reopened.
 */
  void
freqplots_reload_port_combos( void )
{
  int p;

  for( p = 0; p < FP_PANEL_COUNT; p++ )
  {
    freqplots_view_t *v = fpv_popups[p];
    if( v == NULL || v->port_button == NULL )
      continue;

    v->ex_port = 0;
    fp_build_port_combo( v, GTK_MENU_BUTTON(v->port_button) );
  }

} /* freqplots_reload_port_combos() */

/*-----------------------------------------------------------------------*/

/* True when @val encodes an unavailable result: NAN, or below @invalid_min. */
  gboolean
fp_value_unavailable(double val, double invalid_min)
{
  return isnan(val) || (val < invalid_min);
}

/* True when any of @count samples in @trace encodes an unavailable result. */
  gboolean
fp_trace_unavailable(const double *trace, int count, double invalid_min)
{
  gboolean unavailable = FALSE;
  int idx;

  for( idx = 0; (idx < count) && !unavailable; idx++ )
    unavailable = fp_value_unavailable( trace[idx], invalid_min );

  return unavailable;
}

/* Format readout column @f from measurement @m into @out.  An unavailable
 * value renders as an em dash with the unit so sentinel results read as
 * unavailable. */
  static void
fp_readout_format(const fp_readout_field_t *f, measurement_t *m,
    char *out, int outlen)
{
  double val = m->a[f->meas_idx];

  if( fp_value_unavailable(val, f->invalid_min) )
  {
    snprintf( out, outlen, READOUT_PLACEHOLDER "%s", f->unit );
    return;
  }

  char num[32];
  snprintf( num, sizeof(num), f->fmt, val );
  snprintf( out, outlen, "%s%s", num, f->unit );
}

/* freqplots_readout_bar_new()
 *
 * Build a popup's selected-frequency readout bar: one cell per displayed
 * column, each a bold name label from meas_display_names paired with a value
 * label refreshed by freqplots_update_readout.  Stores cell and value widgets
 * in the view so the per-draw update can set text and toggle visibility.
 */
  GtkWidget *
freqplots_readout_bar_new(freqplots_view_t *v)
{
  GtkWidget *bar = gtk_box_new( GTK_ORIENTATION_HORIZONTAL, 12 );
  int i, n;

  gtk_container_set_border_width( GTK_CONTAINER(bar), 4 );

  n = fp_readout_field_count( v->filter );
  mem_array_alloc( &v->readout_field, n );
  mem_array_alloc( &v->readout_value, n );

  for( i = 0; i < n; i++ )
  {
    const fp_readout_field_t *f = fp_readout_field_at( v->filter, i );
    GtkWidget *cell = gtk_box_new( GTK_ORIENTATION_HORIZONTAL, 4 );
    GtkWidget *name = gtk_label_new( NULL );
    GtkWidget *val  = gtk_label_new( READOUT_PLACEHOLDER );
    char markup[96];

    snprintf( markup, sizeof(markup), "<b>%s:</b>",
        _(meas_display_names[f->meas_idx]) );
    gtk_label_set_markup( GTK_LABEL(name), markup );

    gtk_box_pack_start( GTK_BOX(cell), name, FALSE, FALSE, 0 );
    gtk_box_pack_start( GTK_BOX(cell), val,  FALSE, FALSE, 0 );
    gtk_box_pack_start( GTK_BOX(bar),  cell, FALSE, FALSE, 0 );

    v->readout_field[i] = cell;
    v->readout_value[i] = val;
  }

  return bar;
}

/* freqplots_update_readout()
 *
 * Refresh a popup's readout bar from the selected-frequency measurement.
 * Each column is shown only when its gating setting is active, so toggling a
 * graph option (net gain, S11, antenna-temperature view) adds or drops the
 * matching value in step with the graph.  The selected step is calc_data.
 * freq_step, identical to the value the green frequency line marks.
 */
  static void
freqplots_update_readout(freqplots_view_t *v)
{
  measurement_t meas;
  int fstep, i;
  int n = mem_array_count( v->readout_value );

  if( n <= 0 )
    return;

  fstep = fp_selected_fstep();

  if( fstep < 0 )
    return;

  meas_calc( &meas, fstep, fp_view_port(v) );

  for( i = 0; i < n; i++ )
  {
    const fp_readout_field_t *f = fp_readout_field_at( v->filter, i );
    gboolean active = fp_field_cond_active( f->cond );
    char txt[48];

    gtk_widget_set_visible( v->readout_field[i], active );

    if( !active )
      continue;

    fp_readout_format( f, &meas, txt, sizeof(txt) );
    gtk_label_set_text( GTK_LABEL(v->readout_value[i]), txt );
  }
}

/*-----------------------------------------------------------------------*/

/* Emit one dual-axis XY panel through the shared plot renderer, advancing
 * the panel position.  Centralizes the Plot_Graph invocation common to every
 * XY plot type so individual renderers carry only their data preparation.
 * The orchestrator guarantees num_fsteps > 0 before any renderer runs. */
  void
fp_plot_panel(fp_plot_ctx_t *ctx, double *left, double *right, char *titles[3],
    fp_panel_t panel)
{
  if( !fp_panel_active(ctx->view, panel) )
    return;

  Plot_Graph(ctx->view, ctx->fp, left, right, ctx->fplot, ctx->num_fsteps,
      ctx->card_nfsteps, titles, ctx->posn++, panel);
}

/* Emit the Smith-chart panel through the shared renderer under the same view
 * filter gate as fp_plot_panel; posn advances only on emission. */
  void
fp_plot_smith_panel(fp_plot_ctx_t *ctx, double *fa, double *fb, double *fc,
    int nc, fp_panel_t panel)
{
  if( !fp_panel_active(ctx->view, panel) )
    return;

  Plot_Graph_Smith(ctx->view, ctx->fp, fa, fb, fc, nc,
      ctx->card_nfsteps, ctx->posn++);
}

/*-----------------------------------------------------------------------*/

/* Walk the dispatch table in panel order, running each enabled plot type's
 * accumulating renderer.  Returns FALSE when a renderer aborts the frame. */
  static gboolean
fp_run_dispatch(fp_plot_ctx_t *ctx)
{
  size_t i;

  /* The primary all-panels view skips groups whose enabled() predicate is
   * false for efficiency.  A popup runs every group and lets the per-panel
   * filter emit only its one graph, so a graph unselected in the main window
   * still draws in its popup. */
  gboolean gate_by_enabled = (ctx->view->filter == FP_PANEL_ALL);

  for( i = 0; i < G_N_ELEMENTS(fp_plot_dispatch); i++ )
  {
    if( gate_by_enabled && !fp_plot_dispatch[i].enabled() )
      continue;

    if( !fp_plot_dispatch[i].render(ctx) )
      return FALSE;
  }

  return TRUE;
}

/*-----------------------------------------------------------------------*/

/* freqloop_card_of_fmhz()
 *
 * Resolve the FR card that owns a frequency: the card whose data range contains
 * it, or failing that the card whose display extent contains it.  Single
 * authority for that judgment; green_line_eval marks the green line
 * GREEN_LINE_EXTRA exactly when this returns a card.  The display-extent
 * fallback reads the main view, the single authority for panel extents, so
 * every view resolves a frequency to the same card regardless of whether its
 * own panels have painted.
 * Returns -1 when no card covers the frequency.
 */
int
freqloop_card_of_fmhz( double fmhz )
{
  fr_plot_t *fr_plots = freqplots_main_view()->fr_plots;
  int fr;

  for( fr = 0; fr < calc_data.FR_cards; fr++ )
  {
    freq_loop_data_t *fld = &calc_data.freq_loop_data[fr];
    if( FREQ_GE(fmhz, fld->min_freq) && FREQ_LE(fmhz, fld->max_freq) )
      return fr;
  }

  if( fr_plots == NULL )
    return -1;

  for( fr = 0; fr < calc_data.FR_cards; fr++ )
  {
    fr_plot_t *p = &fr_plots[fr];
    if( FR_PLOT_T_IS_VALID(p) &&
        FREQ_GE(fmhz, p->min_fscale) && FREQ_LE(fmhz, p->max_fscale) )
      return fr;
  }

  return -1;
}

/* Frequency-plot scratch arrays built per redraw in _Plot_Frequency_Data():
 * the compact valid-step index, plotted values, per-card step counts, and
 * computed measurement rows. Capacity includes the green-line extra slot. */
static int           *valid_steps_map = NULL;
static double        *fplot           = NULL;
static int           *card_nfsteps    = NULL;
static measurement_t *meas_rows       = NULL;

/**
 * freqplots_cleanup() - Release frequency-plot caches at program exit
 */
  void
freqplots_cleanup( void )
{
  mem_array_free( &valid_steps_map );
  mem_array_free( &fplot );
  mem_array_free( &card_nfsteps );
  mem_array_free( &meas_rows );

  fp_gain_free();
  fp_viewer_free();
  fp_vswr_free();
  fp_impedance_free();
  fp_ant_temp_free();
  fp_agt_free();
  fp_cond_free();

} /* freqplots_cleanup() */

/* Plot_Frequency_Data()
 *
 * Plots a graph of frequency-dependent parameters
 * (gain, vswr, imoedance etc) against frequency
 */
  void
_Plot_Frequency_Data( freqplots_view_t *v, cairo_t *cr )
{
  /* Abort plotting while this view presents no surface
   * or while the excitation is undefined */
  if( !canvas_bound(v->canvas) ||
      isFlagClear(ENABLE_EXCITN) )
    return;

  int idx, num_fsteps; /* Loop index and valid freq-step count */

  /* Per-frame render handle for the depth-buffered segment pipeline */
  fp_render_t fp;

  /* Shared per-frame data handed to the dispatched plot renderers */
  fp_plot_ctx_t ctx;

  /* Primary shows every panel; a popup pins ngraph to its single graph. */
  v->ngraph = (v->filter == FP_PANEL_ALL) ? calc_data.ngraph : 1;

  fr_plots_init(v);

  if (v->fr_plots == NULL)
	  return; // nothing to do here...

  /* Clear drawingarea to the active theme's background surface; foreground
   * roles are contrast-solved against this same surface. */
  const theme_t *th = theme_active();
  cairo_set_source_rgb( cr, (double)th->colors[THEME_ROLE_BACKGROUND].r,
      (double)th->colors[THEME_ROLE_BACKGROUND].g,
      (double)th->colors[THEME_ROLE_BACKGROUND].b );
  cairo_rectangle(
      cr, 0.0, 0.0,
      (double)v->width,
      (double)v->height );
  cairo_fill( cr );

  /* Begin a new depth-buffered frame; plot types deposit segments and
   * deferred text, flushed together after all panels are drawn. */
  /* Bind this view's own base font; created once, freed at view teardown. */
  if( v->text_layout == NULL )
    v->text_layout = canvas_pango_layout(v->canvas, NULL);
  if( !fp_render_reset(&fp,
      canvas_surface_of(v->canvas, &cairo_engine), cr, v->text_layout) )
  {
    BUG("freqplots canvas %d has incomplete frame resources\n", (int)v->canvas);
    return;
  }

  /* Build compact index list; out-of-order arrivals appear immediately.
   * Capacity holds every sweep step plus the green-line extra slot. */
  mem_array_realloc(&valid_steps_map, (calc_data.steps_total + 1));
  mem_array_realloc(&fplot, (calc_data.steps_total + 1));
  mem_array_realloc(&card_nfsteps, calc_data.FR_cards);

  /* The extra slot at steps_total holds a computed green-line measurement when
   * save.fstep marks it valid; render it inside its home card at the sorted
   * frequency position so the trace stays monotonic in frequency. */
  int extra_idx  = calc_data.steps_total;
  int extra_card = save.fstep[extra_idx]
      ? freqloop_card_of_fmhz( save.freq[extra_idx] ) : -1;

  /* Walk each FR card's contiguous step block in turn, recording the actual
   * valid-point count per card so the renderer partitions the flat arrays by
   * real counts rather than the static sweep stride. */
  num_fsteps = 0;
  int card_start = 0;
  for( int fr = 0; fr < calc_data.FR_cards; fr++ )
  {
    int block_start = num_fsteps;
    int card_steps  = calc_data.freq_loop_data[fr].freq_steps;

    for( idx = card_start;
         idx < card_start + card_steps && idx < calc_data.steps_total; idx++ )
    {
      if( !save.fstep[idx] )
        continue;
      valid_steps_map[num_fsteps] = idx;
      fplot[num_fsteps]           = save.freq[idx];
      num_fsteps++;
    }

    if( fr == extra_card )
    {
      int pos = block_start;
      while( pos < num_fsteps && fplot[pos] < save.freq[extra_idx] )
        pos++;
      memmove( &valid_steps_map[pos+1], &valid_steps_map[pos],
          (size_t)(num_fsteps - pos) * sizeof(int) );
      memmove( &fplot[pos+1], &fplot[pos],
          (size_t)(num_fsteps - pos) * sizeof(double) );
      valid_steps_map[pos] = extra_idx;
      fplot[pos]           = save.freq[extra_idx];
      num_fsteps++;
    }

    card_nfsteps[fr] = num_fsteps - block_start;
    card_start      += card_steps;
  }

  /* Abort if plotting is not possible FIXME */
  if( (num_fsteps <= 0) || !freq_sweep_has_results() ||
      !fp_view_any_selected(v) )
  {
    return;
  }

  // Apply the gesture parked before this view carried geometry; the idle slot
  // is recognised inside the replay entry.
  freqplots_pointer_replay(v);

  /* Compute every per-frequency measurement once per frame; meas_calc is
   * costly (antenna-temperature spherical integration) and was previously
   * repeated by each plot type.  All plot types now read these rows. */
  mem_array_realloc(&meas_rows, num_fsteps);
  for( idx = 0; idx < num_fsteps; idx++ )
    meas_calc( &meas_rows[idx], valid_steps_map[idx], fp_view_port(v) );

  /* Resolve every enabled plot panel through the dispatch table; each
   * renderer deposits segments and defers its text.  posn advances across
   * renderers so panels lay out top to bottom. */
  ctx.view            = v;
  ctx.fp              = &fp;
  ctx.valid_steps_map = valid_steps_map;
  ctx.fplot           = fplot;
  ctx.card_nfsteps    = card_nfsteps;
  ctx.meas_rows       = meas_rows;
  ctx.num_fsteps      = num_fsteps;
  ctx.posn            = 0;

  /* Reset the click-resolution registry before producers deposit their
   * rendered loci for this frame. */
  fp_locus_frame_begin( v );

  if( !fp_run_dispatch( &ctx ) )
    return;

  /* Flush all deposited segments depth-sorted, then paint deferred text */
  fp_render_flush( &fp );

  /* Refresh the selected-frequency readouts: the primary window's builder
   * entry grid, or a popup's per-graph label bar. */
  if( v->filter == FP_PANEL_ALL )
    Display_Frequency_Data();
  else
    freqplots_update_readout( v );


} /* Plot_Frequency_Data() */

void Plot_Frequency_Data( freqplots_view_t *view, cairo_t *cr )
{
	if (isFlagSet(ERROR_CONDX))
		return;
	g_rec_mutex_lock(&freq_data_lock);
	_Plot_Frequency_Data( view, cr );
	g_rec_mutex_unlock(&freq_data_lock);
}

/*-----------------------------------------------------------------------*/

/**
 * freqplots_marker_show() - present the selected-frequency marker
 *
 * Every recorded frequency selection calls this, so the marker returns after
 * the clear gesture drops it.  Writes no frequency and requests no frame; the
 * selection showing the marker carries its own.
 */
  void
freqplots_marker_show(void)
{
  marker_visible = TRUE;
}

/*-----------------------------------------------------------------------*/

/**
 * freqplots_marker_hide() - drop the selected-frequency marker
 *
 * Serves the clear gesture, which leaves the selected frequency, the active
 * step, and every readout derived from them in place.
 */
  void
freqplots_marker_hide(void)
{
  marker_visible = FALSE;
}

/*-----------------------------------------------------------------------*/

/**
 * freqplots_marker_is_visible() - report whether the plots draw the marker
 *
 * Each plot family pairs this with its own frequency and range conditions.
 */
  gboolean
freqplots_marker_is_visible(void)
{
  return marker_visible;
}

/*-----------------------------------------------------------------------*/

freqplots_view_t *freqplots_main_view(void)
{
	return &fpv_main;
}

/* True when a detached popup for graph type @panel is currently open.  Lets
 * rotation observers refresh a popped-out graph even when the main window's
 * corresponding PLOT_* flag is clear. */
gboolean freqplots_popup_open(fp_panel_t panel)
{
	if (panel < 0 || panel >= FP_PANEL_COUNT)
		return FALSE;

	return fpv_popups[panel] != NULL;
}

/* True when @panel is on screen in either view: selected by its main-window
 * toggle or pinned in a detached popup.  Reads the toggle through the panel
 * descriptor table so observers never re-list the per-panel rc_config
 * fields. */
static gboolean freqplots_panel_showing(fp_panel_t panel)
{
	return (*fp_panel_desc[panel].select_field != 0) || freqplots_popup_open(panel);
}

/* Repaint every frequency-plot view when at least one panel of @panels is on
 * screen, so an observer names only the panels whose traces its change moves.
 * @panels ends at FP_PANEL_COUNT.  Stays quiet while intermediate redraws
 * are suppressed and while no named panel shows. */
void freqplots_redraw_if_showing(const fp_panel_t *panels)
{
	gboolean showing = FALSE;
	int i;

	if (intermediate_redraws_suppressed())
		return;

	for (i = 0; !showing && panels[i] != FP_PANEL_COUNT; i++)
		showing = freqplots_panel_showing(panels[i]);

	if (showing)
		freqplots_redraw_all(TRUE);
}

/* Queue a redraw for the primary window and every open popup so one data or
 * parameter mutation refreshes all frequency-plot views.  Every view names its
 * own canvas, so each request takes the same suppression gate and main-thread
 * marshal from the redraw scheduler. */
void freqplots_redraw_all(gboolean force)
{
	int p;

	canvas_queue_redraw(CANVAS_FREQPLOTS, force);

	for (p = 0; p < FP_PANEL_COUNT; p++)
		if (fpv_popups[p] != NULL)
			canvas_queue_redraw(fpv_popups[p]->canvas, force);
}

/* Open the popup for graph type @panel, or raise it if already open.  A new
 * popup gets a heap view filtered to the one graph with ngraph fixed at 1. */
void freqplots_open_panel(fp_panel_t panel)
{
	freqplots_view_t *v = NULL;

	if (panel < 0 || panel >= FP_PANEL_COUNT)
		return;

	if (fpv_popups[panel] != NULL)
	{
		gtk_window_present(GTK_WINDOW(fpv_popups[panel]->window));
		return;
	}

	mem_new(&v);

	v->filter = panel;
	v->ngraph = 1;
	v->ex_port = calc_data.ex_port;

	create_freqplots_popup_window(v, _(fp_panel_names[panel]));
	fpv_popups[panel] = v;
	gtk_widget_show_all(v->window);
}

/* Close the popup for graph type @panel: drop it from the registry and free
 * its view and plot table.  The window is destroyed by the caller's destroy
 * path, so this only releases heap state. */
void freqplots_close_panel(fp_panel_t panel)
{
	freqplots_view_t *v;

	if (panel < 0 || panel >= FP_PANEL_COUNT)
		return;

	v = fpv_popups[panel];
	if (v == NULL)
		return;

	fpv_popups[panel] = NULL;

	/* A hover staging into this view's port must not outlive the field it
	 * restores into. */
	config_preview_discard(fp_port_storage(v));

	/* The window took its drawing area down with it, so the surface
	 * registration goes before the view holding the handle. */
	canvas_clear(v->canvas);

	mem_array_free(&v->fr_plots);
	mem_array_free(&v->readout_field);
	mem_array_free(&v->readout_value);
	fp_locus_free(v);
	if (v->text_layout != NULL)
		g_object_unref(v->text_layout);
	mem_free(&v);
}

/* Destroy every open popup window; each window's destroy handler frees its
 * view through freqplots_close_panel.  A popup holds its own view and canvas
 * and so outlives the primary window; the application exit path and the failed
 * model reload each call this. */
void freqplots_destroy_all_popups(void)
{
	int p;

	for (p = 0; p < FP_PANEL_COUNT; p++)
		if (fpv_popups[p] != NULL)
			gtk_widget_destroy(fpv_popups[p]->window);
}

/*-----------------------------------------------------------------------*/
