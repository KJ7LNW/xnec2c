/*
 * deck_mnemonic.c - resolve command and geometry card mnemonics
 */

#include <string.h>
#include "deck_mnemonic.h"

/* Command card mnemonics indexed by enum CMND_MNM; the designated
 * initializer binds each mnemonic to its enumerator so the table and the
 * enum cannot drift apart. The NULL entry at NUM_CMNDS terminates the
 * list for sentinel-bounded iteration. */
static const char *const cmnd_mnemonics[] =
{
  [CM] = "CM", [CP] = "CP", [EK] = "EK", [EN] = "EN", [EX] = "EX",
  [FR] = "FR", [GD] = "GD", [GN] = "GN", [KH] = "KH", [LD] = "LD",
  [NE] = "NE", [NH] = "NH", [NT] = "NT", [PQ] = "PQ", [PT] = "PT",
  [RP] = "RP", [SY] = "SY", [TL] = "TL", [XQ] = "XQ", [Z0] = "Z0",
  [PL] = "PL",
  [NUM_CMNDS] = NULL,
};

/* Legacy input-only mnemonic aliases mapped to their canonical
 * enumerator; the NULL alias entry terminates the list. Consulted only
 * after the canonical table misses, so a canonical spelling never routes
 * through an alias. */
static const struct { const char *alias; enum CMND_MNM canon; }
cmnd_aliases[] =
{
  { "ZO", Z0 },   /* legacy letter-O spelling of Z-naught */
  { NULL, 0 },
};

/* Geometry card mnemonics indexed by enum GEOM_MNM; the NULL entry at
 * NUM_GEOMN terminates the list. */
const char *const geom_mnemonics[] =
{
  [GW] = "GW", [GX] = "GX", [GR] = "GR", [GS] = "GS", [GE] = "GE",
  [GM] = "GM", [SP] = "SP", [SM] = "SM", [GA] = "GA", [SC] = "SC",
  [GH] = "GH", [GF] = "GF", [CT] = "CT", [SY_GEOM] = "SY", [GC] = "GC",
  [NUM_GEOMN] = NULL,
};

/* mnemonic_in_list()
 *
 * Reports whether a two-character card mnemonic appears in a
 * NULL-terminated mnemonic table, comparing only the two mnemonic
 * characters.
 */
  static gboolean
mnemonic_in_list( const char *mn, const char *const *list )
{
  int i;

  for( i = 0; list[i] != NULL; i++ )
    if( strncmp( mn, list[i], 2 ) == 0 )
      return( TRUE );

  return( FALSE );
}

/* is_geometry_mnemonic()
 *
 * Reports whether a mnemonic names a geometry card, letting the command
 * reader tell a misplaced geometry card apart from a mnemonic that
 * belongs to no section.
 */
  gboolean
is_geometry_mnemonic( const char *mn )
{
  return mnemonic_in_list( mn, geom_mnemonics );
}

/* cmnd_mnemonic_num()
 *
 * Resolves a two-character card mnemonic to its enumerator, scanning the
 * canonical table first and the legacy alias table second, so both the
 * canonical and legacy spellings parse while only the canonical token is
 * emitted. Returns NUM_CMNDS when the mnemonic names no command card.
 */
  enum CMND_MNM
cmnd_mnemonic_num( const char *mn )
{
  int i;

  for( i = 0; cmnd_mnemonics[i] != NULL; i++ )
    if( strncmp( mn, cmnd_mnemonics[i], 2 ) == 0 )
      return( i );

  for( i = 0; cmnd_aliases[i].alias != NULL; i++ )
    if( strncmp( mn, cmnd_aliases[i].alias, 2 ) == 0 )
      return( cmnd_aliases[i].canon );

  return( NUM_CMNDS );
}

/* cmnd_mnemonic()
 *
 * Returns the canonical two-character token for a command enumerator, or
 * NULL when the enumerator names no command card.
 */
  const char *
cmnd_mnemonic( enum CMND_MNM num )
{
  if( num < 0 || num >= NUM_CMNDS )
    return( NULL );

  return( cmnd_mnemonics[num] );
}

/* is_command_mnemonic()
 *
 * Reports whether a mnemonic names a command card, letting the geometry
 * reader tell a misplaced command card apart from a mnemonic that
 * belongs to no section. Recognises legacy aliases through the resolver.
 */
  gboolean
is_command_mnemonic( const char *mn )
{
  return( cmnd_mnemonic_num( mn ) != NUM_CMNDS );
}
