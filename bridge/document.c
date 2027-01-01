// A document with what all its editors share, its thread, and when it ends.
#include "bridge.h"
#include "check.h"
#include "inside.h"

#include <blinky.h>

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ROOM_BYTES_MIN (1U << 20U)
#define EDITS_MIN 16384U
#define EDITS_MAX (1U << 28U)
#define CURSORS_USUAL 10000U
#define MARKS_USUAL 10000U
#define ROOM_TURNS 35U // A document grows 31 times at most.
#define CHANGES_STEP 64U

// Making it ---------------------------------------------------------------------------------------

static uint32_t number_or(uint32_t number, uint32_t usual) {
    if (number == 0) return usual;
    return number < EDITS_MAX ? number : EDITS_MAX;
}

static uint32_t lines_count(blk_piece text) {
    uint64_t lines = 1;
    for (uint64_t at = 0; at < text.text_bytes; at += 1) {
        const uint8_t byte = text.text[at];
        if (byte > '\r') continue;
        const bool is_pair = byte == '\r' && at + 1U < text.text_bytes &&
                             text.text[at + 1U] == '\n';
        if (byte == '\n' || (byte == '\r' && !is_pair)) lines += 1U;
    }
    return lines < BLK_BRIDGE_LINES_MAX ? (uint32_t)lines : BLK_BRIDGE_LINES_MAX;
}

// The colours, the brackets and the indentation, which have room for some lines each: one for each
// 8 bytes, as is usual, or twice the ones that there are if they are shorter.
static blk_result parts_open(blk_bridge_document *self, uint64_t bytes_max, uint32_t lines_now) {
    const uint64_t usual = bytes_max / 8U + 1000U;
    const uint64_t twice = 2U * (uint64_t)lines_now;
    const uint64_t lines = usual > twice ? usual : twice;
    const uint32_t lines_max = lines < BLK_BRIDGE_LINES_MAX ? (uint32_t)lines
                                                            : BLK_BRIDGE_LINES_MAX;
    const blk_languages *languages = blk_bridge_languages();
    if (languages == NULL) return BLK_OUT_OF_MEMORY;
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .lines_max = lines_max,
        .language = self->language,
        .allocator = blk_bridge_allocator,
        .languages = languages,
        .document = self->document};
    blk_result result = blk_document_colours_create(&colours, &self->colours);
    if (result != BLK_OK) return result;
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = blk_bridge_allocator,
        .colours = self->colours,
        .languages = languages,
        .document = self->document};
    result = blk_document_brackets_create(&brackets, &self->brackets);
    if (result != BLK_OK) return result;
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .lines_max = lines_max,
        .language = self->language,
        .allocator = blk_bridge_allocator,
        .document = self->document,
        .languages = languages};
    return blk_document_indents_create(&indents, &self->indents);
}

static void document_free(blk_bridge_document *self) {
    while (self->editors != NULL) {
        blk_bridge_editor *editor = self->editors;
        self->editors = editor->next;
        blk_bridge_editor_destroy(editor);
    }
    if (self->marks != NULL) blk_decorations_destroy(self->marks);
    if (self->indents != NULL) blk_document_indents_destroy(self->indents);
    if (self->brackets != NULL) blk_document_brackets_destroy(self->brackets);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    if (self->document != NULL) {
        const blk_result result = blk_document_destroy(self->document);
        BLK_BRIDGE_CHECK(result == BLK_OK);
    }
    blk_bridge_give(self, sizeof(*self));
}

// How much each part of a document may have, by its text and by what the app said.
static blk_document_options options_of(
    blk_bridge_document *self, const blk_bridge_document_options *options, uint32_t lines_here) {
    const uint32_t lines_said = number_or(options->lines_max, 1);
    const uint32_t lines = lines_said > lines_here ? lines_said : lines_here;
    // One edit for each line, and there may be more lines later.
    const uint64_t edits = (uint64_t)lines + lines / 4U;
    self->edits_max = edits < EDITS_MIN ? EDITS_MIN : EDITS_MAX;
    if (edits >= EDITS_MIN && edits < EDITS_MAX) self->edits_max = (uint32_t)edits;
    self->cursors_max = number_or(options->cursors_max, CURSORS_USUAL);
    const uint64_t bytes = options->text.text_bytes;
    self->room_bytes = bytes / 4U > ROOM_BYTES_MIN ? bytes / 4U : ROOM_BYTES_MIN;
    if (options->room_bytes > 0) self->room_bytes = options->room_bytes;
    // One that no document can have is refused by the core.
    const bool is_possible = bytes < UINT32_MAX && self->room_bytes < UINT32_MAX;
    return (blk_document_options){.size = sizeof(blk_document_options),
        .allocator = blk_bridge_allocator,
        .text = options->text.text,
        .text_bytes = bytes,
        .text_bytes_max = is_possible ? bytes + self->room_bytes : UINT64_MAX,
        .undo_steps_max = 4U * self->edits_max,
        .edits_max = 2U * self->cursors_max + 64U,
        .anchors_max = 8U * self->cursors_max + 1024U};
}

