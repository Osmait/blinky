#include "edit/links.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/edits.h"
#include "edit/executor.h"
#include "edit/spots.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_links bk_links_create(bk_arena *arena, uint32_t ranges_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(ranges_max < UINT32_MAX / 2U);
    if (ranges_max == 0) return (bk_links){.ranges_max = 0};
    const uint64_t bytes = sizeof(bk_anchor) * 2U * (uint64_t)ranges_max;
    return (bk_links){
        .anchors = bk_arena_take(arena, bytes, alignof(bk_anchor)), .ranges_max = ranges_max};
}

// The two anchors of a range.
static bk_anchor *links_ends(const bk_links *self, uint32_t index) {
    BK_ASSERT(self->anchors != NULL);
    BK_ASSERT(index < self->ranges_max);
    const uint32_t at = 2U * index;
    return &self->anchors[at];
}

void bk_links_end(bk_editor *editor) {
    bk_links *self = &editor->links;
    BK_ASSERT(editor->document != NULL);
    BK_ASSERT(self->count <= self->ranges_max);
    for (uint32_t index = 0; index < 2U * self->count; index += 1) {
        bk_anchor_remove(editor->document, self->anchors[index]);
    }
    self->count = 0;
    self->is_due = false;
}

bk_link bk_links_range(const bk_editor *editor, uint32_t index) {
    const bk_links *self = &editor->links;
    BK_ASSERT(index < self->count);
    const bk_anchor *ends = links_ends(self, index);
    bk_link range = {.start = bk_anchor_place(editor->document, ends[0]).at,
        .end = bk_anchor_place(editor->document, ends[1]).at};
    // Others took out all of it, and wrote there.
    if (range.start > range.end) range.start = range.end;
    BK_ASSERT(range.start <= range.end);
    return range;
}

// `containsPosition`, of the cursor when it is the only one: also at the ends.
static bool links_has_cursor(const bk_editor *editor, bk_link range) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(range.start <= range.end);
    if (editor->cursors.count > 1) return false;
    const bk_reader reader = bk_document_reader(editor->document);
    const uint64_t place = bk_spot_byte(&reader, editor->cursors.cursors[0].place);
    return range.start <= place && place <= range.end;
}

// `AlwaysGrowsWhenTypingAtEdges`. What other people write at an end is not of the name, or it would
// go to all the other ranges.
static bk_result links_add(bk_editor *editor, bk_link range) {
    bk_links *self = &editor->links;
    BK_ASSERT(self->count < self->ranges_max);
    BK_ASSERT(range.start <= range.end);
    bk_anchor *ends = links_ends(self, self->count);
    const bk_side others = range.start == range.end ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
    const bk_result start = bk_anchor_add_apart(
        editor->document, range.start, BK_SIDE_BEFORE, others, &ends[0]);
    BK_ASSERT(start != BK_INVALID);
    if (start != BK_OK) return start;
    const bk_result end = bk_anchor_add_apart(
        editor->document, range.end, BK_SIDE_AFTER, BK_SIDE_BEFORE, &ends[1]);
    if (end == BK_OK) {
        self->count += 1;
    } else {
        bk_anchor_remove(editor->document, ends[0]);
    }
    return end;
}

bk_result bk_links_set(bk_editor *editor, const bk_link *ranges, uint32_t count,
    bk_first_word first_word, void *context) {
    bk_links *self = &editor->links;
    BK_ASSERT(ranges != NULL || count == 0);
    if (editor->is_in_sequence) return BK_BUSY;
    bk_editor_follow(editor);
    bk_links_end(editor);
    uint32_t first = 0;
    while (first < count && !links_has_cursor(editor, ranges[first])) first += 1;
    if (first == count) return BK_NOTHING_TO_DO;
    if (count > self->ranges_max) return BK_LIMIT_REACHED;
    bk_result result = links_add(editor, ranges[first]);
    for (uint32_t index = 0; index < count && result == BK_OK; index += 1) {
        if (index != first) result = links_add(editor, ranges[index]);
    }
    BK_ASSERT(result != BK_INVALID);
    if (result != BK_OK) bk_links_end(editor);
    self->first_word = first_word;
    self->context = context;
    return result;
}

