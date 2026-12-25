// What the parts of the layer share.
#pragma once

#include "web.h"

#include <blinky.h>

#include <stdbool.h>
#include <stdint.h>

/// A document that asks for so much more room each time forgets its oldest undo and does not grow.
#define WEB_ROOM_AHEAD_MAX (64U << 20U)

/// What there is once in the module.
typedef struct web_module {
    blk_allocator allocator; // Over the heap.
    blk_languages *languages;
    blk_lexer *lexer; // Only to know the language of a file.
    uint32_t languages_count;
    double numbers[WEB_NUMBERS];
} web_module;

extern web_module web;

/// Where the memory of the module comes from. A test has its own.
void *web_memory_base(void);
bool web_memory_grow(void *context, uint64_t bytes);

/// A block with zeros, or NULL.
void *web_new(uint64_t bytes);

struct web_document {
    blk_document *document;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_decorations *marks;
    web_editor *editors; // The first one.
    uint32_t language;
    uint32_t tab_size; // Of all its editors. Zero until the first one opens.
    uint32_t cursors_max;
    uint32_t edits_max; // Of each of its editors.
    uint32_t snapshots;
    bool has_new_room;   // Since the colours and the others were made.
    uint64_t room_bytes; // That it asks for the next time.
    uint64_t bytes_max;  // Of the text and its undo, with what was reserved.
    uint32_t lines_max;  // That the colours and the others have room for.
    blk_document_info info;
};

struct web_editor {
    web_document *owner;
    web_editor *next; // Of the same document.
    blk_editor *editor;
    blk_view *view;
    blk_folds *folds;
    blk_finding *finding;  // NULL until the first search.
    bool is_finding;       // It is open.
    bool has_to_search;    // The text changed since the last search.
    bool has_to_repeat;    // The last command has its room now, and waits for a search to end.
    uint32_t find_command; // The last one, to do it again with more room. A search is none.
    uint32_t find_index;
    // What was folded, while the folds are made again.
    blk_fold_saved *saved;
    uint32_t saved_count;
    uint32_t has_folded_imports;
    blk_editor_settings settings;
    blk_view_settings look;
    blk_editor_command command;
    blk_editor_answer answer;
    blk_frame frame;
    blk_view_info view_info;
    blk_view_hit hit;
    blk_view_box box;
    blk_finding_state found;
};

/// A place that the page says. One that no text has is refused by the core.
uint64_t web_place_of(double place);

/// Asks for more room for a document: at least so many bytes.
bool web_document_grow(web_document *self, uint64_t missing_bytes);

/// Makes again what has no room for the lines that there are now. False if there is no memory: the
/// lines that do not fit are plain.
bool web_document_renew(web_document *self);

/// The text changed, so each open box of find has to search again. The one of `writer` does it by
/// itself, and NULL is none.
void web_document_changed(web_document *self, const web_editor *writer);

/// What an editor reads of its document, or nothing before it is destroyed.
blk_result web_editor_parts_set(web_editor *self);
void web_editor_parts_leave(web_editor *self);

/// After a call that answered `result`: true if it lacked the width of some letters, and now it has
/// them. `turns` starts at zero and ends what would never end.
bool web_widths_given(web_editor *self, blk_result result, uint32_t *turns);
