/*
 * deck_text.c - open the repaired input deck and index its cards
 *
 * The deck opens as a memory stream holding its cards as the parser reads
 * them, its CM cards gathered ahead of its CE card and each section closed by
 * its CE, GE or EN card.  The card table maps each stream offset the parser
 * reaches to the card it last read, so a problem the parser reports names that
 * card's section, NEC2 editor row and physical line.
 */

#include <errno.h>
#include <stdarg.h>
#include "deck_mnemonic.h"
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

  /* Index of the first segment and patch the card adds, by location kind; -1
   * for a card the geometry parser has not read at its loop */
  int         first[DECK_LOCUS_COUNT];

  /* What the card changes in place among the elements of earlier cards */
  deck_transform_t transform;

  /* Tag each segment held ahead of a card adding an increment to tags, by
   * segment index; a managed array, NULL for any other card */
  int        *tags;
} deck_card_row_t;

/* One card in the chain that built a structure element: the card creating it,
 * or one copying, moving or scaling it */
typedef struct
{
  /* card_rows[] index of the card; -1 ahead of the creating card */
  int row;

  /* 0-based index among its kind of the element the card made or changed */
  int index;
} deck_element_step_t;

/* Test of a card in the chain that built the element at a structure location */
typedef gboolean (*deck_card_test_t)( deck_locus_t locus, int row );

/* One card of the deck file: its text as Load_Line() returns it, the offset
 * Load_Line() leaves after reading it, its physical line and its capitalized
 * mnemonic */
typedef struct
{
  const char *text;
  long        end;
  int         line;
  char        mnemonic[3];
} deck_file_card_t;

/* A section's closing mnemonic and the section the following card opens */
typedef struct
{
  const char     *close;
  deck_section_t  next;
} deck_section_end_t;

/* Part of its elements a geometry card sets, or of its field points a near
 * field card sets, and the card field holding it */
typedef struct
{
  const char          *mnemonic;
  deck_element_part_t  part;
  deck_field_t         field;
} deck_element_part_field_t;

/* Card a problem at one kind of structure location lists at */
typedef struct
{
  /* The deck's last card of the mnemonic in the section; a kind naming no
   * mnemonic lists at the geometry card that set its element's faulty part */
  deck_section_t  section;
  const char     *mnemonic;

  /* The location's index names a wire segment */
  gboolean        segment;
} deck_locus_kind_row_t;

/* Range of segments one check lists as one problem */
struct deck_segment_fault
{
  const deck_segment_check_t *check;

  deck_segment_span_t         span;

  /* Segments the range fails against; positions 0 when the check compares no
   * pairs */
  deck_segment_span_t         partner;

  deck_value_range_t          values[DECK_SEGMENT_CHECK_VALUES];
};

/* CE closes the comments, GE the geometry and EN the commands; cards after
 * EN stay in the command section, where the parser stops reading */
static const deck_section_end_t section_ends[DECK_SECTION_COUNT] =
{
  [DECK_SECTION_COMMENT]  = { .close = "CE", .next = DECK_SECTION_GEOMETRY },
  [DECK_SECTION_GEOMETRY] = { .close = "GE", .next = DECK_SECTION_COMMAND  },
  [DECK_SECTION_COMMAND]  = { .close = "EN", .next = DECK_SECTION_COMMAND  },
};

/* Parts each card sets and the field holding each, ended by a row naming no
 * mnemonic and no field; a card copying, moving or scaling an element leaves
 * each part no row names as an earlier card set it.
 * The position field is the first end's or corner's X on GW, SP and SM cards,
 * the first end's angle on GA, the length on GH, the X translation on GM, and
 * on NE and NH the first field point's X or radius; GX and GR place their
 * copies through no field of their own.
 * The length and subdivision fields are the segment count of GW, GA and GH,
 * and their extent field is their position field.  A GS card scales length and
 * radius alike, which leaves the subdivision, through its scale factor */
static const deck_element_part_field_t element_part_fields[] =
{
  { .mnemonic = "GW", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "GA", .part = DECK_PART_POSITION, .field = DECK_FIELD_F2 },
  { .mnemonic = "GH", .part = DECK_PART_POSITION, .field = DECK_FIELD_F2 },
  { .mnemonic = "GM", .part = DECK_PART_POSITION, .field = DECK_FIELD_F4 },
  { .mnemonic = "GS", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "GX", .part = DECK_PART_POSITION, .field = DECK_FIELD_NONE },
  { .mnemonic = "GR", .part = DECK_PART_POSITION, .field = DECK_FIELD_NONE },
  { .mnemonic = "SP", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "SM", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "NE", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "NH", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "GW", .part = DECK_PART_LENGTH, .field = DECK_FIELD_I2 },
  { .mnemonic = "GA", .part = DECK_PART_LENGTH, .field = DECK_FIELD_I2 },
  { .mnemonic = "GH", .part = DECK_PART_LENGTH, .field = DECK_FIELD_I2 },
  { .mnemonic = "GS", .part = DECK_PART_LENGTH, .field = DECK_FIELD_F1 },
  { .mnemonic = "GW", .part = DECK_PART_SUBDIVISION, .field = DECK_FIELD_I2 },
  { .mnemonic = "GA", .part = DECK_PART_SUBDIVISION, .field = DECK_FIELD_I2 },
  { .mnemonic = "GH", .part = DECK_PART_SUBDIVISION, .field = DECK_FIELD_I2 },
  { .mnemonic = "GW", .part = DECK_PART_EXTENT, .field = DECK_FIELD_F1 },
  { .mnemonic = "GA", .part = DECK_PART_EXTENT, .field = DECK_FIELD_F2 },
  { .mnemonic = "GH", .part = DECK_PART_EXTENT, .field = DECK_FIELD_F2 },
  { .mnemonic = "GS", .part = DECK_PART_EXTENT, .field = DECK_FIELD_F1 },
  { .mnemonic = NULL, .field = DECK_FIELD_NONE }
};

/* Card each kind of structure location lists at: the GE card closes the
 * structure, and the last GN, RP, NE and NH cards set the ground, the pattern
 * and the near fields a sweep computes */
static const deck_locus_kind_row_t locus_kinds[DECK_LOCUS_COUNT] =
{
  [DECK_LOCUS_STRUCTURE] = { .section = DECK_SECTION_GEOMETRY, .mnemonic = "GE" },
  [DECK_LOCUS_SEGMENT]   = { .section = DECK_SECTION_GEOMETRY, .segment = TRUE },
  [DECK_LOCUS_PATCH]     = { .section = DECK_SECTION_GEOMETRY },
  [DECK_LOCUS_GROUND]    = { .section = DECK_SECTION_COMMAND, .mnemonic = "GN" },
  [DECK_LOCUS_PATTERN]   = { .section = DECK_SECTION_COMMAND, .mnemonic = "RP" },
  [DECK_LOCUS_NEAR_E]    = { .section = DECK_SECTION_COMMAND, .mnemonic = "NE",
    .segment = TRUE },
  [DECK_LOCUS_NEAR_H]    = { .section = DECK_SECTION_COMMAND, .mnemonic = "NH",
    .segment = TRUE },
};

/* Cards of the deck input_fp holds, in stream order; a managed array */
static deck_card_row_t *card_rows;

/**
 * deck_section_after() - name the section of the card following a card
 * @section: section the card belongs to
 * @mnemonic: the card's capitalized mnemonic
 *
 * Return: the next section when the card closes @section, else @section
 */
static deck_section_t
deck_section_after( deck_section_t section, const char *mnemonic )
{
  const deck_section_end_t *end = &section_ends[section];

  return( (strcmp(mnemonic, end->close) == 0) ? end->next : section );
}

/**
 * deck_card_row_init() - start a card table row no geometry pass has marked
 * @end: offset Load_Line() leaves after reading the card
 * @section: section the card belongs to
 *
 * Numbers the card by the card table position its append takes.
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
    .card.number  = mem_array_count( card_rows ) + 1,
    .first        = { [DECK_LOCUS_SEGMENT] = -1, [DECK_LOCUS_PATCH] = -1 },
  };

  return( row );
}

/**
 * deck_file_card_is_cm() - report whether a deck file card is a CM comment card
 * @card: the card
 *
 * Return: TRUE for a CM card
 */
static gboolean
deck_file_card_is_cm( const deck_file_card_t *card )
{
  return( strcmp(card->mnemonic, "CM") == 0 );
}