static uintptr_t thread_now(void) {
    static _Thread_local uint8_t here;
    return (uintptr_t)&here;
}

blk_result blk_bridge_document_open(
    const blk_bridge_document_options *options, blk_bridge_document **document) {
    blk_bridge_document *self = blk_bridge_new(sizeof(*self));
    if (self == NULL) return BLK_OUT_OF_MEMORY;
    self->is_of_any = options->callers == BLK_BRIDGE_CALLERS_ONE_AT_A_TIME;
    self->language = options->language;
    self->counts = options->counts;
    atomic_init(&self->thread, thread_now());
    atomic_init(&self->uses, 1U);
    const uint32_t lines = lines_count(options->text);
    blk_document_options made = options_of(self, options, lines);
    blk_result result = blk_document_create(&made, &self->document);
    if (result == BLK_INVALID) {
        made.flags = BLK_DOCUMENT_REPLACES_INVALID;
        result = blk_document_create(&made, &self->document);
        self->has_replaced = true;
    }
    if (result != BLK_OK) self->document = NULL;
    if (result == BLK_OK) result = parts_open(self, made.text_bytes_max, lines);
    if (result == BLK_OK) {
        result = blk_decorations_create(&blk_bridge_allocator, self->document,
            number_or(options->marks_max, MARKS_USUAL), &self->marks);
    }
    if (result != BLK_OK) {
        document_free(self);
        return result;
    }
    *document = self;
    return BLK_OK;
}

// Its thread and its end --------------------------------------------------------------------------

// Takes out what was left. A view goes before its editor, whichever was left first.
static void left_sweep(blk_bridge_document *self) {
    if (!atomic_exchange(&self->has_left, false)) return;
    blk_bridge_editor **link = &self->editors;
    while (*link != NULL) {
        blk_bridge_editor *one = *link;
        if (one->view != NULL && atomic_load(&one->view->is_left))
            blk_bridge_view_destroy(one->view);
        if (one->view == NULL && atomic_load(&one->is_left)) {
            *link = one->next;
            blk_bridge_editor_destroy(one);
        } else {
            link = &one->next;
        }
    }
}

static bool is_of_this_thread(const blk_bridge_document *self) {
    return self->is_of_any || atomic_load(&self->thread) == thread_now();
}

blk_result blk_bridge_enter(blk_bridge_document *self) {
    if (!is_of_this_thread(self)) return BLK_BRIDGE_OTHER_THREAD;
    if (atomic_exchange(&self->is_inside, true)) return BLK_BUSY;
    // Another thread may have adopted it just now.
    if (!is_of_this_thread(self)) {
        atomic_store(&self->is_inside, false);
        return BLK_BRIDGE_OTHER_THREAD;
    }
    left_sweep(self);
    return BLK_OK;
}

void blk_bridge_exit(blk_bridge_document *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    atomic_store(&self->is_inside, false);
}

bool blk_bridge_is_inside(const blk_bridge_document *self) {
    return atomic_load(&self->is_inside) && is_of_this_thread(self);
}

blk_result blk_bridge_document_adopt(blk_bridge_document *self) {
    if (atomic_exchange(&self->is_inside, true)) return BLK_BUSY;
    atomic_store(&self->thread, thread_now());
    atomic_store(&self->is_inside, false);
    return BLK_OK;
}

void blk_bridge_document_use_end(blk_bridge_document *self) {
    // Nobody else can reach it any more, so this thread is as good as any other one.
    if (atomic_fetch_sub(&self->uses, 1U) == 1U) document_free(self);
}

blk_result blk_bridge_document_close(blk_bridge_document *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    if (atomic_load(&self->uses) > 1U) return BLK_BUSY;
    document_free(self);
    return BLK_OK;
}

void blk_bridge_document_leave(blk_bridge_document *self) {
    blk_bridge_document_use_end(self);
}

// What it says ------------------------------------------------------------------------------------

