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

  /* Index of the first segment and patch the card adds; -1 for a card the
   * geometry parser has not read at its loop */
  int         first[DECK_ELEMENT_COUNT];
} deck_card_row_t;

/* Problem texts an element kind's check appends after a card's first fault
 * text: how many elements of the card fail the check, and the card and line
 * creating the earlier element a pair fault lies against */
typedef struct
{
  const char *failing_count;
  const char *pair_partner;
} element_kind_texts_t;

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

/* Card field holding one part of the elements a geometry card adds */
typedef struct
{
  const char          *mnemonic;
  deck_element_part_t  part;
  deck_field_t         field;
} deck_element_part_field_t;

/* Text of the first fault and count of faulty elements of one card a check
 * found at fault */
typedef struct
{
  deck_card_t  card;
  gchar       *text;
  int          count;
} deck_card_faults_t;

/* Faults one element check found, grouped by the card creating each element */
struct deck_element_faults
{
  deck_element_t       kind;
  deck_severity_t      severity;
  deck_element_part_t  part;
  deck_card_faults_t  *cards;
};

/* CE closes the comments, GE the geometry and EN the commands; cards after
 * EN stay in the command section, where the parser stops reading */
static const deck_section_end_t section_ends[DECK_SECTION_COUNT] =
{
  [DECK_SECTION_COMMENT]  = { .close = "CE", .next = DECK_SECTION_GEOMETRY },
  [DECK_SECTION_GEOMETRY] = { .close = "GE", .next = DECK_SECTION_COMMAND  },
  [DECK_SECTION_COMMAND]  = { .close = "EN", .next = DECK_SECTION_COMMAND  },
};

/* Fields holding each element part per geometry mnemonic, ended by a row
 * naming no mnemonic; a part no row names for a card names the whole card.
 * The position field is the first end's or corner's X on GW, SP and SM cards,
 * the first end's angle on GA, the length on GH, and on GM the X translation
 * placing its copies; the subdivision field is the segment count of GW, GA
 * and GH */
static const deck_element_part_field_t element_part_fields[] =
{
  { .mnemonic = "GW", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "GA", .part = DECK_PART_POSITION, .field = DECK_FIELD_F2 },
  { .mnemonic = "GH", .part = DECK_PART_POSITION, .field = DECK_FIELD_F2 },
  { .mnemonic = "GM", .part = DECK_PART_POSITION, .field = DECK_FIELD_F4 },
  { .mnemonic = "SP", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "SM", .part = DECK_PART_POSITION, .field = DECK_FIELD_F1 },
  { .mnemonic = "GW", .part = DECK_PART_SUBDIVISION, .field = DECK_FIELD_I2 },
  { .mnemonic = "GA", .part = DECK_PART_SUBDIVISION, .field = DECK_FIELD_I2 },
  { .mnemonic = "GH", .part = DECK_PART_SUBDIVISION, .field = DECK_FIELD_I2 },
  { .mnemonic = NULL }
};

/* Problem texts of each element kind */
static const element_kind_texts_t element_kind_texts[DECK_ELEMENT_COUNT] =
{
  [DECK_ELEMENT_SEGMENT] =
  {
    /* xgettext:c-format */
    .failing_count = N_("%s; segments of this card failing this check: %d"),
    /* xgettext:c-format */
    .pair_partner  = N_("%s; segment %d belongs to %s at line %d"),
  },
  [DECK_ELEMENT_PATCH] =
  {
    /* xgettext:c-format */
    .failing_count = N_("%s; patches of this card failing this check: %d"),
    /* xgettext:c-format */
    .pair_partner  = N_("%s; patch %d belongs to %s at line %d"),
  },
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
    .first        = { [DECK_ELEMENT_SEGMENT] = -1, [DECK_ELEMENT_PATCH] = -1 },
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
      deck_repair_log( moved, _("Moved CM card from the geometry into the comments") );
      break;

    case DECK_SECTION_COMMAND:
      deck_repair_log( moved, _("Moved CM card from the commands into the comments") );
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
        _("Comments lacked their CE card; inserted one") );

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
      _("Command card in geometry section") );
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
          _("Geometry data card error\n"
            "Unexpected EOF while reading input file\n"
            "Appending a default GE card") );
      break;

    case DECK_SECTION_COMMAND:
      deck_repair_log( appended,
          _("Command data card error\n"
            "Unexpected EOF while reading input file\n"
            "Appending a default EN card") );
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
  mem_array_free( &card_rows );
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
static deck_card_t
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
 * deck_card_of_fault() - name the card holding the structure part a run error
 * names
 * @subject: structure part the error names
 * @index: 0-based segment a FAULT_SUBJECT_SEGMENT error names
 *
 * A segment names the geometry card that added it, the ground parameters the
 * deck's last GN card, which sets the ground its sweep computes, and an error
 * naming no part the GE card closing the structure.
 *
 * Return: the card; a card of section DECK_SECTION_NONE when the card table
 * holds no such card
 */