/**
 * deck_file_cards_read() - read each card of a deck file
 * @fp: deck file stream positioned at its start
 *
 * Reads the cards through Load_Line(), the reader every deck section uses,
 * recording each card's text, the offset Load_Line() leaves after reading it
 * and its capitalized mnemonic.
 *
 * Return: the cards in file order, a managed array released through
 * deck_file_cards_free(); NULL for a deck holding no card
 */
static deck_file_card_t *
deck_file_cards_read( FILE *fp )
{
  char buff[LINE_LEN + 1];
  deck_file_card_t *cards = NULL;
  int count;

  /* Each Load_Line() call reads one card until it returns EOF */
  while( Load_Line(buff, fp) != EOF )
  {
    count = mem_array_count( cards );
    mem_array_realloc( &cards, count + 1 );
    cards[count].text = mem_strdup( buff );
    cards[count].end = ftell( fp );

    /* Capitalize the mnemonic, as the section readers compare it */
    cards[count].mnemonic[0] = g_ascii_toupper( buff[0] );
    cards[count].mnemonic[1] = g_ascii_toupper( buff[1] );
  }

  return( cards );
}

/**
 * deck_file_cards_number() - give each card of a deck file its physical line
 * @fp: deck file stream the cards were read from
 * @cards: the cards, each holding its end offset
 *
 * A line break is a CR, or an LF not following a CR, so LF, CRLF and CR
 * decks number alike.  A card's line is one past the breaks before its last
 * consumed byte: Load_Line() consumes the terminator ending the card's line,
 * and none at the end of the file.
 */
static void
deck_file_cards_number( FILE *fp, deck_file_card_t *cards )
{
  int breaks = 0, prev = EOF, chr, idx;
  gboolean broke = FALSE;
  long pos = 0;

  rewind( fp );
  for( idx = 0; idx < mem_array_count(cards); idx++ )
  {
    while( pos < cards[idx].end )
    {
      chr = fgetc( fp );
      broke = (chr == CR) || ((chr == LF) && (prev != CR));
      breaks += broke ? 1 : 0;
      prev = chr;
      pos++;
    }

    cards[idx].line = breaks - (broke ? 1 : 0) + 1;
  }
}

/**
 * deck_file_cards_free() - release the cards of a deck file
 * @cards: the managed card array, left NULL
 */
static void
deck_file_cards_free( deck_file_card_t **cards )
{
  int idx;

  for( idx = 0; idx < mem_array_count(*cards); idx++ )
    mem_free( &(*cards)[idx].text );

  mem_array_free( cards );
}

/**
 * deck_text_size() - size the memory stream holding a deck's repaired text
 * @cards: the deck file's cards
 *
 * Return: bytes holding each card's text and line break, the closing card of
 * each section a repair can insert with its line break, and the null byte the
 * stream writes after its text
 */
static size_t
deck_text_size( const deck_file_card_t *cards )
{
  size_t size = 1;
  int idx;

  for( idx = 0; idx < DECK_SECTION_COUNT; idx++ )
    size += strlen( section_ends[idx].close ) + 1;

  for( idx = 0; idx < mem_array_count(cards); idx++ )
    size += strlen( cards[idx].text ) + 1;

  return( size );
}

/**
 * deck_close_card() - build the closing card a repair writes into a section
 * @section: the section the card closes
 *
 * Return: the card, carrying no physical line
 */
static deck_file_card_t
deck_close_card( deck_section_t section )
{
  deck_file_card_t card = { .text = section_ends[section].close };

  g_strlcpy( card.mnemonic, card.text, sizeof(card.mnemonic) );

  return( card );
}

/**
 * deck_section_next() - name the section of the card the repaired deck text holds next
 *
 * Return: the section following the card written last; the comments before
 * the first card
 */
static deck_section_t
deck_section_next( void )
{
  int count = mem_array_count( card_rows );
  const deck_card_t *last = (count > 0) ? &card_rows[count - 1].card : NULL;

  return( (last != NULL)
      ? deck_section_after( last->section, last->mnemonic ) : DECK_SECTION_COMMENT );
}

/**
 * deck_card_row_append() - write a card into the repaired deck text and index it
 * @stream: memory stream receiving the repaired deck text
 * @card: the card; its line is 0 for a card a repair inserts
 *
 * Writes the card's text on a line of its own and records the card on the
 * section and NEC2 editor row following the card written before it.
 *
 * Return: the recorded card
 */
static deck_card_t
deck_card_row_append( FILE *stream, const deck_file_card_t *card )
{
  int count = mem_array_count( card_rows );
  const deck_card_t *prev = (count > 0) ? &card_rows[count - 1].card : NULL;
  deck_section_t section = deck_section_next();
  deck_card_row_t row;

  /* A write overrunning the stream surfaces when deck_text_open() flushes it */
  fprintf( stream, "%s\n", card->text );

  row = deck_card_row_init( ftell(stream), section );
  row.card.row = ((prev != NULL) && (prev->section == section)) ? (prev->row + 1) : 0;
  row.card.line = card->line;
  memcpy( row.card.mnemonic, card->mnemonic, sizeof(row.card.mnemonic) );

  mem_array_realloc( &card_rows, count + 1 );
  card_rows[count] = row;

  return( row.card );
}

/**
 * deck_comment_move_log() - log a CM card's move into the comments
 * @moved: the moved card, at its row among the comments
 * @left: section the card stood in before its move
 */
static void
deck_comment_move_log( deck_card_t moved, deck_section_t left )
{
  switch( left )
  {
    case DECK_SECTION_GEOMETRY:
      deck_repair_log( moved, _("CM card moved to the comments: stood among the geometry cards") );
      break;

    case DECK_SECTION_COMMAND:
      deck_repair_log( moved, _("CM card moved to the comments: stood among the command cards") );
      break;

    case DECK_SECTION_NONE:
    case DECK_SECTION_COMMENT:
    case DECK_SECTION_COUNT:
      BUG( "CM card on comment row %d moved from section %d, which follows no comments\n",
          moved.row, left );
      break;
  }
}

/**
 * deck_comments_move() - write a deck's CM cards among its data cards into its comments
 * @stream: memory stream receiving the repaired deck text
 * @cards: the deck file's cards
 * @first: index of the first card after the deck's comments
 *
 * Writes each CM card from @first on, in deck order, and logs its move with
 * the section the data cards before it open.
 */
static void
deck_comments_move( FILE *stream, const deck_file_card_t *cards, int first )
{
  deck_section_t section = section_ends[DECK_SECTION_COMMENT].next;
  int idx;

  for( idx = first; idx < mem_array_count(cards); idx++ )
  {
    if( deck_file_card_is_cm(&cards[idx]) )
      deck_comment_move_log( deck_card_row_append(stream, &cards[idx]), section );
    else
      section = deck_section_after( section, cards[idx].mnemonic );
  }
}

/**
 * deck_comments_end() - find the card ending a deck's leading CM cards
 * @cards: the deck file's cards
 *
 * Return: the index of the first card that is not a CM card; the card count
 * when every card is one
 */
static int
deck_comments_end( const deck_file_card_t *cards )
{
  int idx = 0;

  while( (idx < mem_array_count(cards)) && deck_file_card_is_cm(&cards[idx]) )
    idx++;

  return( idx );
}

/**
 * deck_comments_repair() - write a deck's comments repaired
 * @stream: memory stream receiving the repaired deck text
 * @cards: the deck file's cards
 *
 * Writes the deck's leading CM cards, then each CM card among its data cards,
 * then the CE card closing its comments, inserted when the deck lacks one.
 * Each moved CM card and an inserted CE card log their repair.
 *
 * Return: the index of the deck's first data card
 */
static int
deck_comments_repair( FILE *stream, const deck_file_card_t *cards )
{
  const char *ce = section_ends[DECK_SECTION_COMMENT].close;
  deck_file_card_t inserted = deck_close_card( DECK_SECTION_COMMENT );
  int count = mem_array_count( cards );
  int end = deck_comments_end( cards );
  gboolean closed = (end < count) && (strcmp(cards[end].mnemonic, ce) == 0);
  int first = closed ? (end + 1) : end;
  int idx;

  for( idx = 0; idx < end; idx++ )
    deck_card_row_append( stream, &cards[idx] );

  deck_comments_move( stream, cards, first );

  /* Close the comments with the deck's CE card, else with a CE card inserted
   * ahead of the first data card, or at the end of a deck holding none */
  if( closed )
    deck_card_row_append( stream, &cards[end] );
  else
    deck_repair_log( deck_card_row_append(stream, &inserted),
        _("CE card added: the comments ended without one") );

  return( first );
}

