// Words, as `WordOperations` and `WordPartOperations` of Monaco: moving by them, deleting them,
// and selecting them with the mouse.
#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Letters of a line that the finders went over, in bytes of the text.
typedef struct bk_word_stretch {
    uint32_t from;
    uint32_t to; // As `from` for none.
    // Only of a run: the class of its letters, and of the ones around it. Past the line, a blank.
    uint8_t sort;
    uint8_t before;
    uint8_t after;
} bk_word_stretch;

typedef enum bk_word_seen_kind {
    BK_WORD_SEEN_RUN,        // All the letters in a row of one class.
    BK_WORD_SEEN_PART_LEFT,  // A part of a word, or of a run, as going to the left cuts it.
    BK_WORD_SEEN_PART_RIGHT, // The same, to the right.
    BK_WORD_SEEN_FAR_LEFT,   // From the start of a word of letters, with none after it.
    BK_WORD_SEEN_FAR_RIGHT,  // Up to the start of a word of letters, with none before it.
    BK_WORD_SEEN_KINDS,
} bk_word_seen_kind;

#define BK_WORD_SEEN_EACH 4U

/// The last ones of each kind. The cursors of a command are often in the same word, and only the
/// first one reads it. All zeros at the start, and again when the text or the separators change.
typedef struct bk_word_seen {
    bk_word_stretch of[BK_WORD_SEEN_KINDS][BK_WORD_SEEN_EACH];
    uint8_t next[BK_WORD_SEEN_KINDS]; // The oldest one.
} bk_word_seen;

/// `WordCharacterClassifier`: which letters end words. Spaces and tabs are blanks; the
/// separators are taken a letter at a time.
typedef struct bk_word_classes {
    const bk_moves *moves;
    bk_name separators;
    uint64_t ascii[2];  // A bit for each separator below 128.
    bk_word_seen *seen; // NULL if nothing is remembered.
} bk_word_classes;

/// The letters that end a word: these, or the usual ones if the text is NULL.
bk_name bk_words_separators(bk_name separators);

/// The words of `wordSeparators`, or of the usual separators when `separators.text` is NULL.
bk_word_classes bk_words_of(const bk_moves *moves, bk_name separators);

/// `moveWordLeft` and `moveWordRight`, or the word parts. `has_many`: there is more than one
/// cursor, so a fast start stops at every separator.
bk_spot bk_words_left(const bk_word_classes *words, bk_spot spot, bk_word_way way, bool has_many);
bk_spot bk_words_right(const bk_word_classes *words, bk_spot spot, bk_word_way way);

/// `deleteWordLeft` and `deleteWordRight` of an empty selection, without the pairs that the
/// editor closed. False when there is nothing to delete: at the start or the end of the text.
bool bk_words_delete_left(const bk_word_classes *words, bk_spot place, bk_word_way way,
    bool is_spacing, bk_selection *range);
bool bk_words_delete_right(const bk_word_classes *words, bk_spot place, bk_word_way way,
    bool is_spacing, bk_selection *range);

/// `deleteInsideWord` of an empty selection.
bk_selection bk_words_delete_inside(const bk_word_classes *words, bk_spot place, bool is_word_only);

/// `getWordAtPosition`: the word of letters that touches `spot` at either end. False if none.
bool bk_words_at(const bk_word_classes *words, bk_spot spot, bk_selection *word);

/// `WordOperations.word`: a double click at `spot` selects its word; dragging grows the selection
/// a word at a time.
bk_cursor bk_words_select(
    const bk_word_classes *words, const bk_cursor *cursor, bool is_selecting, bk_spot spot);

/// Runs BK_DO_WORD_LEFT and BK_DO_WORD_RIGHT.
bk_done bk_words_move(bk_editor *editor, const bk_moves *moves, const bk_do *command);

/// Runs BK_DO_WORD_DELETE_LEFT, BK_DO_WORD_DELETE_RIGHT and BK_DO_DELETE_WORD.
bk_done bk_words_do(bk_editor *editor, const bk_do *command);
