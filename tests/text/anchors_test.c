#include "text/anchors.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANCHORS 40U
#define EDITS_MAX 4U

typedef enum marker_rule {
    MARKER_STAYS,
    MARKER_MOVES,
    MARKER_BY_SIDE,
} marker_rule;

// `adjustMarkerBeforeColumn` of Monaco: whether the marker is before that place.
static bool marker_is_before(uint32_t marker, blk_side side, uint32_t place, marker_rule rule) {
    if (marker != place) return marker < place;
    if (rule == MARKER_BY_SIDE) return side == BLK_SIDE_BEFORE;
    return rule == MARKER_STAYS;
}

// `nodeAcceptEdit` of Monaco, for one end. Everything is in UTF-16.
static uint32_t marker_move(
    uint32_t marker, blk_side side, const blk_change *change, bool moves_all) {
    const uint32_t start = change->start.of[BLK_SUM_UNITS];
    const uint32_t end = change->end_old.of[BLK_SUM_UNITS];
    const uint32_t deleted = end - start;
    const uint32_t inserted = change->end_new.of[BLK_SUM_UNITS] - start;
    const uint32_t common = deleted < inserted ? deleted : inserted;
    marker_rule rule = deleted > 0 ? MARKER_STAYS : MARKER_BY_SIDE;
    if (moves_all) rule = MARKER_MOVES;
    if (marker_is_before(marker, side, start, rule)) return marker;
    if (common > 0 && !moves_all) {
        rule = deleted > inserted ? MARKER_STAYS : MARKER_BY_SIDE;
        if (marker_is_before(marker, side, start + common, rule)) return marker;
    }
    rule = moves_all ? MARKER_MOVES : MARKER_BY_SIDE;
    if (marker_is_before(marker, side, end, rule)) return start + inserted;
    return marker + inserted - deleted;
}

typedef struct world {
    blk_document *document;
    blk_anchor anchors[ANCHORS];
    blk_side sides[ANCHORS];
    uint32_t units[ANCHORS];
} world;

static uint32_t place_units(const blk_document *document, blk_byte place) {
    const blk_reader reader = blk_document_reader(document);
    return blk_reader_place(&reader, place).of[BLK_SUM_UNITS];
}

// Some letter of the text, as a byte.
static uint32_t any_place(const blk_document *document, test_random *random, uint32_t from) {
    const blk_reader reader = blk_document_reader(document);
    const uint32_t size = blk_reader_end(&reader).of[BLK_SUM_BYTES];
    uint32_t byte = from + (test_random_next(random) % (size - from + 1U));
    while (!blk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

static void world_follow(world *self, bool moves_all) {
    const blk_document *document = self->document;
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        for (uint32_t at = 0; at < ANCHORS; at += 1) {
            self->units[at] = marker_move(
                self->units[at], self->sides[at], &document->changes[index], moves_all);
        }
    }
    for (uint32_t at = 0; at < ANCHORS; at += 1) {
        const blk_byte place = blk_anchor_place(document, self->anchors[at]);
        TEST_CHECK(place_units(document, place) == self->units[at]);
    }
}

static void world_anchor(world *self, test_random *random, uint32_t at) {
    const uint32_t byte = any_place(self->document, random, 0);
    self->sides[at] = test_random_next(random) % 2U == 0 ? BLK_SIDE_BEFORE : BLK_SIDE_AFTER;
    TEST_CHECK(blk_anchor_add(self->document, byte, self->sides[at], &self->anchors[at]) == BLK_OK);
    self->units[at] = place_units(self->document, (blk_byte){byte});
}

static void world_edit(world *self, test_random *random) {
    static const char *const texts[] = {
        "", "", "a", "\n", "\xC3\xB1\xE4\xBD\xA0", "xyz", "abcdefghi"};
    static const uint32_t sizes[] = {0, 0, 1, 1, 5, 3, 9};
    const bool moves_all = test_random_next(random) % 4U == 0;
    blk_edit edits[EDITS_MAX];
    const uint32_t count = 1U + (test_random_next(random) % EDITS_MAX);
    uint32_t start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        start = any_place(self->document, random, start);
        const uint32_t chosen = test_random_next(random) % 7U;
        uint32_t end = start;
        // Near, so that the text does not become empty each time.
        if (test_random_next(random) % 2U == 0) {
            end = any_place(self->document, random, start);
            if (end - start > 12U) end = start;
        }
        edits[index] = (blk_edit){.start = start,
            .end = end,
            .text = (const uint8_t *)texts[chosen],
            .text_bytes = sizes[chosen],
            .moves_anchors = moves_all};
        start = end;
    }
    const blk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    const uint64_t version = self->document->version;
    blk_answer answer;
    TEST_CHECK(blk_document_edit(self->document, &batch, &answer) == BLK_OK);
    if (self->document->version != version) world_follow(self, moves_all);
}