/**
 * deck_geometry_close_ahead() - close the open geometry ahead of a command card
 * @stream: memory stream receiving the repaired deck text
 * @card: the deck file card written next
 *
 * Writes a GE card ahead of a card naming a command and no geometry card
 * while the geometry is open, and logs its insertion.
 */
static void
deck_geometry_close_ahead( FILE *stream, const deck_file_card_t *card )
{
  deck_file_card_t ge;

  /* Only a command card arriving while the geometry is open closes it; SY
   * names a card of either section */
  if( (deck_section_next() != DECK_SECTION_GEOMETRY) ||
      !is_command_mnemonic(card->mnemonic) || is_geometry_mnemonic(card->mnemonic) )
    return;

  ge = deck_close_card( DECK_SECTION_GEOMETRY );
  deck_repair_log( deck_card_row_append(stream, &ge),
      _("GE card added: a command card followed the geometry cards without one") );
}

/**
 * deck_card_last() - name the last card of a mnemonic in a section
 * @section: the section
 * @mnemonic: the card's mnemonic
 *
 * Return: the last such card the card table holds; a card of section
 * DECK_SECTION_NONE when it holds none
 */
deck_card_t
deck_card_last( deck_section_t section, const char *mnemonic )
{
  deck_card_t none = { .section = DECK_SECTION_NONE };
  int idx = mem_array_count( card_rows );

  while( (idx > 0) && !((card_rows[idx - 1].card.section == section) &&
        (strcmp(card_rows[idx - 1].card.mnemonic, mnemonic) == 0)) )
    idx--;

  return( (idx > 0) ? card_rows[idx - 1].card : none );
}

/**
 * deck_section_closed() - report whether the repaired deck text closes a section
 * @section: the section
 *
 * Return: TRUE when a card written in @section carries its closing mnemonic
 */
static gboolean
deck_section_closed( deck_section_t section )
{
  return( deck_card_last(section, section_ends[section].close).section !=
      DECK_SECTION_NONE );
}

/**
 * deck_section_close_log() - log a closing card appended at the deck's end
 * @appended: the appended card, in the section it closes
 */
static void
deck_section_close_log( deck_card_t appended )
{
  switch( appended.section )
  {
    case DECK_SECTION_GEOMETRY:
      deck_repair_log( appended,
          _("GE card added: the deck ended inside the geometry section") );
      break;

    case DECK_SECTION_COMMAND:
      deck_repair_log( appended,
          _("EN card added: the deck ended inside the command section") );
      break;

    case DECK_SECTION_NONE:
    case DECK_SECTION_COMMENT:
    case DECK_SECTION_COUNT:
      BUG( "%s card appended at the deck's end in section %d, which no appended card closes\n",
          appended.mnemonic, appended.section );
      break;
  }
}

/**
 * deck_section_close_append() - append a section's missing closing card at the deck's end
 * @stream: memory stream receiving the repaired deck text
 * @section: the geometry or command section
 *
 * Writes the section's closing card after the cards written before it when
 * none closed the section, and logs its append.
 */
static void
deck_section_close_append( FILE *stream, deck_section_t section )
{
  deck_file_card_t closing;

  /* A deck closing the section needs no card appended */
  if( deck_section_closed(section) )
    return;

  closing = deck_close_card( section );
  deck_section_close_log( deck_card_row_append(stream, &closing) );
}

/**
 * deck_sections_repair() - write a deck's data cards with its geometry and command sections closed
 * @stream: memory stream receiving the repaired deck text
 * @cards: the deck file's cards
 * @first: index of the deck's first data card
 *
 * Writes each data card in deck order but the CM cards, closing the geometry
 * ahead of the first command card it holds, then appends the GE and EN cards
 * the deck lacks.  Each inserted card logs its repair.
 */
static void
deck_sections_repair( FILE *stream, const deck_file_card_t *cards, int first )
{
  int idx;

  for( idx = first; idx < mem_array_count(cards); idx++ )
  {
    /* The CM cards among the data cards stand among the comments */
    if( deck_file_card_is_cm(&cards[idx]) )
      continue;

    deck_geometry_close_ahead( stream, &cards[idx] );
    deck_card_row_append( stream, &cards[idx] );
  }

  deck_section_close_append( stream, DECK_SECTION_GEOMETRY );
  deck_section_close_append( stream, DECK_SECTION_COMMAND );
}

/**
 * deck_text_close() - close the input deck and empty its card table
 */
static void
deck_text_close( void )
{
  Close_File( &input_fp );
  deck_card_table_free();
}

/**
 * deck_text_open() - open the repaired input deck and index its cards
 * @path: deck file path
 *
 * Reads the deck file's cards and opens input_fp on a memory stream holding
 * them with the deck's comments and sections repaired, recording each card's
 * stream end, section, NEC2 editor row and physical line, then rewinds
 * input_fp for the parser.  The memory stream owns the buffer it allocates and
 * frees it when input_fp closes.
 *
 * Return: TRUE when the deck opened; FALSE, no deck left open, once the file
 * or its memory stream failed to open
 */
gboolean
deck_text_open( char *path )
{
  FILE *deck_fp = NULL;
  deck_file_card_t *cards;
  gboolean opened = FALSE;

  /* Close the open deck, so a deck failing to open leaves none open */
  deck_text_close();
  if( !Open_File(&deck_fp, path, "r") )
    return( FALSE );

  cards = deck_file_cards_read( deck_fp );
  deck_file_cards_number( deck_fp, cards );
  Close_File( &deck_fp );

  input_fp = fmemopen( NULL, deck_text_size(cards), "w+" );
  if( input_fp == NULL )
  {
    /* The stream's size counts at least its null byte, so only its buffer
     * allocation fails */
    BUG( "memory stream for the repaired deck text of %s failed to open: %s\n",
        path, strerror(errno) );
  }
  else
  {
    /* Write the comments, then the data cards after them */
    deck_sections_repair( input_fp, cards, deck_comments_repair(input_fp, cards) );

    /* Seeking flushes the text deck_text_size() sized the stream for, so a
     * failed flush marks a sizing defect */
    if( fseek(input_fp, 0, SEEK_SET) != 0 )
    {
      BUG( "repaired deck text of %s overran its memory stream: %s\n", path, strerror(errno) );
      deck_text_close();
    }
    else
    {
      opened = TRUE;
    }
  }

  deck_file_cards_free( &cards );

  return( opened );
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
 * Marks the card the parser read last, so deck_element_row() names the card that
 * added a segment or patch.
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
    card_rows[idx].first[DECK_LOCUS_SEGMENT] = segments;
    card_rows[idx].first[DECK_LOCUS_PATCH] = patches;
  }
}

/**
 * deck_card_transform_mark() - record what the geometry card read last changes
 * in place
 * @transform: the change and the elements it covers
 *
 * A card moving or scaling elements in place adds none, so deck_element_row()
 * never names it.  A card adding an increment to tags marks ahead of adding it,
 * since this records each segment's tag as it stands.
 */
void
deck_card_transform_mark( const deck_transform_t *transform )
{
  int idx = deck_card_current_index();

  /* The geometry parser marks a card it has just read */
  if( idx < 0 )
  {
    BUG( "no card read to mark as changing segments from %d on in place\n",
        transform->segment );
    return;
  }

  card_rows[idx].transform = *transform;

  if( (transform->tag_step != 0) && (data.n > 0) )
  {
    mem_array_realloc( &card_rows[idx].tags, data.n );
    for( int seg = 0; seg < data.n; seg++ )
      card_rows[idx].tags[seg] = data.segments[seg].itag;
  }
  else
  {
    /* The card leaves every tag as it stands */
  }
}

/**
 * deck_card_elements_shift() - move the cards' marks past elements inserted
 * into the structure
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element the inserted ones follow
 * @count: number of elements inserted
 *
 * The inserted elements belong to the card that added the element at @index, so
 * its mark stays, as does the negative mark of a card the geometry parser has
 * not read at its loop.
 */
void
deck_card_elements_shift( deck_locus_kind_t kind, int index, int count )
{
  int idx;

  for( idx = mem_array_count( card_rows ) - 1; idx >= 0; idx-- )
  {
    if( card_rows[idx].first[kind] <= index ) continue;

    card_rows[idx].first[kind] += count;
  }
}

/**
 * deck_element_row() - find the geometry card that added a structure element
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element among its kind
 *
 * Return: the card_rows[] index of the last marked card whose structure began
 * at or before @index; -1 when no marked card added the element
 */
