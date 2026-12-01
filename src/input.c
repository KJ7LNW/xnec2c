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

/******* Translated to the C language by N. Kyriazis  20 Aug 2003 ******

  Program NEC(input,tape5=input,output,tape11,tape12,tape13,tape14,
  tape15,tape16,tape20,tape21)

  Numerical Electromagnetics Code (NEC2)  developed at Lawrence
  Livermore lab., Livermore, CA.  (contact G. Burke at 415-422-8414
  for problems with the NEC code. For problems with the vax implem-
  entation, contact J. Breakall at 415-422-8196 or E. Domning at 415
  422-5936)
  file created 4/11/80

 *********** Notice **********
 This computer code material was prepared as an account of work
 sponsored by the United States government.  Neither the United
 States nor the United States Department Of Energy, nor any of
 their employees, nor any of their contractors, subcontractors,
 or their employees, makes any warranty, express or implied, or
 assumes any legal liability or responsibility for the accuracy,
 completeness or usefulness of any information, apparatus, product
 or process disclosed, or represents that its use would not infringe
 privately-owned rights.

 ***********************************************************************/

#include "input.h"
#include "shared.h"
#include "structure_canvas.h"
#include "structure_crnt.h"
#include "rdpattern_ui.h"
#include "prerender/prerender_state.h"
#include "prerender/prerender_aggregate.h"
#include "prerender/prerender_rdpattern.h"
#include "prerender/prerender_color.h"
#include "geometry.h"
#include "sy_overrides.h"
#include "utils.h"
#include "sy_expr.h"
#include "deck/deck_problem.h"
#include "deck/deck_text.h"

// For use if you need to pr_debug based on line number in readgm()
static int readgm_line_count = 0;

/* Forward declarations for internal helper functions */
static void parse_sy_card(const char *line_content);
static gboolean validate_card_characters(const char *line_buf, int start_idx, int len, const char *card_type);
static gboolean parse_field_with_expression(const char **line_ptr, char **endptr, double *result,
    const char *context, char *expr_out);

/*------------------------------------------------------------------------*/

/* input_data_free()
 *
 * Releases the managed members of the NEC2 input-data structures: comment
 * lines, the per-frequency save buffers, segment currents, loads, sources,
 * impedance results, network parameters, and the symmetric-matrix store.
 */
  void
input_data_free( void )
{
  int i;

  for( i = 0; i < comments.num; i++ )
    mem_free( &comments.lines[i] );
  mem_array_free( &comments.lines );
  comments.num = 0;

  mem_array_free( &save.xtemp );
  mem_array_free( &save.ytemp );
  mem_array_free( &save.ztemp );
  mem_array_free( &save.sitemp );
  mem_array_free( &save.bitemp );
  mem_array_free( &save.ip );
  mem_array_free( &save.freq );
  mem_array_free( &save.fstep );

  mem_array_free( &zload.zarray );
  mem_array_free( &zload.ldsegn );
  mem_array_free( &zload.ldtype );

  mem_array_free( &vsorc.isant );
  mem_array_free( &vsorc.ivqd );
  mem_array_free( &vsorc.iqds );
  mem_array_free( &vsorc.vqd );
  mem_array_free( &vsorc.vqds );
  mem_array_free( &vsorc.vsant );

  /* Release each fstep's per-port sub-buffers and the outer impedance array. */
  Free_Impedance_Buffers();

  mem_array_free( &solver_cond );

  mem_array_free( &netcx.zped_port );
  mem_array_free( &netcx.iseg1 );
  mem_array_free( &netcx.iseg2 );
  mem_array_free( &netcx.ntyp );
  mem_array_free( &netcx.x11r );
  mem_array_free( &netcx.x11i );
  mem_array_free( &netcx.x12r );
  mem_array_free( &netcx.x12i );
  mem_array_free( &netcx.x22r );
  mem_array_free( &netcx.x22i );

  mem_array_free( &smat.ssx );

} /* input_data_free() */

/*------------------------------------------------------------------------*/

/* Read_Comments()
 *
 * Reads CM comment cards from input file
 */
  gboolean
Read_Comments( void )
{
  char ain[3], line_buf[LINE_LEN+1];
  int i;
  size_t line_len;

  /* Free old comment strings before reallocating array */
  for( i = 0; i < comments.num; i++ )
    mem_free(&comments.lines[i]);

  comments.num = 0;

  /* Look for CM or CE card */
  do
  {
    /* read a line from input file */
    if( Load_Line(line_buf, input_fp) == EOF )
    {
      Stop( ERR_OK, _("Error reading Comments\n"
            "Unexpected EOF (End of File)") );
      return( FALSE );
    }

    /* Capitalize first two characters (mnemonics) */
    if( (line_buf[0] > 0x60) && (line_buf[0] < 0x79) )
      line_buf[0] = (char)toupper( (int)line_buf[0] );
    if( (line_buf[1] > 0x60) && (line_buf[1] < 0x79) )
       line_buf[1] = (char)toupper( (int)line_buf[1] );

    /* Check that comment line is not short */
    if( strlen(line_buf) < 2 )
    {
      Stop( ERR_OK, _("Error reading Comments\n"
            "Comment mnemonic short or missing") );
      return( FALSE );
    }

    /* separate card's id mnemonic */
    Strlcpy( ain, line_buf, sizeof(ain) );

    /* Check for incorrect mnemonic */
    if( (strcmp(ain, "CM") != 0) && (strcmp(ain, "CE") != 0) )
    {
      Stop( ERR_OK, _("Read_Comments():\n"
            " Error reading input file\n"
            "Comment mnemonic incorrect") );
      return( FALSE );
    }

    /* Store CM card text (skip CE card) */
    if( strcmp(ain, "CM") == 0 )
    {
      mem_array_realloc(&comments.lines, (comments.num + 1));

      line_len = strlen(&line_buf[3]) + 1;
      mem_alloc(&comments.lines[comments.num], line_len);
      Strlcpy( comments.lines[comments.num], &line_buf[3], line_len );

      comments.num++;
    }
  }
  while( (strcmp(ain, "CE") != 0) );

  Update_Window_Titles();

  return( TRUE );
} /* Read_Comments() */

/*-----------------------------------------------------------------------*/

/* Tag_Seg_Error()
 *
 * Checks that the geometry card at states a usable tag and segment count,
 * listing each failure at that card. A zero tag leaves the wire untagged,
 * which NEC permits: a card referencing an untagged segment selects it by
 * absolute position in the whole structure.
 */
  static gboolean
Tag_Seg_Error( deck_card_t at, int tag, int segs )
{
  gboolean retv = FALSE;

  if( tag < 0 )
  {
    deck_problem_add( deck_load_problems(), at,
        DECK_ERROR, DECK_FIELD_NONE,
        _("Geometry data error\n"
          "Tag number is negative") );
    retv = TRUE;
  }

  if( segs <= 0 )
  {
    deck_problem_add( deck_load_problems(), at,
        DECK_ERROR, DECK_FIELD_NONE,
        _("Geometry data error\n"
          "Number of segments is less than 1") );
    retv = TRUE;
  }

  if( segs > 1000000 )
  {
    pr_warn("warning - number of segments is greater than 1000000\n");
    retv = FALSE;
  }

  return( retv );
}

/*-----------------------------------------------------------------------*/

/* zero_tag_notice()
 *
 * Reports a control card that selects a segment through a zero tag. A zero tag
 * selects no tag at all: the segment field is then an absolute position in the
 * assembled structure, so geometry inserted ahead of it moves the reference
 * onto a different conductor. Tagging the wire and selecting the segment
 * within that tag binds the reference to the intended conductor. The card is
 * accepted either way, since absolute positioning is legal NEC input.
 */
  static void
zero_tag_notice( const char *card, int tag, int seg )
{
  if( (tag != 0) || (seg <= 0) ) return;

  pr_warn("%s card: tag 0 selects segment %d by absolute position in the"
      " structure, not within a tagged wire; give the wire a tag number and"
      " reference the segment within that tag unless absolute positioning is"
      " intended\n", card, seg);
}

/*-----------------------------------------------------------------------*/

/* validate_card_characters()
 *
 * Validates characters in NEC2 card data fields
 * Accepts numeric values and expression syntax (for SY card support)
 * Logs the first spurious character it finds; its caller reports the card
 */
static gboolean
validate_card_characters(const char *line_buf, int start_idx, int len, const char *card_type)
{
  int idx;

  for( idx = start_idx; idx < len; idx++ )
  {
    if( ((line_buf[idx] >= '0') &&
         (line_buf[idx] <= '9')) ||
         ((line_buf[idx] >= 'a') &&
         (line_buf[idx] <= 'z')) ||
         ((line_buf[idx] >= 'A') &&
         (line_buf[idx] <= 'Z')) ||
         (line_buf[idx] == ' ')  ||
         (line_buf[idx] == '.')  ||
         (line_buf[idx] == ',')  ||
         (line_buf[idx] == '+')  ||
         (line_buf[idx] == '-')  ||
         (line_buf[idx] == '*')  ||
         (line_buf[idx] == '/')  ||
         (line_buf[idx] == '^')  ||
         (line_buf[idx] == '(')  ||
         (line_buf[idx] == ')')  ||
         (line_buf[idx] == '_')  ||
         (line_buf[idx] == '=')  ||
         (line_buf[idx] == 'E')  ||
         (line_buf[idx] == 'e')  ||
         (line_buf[idx] == '\t') ||
         (line_buf[idx] == '\n') ||
         (line_buf[idx] == '\r') ||
         (line_buf[idx] == '\0') )
      continue;
    else
    {
      pr_err("%s data card error: Spurious character '%c' at column %d\n",
          card_type, line_buf[idx], idx + 1);
      return FALSE;
    }
  }

  return TRUE;
}

/*-----------------------------------------------------------------------*/

/* strip_card_comment()
 *
 * Truncate a parsed card at the first '!', discarding the inline
 * trailing comment before length, validation and field parsing
 */
static void
strip_card_comment( char *line_buf )
{
  char *bang = strchr( line_buf, '!' );
  if( bang != NULL )
    *bang = '\0';
}

/*-----------------------------------------------------------------------*/

/**
 * sy_errors_list() - list each message an SY accumulation holds, then end it
 *
 * Lists each message recorded since the sy_errors_begin() its caller opened as
 * one error at the card the deck stream last read, so each expression problem
 * names its own card, then ends that accumulation.
 */