deck_card_t
deck_card_of_fault( fault_subject_t subject, int index )
{
  deck_card_t card = { .section = DECK_SECTION_NONE };

  switch( subject )
  {
    case FAULT_SUBJECT_NONE:
      card = deck_card_last( DECK_SECTION_GEOMETRY,
          section_ends[DECK_SECTION_GEOMETRY].close );
      break;

    case FAULT_SUBJECT_SEGMENT:
      card = deck_card_of_element( DECK_ELEMENT_SEGMENT, index );
      break;

    case FAULT_SUBJECT_GROUND:
      card = deck_card_last( DECK_SECTION_COMMAND, "GN" );
      break;

    case FAULT_SUBJECT_COUNT:
      BUG( "fault subject %d names no structure part\n", subject );
      break;
  }

  return( card );
}

/**
 * element_part_field() - name the card field holding one part of the
 * elements a geometry card adds
 * @mnemonic: mnemonic of the card that added the elements
 * @part: element part a fault names
 *
 * Return: the field, DECK_FIELD_NONE for a part no field of the card holds
 */
static deck_field_t
element_part_field( const char *mnemonic, deck_element_part_t part )
{
  const deck_element_part_field_t *row = element_part_fields;

  while( (row->mnemonic != NULL) &&
      !((row->part == part) && (strcmp(row->mnemonic, mnemonic) == 0)) )
    row++;

  return( (row->mnemonic != NULL) ? row->field : DECK_FIELD_NONE );
}

/**
 * element_problem_record() - record a problem at the card field holding one
 * part of a card's elements
 * @card: card that added the faulty elements
 * @severity: problem severity
 * @part: part of the elements at fault, DECK_PART_NONE for whole elements
 * @text: problem text
 */
static void
element_problem_record( deck_card_t card, deck_severity_t severity,
    deck_element_part_t part, const char *text )
{
  deck_problem_add( deck_load_problems(), card, severity,
      element_part_field(card.mnemonic, part), "%s", text );
}

/**
 * deck_element_report() - record a problem at the geometry card that added a structure element
 * @kind: element kind, a wire segment or a surface patch
 * @index: 0-based index of the faulty element among its kind
 * @severity: problem severity
 * @part: part of the element at fault, DECK_PART_NONE for the whole element
 * @fmt: printf-style message format, translated by the caller
 * @...: arguments matching @fmt
 *
 * The problem names the card field holding @part, or the whole card for a
 * part none of the card's fields holds.
 */
void
deck_element_report( deck_element_t kind, int index, deck_severity_t severity,
    deck_element_part_t part, const char *fmt, ... )
{
  deck_card_t card = deck_card_of_element( kind, index );
  va_list args;
  gchar *text;

  va_start( args, fmt );
  text = g_strdup_vprintf( fmt, args );
  va_end( args );

  element_problem_record( card, severity, part, text );
  g_free( text );
}

/**
 * deck_element_faults_new() - start collecting the faults one element check finds
 * @kind: element kind the check judges
 * @severity: severity of each problem the collection lists
 * @part: part of the elements at fault, DECK_PART_NONE for whole elements
 *
 * Return: an empty collection, which deck_element_faults_report() lists and frees
 */
