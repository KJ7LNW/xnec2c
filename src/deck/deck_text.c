/*
 * deck_text.c - open the input deck and index its cards
 *
 * The card table maps each stream offset the parser reaches to the card it
 * last read, so a problem the parser reports names that card's section,
 * NEC2 editor row and physical line.
 */

#include <errno.h>
#include <stdarg.h>
#include "deck_text.h"
#include "../shared.h"
#include "../utils.h"

/* One card of the open deck: the offset Load_Line() leaves after reading it,
 * the card's position in the deck and the NEC2 editor, and where the
 * structure stood when the geometry parser read the card */
typedef struct
{
  long        end;
  deck_card_t card;

  /* Index of the first segment and patch the card adds; -1 for a card the
   * geometry parser has not read at its loop */
  int         first[DECK_ELEMENT_COUNT];
} deck_card_row_t;

/* A section's closing mnemonic and the section the following card opens */
typedef struct
{
  const char     *close;
  deck_section_t  next;
} deck_section_end_t;

/* CE closes the comments and GE the geometry; cards after EN stay in the
 * command section, where the parser stops reading */
static const deck_section_end_t section_ends[DECK_SECTION_COUNT] =
{
  [DECK_SECTION_COMMENT]  = { .close = "CE", .next = DECK_SECTION_GEOMETRY },
  [DECK_SECTION_GEOMETRY] = { .close = "GE", .next = DECK_SECTION_COMMAND  },
  [DECK_SECTION_COMMAND]  = { .close = NULL, .next = DECK_SECTION_COMMAND  },
};

/* Cards of the deck input_fp holds, in stream order; a managed array */
static deck_card_row_t *card_rows;

/**
 * deck_card_takes_row() - report whether the NEC2 editor lists a row for a card
 * @card: card with its section and mnemonic set
 *
 * The geometry and command lists skip in-data CM comments.
 *
 * Return: TRUE when the card's section list holds a row for it
 */
static gboolean
deck_card_takes_row( const deck_card_t *card )
{
  return( (card->section == DECK_SECTION_COMMENT) ||
      (strcmp(card->mnemonic, "CM") != 0) );
}

/**
 * deck_section_after() - name the section of the card following a card
 * @card: card with its section and mnemonic set
 *
 * Return: the next section when @card closes its own, else @card's section
 */
static deck_section_t
deck_section_after( const deck_card_t *card )
{
  const deck_section_end_t *end = &section_ends[card->section];

  return( ((end->close != NULL) && (strcmp(card->mnemonic, end->close) == 0))
      ? end->next : card->section );
}

/**
 * deck_card_row_init() - start a card table row no geometry pass has marked
 * @end: offset Load_Line() leaves after reading the card
 * @section: section the card belongs to
 *
 * Return: the row, its structure element starts unmarked
 */
static deck_card_row_t
deck_card_row_init( long end, deck_section_t section )
{
  deck_card_row_t row =
  {
    .end          = end,
    .card.section = section,
    .first        = { [DECK_ELEMENT_SEGMENT] = -1, [DECK_ELEMENT_PATCH] = -1 },
  };

  return( row );
}

/**
 * deck_card_rows_scan() - record each card's end offset, section and row
 * @fp: deck stream positioned at its start
 *
 * Reads the cards through Load_Line(), the reader every deck section uses,
 * so each recorded end is an offset the parser reaches after that card.
 */
static void
deck_card_rows_scan( FILE *fp )
{
  char buff[LINE_LEN + 1];
  int section_rows[DECK_SECTION_COUNT] = { 0 };
  deck_section_t section = DECK_SECTION_COMMENT;
  int count;

  mem_array_free( &card_rows );

  /* Each Load_Line() call reads one card until it returns EOF */
  while( Load_Line(buff, fp) != EOF )
  {
    deck_card_row_t row = deck_card_row_init( ftell(fp), section );

    /* Capitalize the mnemonic, as the section readers compare it */
    row.card.mnemonic[0] = g_ascii_toupper( buff[0] );
    row.card.mnemonic[1] = g_ascii_toupper( buff[1] );

    /* Number the card among the rows of its section's editor list */
    if( deck_card_takes_row(&row.card) )
      row.card.row = section_rows[section]++;
    else
      row.card.row = -1;

    count = mem_array_count( card_rows );
    mem_array_realloc( &card_rows, count + 1 );
    card_rows[count] = row;

    section = deck_section_after( &row.card );
  }
}

