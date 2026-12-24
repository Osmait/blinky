#include "text/marks_model.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/anchors.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marker.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define MODEL_MARKS_MAX 40U
#define MODEL_EDITS_MAX 4U
#define MODEL_NEAR_BYTES 12U

typedef struct model_mark {
    bk_mark mark;
    uint32_t start; // Units of UTF-16.
    uint32_t end;
    uint32_t flags;
    uint32_t value;
} model_mark;

typedef struct model {
    bk_document *document;
    bk_marks marks;
    model_mark list[MODEL_MARKS_MAX];
    uint32_t count;
    uint32_t values; // The last one given.
} model;

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t
    memory_of_marks[(MODEL_MARKS_MAX + 1U) * sizeof(bk_mark_node)];

static uint32_t source_take(source *from, uint32_t limit) {
    const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
    from->at += 1;
    return byte % limit;
}

// Some letter of the text, as a byte.
static uint32_t model_place(const model *self, source *from, uint32_t first, uint32_t span) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t left = bk_reader_end(&reader).of[BK_SUM_BYTES] - first;
    uint32_t byte = first + source_take(from, (left < span ? left : span) + 1U);
    while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

static uint32_t model_units(const model *self, uint32_t byte) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_UNITS];
}

// Whether one of the marks with BK_MARK_IS_WIDE is in the list.
static bool model_is_wide(const model *self, bk_mark mark) {
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (self->list[index].mark.index != mark.index) continue;
        return (self->list[index].flags & BK_MARK_IS_WIDE) != 0;
    }
    TEST_CHECK(false);
    return false;
}

// The same ones as in a search of all, without the others.
static void model_search_wide(const model *self, bk_mark_range range) {
    bk_marks_walk walk = bk_marks_search(&self->marks, range);
    bk_marks_walk wide = bk_marks_search_wide(&self->marks, range);
    bk_mark_found found;
    bk_mark_found own;
    while (bk_marks_next(&self->marks, &walk, &found)) {
        if (!model_is_wide(self, found.mark)) continue;
        TEST_CHECK(bk_marks_next(&self->marks, &wide, &own));
        TEST_CHECK(own.mark.index == found.mark.index);
        TEST_CHECK(own.range.start == found.range.start && own.range.end == found.range.end);
    }
    TEST_CHECK(!bk_marks_next(&self->marks, &wide, &own));
}

// A sum that is too large gives the same answers, but slowly.
static void model_check_end_max(const bk_marks *marks, uint32_t index) {
    const bk_mark_node *node = &marks->nodes[index];
    uint32_t end_max = node->end;
    const uint32_t below[] = {node->left, node->right};
    for (uint32_t side = 0; side < 2; side += 1) {
        if (below[side] == UINT32_MAX) continue;
        TEST_CHECK(marks->nodes[below[side]].parent == index);
        const uint32_t end = marks->nodes[below[side]].end_max + node->shift;
        if (end > end_max) end_max = end;
    }
    TEST_CHECK(node->end_max == end_max);
}

static void model_check(const model *self) {
    TEST_CHECK(self->marks.count == self->count);
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_mark *expected = &self->list[index];
        TEST_CHECK(bk_marks_is_used(&self->marks, expected->mark));
        TEST_CHECK(bk_marks_value(&self->marks, expected->mark) == expected->value);
        const bk_mark_range range = bk_marks_range(&self->marks, expected->mark);
        TEST_CHECK(model_units(self, range.start) == expected->start);
        TEST_CHECK(model_units(self, range.end) == expected->end);
        model_check_end_max(&self->marks, expected->mark.index);
    }
}

static void model_search(const model *self, source *from) {
    const uint32_t start = model_place(self, from, 0, UINT8_MAX);
    const uint32_t end = model_place(self, from, start, UINT8_MAX);
    uint32_t expected = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const bk_mark_range range = bk_marks_range(&self->marks, self->list[index].mark);
        if (range.start <= end && range.end >= start) expected += 1;
    }
    bk_marks_walk walk = bk_marks_search(&self->marks, (bk_mark_range){start, end});
    bk_mark_found found;
    bk_mark_found last = {.value = 0};
    uint32_t count = 0;
    while (bk_marks_next(&self->marks, &walk, &found)) {
        TEST_CHECK(found.range.start <= end);
        TEST_CHECK(found.range.end >= start);
        const bk_mark_range range = bk_marks_range(&self->marks, found.mark);
        TEST_CHECK(range.start == found.range.start);
        TEST_CHECK(range.end == found.range.end);
        TEST_CHECK(bk_marks_value(&self->marks, found.mark) == found.value);
        // Always after the last one, so none comes twice.
        if (count > 0 && range.start == last.range.start) {
            TEST_CHECK(range.end >= last.range.end);
            if (range.end == last.range.end) TEST_CHECK(found.mark.index > last.mark.index);
        } else if (count > 0) {
            TEST_CHECK(range.start > last.range.start);
        }
        last = found;
        count += 1;
        TEST_CHECK(count <= expected);
    }
    TEST_CHECK(count == expected);
    model_search_wide(self, (bk_mark_range){start, end});
    TEST_CHECK(!bk_marks_next(&self->marks, &walk, &found));
}