deck_element_faults_t *
deck_element_faults_new( deck_element_t kind, deck_severity_t severity,
    deck_element_part_t part )
{
  deck_element_faults_t *faults = NULL;

  mem_new( &faults );
  *faults = (deck_element_faults_t){ .kind = kind, .severity = severity,
    .part = part };

  return( faults );
}

/**
 * deck_element_fault_add() - add one faulty element to a check's collection
 * @faults: the check's fault collection
 * @index: 0-based index of the faulty element among its kind
 * @fmt: printf-style fault text, translated by the caller
 * @...: arguments matching @fmt
 *
 * The first faulty element of each card keeps its text; later ones of that
 * card add to its count.
 */
void
deck_element_fault_add( deck_element_faults_t *faults, int index,
    const char *fmt, ... )
{
  deck_card_t card = deck_card_of_element( faults->kind, index );
  int count = mem_array_count( faults->cards );
  int found = count - 1;

  /* Search from the newest card, since a check visits a card's elements in turn */
  while( (found >= 0) && !deck_card_same(faults->cards[found].card, card) )
    found--;

  if( found >= 0 )
    faults->cards[found].count++;
  else
  {
    va_list args;

    /* A card's first faulty element keeps its text */
    mem_array_realloc( &faults->cards, count + 1 );
    va_start( args, fmt );
    faults->cards[count] = (deck_card_faults_t){ .card = card,
      .text = g_strdup_vprintf(fmt, args), .count = 1 };
    va_end( args );
  }
}

/**
 * deck_element_pair_fault_add() - add one faulty element whose fault lies
 * against an earlier element to a check's collection
 * @faults: the check's fault collection
 * @index: 0-based index of the faulty element among its kind
 * @partner: 0-based index of the earlier element of that kind the fault lies
 * against
 * @fmt: printf-style fault text naming both elements, translated by the caller
 * @...: arguments matching @fmt
 *
 * The fault lists at the card creating @index, as a compiler reports a
 * redefinition at its second site, and its text names the card and line
 * creating @partner.
 */
void
deck_element_pair_fault_add( deck_element_faults_t *faults, int index,
    int partner, const char *fmt, ... )
{
  deck_card_t partner_card = deck_card_of_element( faults->kind, partner );
  va_list args;
  gchar *text;

  va_start( args, fmt );
  text = g_strdup_vprintf( fmt, args );
  va_end( args );

  if( deck_card_has_line(partner_card) )
  {
    char *label = deck_card_label( partner_card );

    deck_element_fault_add( faults, index,
        _(element_kind_texts[faults->kind].pair_partner),
        text, partner + 1, label, partner_card.line );
    g_free( label );
  }
  else
  {
    /* A partner no deck card created, as in a structure no deck built, is
     * named by the fault text alone */
    deck_element_fault_add( faults, index, "%s", text );
  }
  g_free( text );
}

/**
 * deck_element_faults_report() - list one problem per card a check found at
 * fault, then free the collection
 * @faults: the check's fault collection, set to NULL once freed
 *
 * Each problem gives its card's first fault and, when more of that card's
 * elements fail, how many fail in all.
 */
void
deck_element_faults_report( deck_element_faults_t **faults )
{
  deck_element_faults_t *collection = *faults;
  int count = mem_array_count( collection->cards );

  for( int idx = 0; idx < count; idx++ )
  {
    deck_card_faults_t *entry = &collection->cards[idx];

    if( entry->count > 1 )
    {
      gchar *text = g_strdup_printf( _(element_kind_texts[collection->kind].failing_count),
          entry->text, entry->count );

      element_problem_record( entry->card, collection->severity,
          collection->part, text );
      g_free( text );
    }
    else
    {
      /* A card holding one faulty element needs no count */
      element_problem_record( entry->card, collection->severity,
          collection->part, entry->text );
    }
    g_free( entry->text );
  }

  mem_array_free( &collection->cards );
  mem_free( faults );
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
 * deck_card_table_free() - release the card table at teardown
 */
void
deck_card_table_free( void )
{
  mem_array_free( &card_rows );
}