static void
sy_errors_list( void )
{
  gchar **messages = g_strsplit( sy_errors_text(), "\n", -1 );
  int idx;

  /* Each message ends in a newline, which leaves an empty last element */
  for( idx = 0; messages[idx] != NULL; idx++ )
  {
    if( messages[idx][0] == '\0' ) continue;
    deck_report( DECK_ERROR, DECK_FIELD_NONE, "%s", messages[idx] );
  }

  g_strfreev( messages );
  sy_errors_discard();
}

/*-----------------------------------------------------------------------*/

/* parse_field_with_expression()
 *
 * Parse a numeric field that can be a plain number or expression
 * Handles field extraction, expression detection, and evaluation
 * Lists each evaluation error at the card holding the field
 * Updates line_ptr to point past the parsed field
 */
static gboolean
parse_field_with_expression(const char **line_ptr, char **endptr, double *result,
    const char *context, char *expr_out)
{
  const char *line_buf = *line_ptr;
  char field_buf[256];
  int field_len;
  const char *field_end;

  /* Skip leading field delimiters; NEC-2 separates fields with spaces, tabs, or commas. */
  while( *line_buf == ' ' || *line_buf == '\t' || *line_buf == ',' )
    line_buf++;

  if( *line_buf == '\0' )
  {
    *endptr = (char *)line_buf;
    *line_ptr = line_buf;
    return TRUE;
  }

  field_end = line_buf;
  while( *field_end != '\0' && *field_end != ' ' && *field_end != ',' && *field_end != '\t' && *field_end != '\n' && *field_end != '\r' )
    field_end++;

  field_len = (int)(field_end - line_buf);
  if( field_len >= (int)sizeof(field_buf) )
    field_len = sizeof(field_buf) - 1;

  strncpy(field_buf, line_buf, (size_t)field_len);
  field_buf[field_len] = '\0';

  /* Preserve original expression text for shadow column storage */
  if( expr_out != NULL )
    g_strlcpy(expr_out, field_buf, EXPR_FIELD_LEN);

  if( sy_is_expression(field_buf) )
  {
    gboolean evaluated;

    /* Accumulate the evaluator's messages, so sy_errors_list() lists each at
     * the card holding this field and ends the accumulation */
    sy_errors_begin();
    evaluated = sy_evaluate(field_buf, result);
    sy_errors_list();

    if( !evaluated )
    {
      pr_err("%s: expression evaluation failed for \"%s\"\n", context, field_buf);
      return FALSE;
    }
  }
  else
  {
    *result = Strtod( field_buf, endptr );

    /* Plain numeric is not an expression; clear the shadow text */
    if( expr_out != NULL )
      expr_out[0] = '\0';
  }

  *line_ptr = field_end;
  *endptr = (char *)field_end;
  return TRUE;
}

/*-----------------------------------------------------------------------*/
void readgm_reset_count(void)
{
	readgm_line_count = 0;
}

/*-----------------------------------------------------------------------*/

/* parse_sy_card()
 *
 * Parse SY card line content and define symbols
 * Handles comma-separated definitions: name1=expr1, name2=expr2
 * Lists each failure at the SY card and ends the card at its first failure;
 * the definitions ahead of it stay defined
 */
static void
parse_sy_card(const char *line_content)
{
  char *p, *eq, *comma;
  char name[64];
  char expr[256];
  int name_len, expr_len;
  gboolean defined;

  if( line_content == NULL )
  {
    pr_err("SY card: no line content available\n");
    deck_report( DECK_ERROR, DECK_FIELD_NONE, _("SY card: no line content available") );
    return;
  }

  p = (char *)line_content;

  while( *p != '\0' )
  {
    while( isspace((int)*p) )
      p++;

    if( *p == '\0' )
      break;

    eq = strchr(p, '=');
    if( eq == NULL )
    {
      pr_err("SY card: missing '=' in definition\n");
      deck_report( DECK_ERROR, DECK_FIELD_NONE, _("SY card: missing '=' in definition") );
      return;
    }

    name_len = (int)(eq - p);
    if( name_len >= (int)sizeof(name) )
      name_len = (int)sizeof(name) - 1;

    g_strlcpy(name, p, (size_t)(name_len + 1));

    while( name_len > 0 && isspace((int)name[name_len - 1]) )
      name[--name_len] = '\0';

    p = eq + 1;
    while( isspace((int)*p) )
      p++;

    comma = strchr(p, ',');
    if( comma != NULL )
      expr_len = (int)(comma - p);
    else
      expr_len = (int)strlen(p);

    if( expr_len >= (int)sizeof(expr) )
      expr_len = (int)sizeof(expr) - 1;

    g_strlcpy(expr, p, (size_t)(expr_len + 1));

    while( expr_len > 0 && isspace((int)expr[expr_len - 1]) )
      expr[--expr_len] = '\0';

    /* Accumulate the evaluator's messages, so sy_errors_list() lists each at
     * this SY card and ends the accumulation */
    sy_errors_begin();
    defined = sy_define(name, expr);
    sy_errors_list();

    if( !defined )
    {
      pr_err("SY card: symbol definition failed for %s=%s\n", name, expr);
      return;
    }

    if( comma != NULL )
      p = comma + 1;
    else
      break;
  }
}

