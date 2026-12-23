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
#include "utils.h"
#include "sy_expr.h"
#include "deck/deck_check.h"
#include "deck/deck_problem.h"
#include "deck/deck_text.h"

/* Sweep a deck naming no FR card at this frequency in MHz, the upstream
 * Fortran's initial FMHZ (nec2dx.f) */
static const double freq_default_mhz = CVEL;

// For use if you need to pr_debug based on line number in readgm()
static int readgm_line_count = 0;

/* Check of a wire's length and radius, whose fault rejects the deck */
static const deck_segment_check_t segment_extent_check =
{
  .severity = DECK_ERROR,
  .part     = DECK_PART_EXTENT,
  /* xgettext:c-format */
  .single   = N_("Segment lacks length or radius: %s is %s m long with radius "
    "%s m, both must be above 0 m"),
  /* xgettext:c-format */
  .range    = N_("Segment lacks length or radius: %s are %s m long with radius "
    "%s m, both must be above 0 m"),
  .digits   = { 4, 4 },
};

/* Forward declarations for internal helper functions */
static void parse_sy_card(const char *line_content);
static gboolean validate_card_characters(const char *line_buf, int start_idx, int len);
static gboolean parse_field_with_expression(const char **line_ptr, char **endptr, double *result,
    char *expr_out);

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
  mem_array_free( &step_diags );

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
 * Reads CM comment cards from input file through the CE card, which
 * deck_text_open() inserts when the deck lacks it; a stream ending or
 * holding another card before that CE card reports a defect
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
    /* read a line from input file; deck_text_open() closes the comments
     * with a CE card, so the end of the file reached first is a defect */
    if( Load_Line(line_buf, input_fp) == EOF )
    {
      BUG( "comment reader reached the end of the repaired deck before its CE card\n" );
      return( FALSE );
    }

    /* Capitalize first two characters (mnemonics) */
    if( (line_buf[0] > 0x60) && (line_buf[0] < 0x79) )
      line_buf[0] = (char)toupper( (int)line_buf[0] );
    if( (line_buf[1] > 0x60) && (line_buf[1] < 0x79) )
       line_buf[1] = (char)toupper( (int)line_buf[1] );

    /* Check that comment line is not short; each CM and CE card holds its
     * two-character mnemonic, so a shorter line is a defect */
    if( strlen(line_buf) < 2 )
    {
      BUG( "comment reader read a %zu-character line holding no mnemonic\n",
          strlen(line_buf) );
      return( FALSE );
    }

    /* separate card's id mnemonic */
    Strlcpy( ain, line_buf, sizeof(ain) );

    /* Check for incorrect mnemonic; deck_text_open() writes only CM cards
     * ahead of the CE card, so another mnemonic is a defect */
    if( (strcmp(ain, "CM") != 0) && (strcmp(ain, "CE") != 0) )
    {
      BUG( "comment reader read a %s card among the repaired deck's comments\n", ain );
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

/**
 * card_spurious_char_report() - list a spurious character as an error at the
 * card being read
 * @spurious: the character
 * @column: its 1-based column on the card
 *
 * A byte outside printable ASCII shows as its value, keeping the listed text
 * valid UTF-8.
 */
static void
card_spurious_char_report( char spurious, int column )
{
  gchar shown[8];

  if( g_ascii_isprint(spurious) )
    g_snprintf( shown, sizeof(shown), "'%c'", spurious );
  else
    g_snprintf( shown, sizeof(shown), "0x%02X", (unsigned int)(guchar)spurious );

  deck_report( DECK_ERROR, DECK_FIELD_NONE,
      _("Spurious character %s: column %d, delete it"), shown, column );
}

/*-----------------------------------------------------------------------*/

/**
 * card_name_short_report() - list a line too short to hold a card name as an
 * error at the card being read
 * @length: count of characters the line holds ahead of its inline comment
 */
static void
card_name_short_report( int length )
{
  deck_report( DECK_ERROR, DECK_FIELD_NONE,
      _("Card name incomplete: holds %d of its 2 letters, a line must start "
        "with a card name"), length );
}

/*-----------------------------------------------------------------------*/

/**
 * card_unknown_report() - list a card neither section knows as an error at the
 * card being read
 *
 * The listed problem's card label shows the name.
 */
static void
card_unknown_report( void )
{
  deck_report( DECK_ERROR, DECK_FIELD_NONE,
      _("Card name unknown: xnec2c reads no geometry or command card of this "
        "name") );
}

/*-----------------------------------------------------------------------*/

/* validate_card_characters()
 *
 * Validates characters in NEC2 card data fields
 * Accepts numeric values and expression syntax (for SY card support)
 * Lists the first spurious character it finds as an error at the card being
 * read
 */
static gboolean
validate_card_characters(const char *line_buf, int start_idx, int len)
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
      card_spurious_char_report( line_buf[idx], idx + 1 );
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
 * @source: deck text the accumulated evaluation read, which each problem quotes
 *
 * Lists each message recorded since the sy_errors_begin() its caller opened as
 * one error at the card the deck stream last read, so each expression problem
 * names its own card and the text at fault, then ends that accumulation.
 */
static void
sy_errors_list( const char *source )
{
  gchar **messages = g_strsplit( sy_errors_text(), "\n", -1 );
  int idx;

  /* Each message ends in a newline, which leaves an empty last element */
  for( idx = 0; messages[idx] != NULL; idx++ )
  {
    if( messages[idx][0] == '\0' ) continue;
    deck_report( DECK_ERROR, DECK_FIELD_NONE, _("%s, in \"%s\""),
        messages[idx], source );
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
    char *expr_out)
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
    sy_errors_list( field_buf );

    if( !evaluated )
    {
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

/**
 * sy_override_report() - list the override superseding a symbol the SY card
 * read last defines
 * @name: symbol the card defines
 *
 * An active override, which Symbol Overrides holds and an optimizer run leaves
 * on each symbol it searched, computes in place of the card's value at every
 * load; the information problem names both values, and its activation opens
 * Symbol Overrides at the symbol.
 */
static void
sy_override_report( const char *name )
{
  gdouble override_value, defined_value;

  /* A symbol no active override supersedes computes its card's value */
  if( !sy_get_override(name, &override_value, &defined_value) )
    return;

  deck_report_target( DECK_INFO, DECK_TARGET_SYMBOL_OVERRIDE, name,
      _("Symbol %s overridden: Symbol Overrides sets %g, this card sets %g"),
      name, override_value, defined_value );
}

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
  gchar *definition;
  gboolean defined;

  /* 1-based position on the card of the definition being read */
  int ordinal = 0;

  if( line_content == NULL )
  {
    deck_report( DECK_ERROR, DECK_FIELD_NONE,
        _("Symbol definition missing: the card is empty, must hold name=value") );
    return;
  }

  p = (char *)line_content;

  while( *p != '\0' )
  {
    while( isspace((int)*p) )
      p++;

    if( *p == '\0' )
      break;

    ordinal++;
    eq = strchr(p, '=');
    if( eq == NULL )
    {
      deck_report( DECK_ERROR, DECK_FIELD_NONE,
          _("Symbol definition %d incomplete: holds no =, must be name=value"),
          ordinal );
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
    definition = g_strdup_printf( "%s=%s", name, expr );
    sy_errors_list( definition );
    g_free( definition );

    if( !defined )
    {
      return;
    }

    sy_override_report( name );

    if( comma != NULL )
      p = comma + 1;
    else
      break;
  }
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

/**
 * segment_checks_enabled() - report whether this parse checks its segments
 *
 * Return: TRUE in the parent's parse unless --skip-verify turned the checks
 * off; a forked child's parse leaves them to the parent
 */
  static gboolean
segment_checks_enabled( void )
{
  return( !CHILD && !rc_config.skip_verify_segments );
}

/*-----------------------------------------------------------------------*/

/**
 * card_field_below() - list a geometry card's integer field holding less than
 * its minimum
 * @at: the card holding the field
 * @field: the field
 * @value: the value the field holds
 * @minimum: the least value the field takes
 * @fmt: translated error format naming the field and taking @value, then
 *       @minimum
 *
 * Return: TRUE when @value lies below @minimum, its error listed at @at
 */
  static gboolean
card_field_below( deck_card_t at, deck_field_t field, int value, int minimum,
    const char *fmt )
{
  gboolean below = (value < minimum);

  if( below )
    deck_problem_add( deck_load_problems(), at, DECK_ERROR, field, fmt,
        value, minimum );
  else
  {
    /* The field holds a value its card takes */
  }

  return( below );
}

/*-----------------------------------------------------------------------*/

/**
 * symmetry_fields_below() - list the negative fields of a card reflecting or
 * rotating the structure
 * @at: the GX or GR card
 * @tag_increment: the card's I1 field
 * @copies: the card's I2 field
 * @copies_fmt: translated error format naming what I2 states and taking its
 *              value, then its minimum
 *
 * Return: TRUE when either field is negative, each such field listed
 */
  static gboolean
symmetry_fields_below( deck_card_t at, int tag_increment, int copies,
    const char *copies_fmt )
{
  gboolean tag_below = card_field_below( at, DECK_FIELD_I1, tag_increment, 0,
      /* xgettext:c-format */
      _("Tag increment (ITI) negative: is %d, must be at least %d") );
  gboolean copies_below = card_field_below( at, DECK_FIELD_I2, copies, 0,
      copies_fmt );

  return( tag_below || copies_below );
}

/*-----------------------------------------------------------------------*/

/**
 * patch_first_field_set() - list a patch card's first field holding a value
 * @at: the SP card, or the SC card chained after another patch
 * @value: the value its I1 field holds
 *
 * Return: TRUE when the field NEC-2 leaves blank holds @value, listed at @at
 */
  static gboolean
patch_first_field_set( deck_card_t at, int value )
{
  gboolean set = (value != 0);

  if( set )
    deck_problem_add( deck_load_problems(), at, DECK_ERROR, DECK_FIELD_I1,
        _("First field (I1) not blank: is %d, must be 0 on this card"), value );
  else
  {
    /* The field is blank, or holds the 0 a blank field reads as */
  }

  return( set );
}

/*-----------------------------------------------------------------------*/

/* datagn is the main routine for input of geometry data. */
  static gboolean
datagn( void )
{
  char gm[3];

  int isct, itg, iy=0, iz;
  int ix, i, ns, gm_num; /* geometry card id as a number */
  double rad, xs1, xs2, ys1, ys2, zs1, zs2;
  double x3=0, y3=0, z3=0, x4=0, y4=0, z4=0;
  double xw1, xw2, yw1, yw2, zw1, zw2;
  double dummy;
  deck_card_t card;
  deck_transform_t scale;
  deck_read_t gc_read;

  data.ipsym=0;
  data.n=0;
  data.np=0;
  data.m=0;
  data.mp=0;
  isct=0;

  /* Empty the arrays the previous deck filled, so each element a card creates
   * arrives zeroed and names no element it copies */
  mem_array_realloc( &data.segments, 0 );
  mem_array_realloc( &data.patches, 0 );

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

    /* Pack this card's fields for the checks its case runs */
    deck_card_fields_t fields =
    {
      .iv = { itg, ns },
      .fv = { xw1, yw1, zw1, xw2, yw2, zw2, rad }
    };

    /* identify card id mnemonic */
    for( gm_num = 0; geom_mnemonics[gm_num] != NULL; gm_num++ )
      if( strncmp( gm, geom_mnemonics[gm_num], 2) == 0 )
        break;

    if( gm_num != 9 ) isct=0;

    switch( gm_num )
    {
      case GW: /* "gw" card, generate segment data for straight wire. */
        /* Read the card after the wire ahead of the wire's own checks, so a
         * skipped wire leaves no GC to read as a card of its own: a wire of
         * zero radius continues on its GC card, and one holding a radius
         * takes none */
        gc_read = geometry_continuation_read( "GC", &ix, &iy, &xs1, &ys1, &zs1,
            &dummy, &dummy, &dummy, &dummy );
        switch( gc_read )
        {
          case DECK_READ_OK:
          case DECK_READ_SKIP:
            break;

          case DECK_READ_FAIL:
            return( FALSE );

          case DECK_READ_COUNT:
            BUG("GC read returned DECK_READ_COUNT, which names no read outcome\n");
            return( FALSE );
        }

        if( rad != 0.0)
        {
          /* List a GC card no taper continues, which the read skipped */
          if( gc_read == DECK_READ_OK )
            deck_report( DECK_ERROR, DECK_FIELD_NONE,
                _("GC card unexpected: GW line %d sets radius %g m, a taper "
                  "requires radius 0"), card.line, rad );
          else
          {
            /* No GC card follows the wire */
          }

          xs1=1.0;
          ys1=1.0;
        }
        else if( gc_read == DECK_READ_SKIP )
        {
          deck_problem_add( deck_load_problems(), card,
              DECK_ERROR, DECK_FIELD_F7,
              _("Wire radius (RAD) missing: is 0, must be above 0 unless a "
                "readable GC card follows") );
          continue;
        }
        else
        {
          /* Check the GC card's fields; the look-ahead reads its fields past
           * F3 into dummy */
          deck_card_fields_t taper =
          {
            .iv = { ix, iy },
            .fv = { xs1, ys1, zs1, NAN, NAN, NAN, NAN }
          };
          if( deck_check_card( deck_load_problems(), deck_card_current(),
                &taper ) == DECK_CARD_SKIP )
            continue;

          rad= ys1;
          ys1= pow( (zs1/ys1), (1.0/(ns-1.0)) );
        }

        if( deck_check_card( deck_load_problems(), card, &fields ) == DECK_CARD_SKIP ) continue;
        ns = fields.iv[1];

        wire( xw1, yw1, zw1, xw2, yw2, zw2, rad, xs1, ys1, ns, itg);
        continue;

      /* A GC card reaching its own case followed no wire reading it ahead */
      case GC:
        deck_report( DECK_ERROR, DECK_FIELD_NONE,
            _("GC card unexpected: follows no readable GW card, a taper must "
              "directly follow its wire") );
        continue;

        /* reflect structure along x,y, or z */
        /* axes or rotate to form cylinder.  */
      case GX: /* "gx" card */
        if( symmetry_fields_below( card, itg, ns,
              /* xgettext:c-format */
              _("Reflection digits (I2) negative: is %d, must be at least %d") ) )
          continue;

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
        if( symmetry_fields_below( card, itg, ns,
              /* xgettext:c-format */
              _("Cylinder copy count (I2) negative: is %d, must be at least %d") ) )
          continue;

        ix=-1;
        iz = 0;
        if( !reflc(ix, iy, iz, itg, ns) )
          return( FALSE );
        continue;

      case GS: /* "gs" card, scale structure dimensions by factor xw1 */
        /* Zero tags cover the whole structure */
        scale = (deck_transform_t){ .kind = DECK_TRANSFORM_SCALE, .factor = xw1 };

        if( (itg > 0) && (ns > 0) && (ns >= itg) )
        {
          scale.tags = (deck_span_t){ .first = itg, .last = ns };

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

        deck_card_transform_mark( &scale );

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
            deck_problems_error_free( deck_load_problems() ) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("Structure empty: no card above GE creates a wire or patch, at "
                "least one must") );
          return( FALSE );
        }
        else if( (data.n == 0) && (data.m == 0) )
        {
          return( FALSE );
        }

        /* Verify segment lengths and check for overlapping segments; each
         * fault lists as a problem row, which logs its own console line */
        if( segment_checks_enabled() )
          verify_segments();

        if( !conect(itg) ) return( FALSE );

        gnd.gpflag = itg;

        if( data.n != 0)
        {
          /* Wires of no length or radius, which reject the deck once each card
           * creating one is listed */
          deck_segment_fault_t *faults = NULL;
          gboolean refused = FALSE;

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
              deck_segment_fault_add( &faults, &segment_extent_check, i,
                  (double[]){ data.segments[i].si, data.segments[i].bi } );
              refused = TRUE;
            }

          } /* for( i = 0; i < data.n; i++ ) */

          deck_segment_faults_report( &faults );
          if( refused ) return( FALSE );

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
          gboolean copies_below = card_field_below( card, DECK_FIELD_I2, ns, 0,
              /* xgettext:c-format */
              _("Copy count (NRPT) negative: is %d, must be at least %d") );

          /* A first tag past the integer range rounds to a negative tag */
          gboolean first_tag_outside = (tgf < 0) || (rad < 0.0);

          if( first_tag_outside )
            deck_report( DECK_ERROR, DECK_FIELD_F7,
                _("First tag moved (ITS) out of range: is %g, must be from 0 "
                  "to %d"), rad, G_MAXINT );
          else
          {
            /* ITS rounds to a tag number, or to 0 for the whole structure */
          }

          if( copies_below || first_tag_outside ) continue;
          if( deck_check_card( deck_load_problems(), card, &fields ) == DECK_CARD_SKIP ) continue;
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
              /* ns holds the card's patch shape plus one */
              deck_problem_add( deck_load_problems(), card,
                  DECK_ERROR, DECK_FIELD_NONE,
                  _("SC card missing: patch shape (NS) is %d, so a readable SC "
                    "card must follow"), ns - 1 );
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
          /* Read the card after the arbitrary patch ahead of the patch's own
           * checks, so a skipped patch leaves no SC to read as a card of its
           * own: an arbitrary patch continues on no SC card, whose fields the
           * read discards */
          switch( geometry_continuation_read("SC", &ix, &iy, &dummy, &dummy,
                &dummy, &dummy, &dummy, &dummy, &dummy) )
          {
            case DECK_READ_OK:
              /* ns holds the card's patch shape plus one */
              deck_report( DECK_ERROR, DECK_FIELD_NONE,
                  _("SC card unexpected: SP line %d sets patch shape (NS) %d, "
                    "which takes no SC card"), card.line, ns - 1 );
              break;

            case DECK_READ_SKIP:
              /* No SC card follows the arbitrary patch */
              break;

            case DECK_READ_FAIL:
              return( FALSE );

            case DECK_READ_COUNT:
              BUG("SC read returned DECK_READ_COUNT, which names no read outcome\n");
              return( FALSE );
          }

          xw2= xw2* TORAD;
          yw2= yw2* TORAD;
        }

        if( patch_first_field_set(card, itg) ) continue;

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
                DECK_ERROR, DECK_FIELD_NONE,
                _("SC card missing: an SM surface needs its third corner, so a "
                  "readable SC card must follow") );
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

        {
          gboolean nx_below = card_field_below( card, DECK_FIELD_I1, itg, 1,
              /* xgettext:c-format */
              _("Patch count (NX) too small: is %d, must be at least %d") );
          gboolean ny_below = card_field_below( card, DECK_FIELD_I2, ns, 1,
              /* xgettext:c-format */
              _("Patch count (NY) too small: is %d, must be at least %d") );

          if( nx_below || ny_below ) continue;
        }

        if( !patch(itg, ns, xw1, yw1, zw1, xw2,
            yw2, zw2, x3, y3, z3, x4, y4, z4) )
          return( FALSE );
        continue;

      case GA: /* "ga" card, generate segment data for wire arc */
        if( deck_check_card( deck_load_problems(), card, &fields ) == DECK_CARD_SKIP ) continue;
        ns  = fields.iv[1];
        zw1 = fields.fv[2];
        arc(itg, ns, xw1, yw1, zw1, xw2);
        continue;

      case SC: /* "sc" card */
        if( isct == 0)
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("SC card unexpected: continues no patch above it, only SP "
                "shapes (NS) 1 and 3 chain SC cards") );
          continue;
        }

        ns++;

        {
          gboolean first_field_set = patch_first_field_set( card, itg );

          /* ns holds the card's patch shape plus one */
          gboolean shape_unknown = (ns != 2) && (ns != 4);

          if( shape_unknown )
            deck_report( DECK_ERROR, DECK_FIELD_I2,
                _("Patch shape (NS) unknown: is %d, must be 1 or 3 on a chained "
                  "SC card"), ns - 1 );
          else
          {
            /* The card chains a rectangular or a quadrilateral patch */
          }

          if( first_field_set || shape_unknown ) continue;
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
        if( deck_check_card( deck_load_problems(), card, &fields ) == DECK_CARD_SKIP ) continue;
        ns = fields.iv[1];
        helix( xw1, yw1, zw1, xw2, yw2, zw2, rad, ns, itg);
        continue;

      case GF: /* "gf" card, not supported: its check skips every GF card */
        deck_check_card( deck_load_problems(), card, &fields );
        continue;

      case CT: /* Ignore in-data comments (NEC4 compatibility) */
        deck_report( DECK_WARNING, DECK_FIELD_NONE,
            _("CT comment ignored: xnec2c reads comments from the CM cards above "
              "the geometry") );
        continue;

      case SY_GEOM: /* "sy" card, symbolic variable definition */
        /* SY card handling requires full line content after mnemonic
         * readgm() preserves this in static buffer for SY cards;
         * a failing card lists its problem and is skipped
         */
        parse_sy_card(readgm_get_raw_text());
        continue;

      default: /* error message */

        /* End the section at a command card, which a stream holds where its
         * GE card is missing; deck_text_open() closes the geometry ahead of a
         * deck's first command card.  Skip a card neither section knows */
        if( is_command_mnemonic( gm ) )
        {
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("GE card missing: %s is a command card, the geometry must end "
                "with a GE card"), gm );
          return( FALSE );
        }
        else
        {
          card_unknown_report();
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
    BUG( "symbol table setup failed\n" );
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

  /* Clear the card-presence flags and the near field selection for each
   * parse, so a deck rejected in its geometry section holds no content of
   * the deck it replaces; Read_Commands' card handlers set them */
  ClearFlag( ENABLE_RDPAT | ENABLE_NEAREH | ENABLE_EXCITN );
  fpat.nfeh = 0;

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
  fld->min_freq   = freq_default_mhz;
  fld->max_freq   = freq_default_mhz;
  fld->delta_freq = 0.0;

  if( !CHILD )
    deck_problem_add( deck_load_problems(),
        (deck_card_t){ .section = DECK_SECTION_NONE }, DECK_INFO,
        DECK_FIELD_NONE,
        _("FR card missing: no card sets a frequency, so xnec2c computes %g "
          "MHz, the NEC-2 default"),
        freq_default_mhz );
  else
  {
    /* The parent's load lists the deck's problems */
  }
}

