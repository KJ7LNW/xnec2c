/*
 *  Test stubs for the Touchstone export unit test.
 *
 *  Supplies the runtime and pattern-geometry entry points measurements.c
 *  calls, so the test drives meas_calc() against synthetic NEC results.
 *
 *  Copyright (C) 2026 eWheeler, Inc. <https://www.linuxglobal.com/>
 */

#include <stdio.h>
#include <stdlib.h>

#include "common.h"
#include "console.h"

#include "touchstone_test_stubs.h"

double stub_viewer_gain_dbi = 0.0;
int stub_pattern_cell_calls = 0;

/* Flag word standing in for the runtime state utils.c owns. */
static unsigned long long stub_flags = 0;

int
isFlagClear(unsigned long long int flag)
{
	return (stub_flags & flag) == 0;
}

void
SetFlag(unsigned long long int flag)
{
	stub_flags |= flag;
}

/* The test process keeps the C locale, whose number format FILE_NUMERIC_LOCALE
 * names, so the thread switch utils.c makes for file writers changes nothing. */
locale_t
numeric_locale_enter(const char *name)
{
	(void)name;
	return uselocale((locale_t)0);
}

void
numeric_locale_leave(locale_t prior)
{
	(void)prior;
}

/* The single-cell test pattern samples no rear azimuth, so front-to-back
 * sampling never runs; a call here means the case setup changed. */
int
fpat_theta_cell(double theta_deg)
{
	(void)theta_deg;
	stub_pattern_cell_calls++;
	return 0;
}

int
fpat_phi_cell(double phi_deg)
{
	(void)phi_deg;
	stub_pattern_cell_calls++;
	return 0;
}

/* Grid accessors return the cells of the synthetic grid setup_globals()
 * lays out, matching the radiation.c accessors they stand in for. */
int
fpat_cell_index(int ith, int iph)
{
	return ith + iph * fpat.nth;
}

double
fpat_cell_theta(int ith)
{
	return fpat.thets + ith * fpat.dth;
}

double
fpat_cell_phi(int iph)
{
	return fpat.phis + iph * fpat.dph;
}

/* No Touchstone column reads average gain, so the test leaves it unmeasured. */
double
agt_coverage(const agt_result_t *agt)
{
	(void)agt;
	return NAN;
}

double
agt_efficiency(const agt_result_t *agt)
{
	(void)agt;
	return NAN;
}

/* Total polarization applies no correction to the stored gain, so the
 * test controls gain entirely through rad_pattern gtot. */
double
Polarized_Gain(int pol_type, int fstep, int idx)
{
	(void)pol_type;
	return rad_pattern[fstep].gtot[idx];
}

double
Viewer_Gain(view_t *v, int fstep)
{
	(void)v;
	(void)fstep;
	return stub_viewer_gain_dbi;
}

const char *
freq_sweep_state_name(void)
{
	return "test";
}

void
print_backtrace(char *msg)
{
	(void)msg;
}

void
_print_backtrace(char **strings)
{
	(void)strings;
}

char **
_get_backtrace(void)
{
	return NULL;
}

int
Stop(int err, const char *format, ...)
{
	(void)err;
	(void)format;
	return 0;
}

gboolean
isChild(void)
{
	return FALSE;
}
