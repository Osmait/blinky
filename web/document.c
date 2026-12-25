// A document with what all its editors share.
#include "module.h"

#include "check.h"
#include "web.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ROOM_BYTES_MIN (1U << 20U)
#define EDITS_MIN 16384U
#define EDITS_MAX (1U << 28U)
#define CURSORS_USUAL 10000U
#define MARKS_USUAL 10000U
#define LINES_MAX (1U << 29U)
#define ROOM_TURNS 35U // A document grows 31 times at most.

uint64_t web_place_of(double place) {
    return place >= 0 && place < 9007199254740992.0 ? (uint64_t)place : UINT64_MAX;
}

static uint32_t number_or(double number, uint32_t usual) {
    return number >= 1 && number <= EDITS_MAX ? (uint32_t)number : usual;
}

static uint32_t lines_count(const uint8_t *text, uint32_t text_bytes) {
    uint32_t lines = 1;
    for (uint32_t at = 0; at < text_bytes; at += 1) {
        const bool is_pair = text[at] == '\r' && at + 1U < text_bytes && text[at + 1U] == '\n';
        if (text[at] == '\n' || (text[at] == '\r' && !is_pair)) lines += 1U;
    }
    return lines;
}

static uint32_t lines_now(const web_document *self) {
    const uint64_t lines = blk_text_end(blk_document_text(self->document)).line + 1U;
    return lines < LINES_MAX ? (uint32_t)lines : LINES_MAX;
}

// The colours, the brackets and the indentation, which have room for some lines each: one for each
// 8 bytes, as is usual, or twice the ones that there are if they are shorter.
static blk_result parts_open(web_document *self) {
    const uint64_t usual = self->bytes_max / 8U + 1000U;
    const uint64_t twice = 2U * (uint64_t)lines_now(self);
    const uint64_t lines = usual > twice ? usual : twice;
    self->lines_max = lines < LINES_MAX ? (uint32_t)lines : LINES_MAX;
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .lines_max = self->lines_max,
        .language = self->language,
        .allocator = web.allocator,
        .languages = web.languages,
        .document = self->document};
    blk_result result = blk_document_colours_create(&colours, &self->colours);
    if (result != BLK_OK) return result;
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = web.allocator,
        .colours = self->colours,
        .languages = web.languages,
        .document = self->document};
    result = blk_document_brackets_create(&brackets, &self->brackets);
    if (result != BLK_OK) return result;
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .lines_max = self->lines_max,
        .language = self->language,
        .allocator = web.allocator,
        .document = self->document,
        .languages = web.languages};
    return blk_document_indents_create(&indents, &self->indents);
}

static void parts_close(web_document *self) {
    if (self->indents != NULL) blk_document_indents_destroy(self->indents);
    if (self->brackets != NULL) blk_document_brackets_destroy(self->brackets);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    self->indents = NULL;
    self->brackets = NULL;
    self->colours = NULL;
}

static void document_free(web_document *self) {
    if (self->marks != NULL) blk_decorations_destroy(self->marks);
    self->marks = NULL;
    parts_close(self);
    if (self->document != NULL) {
        const blk_result result = blk_document_destroy(self->document);
        WEB_CHECK(result == BLK_OK);
    }
    web_give(self, sizeof(*self));
}

// How much each part of a document may have, by its text and by what the page said.
static blk_document_options options_of(
    web_document *self, const uint8_t *text, uint32_t text_bytes) {
    const uint32_t lines_said = number_or(web.numbers[3], 1);
    const uint32_t lines_here = lines_count(text, text_bytes);
    const uint32_t lines = lines_said > lines_here ? lines_said : lines_here;
    // One edit for each line, and there may be more lines later.
    const uint64_t edits = (uint64_t)lines + lines / 4U;
    self->edits_max = edits < EDITS_MIN ? EDITS_MIN : EDITS_MAX;
    if (edits >= EDITS_MIN && edits < EDITS_MAX) self->edits_max = (uint32_t)edits;
    self->cursors_max = number_or(web.numbers[1], CURSORS_USUAL);
    self->room_bytes = text_bytes / 4U > ROOM_BYTES_MIN ? text_bytes / 4U : ROOM_BYTES_MIN;
    if (web.numbers[0] >= 1) self->room_bytes = web_place_of(web.numbers[0]);
    const bool is_possible = self->room_bytes < UINT32_MAX;
    self->bytes_max = text_bytes + self->room_bytes;
    return (blk_document_options){.size = sizeof(blk_document_options),
        .allocator = web.allocator,
        .text = text,
        .text_bytes = text_bytes,
        .text_bytes_max = is_possible ? self->bytes_max : UINT64_MAX,
        .undo_steps_max = 4U * self->edits_max,
        .edits_max = 2U * self->cursors_max + 64U,
        .anchors_max = 8U * self->cursors_max + 1024U};
}