/*-----------------------------------------------------------------------*/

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
static const char *const geom_mnemonics[] =
{
  [GW] = "GW", [GX] = "GX", [GR] = "GR", [GS] = "GS", [GE] = "GE",
  [GM] = "GM", [SP] = "SP", [SM] = "SM", [GA] = "GA", [SC] = "SC",
  [GH] = "GH", [GF] = "GF", [CT] = "CT", [SY_GEOM] = "SY",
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
  static gboolean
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
  static gboolean
is_command_mnemonic( const char *mn )
{
  return( cmnd_mnemonic_num( mn ) != NUM_CMNDS );
}

/*-----------------------------------------------------------------------*/

/**
 * geometry_continuation_read() - read the card continuing a geometry card
 * @continuation: mnemonic of the continuing card, GC or SC
 * @i1: receives the continuation's I1 field
 * @i2: receives the continuation's I2 field
 * @x1: receives the continuation's F1 field
 * @y1: receives the continuation's F2 field
 * @z1: receives the continuation's F3 field
 * @x2: receives the continuation's F4 field
 * @y2: receives the continuation's F5 field
 * @z2: receives the continuation's F6 field
 * @rad: receives the continuation's F7 field
 *
 * A tapered GW card continues on a GC card, and an SP or SM card on an SC
 * card.  A readable card of another mnemonic returns to the deck stream, so it
 * reads as a card of its own.
 *
 * Return: DECK_READ_OK for the continuation read; DECK_READ_SKIP for no
 * continuation read, the stream holding the next card or the load's problem
 * list holding the unreadable card read in its place; DECK_READ_FAIL for an
 * unreadable card the list holds no entry for
 */
  static deck_read_t
geometry_continuation_read( const char *continuation, int *i1, int *i2,
    double *x1, double *y1, double *z1, double *x2, double *y2, double *z2,
    double *rad )
{
  char gm[3];
  deck_read_t card_read = readgm( gm, i1, i2, x1, y1, z1, x2, y2, z2, rad );
  deck_read_t outcome;

  /* Return a readable card that is no continuation for the next read */
  if( (card_read == DECK_READ_OK) && (strcmp(gm, continuation) != 0) )
    outcome = deck_card_unread() ? DECK_READ_SKIP : DECK_READ_FAIL;
  else
    outcome = card_read;

  return( outcome );
}

/*-----------------------------------------------------------------------*/

/* datagn is the main routine for input of geometry data. */
  static gboolean
datagn( void )
{
  char gm[3];

  int nwire, isct, itg, iy=0, iz;
  int ix, i, ns, gm_num; /* geometry card id as a number */
  double rad, xs1, xs2, ys1, ys2, zs1, zs2;
  double x3=0, y3=0, z3=0, x4=0, y4=0, z4=0;
  double xw1, xw2, yw1, yw2, zw1, zw2;
  double dummy;
  deck_card_t card;

  data.ipsym=0;
  nwire=0;
  data.n=0;
  data.np=0;
  data.m=0;
  data.mp=0;
  isct=0;

  readgm_reset_count();

  /* read geometry data card and branch to */
  /* section for operation requested */
  do
  {
    /* Skip a card readgm listed as unreadable; end the section at an
     * unreadable card the load's problem list holds no entry for */
    switch( readgm(gm, &itg, &ns, &xw1, &yw1, &zw1, &xw2, &yw2, &zw2, &rad) )
    {
      case DECK_READ_OK:
        break;

      case DECK_READ_SKIP:
        continue;

      case DECK_READ_FAIL:
        return( FALSE );

      case DECK_READ_COUNT:
        BUG("readgm returned DECK_READ_COUNT, which names no read outcome\n");
        return( FALSE );
    }

    /* Name this card before a case reads ahead to its GC or SC card, and mark
     * the structure's size at it, so a check names the card adding an element */
    card = deck_card_current();
    deck_card_elements_mark( data.n, data.m );

    /* identify card id mnemonic */
    for( gm_num = 0; geom_mnemonics[gm_num] != NULL; gm_num++ )
      if( strncmp( gm, geom_mnemonics[gm_num], 2) == 0 )
        break;

    if( gm_num != 9 ) isct=0;

    switch( gm_num )
    {
      case GW: /* "gw" card, generate segment data for straight wire. */
        if( rad != 0.0)
        {
          xs1=1.0;
          ys1=1.0;
        }
        else
        {
          /* Read the tapered wire's GC card ahead of the wire's own checks,
           * so a skipped wire leaves no GC to read as a card of its own */
          switch( geometry_continuation_read("GC", &ix, &iy, &xs1, &ys1, &zs1,
                &dummy, &dummy, &dummy, &dummy) )
          {
            case DECK_READ_OK:
              break;

            case DECK_READ_SKIP:
              deck_problem_add( deck_load_problems(), card,
                  DECK_ERROR, DECK_FIELD_NONE,
                  _("Geometry data error\n"
                    "No GC card for tapered wire") );
              continue;

            case DECK_READ_FAIL:
              return( FALSE );

            case DECK_READ_COUNT:
              BUG("GC read returned DECK_READ_COUNT, which names no read outcome\n");
              return( FALSE );
          }

          if( (ys1 == 0.0) || (zs1 == 0.0) )
          {
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
                _("Geometry GC data card error") );
            continue;
          }

          rad= ys1;
          ys1= pow( (zs1/ys1), (1.0/(ns-1.0)) );
        }

        if( Tag_Seg_Error(card, itg, ns) ) continue;
        nwire++;

        wire( xw1, yw1, zw1, xw2, yw2, zw2, rad, xs1, ys1, ns, itg);
        continue;

        /* reflect structure along x,y, or z */
        /* axes or rotate to form cylinder.  */
      case GX: /* "gx" card */
        if( (ns < 0) || (itg < 0) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Geometry GX data card error") );
          continue;
        }

        iy= ns/10;
        iz= ns- iy*10;
        ix= iy/10;
        iy= iy- ix*10;

        if( ix != 0)
          ix=1;
        if( iy != 0)
          iy=1;
        if( iz != 0)
          iz=1;

        if( !reflc(ix, iy, iz, itg, ns) )
          return( FALSE );
        continue;

      case GR: /* "gr" card */
        if( (ns < 0) || (itg < 0) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Geometry GR data card error") );
          continue;
        }

        ix=-1;
        iz = 0;
        if( !reflc(ix, iy, iz, itg, ns) )
          return( FALSE );
        continue;

      case GS: /* "gs" card, scale structure dimensions by factor xw1 */
        if( (itg > 0) && (ns > 0) && (ns >= itg) )
        {
          for( i = 0; i < data.n; i++ )
          {
            if( (data.segments[i].itag >= itg) && (data.segments[i].itag <= ns) )
            {
              data.segments[i].x1 = data.segments[i].x1 * xw1;
              data.segments[i].y1 = data.segments[i].y1 * xw1;
              data.segments[i].z1 = data.segments[i].z1 * xw1;
              data.segments[i].x2 = data.segments[i].x2 * xw1;
              data.segments[i].y2 = data.segments[i].y2 * xw1;
              data.segments[i].z2 = data.segments[i].z2 * xw1;
              data.segments[i].bi = data.segments[i].bi * xw1;
            }
          }
          /* FIXME corrects errors when GS follows GX but this is just a work-around */
          data.np = data.n;
          data.ipsym = 0;
        }
        else for( i = 0; i < data.n; i++ )
        {
          data.segments[i].x1 = data.segments[i].x1 * xw1;
          data.segments[i].y1 = data.segments[i].y1 * xw1;
          data.segments[i].z1 = data.segments[i].z1 * xw1;
          data.segments[i].x2 = data.segments[i].x2 * xw1;
          data.segments[i].y2 = data.segments[i].y2 * xw1;
          data.segments[i].z2 = data.segments[i].z2 * xw1;
          data.segments[i].bi = data.segments[i].bi * xw1;
        }

        yw1= xw1* xw1;
        for( i = 0; i < data.m; i++ )
        {
          data.patches[i].px = data.patches[i].px * xw1;
          data.patches[i].py = data.patches[i].py * xw1;
          data.patches[i].pz = data.patches[i].pz * xw1;
          data.patches[i].pbi = data.patches[i].pbi * yw1;
        }
        continue;

      case GE: /* "ge" card, terminate structure geometry input. */
        /* An empty structure ends the geometry section; a listed error that
         * skipped the deck's geometry cards accounts for the emptiness */
        if( (data.n == 0) && (data.m == 0) &&
            (deck_problems_count( deck_load_problems(), DECK_ERROR ) == 0) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("No geometry data cards") );
          return( FALSE );
        }
        else if( (data.n == 0) && (data.m == 0) )
        {
          return( FALSE );
        }

        /* Verify segment lengths and check for overlapping segments */
        if( !CHILD && !rc_config.skip_verify_segments )
        {
          if( !verify_segments() )
          {
            pr_warn("Probable invalid segment geometry (see above)\n");
          }
          else
            pr_info("verify_segments() passed\n");
        }

        if( !conect(itg) ) return( FALSE );

        gnd.gpflag = itg;

        if( data.n != 0)
        {
          /* Segments already allocated; compute derived fields */
          for( i = 0; i < data.n; i++ )
          {
            xw1= data.segments[i].x2 - data.segments[i].x1;
            yw1= data.segments[i].y2 - data.segments[i].y1;
            zw1= data.segments[i].z2 - data.segments[i].z1;
            data.segments[i].x=(data.segments[i].x1 + data.segments[i].x2)/2.0;
            data.segments[i].y=(data.segments[i].y1 + data.segments[i].y2)/2.0;
            data.segments[i].z=(data.segments[i].z1 + data.segments[i].z2)/2.0;
            xw2= xw1* xw1+ yw1* yw1+ zw1* zw1;
            yw2= sqrt( xw2);
            //yw2=( xw2/yw2 + yw2)/2.0;
            data.segments[i].si = yw2;
            data.segments[i].cab = xw1/ yw2;
            data.segments[i].sab = yw1/ yw2;

            xw2= zw1/ yw2;
            if( xw2 > 1.0)
              xw2=1.0;
            if( xw2 < -1.0)
              xw2=-1.0;
            data.segments[i].salp = xw2;

            //xw2= asin( xw2)* TD;
            //yw2= atan2( yw1, xw1)* TD;

            if( (data.segments[i].si <= 1.0e-20) || (data.segments[i].bi <= 0.0) )
            {
              pr_err("segment data error: tag=%d si=%f, bi=%f\n",
                     i + 1, data.segments[i].si, data.segments[i].bi);
              deck_problem_add( deck_load_problems(),
                  deck_card_of_element( DECK_ELEMENT_SEGMENT, i ),
                  DECK_ERROR, DECK_FIELD_NONE,
                  _("Segment data error, zero-length line?  See console.") );
              return( FALSE );
            }

          } /* for( i = 0; i < data.n; i++ ) */

        } /* if( data.n != 0) */

        if( data.m != 0)
        {
          for( i = 0; i < data.m; i++ )
          {
            xw1=(data.patches[i].t1y * data.patches[i].t2z -
                 data.patches[i].t1z * data.patches[i].t2y)* data.patches[i].psalp;
            yw1=(data.patches[i].t1z * data.patches[i].t2x -
                 data.patches[i].t1x * data.patches[i].t2z)* data.patches[i].psalp;
            zw1=(data.patches[i].t1x * data.patches[i].t2y -
                 data.patches[i].t1y * data.patches[i].t2x)* data.patches[i].psalp;
          } /* for( i = 0; i < data.m; i++ ) */

        } /* if( data.m != 0) */

        data.npm  = data.n+data.m;
        data.np2m = data.n+2*data.m;
        data.np3m = data.n+3*data.m;

        /* Initialize structure drawing after symmetry expansion and
         * derived-field computation so data.n and data.m are final. */
        if( ((data.n > 0) || (data.m > 0)) && !CHILD )
          Init_Struct_Drawing();

        return( TRUE );

        /* "gm" card, move structure or reproduce */
        /* original structure in new positions.   */
      case GM:
        {
          int tgf = (int)(rad + 0.5);
          if( (tgf < 0) || (ns < 0) || (rad < 0.0) )
          {
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
                _("Move GM data card error") );
            continue;
          }
          xw1= xw1* TORAD;
          yw1= yw1* TORAD;
          zw1= zw1* TORAD;
          if( !move(xw1, yw1, zw1, xw2, yw2, zw2, (int)(rad+.5), ns, itg) )
            return( FALSE );
        }
        continue;

      case SP: /* "sp" card, generate single new patch */
        ns++;

        if( ns > 1)
        {
          /* Read the patch's SC card ahead of the patch's own checks, so a
           * skipped patch leaves no SC to read as a card of its own */
          switch( geometry_continuation_read("SC", &ix, &iy, &x3, &y3,
                &z3, &x4, &y4, &z4, &dummy) )
          {
            case DECK_READ_OK:
              break;

            case DECK_READ_SKIP:
              deck_problem_add( deck_load_problems(), card,
                  DECK_ERROR, DECK_FIELD_NONE, _("Patch data error") );
              continue;

            case DECK_READ_FAIL:
              return( FALSE );

            case DECK_READ_COUNT:
              BUG("SC read returned DECK_READ_COUNT, which names no read outcome\n");
              return( FALSE );
          }

          if( (ns == 2) || (itg > 0) )
          {
            x4= xw1+ x3- xw2;
            y4= yw1+ y3- yw2;
            z4= zw1+ z3- zw2;
          }

        } /* if( ns > 1) */
        else
        {
          xw2= xw2* TORAD;
          yw2= yw2* TORAD;
        }

        if( itg != 0)
        {
          deck_problem_add( deck_load_problems(), card,
              DECK_ERROR, DECK_FIELD_NONE, _("Patch data card error") );
          continue;
        }

        if( (ns == 2) || (ns == 4) )
          isct=1;

        if( !patch( itg, ns, xw1, yw1, zw1, xw2,
            yw2, zw2, x3, y3, z3, x4, y4, z4) )
            return( FALSE );
        continue;

      case SM: /* "sm" card, generate multiple-patch surface */
        /* Read the surface's SC card ahead of the surface's own checks, so a
         * skipped surface leaves no SC to read as a card of its own */
        switch( geometry_continuation_read("SC", &ix, &iy, &x3, &y3,
              &z3, &x4, &y4, &z4, &dummy) )
        {
          case DECK_READ_OK:
            break;

          case DECK_READ_SKIP:
            deck_problem_add( deck_load_problems(), card,
                DECK_ERROR, DECK_FIELD_NONE, _("Patch data card error") );
            continue;

          case DECK_READ_FAIL:
            return( FALSE );

          case DECK_READ_COUNT:
            BUG("SC read returned DECK_READ_COUNT, which names no read outcome\n");
            return( FALSE );
        }

        if( (ns == 2) || (itg > 0) )
        {
          x4= xw1+ x3- xw2;
          y4= yw1+ y3- yw2;
          z4= zw1+ z3- zw2;
        }

        if( (itg < 1) || (ns < 1) )
        {
          deck_problem_add( deck_load_problems(), card,
              DECK_ERROR, DECK_FIELD_NONE, _("Patch data card error") );
          continue;
        }

        if( !patch(itg, ns, xw1, yw1, zw1, xw2,
            yw2, zw2, x3, y3, z3, x4, y4, z4) )
          return( FALSE );
        continue;

      case GA: /* "ga" card, generate segment data for wire arc */
        if( Tag_Seg_Error(card, itg, ns) ) continue;
        nwire++;
        if( !arc(itg, ns, xw1, yw1, zw1, xw2) ) return( FALSE );
        continue;

      case SC: /* "sc" card */
        if( isct == 0)
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE, _("Patch data card error") );
          continue;
        }

        ns++;

        if( (itg != 0) || ((ns != 2) && (ns != 4)) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE, _("Patch data card error") );
          continue;
        }

        xs1= x4;
        ys1= y4;
        zs1= z4;
        xs2= x3;
        ys2= y3;
        zs2= z3;
        x3= xw1;
        y3= yw1;
        z3= zw1;

        if( ns == 4)
        {
          x4= xw2;
          y4= yw2;
          z4= zw2;
        }

        xw1= xs1;
        yw1= ys1;
        zw1= zs1;
        xw2= xs2;
        yw2= ys2;
        zw2= zs2;

        if( ns != 4)
        {
          x4= xw1+ x3- xw2;
          y4= yw1+ y3- yw2;
          z4= zw1+ z3- zw2;
        }

        if( !patch(itg, ns, xw1, yw1, zw1, xw2,
            yw2, zw2, x3, y3, z3, x4, y4, z4) )
          return( FALSE );
        continue;

      case GH: /* "gh" card, generate helix */
        if( Tag_Seg_Error(card, itg, ns) ) continue;
        nwire++;
        helix( xw1, yw1, zw1, xw2, yw2, zw2, rad, ns, itg);
        continue;

      case GF: /* "gf" card, not supported */
        deck_report( DECK_ERROR, DECK_FIELD_NONE,
            _("\"GF\" card (NGF solution)\n"
              "is not supported") );
        continue;

      case CT: /* Ignore in-data comments (NEC4 compatibility) */
        deck_report( DECK_WARNING, DECK_FIELD_NONE, _("Ignoring CM card in geometry") );
        continue;

      case SY_GEOM: /* "sy" card, symbolic variable definition */
        /* SY card handling requires full line content after mnemonic
         * readgm() preserves this in static buffer for SY cards;
         * a failing card lists its problem and is skipped
         */
        parse_sy_card(readgm_get_raw_text());
        continue;

      default: /* error message */
        pr_err("geometry data card error (nwire=%d)\n", nwire);
        pr_err("%2s %3d %5d %10.5f %10.5f %10.5f %10.5f %10.5f %10.5f %10.5f\n",
			gm, itg, ns, xw1, yw1, zw1, xw2, yw2, zw2, rad);

        /* End the section at a command card, which marks the geometry
         * section's missing GE card; skip a card neither section knows */
        if( is_command_mnemonic( gm ) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Command card in geometry section") );
          return( FALSE );
        }
        else
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Unrecognized geometry card") );
          continue;
        }

    } /* switch( gm_num ) */

  } /* do */
  while( TRUE );

} /* datagn() */