blk_bridge_text blk_bridge_document_text(blk_bridge_document *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    return blk_bridge_text_of(blk_document_text(self->document), self->counts);
}

blk_document *blk_bridge_document_raw(const blk_bridge_document *self) {
    return self->document;
}

blk_document_info blk_bridge_document_info(const blk_bridge_document *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    return info;
}

bool blk_bridge_document_replaced_invalid(const blk_bridge_document *self) {
    return self->has_replaced;
}

uint32_t blk_bridge_document_language(const blk_bridge_document *self) {
    return self->language;
}

blk_result blk_bridge_document_language_set(blk_bridge_document *self, uint32_t language) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    blk_result result = blk_document_colours_language_set(self->colours, language);
    if (result == BLK_OK) result = blk_document_indents_language_set(self->indents, language);
    for (blk_bridge_editor *one = self->editors; one != NULL && result == BLK_OK; one = one->next) {
        result = blk_editor_language_set(one->editor, blk_bridge_languages(), language);
    }
    if (result == BLK_OK) self->language = language;
    return result;
}

blk_piece blk_bridge_document_colour(const blk_bridge_document *self, uint32_t token) {
    blk_piece name = {.text = NULL};
    // It stays without letters if nobody knows the token.
    if (token != BLK_PIECE_NO_TYPE) {
        (void)blk_document_colours_type(self->colours, token, &name.text, &name.text_bytes);
    }
    return name;
}

// Room --------------------------------------------------------------------------------------------

bool blk_bridge_document_grow(blk_bridge_document *self, uint64_t missing_bytes) {
    uint64_t wanted = missing_bytes > self->room_bytes ? missing_bytes : self->room_bytes;
    blk_result result = blk_document_reserve(self->document, wanted);
    if (result != BLK_OK && missing_bytes > 0 && missing_bytes < wanted) {
        wanted = missing_bytes;
        result = blk_document_reserve(self->document, wanted);
    }
    if (result != BLK_OK) return false;
    self->room_bytes = wanted * 2U;
    return true;
}

void blk_bridge_document_grow_ahead(blk_bridge_document *self) {
    if (self->room_bytes < BLK_BRIDGE_ROOM_AHEAD_MAX) (void)blk_bridge_document_grow(self, 0);
}

void blk_bridge_document_widen(blk_bridge_document *self) {
    blk_document_colours_info colours = {.size = sizeof(colours)};
    (void)blk_document_colours_info_get(self->colours, &colours);
    blk_document_brackets_info brackets = {.size = sizeof(brackets)};
    (void)blk_document_brackets_info_get(self->brackets, &brackets);
    blk_document_indents_info indents = {.size = sizeof(indents)};
    (void)blk_document_indents_info_get(self->indents, &indents);
    if (colours.is_full + brackets.is_full + indents.is_full == 0) return;
    (void)blk_bridge_document_grow(self, 0); // Without memory, those lines stay plain.
}

// Edits -------------------------------------------------------------------------------------------

blk_result blk_bridge_edits_place(blk_bridge_document *self, blk_edit *edits, uint32_t count) {
    const blk_bridge_text text = blk_bridge_document_text(self);
    for (uint32_t index = 0; index < count; index += 1) {
        blk_range range = {.start = 0};
        const blk_result result = blk_bridge_text_range(
            &text, edits[index].start, edits[index].end, &range);
        if (result != BLK_OK) return result;
        edits[index].start = range.start;
        edits[index].end = range.end;
    }
    return BLK_OK;
}

blk_result blk_bridge_document_edit(blk_bridge_document *self, blk_edit *edits, uint32_t count) {
    if (count == 0) return BLK_NOTHING_TO_DO;
    blk_result result = blk_bridge_edits_place(self, edits, count);
    if (result != BLK_OK) return result;
    blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    for (uint32_t turn = 0; turn < ROOM_TURNS; turn += 1) {
        blk_answer answer = {.size = sizeof(answer)};
        result = blk_document_edit(self->document, &command, &answer);
        if (result == BLK_OK) break;
        // The oldest undo is only forgotten when there is a lot of it, as with a command of an
        // editor, or when more room does not help.
        const bool forgets = (command.flags & BLK_COMMAND_FORGETS) != 0;
        const bool is_short = answer.missing_bytes > 0;
        const bool is_ahead = is_short && (forgets || self->room_bytes < BLK_BRIDGE_ROOM_AHEAD_MAX);
        if (is_ahead && blk_bridge_document_grow(self, answer.missing_bytes)) continue;
        if (is_ahead && forgets) return BLK_OUT_OF_MEMORY;
        if (forgets || (!is_short && result != BLK_LIMIT_REACHED)) break;
        command.flags = BLK_COMMAND_FORGETS;
    }
    return result;
}

