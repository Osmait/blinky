// What a view paints: the rows on the screen with their letters, colours and marks, the zones
// between them, the cursors and the selections. It is the render state of PLAN.md.
//
// There are two frames. The one that the app has stays as it is until it asks for the next one,
// whatever happens to the text. The next one takes from it every row that did not change, and only
// makes the others. A row has a stamp, which is another number if what is painted in it changed:
// the app keeps what it drew for each stamp.
#pragma once

// The app has some of these types too.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "language/given_tokens.h"
#include "text/marks.h"
#include "view/bracket_looks.h"
#include "view/decorations.h"
#include "view/layers.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/row_marks.h"
#include "view/row_order.h"
#include "view/row_pieces.h"
#include "view/row_text.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_FRAME_ROW_IS_LAST (1U << 0U) // Of its line.
#define BK_FRAME_ROW_IS_CUT (1U << 1U)  // It has more letters, which are not here.
#define BK_FRAME_ROW_IS_LATE (1U << 2U) // It has no colours yet.
// It has letters with a look that may be wider or narrower: BK_DECORATION_MOVES_LETTERS.
#define BK_FRAME_ROW_MOVES_LETTERS (1U << 3U)
#define BK_FRAME_ROW_IS_FINAL (1U << 4U) // The empty line after the last line break.
// Its letters are not where the text says: `view/row_order.h`. Its `start_width` and its `width`
// are then its left and its right side on the screen.
#define BK_FRAME_ROW_IS_ORDERED (1U << 5U)
#define BK_FRAME_ROW_FROM_RIGHT (1U << 6U) // Its line goes from right to left. It is ordered too.

typedef blk_frame_row bk_frame_row;

typedef blk_frame_zone bk_frame_zone;

/// The part of a selection that is in a row.
typedef blk_frame_selection bk_frame_selection;

typedef blk_frame_cursor bk_frame_cursor;

/// What the rows of a frame share.
typedef enum bk_frame_part {
    BK_FRAME_TEXT = 0, // Bytes.
    BK_FRAME_PIECES,
    BK_FRAME_DECORATIONS,
} bk_frame_part;
#define BK_FRAME_PARTS 3U

/// The most that one row may take of what there is for all of them, so that no row is empty because
/// of the ones above it. The rows that want less take only that. The one of the main cursor has all
/// of its letters.
typedef struct bk_frame_share {
    uint32_t most[BK_FRAME_PARTS]; // `UINT32_MAX` if everything fits.
    // Pixels from the start of the rows. A row that does not fit first loses what is before them,
    // which is not on the screen. It moves by halves of a screen, so that most rows stay.
    uint32_t left;
} bk_frame_share;

/// In a piece, `token` is the type of its colour, or `BK_INDEX_NONE`. The app has to find its name
/// before the text changes, because the lexer may give the number to another one.
typedef struct bk_frame {
    bk_scroll_window window;
    bk_frame_row *rows;
    uint8_t *text;
    bk_row_pieces pieces;
    bk_row_decoration *decorations; // Of each row together, the ones painted first at the start.
    bk_frame_zone *zones;
    bk_frame_selection *selections;
    bk_frame_cursor *cursors;
    uint32_t rows_count;
    uint32_t text_bytes;
    uint32_t decorations_count;
    uint32_t zones_count;
    uint32_t selections_count;
    uint32_t cursors_count;
    // Things that did not fit. Letters are never lost without BK_FRAME_ROW_IS_CUT.
    uint32_t left_out;
    uint32_t widths_left_out; // Of those, letters without room for their width.
    // The `width` of the widest row. One from right to left takes what its letters take, because
    // the rest of it is as wide as the screen.
    uint64_t widest;
    bk_frame_share share; // The next frame starts with it.
    bool is_late;         // Some colours are not the right ones yet: the next frames go on.
} bk_frame;

typedef struct bk_frame_limits {
    bk_row_pieces_limits pieces;
    uint32_t rows_max;
    uint32_t text_max;
    uint32_t decorations_max; // Of all the rows together.
    uint32_t zones_max;
    uint32_t selections_max; // Parts of them in rows, and cursors.
    uint32_t tokens_max;     // Of one row.
} bk_frame_limits;

/// What does not change from a frame to the next one. If it does, every row is made again.
typedef struct bk_frame_options {
    bk_decorations_filter filter; // `paint` is not read.
    uint32_t row_bytes_max;       // `stopRenderingLineAfter`, in bytes.
    uint32_t colour_lines;        // That one frame may colour to have the right state of its rows.
    bk_blanks blanks;
    bool is_control_shown;
} bk_frame_options;

/// The first row of a line that is seen, painted wherever it is asked, and not where it is. The
/// numbers of the rows and the top of the screen may move while the frame is made, so both are
/// found then.
typedef struct bk_frame_pick {
    int32_t top; // Pixels from the top of the screen.
    uint32_t height;
    uint32_t line;
} bk_frame_pick;