static int
deck_element_row( deck_locus_kind_t kind, int index )
{
  int idx = mem_array_count( card_rows );

  /* Skip the cards read after the element's card and the cards no pass marked */
  while( (idx > 0) && !((card_rows[idx - 1].first[kind] >= 0) &&
        (card_rows[idx - 1].first[kind] <= index)) )
    idx--;

  return( idx - 1 );
}

/**
 * deck_element_copied() - name the element a structure element copies
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element among its kind
 *
 * Return: 0-based index of the copied element, which lies ahead of @index; -1
 * for an element its own card creates and for an index outside the structure
 */
static int
deck_element_copied( deck_locus_kind_t kind, int index )
{
  int icopy = 0;

  if( (kind == DECK_LOCUS_SEGMENT) && (index >= 0) && (index < data.n) )
    icopy = data.segments[index].icopy;
  else if( (kind == DECK_LOCUS_PATCH) && (index >= 0) && (index < data.m) )
    icopy = data.patches[index].icopy;
  else
  {
    /* An index outside the structure, as damaged pipe data gives, names no
     * copy */
  }

  return( icopy - 1 );
}

/**
 * deck_element_source() - name the element another card's copy came from
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element among its kind
 *
 * A card copying repeatedly makes each repeat from the one before it, so the
 * walk passes over the elements the copying card added itself.
 *
 * Return: 0-based index of the element, which an earlier card added; -1 for an
 * element its own card creates
 */
static int
deck_element_source( deck_locus_kind_t kind, int index )
{
  int row = deck_element_row( kind, index );
  int source = index;

  if( row < 0 ) return( -1 );

  /* Each copied element lies ahead of its copy, which ends the walk */
  do
    source = deck_element_copied( kind, source );
  while( source >= card_rows[row].first[kind] );

  return( source );
}

/**
 * deck_segment_tag_after() - give the tag a segment held once a card was read
 * @index: 0-based index of the segment
 * @row: card_rows[] index of the card, the segment's own or one read after it
 *
 * A card adding an increment to tags records them as they stood ahead of it, so
 * the first such card read after @row holds the segment's tag.
 *
 * Return: the tag, 0 for a segment holding none
 */
static int
deck_segment_tag_after( int index, int row )
{
  int count = mem_array_count( card_rows );
  int idx = row + 1;

  /* A card recording no tags counts 0 of them */
  while( (idx < count) && (index >= mem_array_count(card_rows[idx].tags)) )
    idx++;

  return( (idx < count) ? card_rows[idx].tags[index] :
      data.segments[index].itag );
}

/**
 * deck_card_transforms() - report whether a card changed an element in place
 * @row: card_rows[] index of the card, read after the element's own
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element among its kind
 *
 * Return: TRUE when the card moved or scaled the element; a card changing any
 * element in place changes every patch
 */
static gboolean
deck_card_transforms( int row, deck_locus_kind_t kind, int index )
{
  const deck_transform_t *transform = &card_rows[row].transform;
  gboolean covered;

  if( transform->kind == DECK_TRANSFORM_NONE ) return( FALSE );

  if( kind == DECK_LOCUS_SEGMENT )
  {
    int tag = deck_segment_tag_after( index, row );

    covered = (index >= transform->segment) &&
      ((transform->tags.first == 0) ||
       ((tag >= transform->tags.first) && (tag <= transform->tags.last)));
  }
  else if( kind == DECK_LOCUS_PATCH )
    covered = TRUE;
  else
  {
    BUG( "location kind %d names no element a card changes\n", (int)kind );
    covered = FALSE;
  }

  return( covered );
}

/**
 * deck_element_step_before() - name the last card ahead of another that made or
 * changed an element
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the element among its kind
 * @before: card_rows[] index of the other card, read after the element's own;
 * the card count for the last card of all
 *
 * Return: the card's step; a row of -1 when no marked card added the element
 */
static deck_element_step_t
deck_element_step_before( deck_locus_kind_t kind, int index, int before )
{
  int adder = deck_element_row( kind, index );
  deck_element_step_t step = { .row = adder, .index = index };

  if( adder < 0 ) return( step );

  /* A card changing the element in place was read after the one adding it */
  step.row = before - 1;
  while( (step.row > adder) && !deck_card_transforms(step.row, kind, index) )
    step.row--;

  return( step );
}

/**
 * deck_element_step_prior() - name the card that built an element ahead of
 * another card of its chain
 * @kind: element kind, a wire segment or a surface patch
 * @step: the other card's step
 *
 * Return: the card's step, on the element @step's card changed in place or
 * copied; a row of -1 for the card creating the element
 */
static deck_element_step_t
deck_element_step_prior( deck_locus_kind_t kind, deck_element_step_t step )
{
  deck_element_step_t none = { .row = -1, .index = step.index };
  int index;

  if( step.row < 0 ) return( none );

  index = (card_rows[step.row].transform.kind != DECK_TRANSFORM_NONE) ?
    step.index : deck_element_source( kind, step.index );

  return( (index >= 0) ?
      deck_element_step_before(kind, index, step.row) : none );
}

/**
 * element_part_row() - find the row of one part a card sets
 * @mnemonic: mnemonic of the card
 * @part: part a problem names
 *
 * Return: the part's element_part_fields[] row; the table's last row, naming no
 * mnemonic and no field, for a part the card leaves
 */
static const deck_element_part_field_t *
element_part_row( const char *mnemonic, deck_element_part_t part )
{
  const deck_element_part_field_t *row = element_part_fields;

  while( (row->mnemonic != NULL) &&
      !((row->part == part) && (strcmp(row->mnemonic, mnemonic) == 0)) )
    row++;

  return( row );
}

/**
 * deck_transform_whole() - report whether a card changes the whole structure in
 * place
 * @transform: the card's change
 *
 * Return: TRUE when the change covers every segment and patch
 */
static gboolean
deck_transform_whole( const deck_transform_t *transform )
{
  return( (transform->kind != DECK_TRANSFORM_NONE) &&
      (transform->segment == 0) && (transform->tags.first == 0) );
}

/**
 * deck_card_changed_both() - report whether a card changed in place both
 * segments a problem compares
 * @locus: structure location of the problem
 * @row: card_rows[] index of a card in the chain of the location's element
 *
 * Moving or scaling two segments alike keeps how they lie and measure against
 * each other.
 *
 * Return: TRUE when it changed both, FALSE for a problem comparing none
 */
static gboolean
deck_card_changed_both( deck_locus_t locus, int row )
{
  deck_element_step_t step;

  if( (locus.partner == 0) ||
      (card_rows[row].transform.kind == DECK_TRANSFORM_NONE) ) return( FALSE );

  step = deck_element_step_before( locus.kind, locus.partner - 1,
      mem_array_count(card_rows) );
  while( step.row > row )
    step = deck_element_step_prior( locus.kind, step );

  return( step.row == row );
}

/**
 * deck_card_changed_part() - report whether a card changed what a problem
 * states of its element
 * @locus: structure location of the problem
 * @row: card_rows[] index of a card in the chain of the location's element
 *
 * Return: TRUE when the card gave the location's part a new value, or changed
 * it against the segment the problem compares
 */
static gboolean
deck_card_changed_part( deck_locus_t locus, int row )
{
  const char *mnemonic = card_rows[row].card.mnemonic;

  return( (element_part_row(mnemonic, locus.part)->mnemonic != NULL) &&
      !deck_card_changed_both(locus, row) );
}

/**
 * deck_card_sets_part() - report whether a problem can stem from a card's change
 * to its element
 * @locus: structure location of the problem
 * @row: card_rows[] index of a card in the chain of the location's element
 *
 * A factor above 0 keeps an element of no length or radius as it was, and one
 * scaling the whole structure keeps where each element lies against the ground
 * and the mirror planes.  A pair's segments keep their places against each other
 * only when the card changed both, which deck_card_changed_part() tests.
 *
 * Return: TRUE when the card set the location's part, FALSE when it left the
 * problem an earlier card's part holds
 */
static gboolean
deck_card_sets_part( deck_locus_t locus, int row )
{
  const deck_transform_t *transform = &card_rows[row].transform;
  gboolean kept = dl_fgt( transform->factor, 0.0 ) &&
    ((locus.part == DECK_PART_EXTENT) ||
     ((locus.part == DECK_PART_POSITION) && (locus.partner == 0) &&
      deck_transform_whole(transform)));

  return( !kept && deck_card_changed_part(locus, row) );
}