/**
 * deck_card_lines_number() - give each recorded card its physical line
 * @fp: deck stream the card rows were scanned from
 *
 * A line break is a CR, or an LF not following a CR, so LF, CRLF and CR
 * decks number alike.  A card's line is one past the breaks before its last
 * consumed byte: Load_Line() consumes the terminator ending the card's line,
 * and none at the end of the file.
 */
static void
deck_card_lines_number( FILE *fp )
{
  int breaks = 0, prev = EOF, chr, idx;
  gboolean broke = FALSE;
  long pos = 0;

  rewind( fp );
  for( idx = 0; idx < mem_array_count(card_rows); idx++ )
  {
    while( pos < card_rows[idx].end )
    {
      chr = fgetc( fp );
      broke = (chr == CR) || ((chr == LF) && (prev != CR));
      breaks += broke ? 1 : 0;
      prev = chr;
      pos++;
    }

    card_rows[idx].card.line = breaks - (broke ? 1 : 0) + 1;
  }
}

/**
 * deck_text_open() - open the input deck and index its cards
 * @path: deck file path
 *
 * Opens input_fp on @path, records each card's stream end, section, NEC2
 * editor row and physical line, then rewinds input_fp for the parser.
 *
 * Return: TRUE when the deck opened, FALSE once Open_File() reported failure
 */
gboolean
deck_text_open( char *path )
{
  if( !Open_File(&input_fp, path, "r") )
    return( FALSE );

  deck_card_rows_scan( input_fp );
  deck_card_lines_number( input_fp );
  rewind( input_fp );

  return( TRUE );
}

/**
 * deck_card_current_index() - find the card table row the parser read last
 *
 * Return: the index of the row whose end is the last at or before input_fp's
 * position; -1 when no deck is open or no card is read
 */
static int
deck_card_current_index( void )
{
  long pos;
  int idx;

  /* No deck is open */
  if( input_fp == NULL )
    return( -1 );

  pos = ftell( input_fp );
  idx = mem_array_count( card_rows );
  while( (idx > 0) && (card_rows[idx - 1].end > pos) )
    idx--;

  return( idx - 1 );
}

/**
 * deck_card_current() - name the card the parser read last
 *
 * Return: the card whose end is the last at or before input_fp's position;
 * a card of section DECK_SECTION_NONE when no deck is open or no card is read
 */
deck_card_t
deck_card_current( void )
{
  deck_card_t none = { .section = DECK_SECTION_NONE };
  int idx = deck_card_current_index();

  return( (idx >= 0) ? card_rows[idx].card : none );
}

/**
 * deck_card_unread() - return the card the parser read last to the deck stream
 *
 * Positions input_fp at the end of the card before it, so the next read reads
 * the card again and deck_card_current() names the card before it.
 *
 * Return: TRUE when input_fp stands at the card; FALSE after a reported defect
 */
gboolean
deck_card_unread( void )
{
  int idx = deck_card_current_index();
  gboolean unread = FALSE;

  /* The geometry parser returns a card it has just read to the stream the
   * card table indexes, so either failure marks a defect */
  if( idx < 0 )
    BUG( "no card read to return to the deck stream\n" );
  else if( fseek(input_fp, (idx > 0) ? card_rows[idx - 1].end : 0, SEEK_SET) != 0 )
    BUG( "deck stream seek back to card %d failed: %s\n", idx, strerror(errno) );
  else
    unread = TRUE;

  return( unread );
}