web_document *WEB_EXPORT(web_document_open)(
    const uint8_t *text, uint32_t text_bytes, uint32_t language) {
    WEB_CHECK(web.languages != NULL);
    web_document *self = web_new(sizeof(*self));
    if (self == NULL) {
        web.numbers[0] = BLK_OUT_OF_MEMORY;
        return NULL;
    }
    self->language = language;
    const uint32_t marks_max = number_or(web.numbers[2], MARKS_USUAL);
    blk_document_options options = options_of(self, text, text_bytes);
    web.numbers[1] = 0;
    blk_result result = blk_document_create(&options, &self->document);
    if (result == BLK_INVALID) {
        options.flags = BLK_DOCUMENT_REPLACES_INVALID;
        result = blk_document_create(&options, &self->document);
        web.numbers[1] = 1;
    }
    if (result != BLK_OK) self->document = NULL;
    if (result == BLK_OK) result = parts_open(self);
    if (result == BLK_OK) {
        result = blk_decorations_create(&web.allocator, self->document, marks_max, &self->marks);
    }
    web.numbers[0] = result;
    if (result == BLK_OK) return self;
    document_free(self);
    return NULL;
}

blk_result WEB_EXPORT(web_document_close)(web_document *self) {
    if (self->editors != NULL || self->snapshots > 0) return BLK_BUSY;
    document_free(self);
    return BLK_OK;
}

const blk_document_info *WEB_EXPORT(web_document_info)(web_document *self) {
    self->info = (blk_document_info){.size = sizeof(self->info)};
    (void)blk_document_info_get(self->document, &self->info);
    return &self->info;
}

uint32_t WEB_EXPORT(web_document_language)(const web_document *self) {
    return self->language;
}

blk_result WEB_EXPORT(web_document_language_set)(web_document *self, uint32_t language) {
    blk_result result = BLK_OK;
    if (self->colours != NULL) {
        result = blk_document_colours_language_set(self->colours, language);
        if (result == BLK_OK) result = blk_document_indents_language_set(self->indents, language);
    }
    for (web_editor *one = self->editors; one != NULL && result == BLK_OK; one = one->next) {
        result = blk_editor_language_set(one->editor, web.languages, language);
    }
    if (result == BLK_OK) self->language = language;
    return result;
}

// Room --------------------------------------------------------------------------------------------

bool web_document_grow(web_document *self, uint64_t missing_bytes) {
    uint64_t wanted = missing_bytes > self->room_bytes ? missing_bytes : self->room_bytes;
    blk_result result = blk_document_reserve(self->document, wanted);
    if (result != BLK_OK && missing_bytes > 0 && missing_bytes < wanted) {
        wanted = missing_bytes;
        result = blk_document_reserve(self->document, wanted);
    }
    if (result != BLK_OK) return false;
    self->room_bytes = wanted * 2U;
    self->bytes_max += wanted;
    self->has_new_room = true;
    return true;
}

// Whether some lines have no colours or no folds, and would have them if the parts were made again.
static bool parts_are_small(const web_document *self) {
    if (self->colours == NULL) return self->has_new_room;
    blk_document_brackets_info brackets = {.size = sizeof(brackets)};
    (void)blk_document_brackets_info_get(self->brackets, &brackets);
    if (self->has_new_room && brackets.is_full != 0) return true;
    const uint32_t lines = lines_now(self);
    return lines > self->lines_max && self->lines_max < LINES_MAX;
}

