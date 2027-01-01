// What the files of the bridge share.
#pragma once

#include "bridge.h"

#include <blinky.h>

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

/// A document that asks for so much more room each time forgets its oldest undo and does not grow.
#define BLK_BRIDGE_ROOM_AHEAD_MAX (64ULL << 20U)
#define BLK_BRIDGE_TAB_SIZE 4U
#define BLK_BRIDGE_LINES_MAX (1U << 29U)

struct blk_bridge_document {
    blk_document *document;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_decorations *marks;
    blk_bridge_editor *editors; // The first one.
    uint32_t counts;
    uint32_t language;
    uint32_t tab_size; // Of all its editors. Zero until the first one opens.
    uint32_t cursors_max;
    uint32_t edits_max;  // Of each of its editors.
    uint64_t room_bytes; // That it asks for the next time.
    bool has_replaced;   // Something was not UTF-8.
    bool is_of_any;      // Any thread may call, one at a time.
    // Any thread, all of them.
    _Atomic uintptr_t thread;
    atomic_bool is_inside;
    atomic_bool has_left;      // An editor or a view was left, and waits for `blk_bridge_enter`.
    atomic_uint_fast32_t uses; // The app has it, and each editor, view and snapshot too.
};

struct blk_bridge_editor {
    blk_bridge_document *owner;
    blk_bridge_editor *next; // Of the same document.
    blk_editor *editor;
    blk_folds *folds;
    blk_finding *finding; // NULL until the first search.
    blk_bridge_view *view;
    uint64_t found_version; // Of the document that was searched.
    bool is_finding;        // It is open.
    atomic_bool is_left;
};

/// What a row of the last frame has, to find it again. What paints it may have changed, as when its
/// brackets get their colours, and the letters are still there.
typedef struct blk_bridge_row {
    uint64_t stamp;
    uint64_t width_before;
    uint32_t line;
    uint32_t row_in_line;
    uint32_t bytes;
    uint32_t reserved;
} blk_bridge_row;

struct blk_bridge_view {
    blk_bridge_editor *owner;
    blk_view *view;
    blk_bridge_measure measure;
    void *context;
    void (*forget)(void *context);
    blk_frame frame;       // The last one.
    blk_bridge_bytes rows; // A `blk_bridge_row` for each one of the last frame that the app has.
    uint64_t rows_version; // Of the text that they have.
    uint64_t number;       // No other view of the program has it.
    atomic_bool is_left;
};

/// A block with zeros, or NULL.
void *blk_bridge_new(uint64_t bytes);
void blk_bridge_give(void *block, uint64_t bytes);

/// Whether somebody is inside. Every function of the bridge that says so checks it.
bool blk_bridge_is_inside(const blk_bridge_document *self);

/// More memory, twice as much each time. False if there is none.
bool blk_bridge_document_grow(blk_bridge_document *self, uint64_t missing_bytes);
/// Before a key has to forget the oldest undo.
void blk_bridge_document_grow_ahead(blk_bridge_document *self);
/// More room for the colours, the brackets and the indentation, if some lines had none.
void blk_bridge_document_widen(blk_bridge_document *self);
/// The places of some edits, in bytes.
blk_result blk_bridge_edits_place(blk_bridge_document *self, blk_edit *edits, uint32_t count);

/// One use less, of something that is not there any more. The last one takes the document with it.
void blk_bridge_document_use_end(blk_bridge_document *self);

/// Takes out of the core what the app does not have. Its document is inside, or of nobody.
void blk_bridge_editor_destroy(blk_bridge_editor *self);
void blk_bridge_view_destroy(blk_bridge_view *self);

/// Searches some more. True if there is no more to search.
bool blk_bridge_find_rest(blk_bridge_editor *self);

/// After BLK_NEEDS_WIDTHS: true if the app gave them, so that it is asked again.
bool blk_bridge_widths_given(blk_bridge_view *self, blk_result result, uint32_t *turns);