/// What it paints. The decorations and the colours may be NULL, and there may be no layers.
typedef struct bk_frame_source {
    bk_scroll *scroll;
    uint32_t units;             // Of the width of a letter, in each pixel. Zero is one.
    const bk_frame_pick *picks; // From above to below: these, and not the rows that are seen.
    uint32_t picks_count;       // Zero for the ones that are seen.
    const bk_decorations *decorations;
    const bk_layer *layers; // Besides the decorations.
    uint32_t layers_count;  // Up to `BK_LAYERS_MAX`.
    uint32_t selections_count;
    bk_colours *colours;
    const bk_given *given[BK_GIVEN_LAYERS]; // Each one goes over the ones before. Or NULL.
    const bk_bracket_looks *brackets;       // Or NULL.
    const bk_selection *selections;
    // Of each selection: on which side of a cut or of a hint its cursor is, as
    // `bk_projection_aside`. With zero, or without them, `affinity` says it.
    const uint32_t *asides;
    bk_affinity affinity;
    uint32_t lines_spent; // Of `colour_lines`, before the frame.
    // Orders the rows that have letters from right to left, or NULL. Its rules have the
    // decorations, the colours and the layers of tokens that are here.
    bk_row_order *order;
    const bk_row_order_rules *order_rules;
} bk_frame_source;

/// What is known of a row that was painted. Its line follows the text.
typedef struct bk_frame_memory {
    uint32_t line;
    uint32_t row_in_line;
    uint32_t start; // Of its line, in bytes of the text.
    uint32_t end;
    uint32_t joined;
    uint32_t state;            // Of the colours before its line.
    uint64_t brackets;         // `bk_bracket_seen_number`, or zero.
    uint64_t brackets_version; // Of them all, when that was found.
    bool is_dirty;             // Its text changed.
    bool is_painted;           // It has the colours of its state.
    bool has_selection;
    bool is_long;      // A line that is cut in parts: its rows may change without an edit.
    bool is_lost;      // Something had no room besides its share, so it may have it the next time.
    uint32_t left_out; // What it adds to the one of the frame.
    uint32_t wanted[BK_FRAME_PARTS]; // With all the room.
    bool is_main;                    // It has the main cursor, so it takes all of its letters.
    int8_t asked;   // What the decorations of its line say of its direction, as -1, 0 or 1.
    uint64_t order; // `bk_row_order_number`, or zero if it is as the text says.
    uint64_t hints; // What `bk_row_text_hints` says of the widths of its hints.
} bk_frame_memory;

typedef struct bk_frames {
    bk_document *document;
    bk_projection *over; // The one that tells them the changes, or NULL if it is the document.
    bk_frame frames[2];
    bk_frame_memory *memory[2];
    bk_frame_limits limits;
    bk_frame_options options;
    bk_row_tokens tokens;
    bk_given_merged merged[2]; // The tokens of a row with one layer, and with the next one.
    bk_row_range *selected;    // Of the row that is being made.
    uint32_t *seen;            // The selections that some row may have.
    bk_bracket_seen brackets;
    uint64_t brackets_version;      // Before the frame that is being made.
    bk_bracket_looks bracket_looks; // Of the current frame.
    uint32_t current;               // The frame that the app has.
    uint64_t stamps;                // The last one given.
    uint64_t version;               // Of the projection, when the current frame was made.
    uint64_t widths;                // Of the projection then: the ones of the letters.
    uint64_t names_version;         // Of the lexer of the colours: the numbers of the types.
    uint64_t states_version;        // The same for the states.
    const bk_colours *colours;
    const bk_given *given[BK_GIVEN_LAYERS]; // As they were then.
    uint64_t given_versions[BK_GIVEN_LAYERS];
    // As they were then too.
    bool has_order;
    bk_row_direction direction;
    uint64_t order_width;
    bool is_stale; // No row may be used again.
} bk_frames;

bk_frames bk_frames_create(bk_arena *arena, const bk_frame_limits *limits);

/// From now on it follows a document. Its address cannot change meanwhile.
bk_result bk_frames_attach(
    bk_frames *frames, bk_document *document, const bk_frame_options *options);
/// The same for the frames of a view, which hear the changes from its projection.
void bk_frames_attach_over(
    bk_frames *frames, bk_projection *projection, const bk_frame_options *options);
void bk_frames_detach(bk_frames *frames);

void bk_frames_options_set(bk_frames *frames, const bk_frame_options *options);

/// Makes the next frame, which is valid until this is called again. NULL if the width of some
/// letter is missing, also in a row that does not wrap: then the last one is still valid.
const bk_frame *bk_frames_next(bk_frames *frames, const bk_frame_source *source);