/*-----------------------------------------------------------------------*/

/* Read_Geometry()
 *
 * Reads geometry data from input file
 */
  gboolean
Read_Geometry( void )
{
  int idx;

  /* Initialize symbol table for SY card support */
  if( !sy_init() )
  {
    pr_err("Failed to initialize symbol table\n");
    Stop( ERR_OK, _("Failed to initialize symbol table") );
    return( FALSE );
  }

  /* Load symbol overrides from .sy file if it exists */
  {
    char sy_path[FILENAME_LEN];

    if( build_companion_path(rc_config.input_file, ".sy",
          sy_path, sizeof(sy_path)) )
    {
      sy_load_overrides(sy_path);
    }
  }

  /* Moved here from Read_Commands() */
  matpar.imat=0;
  data.n = data.m = 0;

  if( !datagn() )
  {
    /* Keep symbol table alive so editors can still display
     * expression text; sy_init() will reset it on next load */
    return( FALSE );
  }

  mem_array_realloc(&save.xtemp, data.npm);
  mem_array_realloc(&save.ytemp, data.npm);
  mem_array_realloc(&save.ztemp, data.npm);
  mem_array_realloc(&save.bitemp, data.npm);
  if( data.n > 0 )
  {
    mem_array_realloc(&save.sitemp, data.n);
  }
  mem_array_realloc(&cm, (data.np2m * (data.np + 2 * data.mp)));
  mem_array_realloc(&zload.zarray, data.npm);

  /* Save segment and patch data for freq scaling */
  if( data.n > 0 )
    for( idx = 0; idx < data.n; idx++ )
    {
      save.xtemp[idx]  = data.segments[idx].x;
      save.ytemp[idx]  = data.segments[idx].y;
      save.ztemp[idx]  = data.segments[idx].z;
      save.sitemp[idx] = data.segments[idx].si;
      save.bitemp[idx] = data.segments[idx].bi;
    }

  if( data.m > 0 )
    for( idx = 0; idx < data.m; idx++ )
    {
      int j;

      j = idx + data.n;
      save.xtemp[j]  = data.patches[idx].px;
      save.ytemp[j]  = data.patches[idx].py;
      save.ztemp[j]  = data.patches[idx].pz;
      save.bitemp[j] = data.patches[idx].pbi;
    }

  /* Refresh SY overrides window if visible */
  sy_overrides_refresh();

  return( TRUE );
} /* Read_Geometry() */

/*------------------------------------------------------------------------*/

/* freq_card_is_duplicate()
 *
 * Reports whether a raw FR card matches an already-accepted card.  Compares
 * the file-identical raw parameters so the parent and the fork child reject
 * the same set of cards and keep calc_data.FR_cards aligned.
 */
  static gboolean
freq_card_is_duplicate( int type, int nsteps, double flo, double fhi )
{
  for( int i = 0; i < calc_data.FR_cards; i++ )
  {
    fr_card_sig_t *s = &calc_data.freq_loop_data[i].sig;
    if( s->type == type && s->nsteps == nsteps &&
        FREQ_EQ(s->flo, flo) && FREQ_EQ(s->fhi, fhi) )
      return( TRUE );
  }

  return( FALSE );
}

/*------------------------------------------------------------------------*/

/* freq_card_append()
 *
 * Appends one frequency loop record sweeping the given number of steps and
 * grows the per-step arrays by those steps.  An FR card and the default card
 * of a deck carrying none both size their sweep through this one mechanism.
 */
  static freq_loop_data_t *
freq_card_append( int steps )
{
  calc_data.FR_cards++;
  mem_array_realloc(&calc_data.freq_loop_data, calc_data.FR_cards);

  /* Reopening a file reuses the allocation without zeroing it, so state the
   * defaults this record carries into the frequency loop */
  freq_loop_data_t *fld = &calc_data.freq_loop_data[calc_data.FR_cards - 1];
  fld->freq_steps = steps;
  fld->max_freq   = 0.0;

  calc_data.steps_total += steps;
  mem_array_realloc(&save.freq, calc_data.steps_total + 1);
  mem_array_realloc(&save.fstep, calc_data.steps_total + 1);

  return( fld );
}

/*------------------------------------------------------------------------*/

/* freq_default_card()
 *
 * Registers the single frequency step a deck carrying no FR card computes at.
 * The upstream Fortran initializes NFRQ to 1 and FMHZ to CVEL before reading
 * cards (nec2dx.f), so a deck naming no frequency sweeps that one step.
 */
  static void
freq_default_card( void )
{
  freq_loop_data_t *fld = freq_card_append( 1 );

  fld->ifreq      = 0;
  fld->min_freq   = CVEL;
  fld->max_freq   = CVEL;
  fld->delta_freq = 0.0;

  if( !CHILD )
    pr_notice("No FR card: computing one step at the NEC-2 default %g MHz\n", CVEL);
}

/*------------------------------------------------------------------------*/

/* Read_Commands()
 *
 * Reads commands from input file and stores
 * them for later execution by user command
 */
  gboolean
