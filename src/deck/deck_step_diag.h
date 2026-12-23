/*
 * deck_step_diag.h - errors and warnings one frequency step's computation raises
 */

#ifndef __DECK_STEP_DIAG_H
#define __DECK_STEP_DIAG_H

#include "deck_problem.h"

// Diagnostics one step's record holds, slot 0 reserved for its first error
#define STEP_DIAG_SLOTS 16

// Most values one message's text shows
#define STEP_DIAG_VALUES 5

/* Messages a frequency step raises, each naming its step_messages[] row, and
 * the values each one's text shows in order:
 * STEP_MSG_JOINT_ONE_WAY - tag, segment position within the tag
 * STEP_MSG_MATRIX_SINGULAR - none
 * STEP_MSG_SOMMERFELD_DIVERGED - dielectric constant, conductivity in S/m
 * STEP_MSG_LOAD_UNMATCHED - tag, first segment, last segment, segments the
 *   structure holds
 * STEP_MSG_INTERNAL - none
 * STEP_MSG_UNLISTED - diagnostics the step's record had no slot for, which
 *   the record's reader raises and no computation does
 * STEP_MSG_BEAM_OFF_AXIS - theta of the peak gain and its largest expected
 *   offset from 90, both in degrees, which the antenna temperature check
 *   raises from a computed pattern and no computation does
 * STEP_MSG_GAIN_EXCESS - average gain, largest average gain a lossless antenna
 *   reaches over the pattern's directions
 * STEP_MSG_INTEGRAL_UNCONVERGED - tag of the source segment, its position
 *   within the tag
 * STEP_MSG_PIVOT_SEGMENT - pivot magnitude, smallest magnitude expected, tag,
 *   segment position within the tag
 * STEP_MSG_PIVOT_PATCH - pivot magnitude, smallest magnitude expected, x, y
 *   and z of the patch's center in meters */
typedef enum
{
  STEP_MSG_JOINT_ONE_WAY,
  STEP_MSG_MATRIX_SINGULAR,
  STEP_MSG_SOMMERFELD_DIVERGED,
  STEP_MSG_LOAD_UNMATCHED,
  STEP_MSG_INTERNAL,
  STEP_MSG_UNLISTED,
  STEP_MSG_BEAM_OFF_AXIS,
  STEP_MSG_GAIN_EXCESS,
  STEP_MSG_INTEGRAL_UNCONVERGED,
  STEP_MSG_PIVOT_SEGMENT,
  STEP_MSG_PIVOT_PATCH,
  STEP_MSG_COUNT
} step_msg_t;

/* One diagnostic of a frequency step; it holds numbers alone, since it crosses
 * the child pipe and lists after a later load can have replaced the structure
 * its location indexes */
typedef struct
{
  step_msg_t   msg;
  deck_locus_t locus;
  double       values[STEP_DIAG_VALUES];

  /* Times the step raised the message at the location; 0 for an empty slot */
  int count;
} step_diag_t;

/* Every diagnostic one frequency step raised */
typedef struct
{
  /* Slot 0 holds the step's first error, which voids its result; the others
   * fill in the order raised */
  step_diag_t items[STEP_DIAG_SLOTS];

  /* Diagnostics raised once no slot was free */
  int unlisted;
} freq_step_diags_t;

void step_diags_add( freq_step_diags_t *diags, const step_diag_t *diag );
gboolean step_diags_failed( const freq_step_diags_t *diags );
gboolean step_diags_empty( const freq_step_diags_t *diags );
void step_diag_report( deck_problems_t *list, const step_diag_t *diag, int fstep,
    double freq_mhz );
void step_diags_report( deck_problems_t *list, const freq_step_diags_t *diags,
    int fstep, double freq_mhz );
void step_ranges_print( deck_problems_t *list );
void step_diags_log( const freq_step_diags_t *diags, double freq_mhz );

#endif
