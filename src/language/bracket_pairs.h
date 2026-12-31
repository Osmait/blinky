// The brackets of a document, up to date after each edit and each change of its tokens: which ones
// there are, in the tree of `bracket_tree.h`. `bracket_find.h`, `bracket_guides.h` and the typing
// of `edit` ask them. `docs/budgets/brackets.md` says what it holds.
//
// The app makes one for each document and gives it to the editors of that document. It follows the
// text by itself, and the line colours tell it the tokens that they find.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/stretches.h"
#include "edit/brackets.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/bracket_tree.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

// Stretches of lines that wait to be read again: as many as edits an editor makes in one command,
// or as many as brackets if there is room for fewer. With more, the closest ones become one.
#define BK_BRACKET_PENDING_MIN 64U
#define BK_BRACKET_PENDING_MAX 16384U

typedef struct bk_bracket_pairs {
    bk_bracket_tree tree;
    const bk_languages *languages;
    uint32_t text_max;       // Of the brackets of any language, in bytes.
    uint32_t language;       // `BK_INDEX_NONE`: the text has no brackets.
    bk_document *document;   // NULL until it is opened.
    const bk_tokens *tokens; // Where the tokens of its lines come from.
    uint64_t version_told;   // Of the given tokens, when the app said which ones changed.
    uint64_t version_read;   // Of the text whose lines that wait are read without its tokens.
    uint32_t tab_size;
    uint32_t lines;        // Of the text.
    uint32_t lines_known;  // The first ones, whose brackets are in the tree or waiting.
    uint32_t lines_unread; // Of the ones that wait, the first ones: these were not read yet.
    bool is_full;          // The next line has no room.
    bool pending_is_rough; // Some lines wait only because they are between two that changed.
    bool is_showing;       // Questions answer without the lines that wait.
    uint32_t brought;      // Lines of the edits since the last question, up to some limit.
    uint32_t lead_tail;    // The least indentation of the known lines after the last item.
    // The line of the right colours that was read again last, and with which ones.
    uint32_t fresh_line;
    uint64_t fresh_epoch;
    uint64_t fresh_version;
    bk_stretches pending; // Known lines that have to be read again.
    // It goes up when some bracket, or its pair, may be another one. Not when they only move.
    uint64_t version;
    uint8_t *line;
    bk_brackets_index index; // For `bk_brackets_index_set` of each editor.
    bk_colours_listener listener;
} bk_bracket_pairs;

/// Over an arena that measures it only counts. `brackets_max` brackets always have room. The
/// languages have to live longer.
bk_bracket_pairs bk_bracket_pairs_create(
    bk_arena *arena, const bk_languages *languages, uint32_t brackets_max);

/// What grows with the text.
typedef struct bk_bracket_pairs_room {
    bk_bracket_room tree;
    bk_stretches pending;
} bk_bracket_pairs_room;

/// Over an arena that measures it only counts.
bk_bracket_pairs_room bk_bracket_pairs_room_create(bk_arena *arena, uint32_t brackets_max);

/// Goes to a larger room, and what is known stays so. The one before is not used any more.
void bk_bracket_pairs_grow(bk_bracket_pairs *pairs, const bk_bracket_pairs_room *room);

/// One for each 10 bytes of the text, and 1,000 more.
uint32_t bk_bracket_pairs_usual(uint64_t text_bytes);

typedef struct bk_bracket_text_of {
    bk_document *document;
    uint32_t language;       // Or `BK_INDEX_NONE`.
    const bk_tokens *tokens; // Of the document. They live until it is closed.
    uint32_t tab_size;
} bk_bracket_text_of;

/// Starts to follow a document, without any line known. It does not move from now on. False if the
/// document has too many followers.
bk_result bk_bracket_pairs_open(bk_bracket_pairs *pairs, const bk_bracket_text_of *text);

/// Before the document or its colours are destroyed.
void bk_bracket_pairs_close(bk_bracket_pairs *pairs);

/// Another language, or other tokens for every line. No line is known.
void bk_bracket_pairs_reset(bk_bracket_pairs *pairs, uint32_t language, const bk_tokens *tokens);

void bk_bracket_pairs_tab_size(bk_bracket_pairs *pairs, uint32_t tab_size);

/// With given tokens: they are those of the text as it is now, and these lines have others, which
/// may be none. The ones that an edit touched are read again without being told. Until then, those
/// are plain, and no line more is read. If they are more than 1,024, the ones from there on are not
/// known any more, as after an edit.
void bk_bracket_pairs_given(bk_bracket_pairs *pairs, bk_stretch lines);

/// Reads up to `*lines` lines more, first the ones that wait since some edit, and takes them from
/// `*lines`. Whether all of them are known. If more wait than that, the line colours go forward by
/// so many instead: they tell the brackets of each line, and nobody colours it twice.
/// The line colours tell what changed after an edit while they run: until then, the lines below it
/// have the brackets of their old colours, as in Monaco.
/// If there is no room for the next one, it stays there until the text loses some brackets.
bool bk_bracket_pairs_run(bk_bracket_pairs *pairs, uint32_t *lines);

/// Every question does it first: the lines that wait are read. If the edits brought more than 1,024
/// lines, without the first one of each edit, the ones from there on are not known any more, and
/// `bk_bracket_pairs_run` reads them. With up to 4,096 they are read here if the text after them is
/// longer than what they bring.
void bk_bracket_pairs_ready(bk_bracket_pairs *pairs);

/// For what is painted, in place of `bk_bracket_pairs_ready`, and until `bk_bracket_pairs_shown`.
/// If hundreds of lines wait for their colours, only these go forward, up to `*lines` lines, which
/// it takes from there, and some hundred at least. They tell the brackets of each one. Of the lines
/// without colours it reads some thousands. If too many are left, it answers true, and the
/// questions until then see them with the brackets that moved with the text. Called again and
/// again, some time it answers false.
bool bk_bracket_pairs_show(bk_bracket_pairs *pairs, uint32_t *lines);
void bk_bracket_pairs_shown(bk_bracket_pairs *pairs);

bool bk_bracket_pairs_is_complete(const bk_bracket_pairs *pairs);

/// Whether some known lines wait to be read again, and not for the tokens of the app.
bool bk_bracket_pairs_is_waiting(const bk_bracket_pairs *pairs);

/// Before an edit that only takes out some brackets, in order: whether the others go on being
/// brackets and nothing else starts to be one, without reading their lines again. It is false too
/// if it is not known.
bool bk_bracket_pairs_keep(bk_bracket_pairs *pairs, const bk_colours_cut *cuts, uint32_t count);

/// After that edit, if the answer was true: its lines do not wait to be read.
void bk_bracket_pairs_kept(bk_bracket_pairs *pairs, const bk_colours_cut *cuts, uint32_t count);