/**
 * deck_card_draws_part() - report whether a problem can stem from what a card
 * drew, copied or moved
 * @locus: structure location of the problem
 * @row: card_rows[] index of a card in the chain of the location's element
 *
 * Return: TRUE when the card set the location's part without scaling it
 */
static gboolean
deck_card_draws_part( deck_locus_t locus, int row )
{
  return( (card_rows[row].transform.kind != DECK_TRANSFORM_SCALE) &&
      deck_card_sets_part(locus, row) );
}

/**
 * deck_card_named() - report whether a problem's text names a card
 * @locus: structure location of the problem
 * @row: card_rows[] index of a card in the chain of the location's element
 *
 * Return: TRUE for a card accounting for the element's tag or for the values
 * the problem states
 */
static gboolean
deck_card_named( deck_locus_t locus, int row )
{
  const deck_transform_t *transform = &card_rows[row].transform;

  return( (transform->kind == DECK_TRANSFORM_NONE) ||
      (transform->tag_step != 0) || deck_card_changed_part(locus, row) );
}

/**
 * deck_element_step_from() - find the last card passing a test in the chain that
 * built an element
 * @locus: structure location of a problem at the element
 * @step: step the search starts from
 * @test: test of a card
 *
 * Return: the card's step, or the creating card's when no later one passes; a
 * row of -1 when no marked card added the element
 */
static deck_element_step_t
deck_element_step_from( deck_locus_t locus, deck_element_step_t step,
    deck_card_test_t test )
{
  deck_element_step_t prior = deck_element_step_prior( locus.kind, step );

  while( (prior.row >= 0) && !test(locus, step.row) )
  {
    step = prior;
    prior = deck_element_step_prior( locus.kind, step );
  }

  return( step );
}

/**
 * deck_part_card() - name the card that last set the part a problem names
 * @locus: structure location of the problem, at a segment or patch
 * @test: test of a card setting the part
 *
 * Return: the last card of the element's chain passing @test, or the card
 * creating the element when none passes; a card of section DECK_SECTION_NONE
 * when no marked card added the element
 */
static deck_card_t
deck_part_card( deck_locus_t locus, deck_card_test_t test )
{
  deck_card_t none = { .section = DECK_SECTION_NONE };
  deck_element_step_t last = deck_element_step_before( locus.kind, locus.index,
      mem_array_count(card_rows) );
  deck_element_step_t step = deck_element_step_from( locus, last, test );

  return( (step.row >= 0) ? card_rows[step.row].card : none );
}

/**
 * deck_card_address() - name a card and its field holding a part
 * @card: card a problem lists at
 * @part: part the problem names
 *
 * Return: the card and field, DECK_FIELD_NONE for a part no field of the card
 * holds
 */
static deck_address_t
deck_card_address( deck_card_t card, deck_element_part_t part )
{
  return( (deck_address_t){ .card = card,
      .field = element_part_row( card.mnemonic, part )->field } );
}

/**
 * deck_locus_kind_row() - give the row of a kind of structure location
 * @kind: location kind
 *
 * A run fault's location crosses the child pipe, so the kind is checked.
 *
 * Return: the kind's row, NULL for a value naming no kind
 */
static const deck_locus_kind_row_t *
deck_locus_kind_row( deck_locus_kind_t kind )
{
  const deck_locus_kind_row_t *row = NULL;

  if( likely((unsigned int)kind < DECK_LOCUS_COUNT) )
    row = &locus_kinds[kind];
  else
  {
    /* Damaged pipe data or a producer's bad value */
    BUG( "location kind %d names no structure part\n", (int)kind );
  }

  return( row );
}

/**
 * deck_locus_resolve() - name the card and field holding a structure location
 * @locus: structure location a problem names
 *
 * Return: the card its kind's locus_kinds[] row names, or the geometry card that
 * set the part of its element, and the card's field holding that part,
 * DECK_FIELD_NONE for a part no field of the card holds; a card of section
 * DECK_SECTION_NONE when the card table holds no such card
 */
deck_address_t
deck_locus_resolve( deck_locus_t locus )
{
  deck_address_t address = { .card.section = DECK_SECTION_NONE,
    .field = DECK_FIELD_NONE };
  const deck_locus_kind_row_t *row = deck_locus_kind_row( locus.kind );

  if( unlikely(row == NULL) ) return( address );

  return( deck_card_address( (row->mnemonic != NULL) ?
        deck_card_last( row->section, row->mnemonic ) :
        deck_part_card( locus, deck_card_sets_part ), locus.part ) );
}

/**
 * deck_transform_cover_text() - name the elements a card changes in place
 * @kind: kind of the element a problem lies at, a wire segment or a surface
 * patch
 * @row: card_rows[] index of the card
 *
 * Return: the translated text; released with g_free()
 */
static gchar *
deck_transform_cover_text( deck_locus_kind_t kind, int row )
{
  const deck_transform_t *transform = &card_rows[row].transform;
  gchar *text;

  if( deck_transform_whole(transform) )
    text = g_strdup( _("the whole structure") );
  else if( kind == DECK_LOCUS_PATCH )
  {
    /* A patch carries no tag, and each such card changes every patch */
    text = g_strdup( _("every patch") );
  }
  else if( transform->segment > 0 )
  {
    /* Name the first segment's tag as it stood ahead of the card */
    text = g_strdup_printf( _("tag %d and all after it"),
        deck_segment_tag_after(transform->segment, row - 1) );
  }
  else if( transform->tags.first == transform->tags.last )
    text = g_strdup_printf( _("tag %d"), transform->tags.first );
  else
  {
    /* Name a tag range by both its ends */
    text = g_strdup_printf( _("tags %d–%d"), transform->tags.first,
        transform->tags.last );
  }

  return( text );
}

/**
 * deck_transform_text() - tell what a card changes in place
 * @kind: kind of the element a problem lies at, a wire segment or a surface
 * patch
 * @row: card_rows[] index of the card
 *
 * Return: the translated text; released with g_free()
 */
static gchar *
deck_transform_text( deck_locus_kind_t kind, int row )
{
  const deck_transform_t *transform = &card_rows[row].transform;
  deck_card_t card = card_rows[row].card;
  gchar *cover = deck_transform_cover_text( kind, row );
  gchar *text = NULL;

  switch( transform->kind )
  {
    case DECK_TRANSFORM_MOVE:
      if( transform->tag_step == 0 )
        text = g_strdup_printf( _("%s line %d moved %s"), card.mnemonic,
            card.line, cover );
      else
      {
        /* Account for tags no creating card holds */
        text = g_strdup_printf( _("%s line %d moved %s, adding %d to each tag"),
            card.mnemonic, card.line, cover, transform->tag_step );
      }
      break;

    case DECK_TRANSFORM_SCALE:
      text = g_strdup_printf( _("%s line %d scaled %s by %g"), card.mnemonic,
          card.line, cover, transform->factor );
      break;

    case DECK_TRANSFORM_NONE:
    case DECK_TRANSFORM_COUNT:
      BUG( "%s line %d changes no element in place\n", card.mnemonic, card.line );
      text = g_strdup( cover );
      break;
  }
  g_free( cover );

  return( text );
}

/**
 * deck_step_first_text() - complete a problem's text with the first card that
 * copied, moved or scaled its element
 * @kind: element kind, a wire segment or a surface patch
 * @step: that card's step
 * @created: step of the card creating the element
 * @detail: translated problem text
 *
 * Return: the translated text; released with g_free()
 */
static gchar *
deck_step_first_text( deck_locus_kind_t kind, deck_element_step_t step,
    deck_element_step_t created, const char *detail )
{
  deck_card_t copier = card_rows[step.row].card;
  deck_card_t creator = card_rows[created.row].card;
  gchar *text;

  if( card_rows[step.row].transform.kind != DECK_TRANSFORM_NONE )
  {
    gchar *change = deck_transform_text( kind, step.row );

    text = g_strdup_printf( _("%s, after %s (%s line %d)"), detail, change,
        creator.mnemonic, creator.line );
    g_free( change );
  }
  else if( kind == DECK_LOCUS_SEGMENT )
  {
    /* Name both tags as they stood once the card made its copy */
    text = g_strdup_printf(
        _("%s, after %s line %d copied tag %d (%s line %d) as tag %d"),
        detail, copier.mnemonic, copier.line,
        deck_segment_tag_after(created.index, step.row),
        creator.mnemonic, creator.line,
        deck_segment_tag_after(step.index, step.row) );
  }
  else if( kind == DECK_LOCUS_PATCH )
  {
    /* A patch carries no tag */
    text = g_strdup_printf(
        _("%s, after %s line %d copied the patch of %s line %d"),
        detail, copier.mnemonic, copier.line, creator.mnemonic, creator.line );
  }
  else
  {
    BUG( "location kind %d names no element a card copies\n", (int)kind );
    text = g_strdup( detail );
  }

  return( text );
}