bool web_document_renew(web_document *self) {
    if (!parts_are_small(self)) return true;
    for (web_editor *one = self->editors; one != NULL; one = one->next) web_editor_parts_leave(one);
    parts_close(self);
    self->has_new_room = false;
    const bool is_open = parts_open(self) == BLK_OK;
    if (!is_open) parts_close(self);
    for (web_editor *one = self->editors; one != NULL; one = one->next) {
        (void)web_editor_parts_set(one);
    }
    return is_open;
}

// Edits -------------------------------------------------------------------------------------------

void web_document_changed(web_document *self, const web_editor *writer) {
    for (web_editor *one = self->editors; one != NULL; one = one->next) {
        if (one != writer) one->has_to_search = one->is_finding;
    }
}

blk_result WEB_EXPORT(web_document_edit)(
    web_document *self, const blk_edit *edits, uint32_t count) {
    blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    blk_result result = BLK_LIMIT_REACHED;
    for (uint32_t turn = 0; turn < ROOM_TURNS; turn += 1) {
        blk_answer answer = {.size = sizeof(answer)};
        result = blk_document_edit(self->document, &command, &answer);
        if (result == BLK_OK) break;
        // The oldest undo is only forgotten when there is a lot of it, as with a command of an
        // editor, or when more room does not help.
        const bool forgets = (command.flags & BLK_COMMAND_FORGETS) != 0;
        const bool is_short = answer.missing_bytes > 0;
        const bool is_ahead = is_short && (forgets || self->room_bytes < WEB_ROOM_AHEAD_MAX);
        if (is_ahead && web_document_grow(self, answer.missing_bytes)) continue;
        if (is_ahead && forgets) return BLK_OUT_OF_MEMORY;
        if (forgets || (!is_short && result != BLK_LIMIT_REACHED)) break;
        command.flags = BLK_COMMAND_FORGETS;
    }
    if (result == BLK_OK) web_document_changed(self, NULL);
    // What follows the text without an editor has to know of every change.
    if (result == BLK_OK && self->colours != NULL) {
        (void)blk_document_colours_run(self->colours, 0);
        (void)blk_document_brackets_run(self->brackets, 0);
    }
    return result;
}

blk_result WEB_EXPORT(web_document_newline_set)(web_document *self, uint32_t newline) {
    return blk_document_newline_set(self->document, newline, 0, NULL);
}

uint32_t WEB_EXPORT(web_document_changes)(const web_document *self, uint32_t first) {
    blk_change *changes = (blk_change *)(void *)web_buffer();
    return blk_document_changes_from(
        self->document, first, changes, WEB_BUFFER_BYTES / sizeof(blk_change));
}

double WEB_EXPORT(web_document_changes_since)(const web_document *self) {
    const uint64_t version = blk_document_changes_since(self->document);
    return (double)version;
}

// Marks -------------------------------------------------------------------------------------------

blk_result WEB_EXPORT(web_mark_add)(web_document *self, const blk_decoration_options *options) {
    blk_mark mark = {.index = 0};
    const blk_result result = blk_decorations_add(self->marks, options, &mark);
    web.numbers[0] = mark.index;
    web.numbers[1] = mark.age;
    return result;
}

blk_result WEB_EXPORT(web_mark_change)(
    web_document *self, uint32_t index, uint32_t age, const blk_decoration_options *options) {
    return blk_decorations_change(self->marks, (blk_mark){.index = index, .age = age}, options);
}

blk_result WEB_EXPORT(web_mark_remove)(web_document *self, uint32_t index, uint32_t age) {
    return blk_decorations_remove(self->marks, (blk_mark){.index = index, .age = age});
}

blk_result WEB_EXPORT(web_mark_get)(const web_document *self, uint32_t index, uint32_t age) {
    blk_decoration_options found = {.size = sizeof(found)};
    const blk_result result = blk_decorations_get(
        self->marks, (blk_mark){.index = index, .age = age}, &found);
    web.numbers[0] = (double)found.start;
    web.numbers[1] = (double)found.end;
    return result;
}

void WEB_EXPORT(web_marks_clear)(web_document *self, uint32_t owner) {
    blk_decorations_clear(self->marks, owner);
}
