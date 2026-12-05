/*
 * deck_mnemonic.h - card mnemonics and their lookups
 */

#ifndef __DECK_MNEMONIC_H
#define __DECK_MNEMONIC_H

#include <glib.h>

/* Command Mnemonics */
enum CMND_MNM
{
  CM = 0, // 0
  CP, // 1
  EK, // 2
  EN, // 3
  EX, // 4
  FR, // 5
  GD, // 6
  GN, // 7
  KH, // 8
  LD, // 9
  NE, // 10
  NH, // 11
  NT, // 12
  PQ, // 13
  PT, // 14
  RP, // 15
  SY, // 16
  TL, // 17
  XQ, // 18
  Z0, // 19
  PL, // 20
  NUM_CMNDS
};

/* Geometry Mnemonics */
enum GEOM_MNM
{
  GW = 0,
  GX,
  GR,
  GS,
  GE,
  GM,
  SP,
  SM,
  GA,
  SC,
  GH,
  GF,
  CT,
  SY_GEOM,
  GC,
  NUM_GEOMN
};

/* Geometry card mnemonics indexed by enum GEOM_MNM */
extern const char *const geom_mnemonics[];

/*
 * cmnd_mnemonic_num - resolve a card mnemonic to its enumerator
 *
 * Consults the canonical mnemonic table first and the legacy alias table
 * second, so both the canonical and legacy spellings resolve. Returns
 * NUM_CMNDS when the mnemonic names no command card.
 */
enum CMND_MNM cmnd_mnemonic_num( const char *mn );

/*
 * cmnd_mnemonic - canonical two-character token for a command enumerator
 *
 * Returns NULL when the enumerator names no command card.
 */
const char *cmnd_mnemonic( enum CMND_MNM num );

/*
 * is_geometry_mnemonic - report whether a mnemonic names a geometry card
 */
gboolean is_geometry_mnemonic( const char *mn );

/*
 * is_command_mnemonic - report whether a mnemonic names a command card
 */
gboolean is_command_mnemonic( const char *mn );

#endif