Read_Commands( void )
{
  char ain[3], notice[128];
  double tmp1, tmp2, tmp3, tmp4, tmp5, tmp6;
  int
    mpcnt, itmp1, itmp2, itmp3, itmp4,
    ain_num;   /* My addition, ain mnemonic as a number */

  /* Initializations etc from original fortran code */
  mpcnt = 0;

  /* Matrix parameters */
  if( matpar.imat == 0)
  {
    netcx.neq  = data.n+2*data.m;
    netcx.neq2 = 0;
  }

  /* Card-presence flags: cleared here so Read_Commands is the single
   * owner; each card handler below re-sets when the card is parsed. */
  ClearFlag( ENABLE_RDPAT | ENABLE_NEAREH | ENABLE_EXCITN );

  /* default values for input parameters and flags */
  calc_data.rkh = 1.0;
  calc_data.iexk = 0;
  calc_data.iped = 0;
  calc_data.freq_mhz = CVEL;
  fpat.dth   = 0.0;
  fpat.thets = 0.0;
  fpat.ixtyp = 0;
  fpat.nfeh  = 0;
  fpat.nrx   = 0;
  fpat.nry   = 0;
  fpat.nrz   = 0;
  fpat.nth   = 0;
  fpat.nph   = 0;
  fpat.near = -1;
  gnd.ifar  = -1;
  gnd.zrati = CPLX_10;
  gnd.ksymp = 1;
  gnd.nradl = 0;
  gnd.iperf = 0;
  netcx.nonet = 0;
  netcx.ntsol = 0;
  netcx.masym = 0;
  netcx.npeq = data.np+2*data.mp;

  /* My additions */
  vsorc.nvqd   = 0;
  vsorc.nsant  = 0;
  zload.nldseg = 0;
  zload.nload  = 0;
  calc_data.FR_cards    = 0;
  calc_data.steps_total = 0;
  mem_array_realloc(&save.ip, data.np2m);

  /* Memory allocation for symmetry array */
  smat.nop = netcx.neq/netcx.npeq;
  mem_array_realloc(&smat.ssx, (smat.nop * smat.nop));

  /* main input section, exits at various points */
  /* depending on error conditions or end of job */
  while( TRUE )
  {
    /* Main input section - standard read statement - jumps */
    /* to appropriate section for specific parameter set up */
    deck_read_t card_read = readmn(
        ain, &itmp1, &itmp2, &itmp3, &itmp4,
        &tmp1, &tmp2, &tmp3, &tmp4, &tmp5, &tmp6 );

    mpcnt++;

    /* Skip a card readmn listed as unreadable; end the section at an
     * unreadable card the load's problem list holds no entry for */
    switch( card_read )
    {
      case DECK_READ_OK:
        break;

      case DECK_READ_SKIP:
        continue;

      case DECK_READ_FAIL:
        return( FALSE );

      case DECK_READ_COUNT:
        BUG("readmn returned DECK_READ_COUNT, which names no read outcome\n");
        return( FALSE );
    }

    /* identify command card id mnemonic */
    ain_num = cmnd_mnemonic_num( ain );

    /* take action according to card id mnemonic */
    switch( ain_num )
    {
      case CM: /* "cm" card ignored, comments in data cards as in NEC4 */
        pr_warn("ignoring CM card in commands\n");

        /* Warn that the NEC2 editor lists no row for the card, so an
         * editor save drops it */
        deck_report( DECK_WARNING, DECK_FIELD_NONE,
            _("Ignoring CM card in commands") );
        continue;

      /* CP requests an auxiliary maximum-coupling and isolation report
       * between antenna feed segments. The reference computes it after
       * the solve, reading only the solved current vector and source
       * voltage; it feeds nothing back into the matrix fill, current
       * solution, impedance, gain, or radiation pattern. Ignoring it
       * omits that report alone and leaves every solved quantity intact. */
      case CP: /* "cp" card ignored, maximum coupling between antennas */
        zero_tag_notice( ain, itmp1, itmp2 );
        zero_tag_notice( ain, itmp3, itmp4 );
        pr_warn("CP card is ignored: coupling calculation not implemented\n");
        continue; /* continue card input loop */

      case EK: /* "ek" card,  extended thin wire kernel option */
        if( itmp1 == -1)
          calc_data.iexk = 0;
        else
          calc_data.iexk = 1;
        continue; /* continue card input loop */

      case EN: /* "en" card, end data input, no action */
        break;

      case EX: /* "ex" card, excitation parameters */
        netcx.masym = itmp4/10;
        fpat.ixtyp  = itmp1;

        /* Applied E field or current discontinuity */
        if( (fpat.ixtyp == 0) || (fpat.ixtyp == 5) )
        {
          netcx.ntsol = 0;

          /* Current discontinuity E source */
          if( fpat.ixtyp == 5 )
          {
            vsorc.nvqd++;
            mem_array_realloc(&vsorc.ivqd, vsorc.nvqd);
            mem_array_realloc(&vsorc.iqds, vsorc.nvqd);
            mem_array_realloc(&vsorc.vqd, vsorc.nvqd);
            mem_array_realloc(&vsorc.vqds, vsorc.nvqd);
            {
              int indx = vsorc.nvqd-1;

              zero_tag_notice( "EX", itmp2, itmp3 );
              if( (vsorc.ivqd[indx] = isegno(itmp2, itmp3)) < 0 )
                return( FALSE ); /* my addition, error */
              vsorc.vqd[indx]= cmplx( tmp1, tmp2);
              if( cabs( vsorc.vqd[indx]) < 1.0e-20)
                vsorc.vqd[indx] = CPLX_10;

              calc_data.iped   = itmp4- netcx.masym*10;
              calc_data.zpnorm = tmp3;
            }

          } /* if( fpat.ixtyp == 5) */
          else
          {
            /* Else, applied E field */
            vsorc.nsant++;
            mem_array_realloc(&vsorc.isant, vsorc.nsant);
            mem_array_realloc(&vsorc.vsant, vsorc.nsant);
            {
              int indx = vsorc.nsant-1;

              zero_tag_notice( "EX", itmp2, itmp3 );
              if( (vsorc.isant[indx] = isegno(itmp2, itmp3)) < 0 )
                  return( FALSE ); /* my addition, error condition */
              vsorc.vsant[indx]= cmplx( tmp1, tmp2);
              if( cabs( vsorc.vsant[indx]) < 1.0e-20)
                vsorc.vsant[indx] = CPLX_10;

              calc_data.iped= itmp4- netcx.masym*10;
              calc_data.zpnorm= tmp3;
              if( (calc_data.iped == 1) && (calc_data.zpnorm > 0.0) )
                calc_data.iped=2;
            }

          } /* if( fpat.ixtyp == 5 ) */

        } /* if( (fpat.ixtyp == 0) || (fpat.ixtyp == 5) ) */
        else
        {
          /* For fpat.ixtyp = 2|3|4 = incident field or current source */
          calc_data.nthi= itmp2;
          calc_data.nphi= itmp3;
          calc_data.xpr1= tmp1;
          calc_data.xpr2= tmp2;
          calc_data.xpr3= tmp3;
          calc_data.xpr4= tmp4;
          calc_data.xpr5= tmp5;
          calc_data.xpr6= tmp6;
          vsorc.nsant=0;
          vsorc.nvqd=0;
          calc_data.thetis= tmp1;
          calc_data.phiss= tmp2;
        }

        SetFlag( ENABLE_EXCITN );
        continue; /* continue card input loop */

      case FR: /* "fr" card, frequency parameters */
        /* Skip an FR card whose raw parameters repeat an accepted card so a
         * frequency region is not swept twice; both processes decide alike */
        if( freq_card_is_duplicate( itmp1, itmp2, tmp1, tmp2 ) )
        {
          if( !CHILD )
            pr_notice("Skipping duplicate FR card at %g MHz\n", tmp1);
          continue;
        }

        /* The child sweeps one step per card; the parent sweeps the count the
         * card states, and one step where it states none */
        int card_steps = 1;

        /* The parent reads the card's stepping before the card registers, so
         * a card failing its range check changes no frequency state; the
         * child leaves the stepping unread */
        int    ifreq      = itmp1;
        int    freq_steps = 1;
        double max_freq   = 0.0;
        double delta_freq = NAN;
        if( !CHILD )
        {
          card_steps = itmp2;
          if( card_steps <= 0 ) card_steps = 1;
          freq_steps = card_steps;

          /* My addition, max frequency */
          if( ifreq == 0 )
            max_freq = (double)tmp1 + (double)tmp2 * (double)(itmp2 - 1);
          else if( ifreq == 1 )
            max_freq = (double)tmp1 * pow( (double)tmp2, (double)(itmp2 - 1) );

          /* My addition, extra features in "fr" card. */
          /* Specifies lower and upper value of frequency range */
          if( ifreq == 2 )
          {
            freq_steps++;

            /* Linear frequency stepping */
            if( freq_steps > 1 )
              delta_freq = ( tmp2 - tmp1 ) / (double)( freq_steps - 1 );
            ifreq    = 0;
            max_freq = (double)tmp2; /* Max frequency */
          }
          else if( ifreq == 3 )
          {
            freq_steps++;

            /* Multiplicative frequency stepping */
            if( freq_steps > 1 )
              delta_freq = pow( (tmp2 - tmp1), 1.0 / (double)(freq_steps - 1) );
            ifreq    = 1;
            max_freq = (double)tmp2; /* Max frequency */
          }
          else delta_freq = tmp2;

          /* Skip a card whose max frequency <= its min frequency */
          if( freq_steps > 1 && max_freq <= tmp1 )
          {
            pr_err("Max frequency <= Min frequency in FR card\n");
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
                _("Max frequency <= Min frequency in FR card\n"
                  "Please check FR card data and correct") );
            continue;
          }
        } /* if( !CHILD ) */

        freq_loop_data_t *fld = freq_card_append( card_steps );

        /* Store raw card identity before the child skips per-card math so the
         * duplicate scan sees identical signatures in both processes */
        fld->sig = (fr_card_sig_t){ .type = itmp1, .nsteps = itmp2,
                                    .flo = tmp1, .fhi = tmp2 };

        if( CHILD ) continue;

        /* Per FR card data */
        fld->ifreq      = ifreq;
        fld->min_freq   = tmp1;
        fld->max_freq   = max_freq;
        fld->freq_steps = freq_steps;
        fld->delta_freq = delta_freq;

        /* Data from first FR card only used here */
        if( calc_data.FR_cards == 1 )
        {
          calc_data.freq_mhz = tmp1;
        }

        if( calc_data.iped == 1) calc_data.zpnorm = 0.0;
        continue; /* continue card input loop */

      case GD: /* "gd" card, ground representation */
        fpat.epsr2 = tmp1;
        fpat.sig2  = tmp2;
        fpat.clt   = tmp3;
        fpat.cht   = tmp4;
        continue; /* continue card input loop */

      case GN: /* "gn" card, ground parameters under the antenna */

        // Ignore the GN card if both GN and GE cards indicate freespace.
        if (itmp1 == -1 && gnd.gpflag == 0)
            continue;

        if (itmp1 == -1 && gnd.gpflag != 0)
        {
            deck_report(DECK_ERROR, DECK_FIELD_NONE, _("Fix the GE/GN cards:\nThe GE card specifies that a ground is present, but the GN indicates otherwise."));
            continue;
        }

        /* Theta must be less than 90 if ground present */
        double test = (double)(fpat.nth - 1) * fpat.dth + fpat.thets;
        if( (gnd.ifar != 1) && (test > 90.0) )
        {
          pr_err("theta > 90 deg. with ground specified\n");
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Theta > 90 deg with ground specified\n"
                "Please check RP card data and correct") );
          continue;
        }

        /* Skip a card placing radial wires over a Sommerfeld ground */
        if( (itmp2 > 0) && (itmp1 == 2) )
        {
          pr_err("radial wire g.s. approximation: may not be used with Sommerfeld ground option\n");
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("radial wire g.s. approximation\n"
                "may not be used with Sommerfeld ground option") );
          continue;
        }

        gnd.iperf = itmp1;
        gnd.nradl = itmp2;
        gnd.ksymp = 2;
        save.epsr = tmp1;
        save.sig  = tmp2;

        if( gnd.nradl > 0)
        {
          save.scrwlt = tmp3;
          save.scrwrt = tmp4;
          continue; /* continue card input loop */
        } /* if( gnd.nradl > 0) */
        else
        {
          save.scrwlt = 0.0;
          save.scrwrt = 0.0;
        }

        fpat.epsr2 = tmp3;
        fpat.sig2  = tmp4;
        fpat.clt   = tmp5;
        fpat.cht   = tmp6;
        continue; /* continue card input loop */

      case KH: /* "kh" card, matrix integration limit */
        calc_data.rkh = tmp1;
        continue; /* continue card input loop */

      case LD: /* "ld" card, loading parameters */
        {
          int idx, nseg;

          if( itmp4 == 0) itmp4= itmp3;

          /* Skip a card whose tag step range runs backwards */
          if( itmp4 < itmp3 )
          {
            pr_err("data fault on loading card no %d: itag step1 %d is greater than itag step2 %d\n",
                   zload.nload + 1, itmp3, itmp4);
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
                _("Data fault on loading card\n"
                  "itag step1 is greater than itag step2") );
            continue;
          }

          /* Reallocate loading buffers */
          zload.nload++;
          mem_array_realloc(&calc_data.ldtyp, zload.nload);
          mem_array_realloc(&calc_data.ldtag, zload.nload);
          mem_array_realloc(&calc_data.ldtagf, zload.nload);
          mem_array_realloc(&calc_data.ldtagt, zload.nload);
          mem_array_realloc(&calc_data.zlr, zload.nload);
          mem_array_realloc(&calc_data.zli, zload.nload);
          mem_array_realloc(&calc_data.zlc, zload.nload);

          idx = zload.nload-1;
          calc_data.ldtyp[idx]= itmp1;
          calc_data.ldtag[idx]= itmp2;
          calc_data.ldtagf[idx]= itmp3;
          calc_data.ldtagt[idx]= itmp4;

          calc_data.zlr[idx]= tmp1;
          calc_data.zli[idx]= tmp2;
          calc_data.zlc[idx]= tmp3;

          /*** My addition, for drawing structure ***/
          /* Work out absolute seg number of loaded segments (!) */
          if( itmp1 == -1 ) /* Null all loads */
            zload.nldseg = 0;
          else if( itmp2 == 0 ) /* No tag num */
          {
            if( itmp3 == 0 ) /* All segs loaded */
            {
              nseg = data.n;
              int nrec = (nseg + zload.nldseg);
              mem_array_realloc(&zload.ldsegn, nrec);
              mem_array_realloc(&zload.ldtype, nrec);
              for( idx = 0; idx < nseg; idx++ )
              {
                zload.ldtype[zload.nldseg]   = itmp1;
                zload.ldsegn[zload.nldseg++] = idx+1;
              }
            }
            else /* Absolute seg num specified */
            {
              zero_tag_notice( "LD", itmp2, itmp3 );
              nseg = itmp4 - itmp3 + 1;
              if( nseg <= 0 ) nseg = 1;
              int nrec = (nseg + zload.nldseg);
              mem_array_realloc(&zload.ldsegn, nrec);
              mem_array_realloc(&zload.ldtype, nrec);
              for( idx = 0; idx < nseg; idx++ )
              {
                zload.ldtype[zload.nldseg]   = itmp1;
                zload.ldsegn[zload.nldseg++] = itmp3+idx;
              }
            }

          } /* if( itmp2 == 0 ) */
          else /* Tag num specified */
          {
            if( (itmp3 == 0) && (itmp4 == 0) ) /* All segs of tag loaded */
            {
              for( idx = 0; idx < data.n; idx++ )
                if(data.segments[idx].itag == itmp2 )
                {
                  int nrec = (zload.nldseg + 1);
                  mem_array_realloc(&zload.ldsegn, nrec);
                  mem_array_realloc(&zload.ldtype, nrec);
                  zload.ldtype[zload.nldseg]   = itmp1;
                  zload.ldsegn[zload.nldseg++] = idx+1;
                }
            }
            else /* A range of segs of tag loaded */
            {
              nseg = itmp4 - itmp3 + 1;
              if( nseg <= 0 ) nseg = 1; /* Just one seg of tag (=itmp3) */
              int nrec = (zload.nldseg + nseg);
              mem_array_realloc(&zload.ldsegn, nrec);
              mem_array_realloc(&zload.ldtype, nrec);
              for( idx = 0; idx < nseg; idx++ )
              {
                zload.ldtype[zload.nldseg] = itmp1;
                if( (zload.ldsegn[zload.nldseg++] =
                      isegno(itmp2, itmp3+idx)) < 0 )
                  return( FALSE );
              }
            }
          }
        } /* case 8: */
        continue; /* continue card input loop */

      case NE: case NH:  /* "negcnh" cards, near field calculation parameters */
        if( ain_num == NH )
          fpat.nfeh |= NEAR_HFIELD;
        else
          fpat.nfeh |= NEAR_EFIELD;

        fpat.near = itmp1;
        fpat.nrx  = itmp2;
        fpat.nry  = itmp3;
        fpat.nrz  = itmp4;
        fpat.xnr  = tmp1;
        fpat.ynr  = tmp2;
        fpat.znr  = tmp3;
        fpat.dxnr = tmp4;
        fpat.dynr = tmp5;
        fpat.dznr = tmp6;

        if( (fpat.nrx > 0) &&
            (fpat.nry > 0) &&
            (fpat.nrz > 0) &&
            (fpat.near != -1) )
        {
          SetFlag( ENABLE_NEAREH );
        }

        /* Because of the interactive GUI, program
         * execution is not triggered by any card */
        continue; /* continue card input loop */

      case NT: case TL: /* "nt" & "tl" cards, network parameters */
        {
          int idx, iseg1, iseg2;

          /* Skip a TL card whose line impedance is zero */
          if( (ain_num == TL) && (tmp1 == 0.0) )
          {
            pr_err("Transmission Line impedance = 0: is not valid. Please correct NT or TL card\n");
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
                _("Transmission Line impedance = 0\n"
                  "is not valid. Please correct NT or TL card") );
            continue;
          }

          zero_tag_notice( ain, itmp1, itmp2 );
          zero_tag_notice( ain, itmp3, itmp4 );
          if( ((iseg1 = isegno(itmp1, itmp2)) < 0) ||
              ((iseg2 = isegno(itmp3, itmp4)) < 0) )
          {
            pr_err("Segment number error in TL or NT card\n");
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Segment number\n"
                "error in NT or TL card") );
            continue;
          }

          /* Re-allocate network buffers */
          netcx.nonet++;
          mem_array_realloc(&netcx.ntyp, netcx.nonet);
          mem_array_realloc(&netcx.iseg1, netcx.nonet);
          mem_array_realloc(&netcx.iseg2, netcx.nonet);
          mem_array_realloc(&netcx.x11r, netcx.nonet);
          mem_array_realloc(&netcx.x11i, netcx.nonet);
          mem_array_realloc(&netcx.x12r, netcx.nonet);
          mem_array_realloc(&netcx.x12i, netcx.nonet);
          mem_array_realloc(&netcx.x22r, netcx.nonet);
          mem_array_realloc(&netcx.x22i, netcx.nonet);

          idx = netcx.nonet-1;
          if( ain_num == NT )
            netcx.ntyp[idx] = 1;
          else
            netcx.ntyp[idx] = 2;

          netcx.iseg1[idx] = iseg1;
          netcx.iseg2[idx] = iseg2;
          netcx.x11r[idx]  = tmp1;
          netcx.x11i[idx]  = tmp2;
          netcx.x12r[idx]  = tmp3;
          netcx.x12i[idx]  = tmp4;
          netcx.x22r[idx]  = tmp5;
          netcx.x22i[idx]  = tmp6;

          if( (netcx.ntyp[idx] == 1) || (tmp1 > 0.0) )
            continue; /* continue card input loop */

          netcx.ntyp[idx] = 3;
          netcx.x11r[idx] = -tmp1;
          continue; /* continue card input loop */

        } /* case 12: case 17: */

      case PQ: case PT: /* "pq" and "pt" cards ignored, no printing */
        zero_tag_notice( ain, itmp2, itmp3 );
        pr_warn("PQ and PT cards are ignored: printing to file not implemented\n");
        continue; /* continue card input loop */

      case PL: /* "pl" plot card ignored, plotting to file not supported */
        pr_warn("PL card is ignored: plotting to file not supported\n");
        continue; /* continue card input loop */

      case RP: /* "rp" card, standard observation angle parameters */
        if( itmp1 == 1 )
        {
          pr_err("Surface wave option (I1=1): of RP command not implemented\n");
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Surface wave option (I1=1)\n"
                "of RP command not implemented") );
          continue;
        }

        /* Theta must be less than 90 if ground present */
        int rp_nth = itmp2;
        if( rp_nth <= 0 ) rp_nth = 1;
        double theta_end = (double)(rp_nth - 1) * tmp3 + tmp1;
        if( (gnd.ksymp == 2) && (itmp1 != 1) && (theta_end > 90.0) )
        {
          pr_err("Theta > 90 deg. with ground specified: Please check RP card data and correct\n");
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Theta > 90 deg. with ground specified\n"
                "Please check RP card data and correct") );
          continue;
        }

        gnd.ifar = itmp1;
        fpat.nth = rp_nth;
        fpat.nph = itmp3;

        if( fpat.nph <= 0)
          fpat.nph=1;

        fpat.ipd  = itmp4 / 10;
        fpat.inor = fpat.ipd / 10;
        fpat.ipd  = fpat.ipd - fpat.inor*10;
        fpat.iax  = fpat.inor / 10;
        fpat.inor = fpat.inor - fpat.iax*10;
        if( fpat.iax != 0) fpat.iax = 1;
        if( fpat.ipd != 0) fpat.ipd = 1;
        fpat.thets = tmp1;
        fpat.phis  = tmp2;
        fpat.dth   = tmp3;
        fpat.dph   = tmp4;
        fpat.rfld  = tmp5;
        fpat.gnor  = tmp6;

        /* Because of the interactive GUI, program
         * execution is not triggered by any card */
        continue; /* continue card input loop */

      case SY: /* "sy" card, symbolic variable definition in command section */
        parse_sy_card(readmn_get_raw_text());
        continue;

      case XQ: /* "xq" execute card */
        /* Because of the interactive GUI, program
         * execution is not triggered by any card.
         * XQ now is the same as EN because of above */
        if( itmp1 == 0 )
          break; /* No rad pat, stop reading commands */

        /* Read radiation pattern parameters */
        gnd.ifar  = 0;
        fpat.rfld = 0.0;
        fpat.ipd  = 0;
        fpat.inor = 0;
        fpat.iax  = 0;
        fpat.nth  = 91;
        fpat.nph  = 1;
        fpat.thets= 0.0;
        fpat.phis = 0.0;
        fpat.dth  = 1.0;
        fpat.dph  = 0.0;

        if( itmp1 == 2)
          fpat.phis = 90.0;
        else if( itmp1 == 3)
        {
          fpat.nph = 2;
          fpat.dph = 90.0;
        }

        SetFlag( ENABLE_RDPAT );

        /* Because of the interactive GUI, program
         * execution is not triggered by any card.
         * XQ now is the same as EN because of above */
        break;

      case Z0: /* My addition, impedance against which VSWR is calculated */
        calc_data.zo = (double)itmp1;

        /* Set the Zo spinbutton value */
        if( freqplots_window_builder )
        {
          GtkWidget *spin = Builder_Get_Object(
              freqplots_window_builder, "freqplots_zo_spinbutton" );
          gtk_spin_button_set_value( GTK_SPIN_BUTTON(spin), (gdouble)calc_data.zo );
        }
        continue;

      default:
        /* separate a geometry card misplaced in the command section from
         * a mnemonic recognized by neither section */
        if( is_geometry_mnemonic( ain ) )
          snprintf(notice, sizeof(notice)-1, "%s: %s (mpcnt=%d)\n",
              _("Geometry card in command section"), ain, mpcnt);
        else
          snprintf(notice, sizeof(notice)-1, "%s: %s (mpcnt=%d)\n",
              _("Unrecognized command card"), ain, mpcnt);
        pr_err("%s", notice);
        deck_report(DECK_ERROR, DECK_FIELD_NONE, "%s", notice);
        continue;
    } /* switch( ain_num ) */

    /* Match the upstream Fortran, which enters the frequency loop with NFRQ
     * of 1 at FMHZ of CVEL when a deck carries no FR card.  Register that
     * default before the per-step arrays below size themselves. */
    if( calc_data.FR_cards == 0 )
      freq_default_card();

    /* Per-fstep outer arrays are an invariant of the frequency loop,
     * independent of the RP/NE cards; freq_fields_xfer indexes them
     * unconditionally, so allocate them before any disable branch.
     * Each allocator self-gates its inner buffers by its own dimensions. */
    Alloc_Rdpattern_Buffers( calc_data.steps_total + 1, fpat.nth, fpat.nph );
    Alloc_Crnt_Fstep_Buffers( calc_data.steps_total + 1 );
    Alloc_Nearfield_Fstep_Buffers( calc_data.steps_total + 1 );
    prerender_state_alloc( calc_data.steps_total + 1 );

    /* Feedpoint-port count is known only after EX cards parse; size the
     * per-port impedance array here rather than in the FR-card loop. */
    Alloc_Impedance_Buffers( calc_data.steps_total + 1, Num_Feedpoint_Ports() );

    /* Reset one factorization-health record for every frequency result. */
    mem_array_realloc( &solver_cond, calc_data.steps_total + 1 );
    mem_array_zero( solver_cond );

    /* Owned by the data model, not the freqplots UI: reset the selected
     * excitation port to the first port so a stale index from a prior model
     * cannot index past this model's port span. */
    calc_data.ex_port = 0;

    /* Near-field normalization tracks the NE/NH cards alone. */
    if( isFlagSet(ENABLE_NEAREH) )
    {
      /* nf_dr_norm reads fpat NF fields set by NE/NH cards above; the
       * parent's draw-time near-field resolver scales displacement by it. */
      compute_nf_dr_norm();
    }

    /* Disable radiation pattern plots */
    if( (fpat.nth < 1) || (fpat.nph < 1) || (gnd.ifar == 1) )
    {
      if (!CHILD) pr_notice("Missing or surface-wave RP card: Radiation pattern and gain calculations disabled\n");
      ClearFlag( ENABLE_RDPAT );
    }
    else
    {
      /* Trig tables and edge topology are parent-only: the child has no
       * consumer for trig tables or ff topology. */
      if( !CHILD )
      {
        compute_trig_tables();
        compute_ff_topology();
      }
      SetFlag( ENABLE_RDPAT );
    }

    /* Excitation-dependent geometry: EX-card populates vsorc before this
     * point, so centroid and segment type colors are computed correctly. */
    if( !CHILD )
    {
      compute_excitation_center();
      init_geometry_colors();
    }

    /* Symbol table persists for UI access after file load */
    return( TRUE );
  } /* while( TRUE ) */

  deck_report(DECK_ERROR, DECK_FIELD_NONE, _("Unexpected exit from while loop"));
  return( FALSE );

} /* Read_Commands() */