blk_result blk_bridge_document_undo(blk_bridge_document *self, bool is_redo) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    blk_result result = BLK_LIMIT_REACHED;
    for (uint32_t turn = 0; turn < ROOM_TURNS; turn += 1) {
        blk_answer answer = {.size = sizeof(answer)};
        result = is_redo ? blk_document_redo(self->document, &answer)
                         : blk_document_undo(self->document, &answer);
        if (result == BLK_OK || answer.missing_bytes == 0) return result;
        if (!blk_bridge_document_grow(self, answer.missing_bytes)) return result;
    }
    return result;
}

blk_result blk_bridge_document_newline_set(blk_bridge_document *self, uint32_t newline) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    const blk_result result = blk_document_newline_set(self->document, newline, 0, NULL);
    return result == BLK_NOTHING_TO_DO ? BLK_OK : result;
}

blk_result blk_bridge_document_changes(const blk_bridge_document *self, blk_bridge_bytes *changes) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    blk_change some[CHANGES_STEP];
    uint32_t first = 0;
    for (;;) {
        const uint32_t count = blk_document_changes_from(self->document, first, some, CHANGES_STEP);
        if (first >= count) return BLK_OK;
        const uint32_t here = count - first < CHANGES_STEP ? count - first : CHANGES_STEP;
        const uint64_t bytes = here * sizeof(some[0]);
        if (!blk_bridge_bytes_grow(changes, bytes)) return BLK_OUT_OF_MEMORY;
        (void)memcpy(&changes->items[changes->used], some, (size_t)bytes);
        changes->used += bytes;
        first += here;
    }
}

// Marks -------------------------------------------------------------------------------------------

blk_result blk_bridge_mark_add(
    blk_bridge_document *self, const blk_decoration_options *mark, blk_mark *added) {
    const blk_bridge_text text = blk_bridge_document_text(self);
    blk_decoration_options options = *mark;
    blk_range range = {.start = 0};
    const blk_result result = blk_bridge_text_range(&text, mark->start, mark->end, &range);
    if (result != BLK_OK) return result;
    options.start = range.start;
    options.end = range.end;
    return blk_decorations_add(self->marks, &options, added);
}

blk_result blk_bridge_mark_get(blk_bridge_document *self, blk_mark mark, blk_range *places) {
    const blk_bridge_text text = blk_bridge_document_text(self);
    blk_decoration_options found = {.size = sizeof(found)};
    blk_result result = blk_decorations_get(self->marks, mark, &found);
    if (result == BLK_OK) result = blk_bridge_text_count(&text, found.start, &places->start);
    return result == BLK_OK ? blk_bridge_text_count(&text, found.end, &places->end) : result;
}

blk_result blk_bridge_mark_remove(blk_bridge_document *self, blk_mark mark) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    return blk_decorations_remove(self->marks, mark);
}

void blk_bridge_marks_clear(blk_bridge_document *self, uint32_t owner) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self));
    blk_decorations_clear(self->marks, owner);
}

// Snapshots ---------------------------------------------------------------------------------------

struct blk_bridge_snapshot {
    blk_bridge_document *owner; // It lives as long as this.
    blk_snapshot *snapshot;
    uint32_t counts;
};

blk_result blk_bridge_snapshot_take(blk_bridge_document *document, blk_bridge_snapshot **snapshot) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(document));
    blk_bridge_snapshot *self = blk_bridge_new(sizeof(*self));
    if (self == NULL) return BLK_OUT_OF_MEMORY;
    const blk_result result = blk_snapshot_take(document->document, &self->snapshot);
    if (result != BLK_OK) {
        blk_bridge_give(self, sizeof(*self));
        return result;
    }
    self->owner = document;
    self->counts = document->counts;
    atomic_fetch_add(&document->uses, 1U);
    *snapshot = self;
    return BLK_OK;
}

blk_bridge_text blk_bridge_snapshot_text(const blk_bridge_snapshot *self) {
    return blk_bridge_text_of(blk_snapshot_text(self->snapshot), self->counts);
}

void blk_bridge_snapshot_leave(blk_bridge_snapshot *self) {
    blk_bridge_document *owner = self->owner;
    blk_snapshot_release(self->snapshot);
    blk_bridge_give(self, sizeof(*self));
    blk_bridge_document_use_end(owner);
}