/**
 * deck_step_next_text() - complete a problem's text with a further card that
 * copied, moved or scaled its element
 * @kind: element kind, a wire segment or a surface patch
 * @step: that card's step
 * @detail: translated problem text naming the earlier cards
 *
 * Return: the translated text; released with g_free()
 */
static gchar *
deck_step_next_text( deck_locus_kind_t kind, deck_element_step_t step,
    const char *detail )
{
  deck_card_t copier = card_rows[step.row].card;
  gchar *text;

  if( card_rows[step.row].transform.kind != DECK_TRANSFORM_NONE )
  {
    gchar *change = deck_transform_text( kind, step.row );

    text = g_strdup_printf( _("%s, then %s"), detail, change );
    g_free( change );
  }
  else if( kind == DECK_LOCUS_SEGMENT )
  {
    text = g_strdup_printf( _("%s, then %s line %d copied it as tag %d"), detail,
        copier.mnemonic, copier.line,
        deck_segment_tag_after(step.index, step.row) );
  }
  else if( kind == DECK_LOCUS_PATCH )
  {
    /* A patch carries no tag */
    text = g_strdup_printf( _("%s, then %s line %d copied it"), detail,
        copier.mnemonic, copier.line );
  }
  else
  {
    BUG( "location kind %d names no element a card copies\n", (int)kind );
    text = g_strdup( detail );
  }

  return( text );
}

/**
 * deck_step_chain_text() - complete a problem's text with the cards that
 * account for its element's tag and values
 * @locus: structure location of the problem
 * @step: step of the last card named
 * @detail: translated problem text
 *
 * Return: the translated text naming the cards in deck order, @detail alone
 * for the card creating the element; released with g_free()
 */
static gchar *
deck_step_chain_text( deck_locus_t locus, deck_element_step_t step,
    const char *detail )
{
  deck_element_step_t prior = deck_element_step_prior( locus.kind, step );
  gchar *text;

  if( prior.row < 0 ) return( g_strdup(detail) );

  prior = deck_element_step_from( locus, prior, deck_card_named );
  if( deck_element_step_prior(locus.kind, prior).row < 0 )
    text = deck_step_first_text( locus.kind, step, prior, detail );
  else
  {
    /* Name the cards the element came through ahead of this one */
    gchar *earlier = deck_step_chain_text( locus, prior, detail );

    text = deck_step_next_text( locus.kind, step, earlier );
    g_free( earlier );
  }

  return( text );
}

/**
 * deck_locus_text() - complete a problem's text with the cards that copied,
 * moved or scaled the element at its structure location
 * @locus: structure location the problem lies at
 * @detail: translated problem text
 *
 * Return: the translated text, @detail alone for an element whose creating card
 * alone accounts for the problem and for a kind whose locus_kinds[] row names
 * its card; released with g_free()
 */
gchar *
deck_locus_text( deck_locus_t locus, const char *detail )
{
  const deck_locus_kind_row_t *row = deck_locus_kind_row( locus.kind );
  deck_element_step_t last;

  if( (row == NULL) || (row->mnemonic != NULL) ) return( g_strdup(detail) );

  last = deck_element_step_before( locus.kind, locus.index,
      mem_array_count(card_rows) );

  return( deck_step_chain_text(locus,
        deck_element_step_from(locus, last, deck_card_named), detail) );
}

/**
 * deck_address_report() - record a problem at a card, its text ending with the
 * cards that copied, moved or scaled its element
 * @list: problem list receiving the problem
 * @address: card and field the problem lists at
 * @locus: structure location the problem lies at
 * @severity: problem severity
 * @detail: translated problem text
 */
static void
deck_address_report( deck_problems_t *list, deck_address_t address,
    deck_locus_t locus, deck_severity_t severity, const char *detail )
{
  gchar *text = deck_locus_text( locus, detail );

  deck_problem_add( list, address.card, severity, address.field, "%s", text );
  g_free( text );
}

/**
 * deck_locus_report() - record a problem at the card holding a structure location
 * @list: problem list receiving the problem
 * @locus: structure location the problem lies at
 * @severity: problem severity
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 *
 * The problem names the card field holding the location's part, or the whole
 * card for a part none of the card's fields holds, and its text ends with the
 * cards that copied, moved or scaled the location's element.
 */
void
deck_locus_report( deck_problems_t *list, deck_locus_t locus,
    deck_severity_t severity, const char *fmt, ... )
{
  va_list args;
  gchar *detail;

  va_start( args, fmt );
  detail = g_strdup_vprintf( fmt, args );
  va_end( args );

  deck_address_report( list, deck_locus_resolve(locus), locus, severity, detail );
  g_free( detail );
}

/**
 * deck_segment_span() - give the span holding one segment
 * @index: 0-based index of the segment
 * @partner: 1-based segment the problem compares it with, 0 for none
 * @part: part of the segment a problem names
 *
 * Return: the segment's tag and the card that set @part, both ends at its
 * position within the tag
 */
static deck_segment_span_t
deck_segment_span( int index, int partner, deck_element_part_t part )
{
  int position = segment_tag_position( index );

  return( (deck_segment_span_t){
      .card = deck_locus_resolve( (deck_locus_t){
        .kind = DECK_LOCUS_SEGMENT, .index = index, .partner = partner,
        .part = part } ).card,
      .tag = data.segments[index].itag,
      .index = index,
      .positions = { .first = position, .last = position } } );
}

/**
 * deck_locus_segments() - give the span holding the segment a structure
 * location names
 * @locus: structure location
 *
 * A run fault's location crosses the child pipe, so the index is checked.
 *
 * Return: the segment's tag and the card that set the location's part, both ends
 * at its position within the tag; positions 0 for a location naming no segment
 */
deck_segment_span_t
deck_locus_segments( deck_locus_t locus )
{
  const deck_locus_kind_row_t *row = deck_locus_kind_row( locus.kind );
  deck_segment_span_t span = { .card.section = DECK_SECTION_NONE };

  if( (row == NULL) || !row->segment ) return( span );

  if( likely((locus.index >= 0) && (locus.index < data.n)) )
    span = deck_segment_span( locus.index, locus.partner, locus.part );
  else
  {
    /* Damaged pipe data or a producer's bad value */
    BUG( "segment index %d lies outside the structure's %d segments\n",
        locus.index, data.n );
  }

  return( span );
}

/**
 * deck_step_chains_same() - report whether the same cards built two segments
 * @a: 0-based index of a segment
 * @b: 0-based index of a segment
 *
 * Return: TRUE when one card created the segments both come from, and the same
 * cards copied, moved or scaled each of them on under the same tags
 */
static gboolean
deck_step_chains_same( int a, int b )
{
  int count = mem_array_count( card_rows );
  deck_element_step_t left =
    deck_element_step_before( DECK_LOCUS_SEGMENT, a, count );
  deck_element_step_t right =
    deck_element_step_before( DECK_LOCUS_SEGMENT, b, count );

  while( (left.row >= 0) && (left.row == right.row) &&
      (data.segments[left.index].itag == data.segments[right.index].itag) )
  {
    left = deck_element_step_prior( DECK_LOCUS_SEGMENT, left );
    right = deck_element_step_prior( DECK_LOCUS_SEGMENT, right );
  }

  return( (left.row < 0) && (right.row < 0) );
}

/**
 * deck_segment_spans_join() - report whether two spans form one
 * @a: span
 * @b: span
 *
 * Return: TRUE when the same cards built both under one tag and no segment of
 * the tag stands between them
 */
gboolean
deck_segment_spans_join( const deck_segment_span_t *a, const deck_segment_span_t *b )
{
  return( deck_card_same(a->card, b->card) && (a->tag == b->tag) &&
      deck_spans_join(&a->positions, &b->positions) &&
      deck_step_chains_same(a->index, b->index) );
}

/**
 * deck_segment_faults_join() - report whether two ranges list as one problem
 * @a: range
 * @b: range
 *
 * Return: TRUE when both fail one check, and their segments and the segments
 * they fail against each form one span
 */