/*-----------------------------------------------------------------------*/

/* Card text after the mnemonic of the most recent readmn() card whose fields
 * cannot hold it, an SY definition or an unreadable card; "" for any other */
static char raw_text_buffer_cmnd[LINE_LEN];

/* Per-call expression text for each integer and float field parsed by readmn().
 * Populated by parse_field_with_expression(); "" when field is plain numeric. */
static char cmnd_iexprs[4][EXPR_FIELD_LEN];
static char cmnd_fexprs[6][EXPR_FIELD_LEN];

/**
 * readmn_get_raw_text() - return raw card text from the most recent readmn() call
 *
 * Return: the content after the mnemonic of a card whose fields cannot hold
 * it, an SY definition or an unreadable card, or NULL for any other card
 */
const char *
readmn_get_raw_text(void)
{
  return strlen(raw_text_buffer_cmnd) > 0 ? raw_text_buffer_cmnd : NULL;
}

/*-----------------------------------------------------------------------*/

/* readmn_get_field_exprs()
 *
 * Returns expression text arrays populated by the most recent readmn() call.
 * iexprs: 4-element array, one entry per integer field (I1-I4).
 * fexprs: 6-element array, one entry per float field (F1-F6).
 * Each entry holds the original expression text or "" for plain numeric.
 */