// Whether the edits left something in a range other than the first one. After a selection from one
// to the other, the text of the first one would take the place of the letter that was typed.
static bool links_is_shared(const bk_editor *editor) {
    const bk_document *document = editor->document;
    BK_ASSERT(editor->links.count > 0);
    BK_ASSERT(document->changes_first <= document->changes_count);
    for (uint32_t other = 1; other < editor->links.count; other += 1) {
        const bk_link range = bk_links_range(editor, other);
        for (uint32_t at = document->changes_first; at < document->changes_count; at += 1) {
            const bk_change *change = &document->changes[at];
            if (change->start.of[BK_SUM_BYTES] <= range.end &&
                change->end_new.of[BK_SUM_BYTES] >= range.start) {
                return true;
            }
        }
    }
    return false;
}

// Whether other people took out all of a range and wrote there. Its text is not the same as the one
// of the others any more, and what is written in it would go beside theirs.
static bool links_is_gone(const bk_editor *editor) {
    BK_ASSERT(editor->links.count > 0);
    BK_ASSERT(editor->links.count <= editor->links.ranges_max);
    for (uint32_t index = 0; index < editor->links.count; index += 1) {
        const bk_anchor *ends = links_ends(&editor->links, index);
        const uint32_t start = bk_anchor_place(editor->document, ends[0]).at;
        if (start > bk_anchor_place(editor->document, ends[1]).at) return true;
    }
    return false;
}

// Whether two parts of the text are the same.
static bool links_is_same(const bk_reader *reader, bk_link one, bk_link other) {
    BK_ASSERT(one.start <= one.end);
    BK_ASSERT(other.start <= other.end);
    const uint64_t size = one.end - one.start;
    if (other.end - other.start != size) return false;
    uint64_t at = 0;
    while (at < size) {
        const bk_chunk a = bk_reader_chunk_after(reader, (bk_byte){(uint32_t)(one.start + at)});
        const bk_chunk b = bk_reader_chunk_after(reader, (bk_byte){(uint32_t)(other.start + at)});
        uint64_t bytes = a.size_bytes < b.size_bytes ? a.size_bytes : b.size_bytes;
        if (bytes > size - at) bytes = size - at;
        BK_ASSERT(bytes > 0);
        if (!bk_memory_is_equal(a.text, b.text, bytes)) return false;
        at += bytes;
    }
    return true;
}

void bk_links_check(bk_editor *editor) {
    const bk_links *self = &editor->links;
    BK_ASSERT(self->count <= self->ranges_max);
    // What was written in the first one goes to the others when the command ends.
    if (self->count == 0 || self->is_due) return;
    bool is_right = !links_is_gone(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_link first = bk_links_range(editor, 0);
    for (uint32_t index = 1; is_right && index < self->count; index += 1) {
        is_right = links_is_same(&reader, first, bk_links_range(editor, index));
    }
    if (is_right) return;
    BK_SEEN(LINK_CHANGED_BY_OTHERS);
    bk_links_end(editor);
}

void bk_links_undone(bk_editor *editor) {
    BK_ASSERT(editor->links.count <= editor->links.ranges_max);
    BK_ASSERT(!editor->document->is_locked);
    editor->links.is_due = false; // It took back what waited too, or it is not of these ranges.
    bk_links_check(editor);
}

void bk_links_look(bk_editor *editor) {
    bk_links *self = &editor->links;
    BK_ASSERT(self->count <= self->ranges_max);
    if (self->count == 0) return;
    if (links_is_gone(editor)) {
        bk_links_end(editor);
        return;
    }
    const bk_document *document = editor->document;
    const bk_link first = bk_links_range(editor, 0);
    bool is_inside = document->changes_count > document->changes_first;
    // `intersectRanges`: the range as it is now, and what each edit took out. Touching is enough.
    const uint32_t from = document->changes_first;
    for (uint32_t index = from; is_inside && index < document->changes_count; index += 1) {
        const bk_change *change = &document->changes[index];
        BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_old.of[BK_SUM_BYTES]);
        is_inside = change->start.of[BK_SUM_BYTES] <= first.end &&
                    change->end_old.of[BK_SUM_BYTES] >= first.start;
    }
    // With text that waits for the others, they are not the same, so what touches them ends them.
    if ((is_inside || self->is_due) && links_is_shared(editor)) {
        if (is_inside) BK_SEEN(LINK_SHARED);
        bk_links_end(editor);
    } else if (is_inside) {
        self->is_due = true;
    } else {
        bk_links_check(editor);
    }
}

// Whether a letter of UTF-8 starts there, or the text ends.
static bool links_is_letter(bk_name text, uint32_t at) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(text.text != NULL);
    return at == text.size || (text.text[at] & 0xC0U) != 0x80U;
}