static void every_anchor_moves_as_in_monaco(void) {
    for (uint32_t seed = 0; seed < 30; seed += 1) {
        test_random random = {.state = seed};
        app_memory memory = {.allocations = 0};
        world self = {
            .document = app_document(&memory, "one \xC3\xB1 two \xE4\xBD\xA0 three\nfour", 8192)};
        for (uint32_t at = 0; at < ANCHORS; at += 1) world_anchor(&self, &random, at);
        for (uint32_t step = 0; step < 400; step += 1) {
            const uint32_t action = test_random_next(&random) % 16U;
            blk_answer answer;
            if (action == 0) {
                const uint32_t at = test_random_next(&random) % ANCHORS;
                blk_anchor_remove(self.document, self.anchors[at]);
                world_anchor(&self, &random, at);
            } else if (action < 4) {
                if (blk_document_undo(self.document, &answer) == BLK_OK) world_follow(&self, false);
            } else if (action < 6) {
                if (blk_document_redo(self.document, &answer) == BLK_OK) world_follow(&self, false);
            } else {
                world_edit(&self, &random);
            }
        }
        document_check(self.document);
        TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    }
}

// Monaco would leave it between the two halves of the second one.
static void it_is_never_inside_a_letter(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "abcd", 4096);
    blk_anchor anchor;
    TEST_CHECK(blk_anchor_add(document, 3, BLK_SIDE_AFTER, &anchor) == BLK_OK);
    app_edit(document, 0, 4, "\xF0\x9F\x98\x80\xF0\x9F\x98\x80");
    TEST_CHECK(blk_anchor_place(document, anchor).at == 4);
    TEST_CHECK(blk_anchor_add(document, 5, BLK_SIDE_AFTER, &anchor) == BLK_INVALID);
    TEST_CHECK(blk_anchor_add(document, 9, BLK_SIDE_AFTER, &anchor) == BLK_INVALID);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// Monaco would put it one unit further with `\r\n`.
static void how_the_file_is_saved_does_not_matter(void) {
    static const char *const texts[] = {"a\nbcd", "a\r\nbcd"};
    for (uint32_t index = 0; index < 2; index += 1) {
        app_memory memory = {.allocations = 0};
        blk_document *document = app_document(&memory, texts[index], 4096);
        TEST_CHECK(document->newline_is_pair == (index == 1));
        blk_anchor anchor;
        TEST_CHECK(blk_anchor_add(document, 3, BLK_SIDE_AFTER, &anchor) == BLK_OK);
        app_edit(document, 0, 5, "123456789");
        TEST_CHECK(blk_anchor_place(document, anchor).at == 3);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    }
}

static void there_is_a_limit(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "abcd", 4096);
    blk_anchor anchors[65];
    for (uint32_t index = 0; index < 64; index += 1) {
        TEST_CHECK(blk_anchor_add(document, 1, BLK_SIDE_AFTER, &anchors[index]) == BLK_OK);
    }
    TEST_CHECK(blk_anchor_add(document, 1, BLK_SIDE_AFTER, &anchors[64]) == BLK_LIMIT_REACHED);
    blk_anchor_remove(document, anchors[10]);
    TEST_CHECK(blk_anchor_add(document, 1, BLK_SIDE_AFTER, &anchors[64]) == BLK_OK);
    TEST_CHECK(anchors[64].index == anchors[10].index);
    TEST_CHECK(anchors[64].age != anchors[10].age);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void use_one_that_was_removed(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "abcd", 4096);
    blk_anchor old;
    blk_anchor now;
    TEST_CHECK(blk_anchor_add(document, 1, BLK_SIDE_AFTER, &old) == BLK_OK);
    blk_anchor_remove(document, old);
    TEST_CHECK(blk_anchor_add(document, 1, BLK_SIDE_AFTER, &now) == BLK_OK);
    (void)blk_anchor_place(document, old);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(use_one_that_was_removed, "slot->age == anchor.age");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_anchor_moves_as_in_monaco),
        TEST_CASE(it_is_never_inside_a_letter),
        TEST_CASE(how_the_file_is_saved_does_not_matter),
        TEST_CASE(there_is_a_limit),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