void
readmn_get_field_exprs( char iexprs[][EXPR_FIELD_LEN],
    char fexprs[][EXPR_FIELD_LEN] )
{
  int i;

  for( i = 0; i < CMND_NUM_ICOLS; i++ )
    g_strlcpy(iexprs[i], cmnd_iexprs[i], EXPR_FIELD_LEN);

  for( i = 0; i < CMND_NUM_FCOLS; i++ )
    g_strlcpy(fexprs[i], cmnd_fexprs[i], EXPR_FIELD_LEN);
}

/*-----------------------------------------------------------------------*/

/* readmn()
 *
 * Reads the next command card from input_fp into its mnemonic and fields.
 * Returns DECK_READ_OK for a card read, the end of the file reading as an
 * appended EN card; DECK_READ_SKIP for an unreadable card the load's problem
 * list holds; DECK_READ_FAIL for an unreadable card the list holds no entry for
 */
  deck_read_t
readmn( char *mn, int *i1, int *i2, int *i3, int *i4,
    double *f1, double *f2, double *f3,
    double *f4, double *f5, double *f6 )
{
  char
    *line_buf = NULL,
    *startptr = NULL,
    *endptr   = NULL;
  int len, i;
  int nint = 4, nflt = 6;
  int iarr[4] = { 0, 0, 0, 0 };
  double rarr[6] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
  int eof; /* EOF error flag */


  /* Clear return values, expression shadow arrays and raw card text */
  *i1 = *i2 = *i3 = *i4 = 0;
  *f1 = *f2 = *f3 = *f4 = *f5 = *f6 = 0.0;

  for( i = 0; i < 4; i++ )
    cmnd_iexprs[i][0] = '\0';

  for( i = 0; i < 6; i++ )
    cmnd_fexprs[i][0] = '\0';

  raw_text_buffer_cmnd[0] = '\0';

  /* read a line from input file */
  mem_alloc(&line_buf, LINE_LEN);
  if( line_buf == NULL ) return( DECK_READ_FAIL );
  startptr = line_buf;
  eof = Load_Line( line_buf, input_fp );

  /* Capitalize first two characters (mnemonics) */
  if( (line_buf[0] > 0x60) && (line_buf[0] < 0x79) )
    line_buf[0] = (char)toupper( (int)line_buf[0] );
  if( (line_buf[1] > 0x60) && (line_buf[1] < 0x79) )
    line_buf[1] = (char)toupper( (int)line_buf[1] );

  /* Read the end of the file as an appended EN card, so the deck loads */
  if( eof == EOF )
  {
    Strlcpy( mn, "EN", 3 );
    pr_err("command data card error: Unexpected EOF while reading input file - appending EN card\n");
    deck_repair_append( DECK_SECTION_COMMAND, "EN",
        _("Command data card error\n"
          "Unexpected EOF while reading input file\n"
          "Appending a default EN card") );
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* drop inline '!' comment tail before parsing */
  strip_card_comment( line_buf );

  /* get line length */
  len = (int)strlen( line_buf );

  /* abort if card's mnemonic too short or missing */
  if( len < 2 )
  {
    Strlcpy( mn, "XX", 3 );
    pr_err("command data card error: card's mnemonic code too short or missing\n");
    deck_report( DECK_ERROR, DECK_FIELD_NONE,
        _("Command data card error\n"
          "Mnemonic code too short or missing") );
    mem_free(&startptr);
    return( DECK_READ_SKIP );
  }

  /* extract card's mnemonic code */
  Strlcpy( mn, line_buf, 3 );

  /* the PL plot card is not processed; it carries a trailing filename
   * token, so skip field parsing and let the command switch ignore it */
  if( strcmp( mn, "PL" ) == 0 )
  {
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Preserve full line for SY card parsing in command section */
  if( strcmp(mn, "SY") == 0 )
  {
    Strlcpy(raw_text_buffer_cmnd, line_buf + 2, sizeof(raw_text_buffer_cmnd));
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Return if only mnemonic on card */
  if( len == 2 )
  {
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Compatibility with NEC4, comments between data cards */
  if( strncmp(mn, "CM", 2) == 0 )
  {
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Validate characters in command card data; the validator logs the
   * spurious character, the card's problem is listed here, and the card
   * text after the mnemonic stays for its NEC2 editor row */
  if( !validate_card_characters(line_buf, 2, len, "command") )
  {
    deck_report( DECK_ERROR, DECK_FIELD_NONE,
        _("Data card error\n"
          "Spurious character in card") );
    Strlcpy(raw_text_buffer_cmnd, line_buf + 2, sizeof(raw_text_buffer_cmnd));
    mem_free(&startptr);
    return( DECK_READ_SKIP );
  }

  /* Read integers from line with expression support */
  line_buf += 2;
  for( i = 0; i < nint; i++ )
  {
    const char *line_ptr = line_buf;
    double value;
    if( !parse_field_with_expression(&line_ptr, &endptr, &value, _("command data"), cmnd_iexprs[i]) )
    {
      /* The field's errors are listed; the card text stays for its editor row */
      Strlcpy(raw_text_buffer_cmnd, startptr + 2, sizeof(raw_text_buffer_cmnd));
      mem_free(&startptr);
      return( DECK_READ_SKIP );
    }
    iarr[i] = (int)value;
    line_buf = (char *)line_ptr;
    if( *endptr == '\0' ) break;
  } /* for( i = 0; i < nint; i++ ) */

  /* Return if no floats are specified in the card */
  if( *endptr == '\0' )
  {
    *i1= iarr[0];
    *i2= iarr[1];
    *i3= iarr[2];
    *i4= iarr[3];
    *f1= rarr[0];
    *f2= rarr[1];
    *f3= rarr[2];
    *f4= rarr[3];
    *f5= rarr[4];
    *f6= rarr[5];
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* read doubles from line, with expression evaluation support */
  for( i = 0; i < nflt; i++ )
  {
    const char *line_ptr = line_buf;
    if( !parse_field_with_expression(&line_ptr, &endptr, &rarr[i], _("command data"), cmnd_fexprs[i]) )
    {
      /* The field's errors are listed; the card text stays for its editor row */
      Strlcpy(raw_text_buffer_cmnd, startptr + 2, sizeof(raw_text_buffer_cmnd));
      mem_free(&startptr);
      return( DECK_READ_SKIP );
    }
    line_buf = (char *)line_ptr;
    if( *endptr == '\0' ) break;
  } /* for( i = 0; i < nflt; i++ ) */

  /* Return values on normal exit */
  *i1= iarr[0];
  *i2= iarr[1];
  *i3= iarr[2];
  *i4= iarr[3];
  *f1= rarr[0];
  *f2= rarr[1];
  *f3= rarr[2];
  *f4= rarr[3];
  *f5= rarr[4];
  *f6= rarr[5];

  mem_free(&startptr);
  return( DECK_READ_OK );
} /* readmn() */

/*-----------------------------------------------------------------------*/

/* Card text after the mnemonic of the most recent readgm() card whose fields
 * cannot hold it, an SY definition or an unreadable card; "" for any other */
static char raw_text_buffer[LINE_LEN];

/* Per-call expression text for each integer and float field parsed by readgm().
 * Populated by parse_field_with_expression(); "" when field is plain numeric. */
static char geom_iexprs[2][EXPR_FIELD_LEN];
static char geom_fexprs[7][EXPR_FIELD_LEN];

/**
 * readgm_get_raw_text() - return raw card text from the most recent readgm() call
 *
 * Return: the content after the mnemonic of a card whose fields cannot hold
 * it, an SY definition or an unreadable card, or NULL for any other card
 */
const char *
readgm_get_raw_text(void)
{
  return strlen(raw_text_buffer) > 0 ? raw_text_buffer : NULL;
}

/*-----------------------------------------------------------------------*/

/* readgm_get_field_exprs()
 *
 * Returns expression text arrays populated by the most recent readgm() call.
 * iexprs: 2-element array, one entry per integer field (I1, I2).
 * fexprs: 7-element array, one entry per float field (F1-F7).
 * Each entry holds the original expression text or "" for plain numeric.
 */
void
readgm_get_field_exprs( char iexprs[][EXPR_FIELD_LEN],
    char fexprs[][EXPR_FIELD_LEN] )
{
  int i;

  for( i = 0; i < GEOM_NUM_ICOLS; i++ )
    g_strlcpy(iexprs[i], geom_iexprs[i], EXPR_FIELD_LEN);

  for( i = 0; i < GEOM_NUM_FCOLS; i++ )
    g_strlcpy(fexprs[i], geom_fexprs[i], EXPR_FIELD_LEN);
}

/*-----------------------------------------------------------------------*/

/**
 * readgm() - read one geometry card from the deck stream
 * @gm: receives the card's two-letter mnemonic
 * @i1: receives the card's I1 field
 * @i2: receives the card's I2 field
 * @x1: receives the card's F1 field
 * @y1: receives the card's F2 field
 * @z1: receives the card's F3 field
 * @x2: receives the card's F4 field
 * @y2: receives the card's F5 field
 * @z2: receives the card's F6 field
 * @rad: receives the card's F7 field
 *
 * Reads the end of the file as an appended GE card, which ends the geometry
 * section.
 *
 * Return: DECK_READ_OK for a card read; DECK_READ_SKIP for an unreadable card
 * the load's problem list holds, a field expression failing to evaluate among
 * them; DECK_READ_FAIL for an unreadable card the list holds no entry for
 */
  deck_read_t
readgm( char *gm, int *i1, int *i2, double *x1,
    double *y1, double *z1, double *x2,
    double *y2, double *z2, double *rad )
{
  char
    *line_buf = NULL,
    *startptr = NULL,
    *endptr   = NULL;
  int len, i;
  int nint = 2, nflt = 7;
  int iarr[2] = { 0, 0 };
  double rarr[7] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
  int eof; /* EOF error flag */


  /* Clear return values, expression shadow arrays and raw card text */
  *i1 = *i2 = 0;
  *x1 = *y1 = *z1 = *x2 = *y2 = *z2 = *rad = 0.0;

  for( i = 0; i < 2; i++ )
    geom_iexprs[i][0] = '\0';

  for( i = 0; i < 7; i++ )
    geom_fexprs[i][0] = '\0';

  raw_text_buffer[0] = '\0';

  /* read a line from input file */
  mem_alloc(&line_buf, LINE_LEN);
  if( line_buf == NULL ) return( DECK_READ_FAIL );
  startptr = line_buf;
   eof = Load_Line( line_buf, input_fp );

  // For use if you need to pr_debug based on line number.
  readgm_line_count++;

  /* Capitalize first two characters (mnemonics) */
  if( (line_buf[0] > 0x60) && (line_buf[0] < 0x79) )
    line_buf[0] = (char)toupper( (int)line_buf[0] );
  if( (line_buf[1] > 0x60) && (line_buf[1] < 0x79) )
    line_buf[1] = (char)toupper( (int)line_buf[1] );

  /* Read the end of the file as an appended GE card, so the geometry section ends */
  if( eof == EOF )
  {
    Strlcpy( gm, "GE", 3 );
    pr_err("geometry data card error: Unexpected EOF while reading input file - appending GE card\n");
    deck_repair_append( DECK_SECTION_GEOMETRY, "GE",
        _("Geometry data card error\n"
          "Unexpected EOF while reading input file\n"
          "Appending a default GE card") );
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* drop inline '!' comment tail before parsing */
  strip_card_comment( line_buf );

  /* get line length */
  len = (int)strlen( line_buf );

  /* abort if card's mnemonic too short or missing */
  if( len < 2 )
  {
    Strlcpy( gm, "XX", 3 );
    pr_err("geometry data card error: card's mnemonic code too short or missing\n");
    deck_report( DECK_ERROR, DECK_FIELD_NONE,
        _("Geometry data card error\n"
          "Card's mnemonic code too short or missing") );
    mem_free(&startptr);
    return( DECK_READ_SKIP );
  }

  /* extract card's mnemonic code */
  Strlcpy( gm, line_buf, 3 );

  /* Preserve full line for SY card parsing */
  if( strcmp(gm, "SY") == 0 )
  {
    Strlcpy(raw_text_buffer, line_buf + 2, sizeof(raw_text_buffer));
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Return if only mnemonic on card */
  if( len == 2 )
  {
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Compatibility with NEC4,
   * comments between data cards */
  if( strcmp(gm, "CM") == 0 )
  {
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* Validate characters in geometry card data; an unreadable card's text
   * after the mnemonic stays for its NEC2 editor row */
  if( !validate_card_characters(line_buf, 2, len, "geometry") )
  {
    deck_report( DECK_ERROR, DECK_FIELD_NONE,
        _("Data card error\n"
          "Spurious character in card") );
    Strlcpy(raw_text_buffer, line_buf + 2, sizeof(raw_text_buffer));
    mem_free(&startptr);
    return( DECK_READ_SKIP );
  }

  /* read integers from line with expression support */
  line_buf += 2;
  for( i = 0; i < nint; i++ )
  {
    const char *line_ptr = line_buf;
    double value;
    if( !parse_field_with_expression(&line_ptr, &endptr, &value, _("geometry data"), geom_iexprs[i]) )
    {
      /* The field's errors are listed; the card text stays for its editor row */
      Strlcpy(raw_text_buffer, startptr + 2, sizeof(raw_text_buffer));
      mem_free(&startptr);
      return( DECK_READ_SKIP );
    }
    iarr[i] = (int)value;
    line_buf = (char *)line_ptr;
    if( *endptr == '\0' ) break;
  } /* for( i = 0; i < nint; i++ ) */

  /* Return if no floats are specified in the card */
  if( *endptr == '\0' )
  {
    *i1 = iarr[0];
    *i2 = iarr[1];
    *x1 = rarr[0];
    *y1 = rarr[1];
    *z1 = rarr[2];
    *x2 = rarr[3];
    *y2 = rarr[4];
    *z2 = rarr[5];
    *rad= rarr[6];
    mem_free(&startptr);
    return( DECK_READ_OK );
  }

  /* read doubles from line, with expression evaluation support */
  for( i = 0; i < nflt; i++ )
  {
    const char *line_ptr = line_buf;
    if( !parse_field_with_expression(&line_ptr, &endptr, &rarr[i], _("geometry data"), geom_fexprs[i]) )
    {
      /* The field's errors are listed; the card text stays for its editor row */
      Strlcpy(raw_text_buffer, startptr + 2, sizeof(raw_text_buffer));
      mem_free(&startptr);
      return( DECK_READ_SKIP );
    }
    line_buf = (char *)line_ptr;
    if( *endptr == '\0' ) break;
  } /* for( i = 0; i < nflt; i++ ) */

  /* Return values on normal exit */
  *i1  = iarr[0];
  *i2  = iarr[1];
  *x1  = rarr[0];
  *y1  = rarr[1];
  *z1  = rarr[2];
  *x2  = rarr[3];
  *y2  = rarr[4];
  *z2  = rarr[5];
  *rad = rarr[6];

  mem_free(&startptr);
  return( DECK_READ_OK );
} /* readgm() */

/*-----------------------------------------------------------------------*/