// The edit that makes range `index` the same as `text`, without what they share at both ends.
static void links_write(bk_editor *editor, const bk_reader *reader, uint32_t index, bk_name text) {
    BK_SEEN(LINK_WRITTEN);
    const bk_link range = bk_links_range(editor, index);
    const uint64_t size = range.end - range.start;
    BK_ASSERT(index > 0);
    BK_ASSERT(text.size <= editor->line_bytes_max);
    uint32_t before = 0;
    uint32_t after = 0;
    if (size <= editor->line_bytes_max) {
        uint8_t *copy = &editor->lines[editor->line_bytes_max];
        (void)bk_reader_copy(reader, (bk_byte){(uint32_t)range.start}, copy, size);
        const bk_name old = {.text = copy, .size = (uint32_t)size};
        const uint32_t shared = old.size < text.size ? old.size : text.size;
        while (before < shared && old.text[before] == text.text[before]) before += 1;
        if (before == old.size && before == text.size) return;
        // Not in the middle of a letter, of either one.
        while (!links_is_letter(old, before) || !links_is_letter(text, before)) before -= 1;
        while (after < shared - before &&
               old.text[old.size - after - 1U] == text.text[text.size - after - 1U]) {
            after += 1;
        }
        while (!links_is_letter(text, text.size - after)) after -= 1;
    }
    const bk_selection place = {.anchor = bk_spot_at(reader, range.start + before),
        .place = bk_spot_at(reader, range.end - after)};
    bk_executor_add(
        &editor->executor, reader, place, &text.text[before], text.size - before - after, false);
}

// Whether the first range is one word, copied in `text`.
static bool links_first(bk_editor *editor, const bk_reader *reader, bk_name *text) {
    const bk_links *self = &editor->links;
    const bk_link first = bk_links_range(editor, 0);
    const uint64_t size = first.end - first.start;
    BK_ASSERT(self->count > 0);
    if (size > editor->line_bytes_max) return false;
    const bk_line line = bk_spot_at(reader, first.start).line;
    if (bk_spot_at(reader, first.end).line.at != line.at) return false;
    (void)bk_reader_copy(reader, (bk_byte){(uint32_t)first.start}, editor->lines, size);
    *text = (bk_name){.text = editor->lines, .size = (uint32_t)size};
    if (self->first_word != NULL) {
        return self->first_word(self->context, text->text, text->size) == text->size;
    }
    const bk_language *language = editor->language == BK_INDEX_NONE
                                      ? NULL
                                      : &editor->languages->languages[editor->language];
    return bk_language_first_word(language, &editor->room, *text) == text->size;
}

static bool links_sync(bk_editor *editor, bk_answer *answer) {
    bk_name text;
    BK_ASSERT(editor->cursors.count == 1);
    BK_ASSERT(!editor->is_in_sequence);
    const bk_reader reader = bk_document_reader(editor->document);
    if (!links_first(editor, &reader, &text)) {
        bk_links_end(editor);
        return false;
    }
    bk_executor *executor = &editor->executor;
    bk_executor_start(executor);
    bk_executor_command(executor, bk_cursor_selection(&editor->cursors.cursors[0]), BK_AFTER_END);
    for (uint32_t index = 1; index < editor->links.count; index += 1) {
        links_write(editor, &reader, index, text);
    }
    if (!executor->is_over && executor->commands[0].count == 0) return false;
    const bk_edit_kind kind = editor->last_edit;
    const uint64_t version = editor->document->version;
    const bool was_open = bk_document_group_is_open(editor->document);
    bk_document_group_open(editor->document);
    editor->links.is_due = false; // From here on they are the same, or they go.
    const bk_do edits = {.kind = BK_DO_EDITS};
    const bk_done done = bk_edits_run(editor, &edits);
    if (done.result != BK_OK) {
        if (!was_open) bk_document_group_close(editor->document);
        bk_links_end(editor);
    }
    editor->last_edit = kind;
    answer->forgotten_records += done.answer.forgotten_records;
    answer->is_almost_full = done.answer.is_almost_full;
    return editor->document->version != version;
}

bool bk_links_follow(bk_editor *editor, bk_answer *answer) {
    bk_links *self = &editor->links;
    BK_ASSERT(editor->cursors.count > 0);
    if (self->count == 0) return false;
    if (editor->cursors.count > 1) {
        bk_links_end(editor);
        return false;
    }
    const bool has_edited = self->is_due && links_sync(editor, answer);
    self->is_due = false;
    if (self->count > 0 && !links_has_cursor(editor, bk_links_range(editor, 0))) {
        bk_links_end(editor);
    }
    BK_ASSERT(!self->is_due);
    return has_edited;
}