static void model_add(model *self, source *from) {
    const uint32_t start = model_place(self, from, 0, UINT8_MAX);
    const uint32_t end = model_place(self, from, start, 2U * MODEL_NEAR_BYTES);
    self->values += 1;
    const bk_mark_options options = {.range = {.start = start, .end = end},
        .flags = source_take(from, 2U * BK_MARK_IS_WIDE),
        .value = self->values};
    bk_mark added;
    const bk_result result = bk_marks_add(&self->marks, &options, &added);
    if (self->count == MODEL_MARKS_MAX) {
        TEST_CHECK(result == BK_LIMIT_REACHED);
        return;
    }
    TEST_CHECK(result == BK_OK);
    self->list[self->count] = (model_mark){.mark = added,
        .start = model_units(self, start),
        .end = model_units(self, end),
        .flags = options.flags,
        .value = options.value};
    self->count += 1;
}

static void model_change(model *self, source *from) {
    if (self->count == 0) return;
    model_mark *mark = &self->list[source_take(from, self->count)];
    const uint32_t start = model_place(self, from, 0, UINT8_MAX);
    const uint32_t end = model_place(self, from, start, 2U * MODEL_NEAR_BYTES);
    self->values += 1;
    const bk_mark_options options = {.range = {.start = start, .end = end},
        .flags = source_take(from, 2U * BK_MARK_IS_WIDE),
        .value = self->values};
    bk_marks_change(&self->marks, mark->mark, &options);
    mark->start = model_units(self, start);
    mark->end = model_units(self, end);
    mark->flags = options.flags;
    mark->value = options.value;
}

static void model_remove(model *self, source *from) {
    if (self->count == 0) return;
    const uint32_t index = source_take(from, self->count);
    const bk_mark mark = self->list[index].mark;
    bk_marks_remove(&self->marks, mark);
    TEST_CHECK(!bk_marks_is_used(&self->marks, mark));
    self->count -= 1;
    self->list[index] = self->list[self->count];
}

static void model_follow(model *self, bool moves_all) {
    const bk_document *document = self->document;
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        const bk_change *change = &document->changes[index];
        const uint32_t start = change->start.of[BK_SUM_UNITS];
        const uint32_t end = change->end_old.of[BK_SUM_UNITS];
        for (uint32_t at = 0; at < self->count; at += 1) {
            model_mark *mark = &self->list[at];
            const bool is_covered = start <= mark->start && mark->end <= end;
            if (is_covered && (mark->flags & BK_MARK_COLLAPSES) != 0) {
                mark->start = start;
                mark->end = start;
                continue;
            }
            const bool start_after = (mark->flags & BK_MARK_START_AFTER) != 0;
            const bool end_after = (mark->flags & BK_MARK_END_AFTER) != 0;
            mark->start = marker_move(
                mark->start, start_after ? BK_SIDE_AFTER : BK_SIDE_BEFORE, change, moves_all);
            mark->end = marker_move(
                mark->end, end_after ? BK_SIDE_AFTER : BK_SIDE_BEFORE, change, moves_all);
            if (mark->end < mark->start) mark->end = mark->start;
        }
    }
}

static void model_edit(model *self, source *from) {
    static const char *const texts[] = {
        "", "", "a", "\n", "\xC3\xB1\xE4\xBD\xA0", "xyz", "abcdefghi"};
    static const uint32_t sizes[] = {0, 0, 1, 1, 5, 3, 9};
    const bool moves_all = source_take(from, 4) == 0;
    blk_edit edits[MODEL_EDITS_MAX];
    const uint32_t count = 1U + source_take(from, MODEL_EDITS_MAX);
    uint32_t start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        start = model_place(self, from, start, UINT8_MAX);
        const uint32_t chosen = source_take(from, 7);
        const bool removes = source_take(from, 2) == 0;
        const uint32_t end = removes ? model_place(self, from, start, MODEL_NEAR_BYTES) : start;
        edits[index] = (blk_edit){.start = start,
            .end = end,
            .text = (const uint8_t *)texts[chosen],
            .text_bytes = sizes[chosen],
            .flags = moves_all ? BLK_EDIT_MOVES_ANCHORS : 0U};
        start = end;
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    const uint64_t version = self->document->version;
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
    if (self->document->version != version) model_follow(self, moves_all);
}

static void model_step(model *self, source *from) {
    const uint32_t action = source_take(from, 32);
    bk_answer answer;
    if (action < 8) {
        model_add(self, from);
    } else if (action < 10) {
        model_remove(self, from);
    } else if (action == 10) {
        // Rarely, because it leaves nothing to look at.
        if (source_take(from, 8) != 0) return;
        bk_marks_clear(&self->marks);
        self->count = 0;
    } else if (action < 14) {
        model_search(self, from);
    } else if (action < 17) {
        if (bk_document_undo(self->document, &answer) == BK_OK) model_follow(self, false);
    } else if (action < 19) {
        if (bk_document_redo(self->document, &answer) == BK_OK) model_follow(self, false);
    } else if (action < 21) {
        model_change(self, from);
    } else {
        model_edit(self, from);
    }
}

void marks_model_run(const uint8_t *actions, uint32_t action_bytes) {
    source from = {.bytes = actions, .count = action_bytes};
    app_memory memory = {.allocations = 0};
    bk_arena arena = bk_arena_open(memory_of_marks, sizeof(memory_of_marks));
    model self = {
        .document = app_document(&memory, "one \xC3\xB1 two \xE4\xBD\xA0 three\nfour", 8192),
        .marks = bk_marks_create(&arena, MODEL_MARKS_MAX)};
    TEST_CHECK(bk_marks_attach(&self.marks, self.document) == BK_OK);
    while (from.at < from.count) {
        model_step(&self, &from);
        model_check(&self);
    }
    bk_marks_detach(&self.marks, self.document);
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}