static gboolean
deck_segment_faults_join( const deck_segment_fault_t *a, const deck_segment_fault_t *b )
{
  return( (a->check == b->check) &&
      deck_segment_spans_join(&a->span, &b->span) &&
      deck_segment_spans_join(&a->partner, &b->partner) );
}

/**
 * deck_segment_fault_widen() - extend a range over another it joins
 * @fault: range extended
 * @other: range joining it
 */
static void
deck_segment_fault_widen( deck_segment_fault_t *fault, const deck_segment_fault_t *other )
{
  deck_span_widen( &fault->span.positions, &other->span.positions );
  deck_span_widen( &fault->partner.positions, &other->partner.positions );
  deck_value_ranges_widen( fault->values, other->values, fault->check->digits );
}

/**
 * deck_segment_fault_init() - give the range holding one faulty segment
 * @check: check the segment fails
 * @index: 0-based index of the segment
 * @partner: 1-based segment it fails against, 0 for none
 * @values: values @check's text gives, in order
 *
 * Return: the range, its span failing against left empty
 */
static deck_segment_fault_t
deck_segment_fault_init( const deck_segment_check_t *check, int index,
    int partner, const double *values )
{
  deck_segment_fault_t fault = { .check = check,
    .span = deck_segment_span( index, partner, check->part ) };

  deck_value_ranges_init( fault.values, values, check->digits );

  return( fault );
}

/**
 * deck_segment_fault_append() - add a range to those a geometry pass found
 * @faults: managed array of ranges
 * @fault: range added
 *
 * A pass visits segments in order, so a segment continuing a range widens the
 * one added last.
 */
static void
deck_segment_fault_append( deck_segment_fault_t **faults,
    const deck_segment_fault_t *fault )
{
  int count = mem_array_count( *faults );

  if( (count > 0) && deck_segment_faults_join(&(*faults)[count - 1], fault) )
    deck_segment_fault_widen( &(*faults)[count - 1], fault );
  else
  {
    /* Start a range at a segment the last one does not reach */
    mem_array_realloc( faults, count + 1 );
    (*faults)[count] = *fault;
  }
}

/**
 * deck_segment_fault_add() - add one faulty segment to those a geometry pass
 * found
 * @faults: managed array of ranges, NULL before the first fault, which
 * deck_segment_faults_report() lists and frees
 * @check: check the segment fails; the checks of one array share one table
 * @index: 0-based index of the segment
 * @values: values @check's text gives, in order
 */
void
deck_segment_fault_add( deck_segment_fault_t **faults,
    const deck_segment_check_t *check, int index, const double *values )
{
  deck_segment_fault_t fault = deck_segment_fault_init( check, index, 0, values );

  deck_segment_fault_append( faults, &fault );
}

/**
 * deck_segment_pair_fault_add() - add one segment faulty against another to
 * those a geometry pass found
 * @faults: managed array of ranges, NULL before the first fault, which
 * deck_segment_faults_report() lists and frees
 * @check: check the pair fails; the checks of one array share one table
 * @index: 0-based index of the faulty segment
 * @partner: 0-based index of the segment it fails against
 * @values: values @check's text gives, in order; NULL for a text giving none
 *
 * The range records the card that set @index's faulty part and the one that set
 * the same part of @partner.  A mutual check's segments trade places when
 * @partner's card stands later, as a compiler reports a redefinition at its
 * second site.
 */
void
deck_segment_pair_fault_add( deck_segment_fault_t **faults,
    const deck_segment_check_t *check, int index, int partner,
    const double *values )
{
  deck_segment_fault_t fault =
    deck_segment_fault_init( check, index, partner + 1, values );
  deck_segment_span_t other =
    deck_segment_span( partner, index + 1, check->part );

  if( check->mutual && (other.card.number > fault.span.card.number) )
  {
    fault.partner = fault.span;
    fault.span = other;
  }
  else
  {
    /* The faulty segment, or the one the later card set, comes first */
    fault.partner = other;
  }

  deck_segment_fault_append( faults, &fault );
}

/**
 * deck_segment_fault_compare() - order two ranges by check, card, tag and
 * position
 * @a: range
 * @b: range
 *
 * Return: below, at or above 0 as @a sorts before, with or after @b
 */
static int
deck_segment_fault_compare( const void *a, const void *b )
{
  const deck_segment_fault_t *left = a;
  const deck_segment_fault_t *right = b;

  /* One table holds the checks of an array, so their addresses order them */
  const int orders[] =
  {
    (left->check > right->check) - (left->check < right->check),
    left->span.card.number - right->span.card.number,
    (left->span.tag > right->span.tag) - (left->span.tag < right->span.tag),
    left->span.positions.first - right->span.positions.first,
  };
  size_t idx = 0;

  while( (idx < G_N_ELEMENTS(orders) - 1) && (orders[idx] == 0) )
    idx++;

  return( orders[idx] );
}

/**
 * deck_segment_span_text() - name a span's segments by tag and position
 * @span: span of segments
 *
 * Return: the translated text; released with g_free()
 */
static gchar *
deck_segment_span_text( const deck_segment_span_t *span )
{
  const deck_span_t *positions = &span->positions;
  gchar *text;

  if( positions->first == positions->last )
    text = g_strdup_printf( _("tag %d segment %d"), span->tag, positions->first );
  else
  {
    /* Name a range by both its ends */
    text = g_strdup_printf( _("tag %d segments %d–%d"), span->tag,
        positions->first, positions->last );
  }

  return( text );
}

/**
 * deck_segment_subject_text() - name the faulty segments a problem covers
 * @span: span of those segments
 *
 * Return: the translated text, telling when a range holds every segment of its
 * tag; released with g_free()
 */
static gchar *
deck_segment_subject_text( const deck_segment_span_t *span )
{
  gchar *segments = deck_segment_span_text( span );
  gchar *text;

  if( (span->positions.first == 1) && (span->positions.last > 1) &&
      (span->positions.last == segment_tag_count(span->tag)) )
    text = g_strdup_printf( _("%s (all)"), segments );
  else
  {
    /* One segment, or a part of its tag's, reads by its ends alone */
    text = g_strdup( segments );
  }
  g_free( segments );

  return( text );
}

/**
 * deck_segment_partner_text() - name the segments a range fails against and the
 * card that set their faulty part
 * @partner: span of those segments
 *
 * Return: the translated text, released with g_free(); NULL when the check
 * compares no pairs
 */
static gchar *
deck_segment_partner_text( const deck_segment_span_t *partner )
{
  gchar *segments, *text;

  /* A segment's position within its tag starts from 1 */
  if( partner->positions.first == 0 ) return( NULL );

  segments = deck_segment_span_text( partner );
  if( deck_card_has_line(partner->card) )
  {
    text = g_strdup_printf( _("%s (%s line %d)"), segments,
        partner->card.mnemonic, partner->card.line );
  }
  else
  {
    /* Segments no deck card created, as in a structure no deck built, are named
     * by tag and position alone */
    text = g_strdup( segments );
  }
  g_free( segments );

  return( text );
}

/**
 * deck_segment_range_format() - give the text a check lists several segments with
 * @check: the check
 *
 * Return: the untranslated format, the one-segment text when it reads for both
 */
static const char *
deck_segment_range_format( const deck_segment_check_t *check )
{
  return( (check->range != NULL) ? check->range : check->single );
}

/**
 * deck_segment_check_text() - fill in a check's text
 * @format: the check's text for one segment or for a range of them
 * @segments: translated name of the faulty segments
 * @partner: translated name of the segments they fail against, NULL when the
 * check compares no pairs
 * @values: lowest and highest of each value the text gives, in order
 * @digits: significant digits each value shows, ended by 0
 *
 * Return: the translated one-line text; released with g_free()
 */
static gchar *
deck_segment_check_text( const char *format, const gchar *segments,
    const gchar *partner, const deck_value_range_t *values, const int *digits )
{
  gchar *shown[DECK_SEGMENT_CHECK_VALUES] = { NULL };

  /* Strings the text takes: the segments, their partners when the check
   * compares pairs, then each value */
  const gchar *args[DECK_SEGMENT_CHECK_VALUES + 2] = { segments, partner };
  int count = (partner == NULL) ? 1 : 2;
  gchar *text;

  _Static_assert( G_N_ELEMENTS(args) == 6,
      "the format call below passes each string of args" );

  for( int idx = 0; digits[idx] > 0; idx++ )
  {
    shown[idx] = deck_value_range_text( &values[idx], digits[idx] );
    args[count++] = shown[idx];
  }

  text = g_strdup_printf( _(format),
      args[0], args[1], args[2], args[3], args[4], args[5] );

  for( int idx = 0; idx < DECK_SEGMENT_CHECK_VALUES; idx++ )
    g_free( shown[idx] );

  return( text );
}