/*------------------------------------------------------------------------*/

/**
 * freq_editor_mhz() - Give the card editors their reference frequency
 *
 * The card editors size segments against the wavelength at this frequency.
 * While no FR card is registered, eg after File->New or a load that never
 * reached the command section, they take the frequency a deck naming no FR
 * card computes at.
 *
 * Return: the last FR card's maximum frequency in MHz, or freq_default_mhz
 * while no FR card is registered.
 */
  double
freq_editor_mhz( void )
{
  double mhz;

  if( calc_data.FR_cards >= 1 )
  {
    mhz = calc_data.freq_loop_data[calc_data.FR_cards - 1].max_freq;
  }
  else
  {
    /* Take the frequency a deck naming no FR card computes at */
    mhz = freq_default_mhz;
  }

  return( mhz );
}

/*------------------------------------------------------------------------*/

/**
 * pattern_theta_ground_clamp() - keep the radiation pattern's theta range over
 * ground at or above the horizon
 * @rp_card: the RP card whose angles the pattern holds
 *
 * Over ground a theta start past the horizon lists an error at @rp_card, and a
 * range ending past it computes up to the horizon, listing a warning; free
 * space and a range within the horizon compute as typed.
 */
  static void
pattern_theta_ground_clamp( deck_card_t rp_card )
{
  double theta_last = fpat.thets + (double)(fpat.nth - 1) * fpat.dth;

  /* Free space, or a range wholly at or above the horizon, computes as typed */
  if( (gnd.ksymp != 2) ||
      (!dl_fgt(fpat.thets, THETA_GROUND_MAX_DEG) &&
       !dl_fgt(theta_last, THETA_GROUND_MAX_DEG)) )
    return;

  if( dl_fgt(fpat.thets, THETA_GROUND_MAX_DEG) )
  {
    deck_problem_add( deck_load_problems(), rp_card, DECK_ERROR, DECK_FIELD_F1,
        _("Theta start (THETS) too large: is %g°, must be at most %g° over "
          "ground"), fpat.thets, THETA_GROUND_MAX_DEG );
  }
  else
  {
    /* The start lies at or above the horizon and the range ends past it, so
     * its increment is positive: keep the angles up to the horizon */
    fpat.nth = (int)floor( (THETA_GROUND_MAX_DEG + DL_EPS - fpat.thets) / fpat.dth ) + 1;
    deck_problem_add( deck_load_problems(), rp_card, DECK_WARNING, DECK_FIELD_I2,
        _("Theta range too large: ends at %g°, expected at most %g° over "
          "ground, so xnec2c drops the rest"),
        theta_last, THETA_GROUND_MAX_DEG );
  }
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
  char ain[3];
  double tmp1, tmp2, tmp3, tmp4, tmp5, tmp6;
  int
    itmp1, itmp2, itmp3, itmp4,
    ain_num;   /* My addition, ain mnemonic as a number */

  /* RP card whose angles the pattern holds, for the theta check */
  deck_card_t rp_card = { .section = DECK_SECTION_NONE };

  /* Initializations etc from original fortran code, matrix parameters first */
  if( matpar.imat == 0)
  {
    netcx.neq  = data.n+2*data.m;
    netcx.neq2 = 0;
  }

  /* default values for input parameters and flags */
  calc_data.rkh = 1.0;
  calc_data.iexk = 0;
  calc_data.iped = 0;
  calc_data.freq_mhz = CVEL;
  fpat.dth   = 0.0;
  fpat.thets = 0.0;
  fpat.ixtyp = 0;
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

    /* Pack this card's fields for the checks its case runs */
    deck_card_fields_t fields =
    {
      .iv = { itmp1, itmp2, itmp3, itmp4 },
      .fv = { tmp1, tmp2, tmp3, tmp4, tmp5, tmp6, NAN }
    };

    /* identify command card id mnemonic */
    ain_num = cmnd_mnemonic_num( ain );

    /* take action according to card id mnemonic */
    switch( ain_num )
    {
      case CM: /* deck_text_open() moves every CM card into the comments */
        BUG( "CM card at deck line %d reached the command parser\n",
            deck_card_current().line );
        continue;

      /* CP requests an auxiliary maximum-coupling and isolation report
       * between antenna feed segments. The reference computes it after
       * the solve, reading only the solved current vector and source
       * voltage; it feeds nothing back into the matrix fill, current
       * solution, impedance, gain, or radiation pattern. Ignoring it
       * omits that report alone and leaves every solved quantity intact. */
      case CP: /* "cp" card ignored, maximum coupling between antennas */
        if( deck_check_tag_refs( deck_load_problems(), deck_card_current(),
              &fields ) == DECK_CARD_SKIP )
          continue;
        deck_report( DECK_WARNING, DECK_FIELD_NONE,
            _("CP card unsupported: xnec2c computes no antenna coupling, remove "
              "the card") );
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
        /* Skip a voltage source naming a segment no wire carries, ahead of
         * the card's first write */
        if( deck_check_tag_refs( deck_load_problems(), deck_card_current(),
              &fields ) == DECK_CARD_SKIP )
          continue;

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
            deck_report( DECK_INFO, DECK_FIELD_NONE,
                _("FR card repeated: an earlier FR card sweeps the same steps "
                  "from %g MHz, so xnec2c skips this one"), tmp1 );
          else
          {
            /* The parent's load lists the deck's problems */
          }
          continue;
        }

        /* The child sweeps one step per card and leaves the rest of the
         * stepping unread; the parent checks the card before it registers, so
         * a card failing its range check changes no frequency state, and
         * sweeps the stepping of its checked fields, which run a range given
         * high to low from its low end */
        deck_fr_stepping_t stepping =
        {
          .card_steps = 1,
          .ifreq      = itmp1,
          .freq_steps = 1,
          .delta_freq = NAN
        };
        if( !CHILD )
        {
          if( deck_check_card( deck_load_problems(), deck_card_current(),
                &fields ) == DECK_CARD_SKIP )
            continue;

          stepping = deck_fr_stepping( &fields );
        }

        freq_loop_data_t *fld = freq_card_append( stepping.card_steps );

        /* Store raw card identity before the child skips per-card math so the
         * duplicate scan sees identical signatures in both processes */
        fld->sig = (fr_card_sig_t){ .type = itmp1, .nsteps = itmp2,
                                    .flo = tmp1, .fhi = tmp2 };

        if( CHILD ) continue;

        /* Per FR card data */
        fld->ifreq      = stepping.ifreq;
        fld->min_freq   = fields.fv[0];
        fld->max_freq   = stepping.max_freq;
        fld->freq_steps = stepping.freq_steps;
        fld->delta_freq = stepping.delta_freq;

        /* Data from first FR card only used here */
        if( calc_data.FR_cards == 1 )
        {
          calc_data.freq_mhz = fields.fv[0];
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
            /* Only a GE card the deck holds sets a ground, so it has a line */
            deck_report(DECK_ERROR, DECK_FIELD_I1,
                _("Ground mismatch: GE line %d sets a ground, this GN card sets "
                  "free space (IPERF -1)"),
                deck_card_last(DECK_SECTION_GEOMETRY, "GE").line);
            continue;
        }

        /* Skip a card placing radial wires over a Sommerfeld ground */
        if( deck_check_card( deck_load_problems(), deck_card_current(),
              &fields ) == DECK_CARD_SKIP )
          continue;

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

          /* Skip a card naming a load type NEC2 defines no load for, and load
           * the tag step range as its check runs it forwards; an I4 of 0 ends
           * the range at I3 */
          if( deck_check_card( deck_load_problems(), deck_card_current(),
                &fields ) == DECK_CARD_SKIP )
            continue;

          /* Skip a load naming a segment no wire carries, over the range its
           * check above leaves */
          if( deck_check_tag_refs( deck_load_problems(), deck_card_current(),
                &fields ) == DECK_CARD_SKIP )
            continue;
          itmp3 = fields.iv[2];
          itmp4 = fields.iv[3];
          if( itmp4 == 0) itmp4= itmp3;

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
            if( itmp3 == 0 ) /* All segs of tag loaded */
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
          if( deck_check_card( deck_load_problems(), deck_card_current(),
                &fields ) == DECK_CARD_SKIP )
            continue;

          if( deck_check_tag_refs( deck_load_problems(), deck_card_current(),
                &fields ) == DECK_CARD_SKIP )
            continue;

          if( ((iseg1 = isegno(itmp1, itmp2)) < 0) ||
              ((iseg2 = isegno(itmp3, itmp4)) < 0) )
          {
            /* deck_check_tag_refs() accepts a card once both its ends name a
             * segment */
            BUG( "%s card passed its tag checks, but tag %d segment %d or tag %d "
                "segment %d names no segment\n", ain, itmp1, itmp2, itmp3, itmp4 );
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
        if( deck_check_tag_refs( deck_load_problems(), deck_card_current(),
              &fields ) == DECK_CARD_SKIP )
          continue;
        deck_report( DECK_WARNING, DECK_FIELD_NONE,
            _("%s card unsupported: xnec2c writes no printed report, remove the "
              "card"), ain );
        continue; /* continue card input loop */

      case PL: /* "pl" plot card ignored, plotting to file not supported */
        deck_report( DECK_WARNING, DECK_FIELD_NONE,
            _("PL card unsupported: xnec2c writes no NEC-2 plot file, remove the "
              "card") );
        continue; /* continue card input loop */

      case RP: /* "rp" card, standard observation angle parameters */
        /* Skip a card requesting the surface wave option, and read the angle
         * counts its check raised to at least one */
        if( deck_check_card( deck_load_problems(), deck_card_current(),
              &fields ) == DECK_CARD_SKIP )
          continue;
        itmp2 = fields.iv[1];
        itmp3 = fields.iv[2];

        /* Hold the card for the theta check once the whole deck is read */
        rp_card = deck_card_current();

        gnd.ifar = itmp1;
        fpat.nth = itmp2;
        fpat.nph = itmp3;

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
          deck_report( DECK_ERROR, DECK_FIELD_NONE,
              _("%s card misplaced: stands among the command cards, must stand "
                "above the GE card"), ain );
        else
          card_unknown_report();
        continue;
    } /* switch( ain_num ) */

    /* Over ground, keep the pattern's theta range at or above the horizon
     * once every RP and GN card is read, whichever came first */
    pattern_theta_ground_clamp( rp_card );

    /* Match the upstream Fortran, which enters the frequency loop with NFRQ
     * of 1 at FMHZ of CVEL when a deck carries no FR card.  Register that
     * default before the per-step arrays below size themselves. */
    if( calc_data.FR_cards == 0 )
      freq_default_card();

    /* Judge segments by this deck's kernel and highest frequency, known once
     * its EK and FR cards are read */
    if( segment_checks_enabled() )
      verify_segment_limits();
    else
    {
      /* A forked child's parse and a --skip-verify parse leave segments unchecked */
    }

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

    /* Reset one record of computation errors and warnings for every frequency
     * result. */
    mem_array_realloc( &step_diags, calc_data.steps_total + 1 );
    mem_array_zero( step_diags );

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

  /* Read a stream ending inside the command section as an appended EN card,
   * so the deck loads; deck_text_open() closes every deck it opens with an
   * EN card */
  if( eof == EOF )
  {
    Strlcpy( mn, "EN", 3 );
    deck_repair_append( DECK_SECTION_COMMAND, "EN",
        _("EN card added: the deck ended inside the command section") );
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
    card_name_short_report( len );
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

  /* Validate characters in command card data; the validator lists the
   * card's problem, and the card text after the mnemonic stays for its NEC2
   * editor row */
  if( !validate_card_characters(line_buf, 2, len) )
  {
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
    if( !parse_field_with_expression(&line_ptr, &endptr, &value, cmnd_iexprs[i]) )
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
    if( !parse_field_with_expression(&line_ptr, &endptr, &rarr[i], cmnd_fexprs[i]) )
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

  /* Read a stream ending inside the geometry section as an appended GE card,
   * so the section ends; deck_text_open() closes the geometry of every deck
   * it opens with a GE card */
  if( eof == EOF )
  {
    Strlcpy( gm, "GE", 3 );
    deck_repair_append( DECK_SECTION_GEOMETRY, "GE",
        _("GE card added: the deck ended inside the geometry section") );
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
    card_name_short_report( len );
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

  /* Validate characters in geometry card data; an unreadable card's text
   * after the mnemonic stays for its NEC2 editor row */
  if( !validate_card_characters(line_buf, 2, len) )
  {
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
    if( !parse_field_with_expression(&line_ptr, &endptr, &value, geom_iexprs[i]) )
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
    if( !parse_field_with_expression(&line_ptr, &endptr, &rarr[i], geom_fexprs[i]) )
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