/**
 * deck_card_elements_mark() - record the structure's size at the geometry card read last
 * @segments: wire segments the structure holds before the card adds its own
 * @patches: surface patches the structure holds before the card adds its own
 *
 * Marks the card the parser read last, so deck_card_of_element() names the
 * card that added a segment or patch.
 */
void
deck_card_elements_mark( int segments, int patches )
{
  int idx = deck_card_current_index();

  /* The geometry parser marks a card it has just read */
  if( idx < 0 )
  {
    BUG( "no card read to mark at segment %d, patch %d\n", segments, patches );
  }
  else
  {
    card_rows[idx].first[DECK_ELEMENT_SEGMENT] = segments;
    card_rows[idx].first[DECK_ELEMENT_PATCH] = patches;
  }
}

/**
 * deck_card_of_element() - name the geometry card that added a structure element
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element among its kind
 *
 * Return: the last marked card whose structure began at or before @index; a
 * card of section DECK_SECTION_NONE when no marked card added the element
 */
deck_card_t
deck_card_of_element( deck_element_t kind, int index )
{
  deck_card_t none = { .section = DECK_SECTION_NONE };
  int idx = mem_array_count( card_rows );

  /* Skip the cards read after the element's card and the cards no pass marked */
  while( (idx > 0) && !((card_rows[idx - 1].first[kind] >= 0) &&
        (card_rows[idx - 1].first[kind] <= index)) )
    idx--;

  return( (idx > 0) ? card_rows[idx - 1].card : none );
}

/**
 * deck_card_appended_holds() - report whether a repair appended a card
 * @section: section the repair ended
 * @mnemonic: mnemonic of the appended card
 *
 * Return: TRUE when the card table holds a card of @mnemonic in @section
 * carrying no physical line, as an appended card does
 */
static gboolean
deck_card_appended_holds( deck_section_t section, const char *mnemonic )
{
  int idx = mem_array_count( card_rows );

  while( (idx > 0) &&
      !((card_rows[idx - 1].card.line == 0) &&
        (card_rows[idx - 1].card.section == section) &&
        (strcmp(card_rows[idx - 1].card.mnemonic, mnemonic) == 0)) )
    idx--;

  return( idx > 0 );
}

/**
 * deck_repair_append() - append a card at the deck's end and log the repair
 * @section: section the repair ends
 * @mnemonic: mnemonic of the appended card
 * @fmt: printf-style repair log format, translated by the caller
 * @...: arguments matching @fmt
 *
 * Records the card on the editor row after its section's last listed card,
 * carrying no physical line and ending at input_fp's position, so the card
 * table describes the repaired deck the parser reads.
 */
void
deck_repair_append( deck_section_t section, const char *mnemonic,
    const char *fmt, ... )
{
  deck_card_row_t row;
  int count = mem_array_count( card_rows );
  va_list args;
  gchar *text;
  int idx;

  /* No deck is open after a failed open, which Open_File() reported */
  if( input_fp == NULL )
    return;

  /* The NEC2 editor's re-listing of the deck reaches its end again, after
   * the open's first read appended the card and logged the repair */
  if( deck_card_appended_holds(section, mnemonic) )
    return;

  row = deck_card_row_init( ftell(input_fp), section );
  for( idx = 0; idx < count; idx++ )
    row.card.row = ((card_rows[idx].card.section == section) &&
        (card_rows[idx].card.row >= row.card.row))
      ? card_rows[idx].card.row + 1 : row.card.row;

  g_strlcpy( row.card.mnemonic, mnemonic, sizeof(row.card.mnemonic) );
  mem_array_realloc( &card_rows, count + 1 );
  card_rows[count] = row;

  va_start( args, fmt );
  text = g_strdup_vprintf( fmt, args );
  va_end( args );

  deck_repair_log( row.card, "%s", text );
  g_free( text );
}

/**
 * deck_card_table_free() - release the card table at teardown
 */
void
deck_card_table_free( void )
{
  mem_array_free( &card_rows );
}