/**
 * deck_segment_fault_text() - compose the problem text of a range
 * @fault: range of faulty segments
 *
 * Return: the translated one-line text; released with g_free()
 */
static gchar *
deck_segment_fault_text( const deck_segment_fault_t *fault )
{
  const deck_segment_check_t *check = fault->check;
  gboolean single =
    (fault->span.positions.first == fault->span.positions.last);
  gchar *segments = deck_segment_subject_text( &fault->span );
  gchar *partner = deck_segment_partner_text( &fault->partner );
  gchar *text = deck_segment_check_text(
      single ? check->single : deck_segment_range_format(check),
      segments, partner, fault->values, check->digits );

  g_free( segments );
  g_free( partner );

  return( text );
}

/**
 * deck_card_row() - give a card's place in the card table
 * @card: card a problem lists at
 *
 * Return: the card's card_rows[] index, its number counting places from 1; -1
 * for a card of section DECK_SECTION_NONE
 */
static int
deck_card_row( deck_card_t card )
{
  return( card.number - 1 );
}

/**
 * deck_wire_faulty() - report whether a wire holds a faulty segment
 * @faults: ranges of faulty segments
 * @count: number of ranges
 * @wire: span of the wire's segments
 *
 * Return: TRUE when a range covers any of the wire's segments
 */
static gboolean
deck_wire_faulty( const deck_segment_fault_t *faults, int count,
    const deck_segment_span_t *wire )
{
  int idx = 0;

  while( (idx < count) && !((faults[idx].span.tag == wire->tag) &&
        (faults[idx].span.positions.first <= wire->positions.last) &&
        (faults[idx].span.positions.last >= wire->positions.first)) )
    idx++;

  return( idx < count );
}

/**
 * deck_scaled_wires_faulty() - report whether every wire a card scaled holds a
 * faulty segment
 * @faults: ranges failing one check, each listing at the card
 * @count: number of ranges
 *
 * A wire is a run of segments the same cards built under one tag, a copy of a
 * scaled wire included.
 *
 * Return: TRUE when a range covers part of each wire whose faulty part the card
 * set
 */
static gboolean
deck_scaled_wires_faulty( const deck_segment_fault_t *faults, int count )
{
  gboolean faulty = TRUE;
  int first = 0;

  while( faulty && (first < data.n) )
  {
    deck_segment_span_t wire =
      deck_segment_span( first, 0, faults->check->part );
    int end = first + 1;

    while( (end < data.n) && deck_step_chains_same(first, end) )
      end++;
    wire.positions.last += end - first - 1;

    /* A wire whose part another card set has no bearing on this one */
    faulty = !deck_card_same( wire.card, faults->span.card ) ||
      deck_wire_faulty( faults, count, &wire );
    first = end;
  }

  return( faulty );
}

/**
 * deck_segment_faults_list() - list each range of faulty segments as one problem
 * @faults: ranges
 * @count: number of ranges
 * @test: test of the card a range lists at
 */
static void
deck_segment_faults_list( const deck_segment_fault_t *faults, int count,
    deck_card_test_t test )
{
  for( int idx = 0; idx < count; idx++ )
  {
    const deck_segment_fault_t *fault = &faults[idx];

    /* A partner's positions start from 1, 0 for a check comparing no pairs */
    deck_locus_t locus =
    {
      .kind    = DECK_LOCUS_SEGMENT,
      .index   = fault->span.index,
      .partner = (fault->partner.positions.first > 0) ?
        (fault->partner.index + 1) : 0,
      .part    = fault->check->part,
    };
    gchar *detail = deck_segment_fault_text( fault );

    deck_address_report( deck_load_problems(),
        deck_card_address(deck_part_card(locus, test), locus.part), locus,
        fault->check->severity, detail );
    g_free( detail );
  }
}

/**
 * deck_scaled_fault_list() - list the ranges on every wire a card scaled as one
 * problem at that card
 * @faults: ranges failing one check, each listing at the card
 * @count: number of ranges
 */
static void
deck_scaled_fault_list( const deck_segment_fault_t *faults, int count )
{
  const deck_segment_check_t *check = faults->check;
  deck_address_t address = deck_card_address( faults->span.card, check->part );
  deck_segment_fault_t every = *faults;
  gchar *detail, *change;

  for( int idx = 1; idx < count; idx++ )
    deck_value_ranges_widen( every.values, faults[idx].values, check->digits );

  /* Wires failing against different segments leave those unnamed */
  detail = deck_segment_check_text( deck_segment_range_format(check),
      _("segments on every scaled wire"),
      (faults->partner.positions.first > 0) ? _("the segment each joins") : NULL,
      every.values, check->digits );
  change = deck_transform_text( DECK_LOCUS_SEGMENT, deck_card_row(address.card) );

  deck_problem_add( deck_load_problems(), address.card, check->severity,
      address.field, _("%s, after %s"), detail, change );
  g_free( detail );
  g_free( change );
}

/**
 * deck_card_faults_list() - list the ranges failing one check at one card
 * @faults: ranges
 * @count: number of ranges
 *
 * A wrong scale factor gives every wire it scaled the fault, so the scaling
 * card holds a fault they all have, while a fault on some of them lies in how
 * each was drawn.  A mutual check compares where two wires lie, so its fault
 * stays at the card that brought them together.
 */
static void
deck_card_faults_list( const deck_segment_fault_t *faults, int count )
{
  int row = deck_card_row( faults->span.card );
  gboolean scaled = !faults->check->mutual && (row >= 0) &&
    (card_rows[row].transform.kind == DECK_TRANSFORM_SCALE);

  if( !scaled )
    deck_segment_faults_list( faults, count, deck_card_sets_part );
  else if( !deck_scaled_wires_faulty(faults, count) )
    deck_segment_faults_list( faults, count, deck_card_draws_part );
  else if( count > 1 )
    deck_scaled_fault_list( faults, count );
  else
  {
    /* One range on the one wire scaled names its segments */
    deck_segment_faults_list( faults, count, deck_card_sets_part );
  }
}

/**
 * deck_segment_faults_merge() - carry each range into the one it continues
 * @faults: sorted ranges, whose first places take the merged ones
 * @count: number of ranges, at least 1
 *
 * Return: number of merged ranges
 */
static int
deck_segment_faults_merge( deck_segment_fault_t *faults, int count )
{
  int last = 0;

  for( int idx = 1; idx < count; idx++ )
  {
    if( deck_segment_faults_join(&faults[last], &faults[idx]) )
      deck_segment_fault_widen( &faults[last], &faults[idx] );
    else
    {
      /* Start a range the last one does not reach */
      last++;
      faults[last] = faults[idx];
    }
  }

  return( last + 1 );
}

/**
 * deck_segment_faults_report() - list each range of faulty segments as one
 * problem, a fault every wire of a scaling card has as one at that card, then
 * free them
 * @faults: managed array of ranges, set to NULL once freed
 */
void
deck_segment_faults_report( deck_segment_fault_t **faults )
{
  deck_segment_fault_t *ranges = *faults;
  int count = mem_array_count( ranges );

  if( count == 0 ) return;

  /* A GM card copying several tags separates each tag's copies in the structure;
   * sorting brings the ranges that meet within a tag together */
  qsort( ranges, (size_t)count, sizeof(*ranges), deck_segment_fault_compare );
  count = deck_segment_faults_merge( ranges, count );

  /* List the ranges of one check and card together, which the sort brings side
   * by side */
  for( int first = 0, end = 0; first < count; first = end )
  {
    end = first + 1;
    while( (end < count) && (ranges[end].check == ranges[first].check) &&
        deck_card_same(ranges[end].span.card, ranges[first].span.card) )
      end++;

    deck_card_faults_list( &ranges[first], end - first );
  }

  mem_array_free( faults );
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
      !((!deck_card_has_line(card_rows[idx - 1].card)) &&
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

  /* Each caller parses an open deck, so a closed one is a defect */
  if( input_fp == NULL )
  {
    BUG( "%s card repair reached with no deck open\n", mnemonic );
    return;
  }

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
 * deck_card_table_free() - release the card table and the tags its rows record
 */
void
deck_card_table_free( void )
{
  for( int idx = 0; idx < mem_array_count(card_rows); idx++ )
    mem_array_free( &card_rows[idx].tags );

  mem_array_free( &card_rows );
}
