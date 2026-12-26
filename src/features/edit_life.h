// What a person does with an edit that a source suggests: goes to it with Tab, accepts it, rejects
// it or forgets it. It has no text and no places, only what `inlineCompletionsModel.ts` of Monaco
// remembers, and the ends that nobody was told yet.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// The ends that wait. With more, the oldest ones are lost.
#define BK_EDIT_ENDS_MAX 8U

/// What Tab does.
typedef enum bk_edit_key {
    BK_EDIT_KEY_NONE, // It is of the editor.
    BK_EDIT_KEY_JUMP,
    BK_EDIT_KEY_ACCEPT,
} bk_edit_key;

typedef enum bk_edit_ending {
    BK_EDIT_IGNORED,
    BK_EDIT_ACCEPTED,
    BK_EDIT_REJECTED,
} bk_edit_ending;

typedef struct bk_edit_end {
    uint32_t id;
    uint32_t next; // The one that took its place, or `BK_INDEX_NONE`.
    uint32_t look; // The first way in which it was shown. Of who calls.
    uint32_t lost; // The ends before it that did not fit.
    bk_edit_ending ending;
    bool was_shown;
    bool was_typed_over; // The person wrote something else.
} bk_edit_end;

typedef struct bk_edit_life {
    bk_edit_end ends[BK_EDIT_ENDS_MAX]; // A ring.
    uint32_t ends_first;
    uint32_t ends_count;
    uint32_t ends_lost;
    uint32_t id;
    uint32_t look;
    uint64_t flow_version; // Of the text. While it is this one, an edit comes after another one.
    bool is_there;
    bool is_shown;
    bool is_jumped; // The person went to it.
    bool is_in_flow;
    bool was_seen; // It was all on the screen when it came.
} bk_edit_life;

/// Another edit comes. The one that there was is ignored, if it is not the same one again, which
/// goes on as it was.
void bk_edit_life_begin(bk_edit_life *self, uint32_t id, bool is_seen);

/// The one that there is ends, if there is one. Nobody can reject what was never shown.
void bk_edit_life_end(bk_edit_life *self, bk_edit_ending ending, bool is_typed_over);

/// It is painted. Whether it is the first time.
bool bk_edit_life_show(bk_edit_life *self, uint32_t look);

/// The person goes on from one edit to the next one: with this version of the text, the next Tab
/// accepts what is on the screen without going there first.
void bk_edit_life_flow(bk_edit_life *self, uint64_t version);
bool bk_edit_life_flows(const bk_edit_life *self, uint64_t version);

typedef struct bk_edit_key_question {
    uint64_t version;    // Of the text.
    bool is_indenting;   // The selection is for Tab: `_tabShouldIndent`.
    bool is_place;       // It is only a place to go to.
    bool has_label;      // It is told somewhere else.
    bool wants_mark;     // `showCollapsed`.
    bool is_touched;     // The text changed after it, and not by typing it.
    bool is_hidden;      // All of it is in a fold.
    bool is_near;        // The cursor is in its lines, or in the line before or after them.
    bool is_in_its_line; // The cursor is in the first one of them.
} bk_edit_key_question;

/// It is going to be painted. If the cursor is away, that the person went there is forgotten.
void bk_edit_life_look(bk_edit_life *self, const bk_edit_key_question *question);

/// `showCollapsed`: only a mark is seen.
bool bk_edit_life_is_mark(const bk_edit_life *self, const bk_edit_key_question *question);

/// Asking changes nothing.
bk_edit_key bk_edit_life_key(const bk_edit_life *self, const bk_edit_key_question *question);

/// Takes the oldest end. False if there is none.
bool bk_edit_life_told(bk_edit_life *self, bk_edit_end *end);
