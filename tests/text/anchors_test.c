#include "text/anchors.h"

#include "blinky.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/marker.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANCHORS 200U
#define ANCHORS_IN_ORDER 150U // As the ones of the cursors.
#define EDITS_MAX 4U
#define LIMIT 256U // Of `app_document`.

typedef struct world {
    bk_document *document;
    bk_anchor anchors[ANCHORS];
    bk_side sides[ANCHORS];
    bk_side sides_of_others[ANCHORS];
    uint32_t units[ANCHORS];
    bool is_shared;    // Some edits are of other people.
    bool is_of_others; // The last one.
} world;

// Who keeps what this person does. Nobody undoes here.
static blk_result anybody_fits(void *context, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    (void)context;
    (void)edits;
    (void)count;
    (void)more_edits;
    (void)more_written;
    (void)more_deleted;
    return BLK_OK;
}

static uint32_t anybody_changes(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts) {
    uint32_t *done = context;
    (void)starts;
    const uint32_t before = *done;
    *done += (uint32_t)(end - start + written_bytes);
    return before;
}

static blk_result nobody_undoes(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    (void)context;
    (void)first;
    (void)end;
    (void)flags;
    *missing_bytes = 0;
    return BLK_NOTHING_TO_DO;
}

static uint32_t place_units(const bk_document *document, bk_byte place) {
    const bk_reader reader = bk_document_reader(document);
    return bk_reader_place(&reader, place).of[BK_SUM_UNITS];
}

// Some letter of the text, as a byte.
static uint32_t any_place(const bk_document *document, test_random *random, uint32_t from) {
    const bk_reader reader = bk_document_reader(document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    uint32_t byte = from + (test_random_next(random) % (size - from + 1U));
    while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

static void world_follow(world *self, bool moves_all) {
    const bk_document *document = self->document;
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        for (uint32_t at = 0; at < ANCHORS; at += 1) {
            const bk_side side = self->is_of_others ? self->sides_of_others[at] : self->sides[at];
            self->units[at] = marker_move(
                self->units[at], side, &document->changes[index], moves_all);
        }
    }
    for (uint32_t at = 0; at < ANCHORS; at += 1) {
        const bk_byte place = bk_anchor_place(document, self->anchors[at]);
        TEST_CHECK(place_units(document, place) == self->units[at]);
    }
}

static void world_anchor(world *self, test_random *random, uint32_t at) {
    uint32_t byte = any_place(self->document, random, 0);
    if (at < ANCHORS_IN_ORDER) {
        const bk_reader reader = bk_document_reader(self->document);
        const uint64_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
        byte = (uint32_t)(size * at / ANCHORS_IN_ORDER);
        while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    }
    self->sides[at] = test_random_next(random) % 2U == 0 ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
    self->sides_of_others[at] = self->sides[at];
    if (test_random_next(random) % 2U == 0) {
        TEST_CHECK(
            bk_anchor_add(self->document, byte, self->sides[at], &self->anchors[at]) == BK_OK);
    } else {
        const bool is_before = test_random_next(random) % 2U == 0;
        self->sides_of_others[at] = is_before ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
        TEST_CHECK(bk_anchor_add_apart(self->document, byte, self->sides[at],
                       self->sides_of_others[at], &self->anchors[at]) == BK_OK);
    }
    self->units[at] = place_units(self->document, (bk_byte){byte});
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
            .flags = moves_all ? BLK_EDIT_MOVES_ANCHORS : 0U};
        start = end;
    }
    self->is_of_others = self->is_shared && test_random_next(random) % 2U == 0;
    const bk_edit_batch batch = {.edits = edits,
        .count = count,
        .forgets = !self->is_shared,
        .of_others = self->is_of_others};
    const uint64_t version = self->document->version;
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
    if (self->document->version != version) world_follow(self, moves_all);
}

static void every_anchor_moves_as_in_monaco(void) {
    for (uint32_t seed = 0; seed < 30; seed += 1) {
        test_random random = {.state = seed};
        app_memory memory = {.allocations = 0};
        uint32_t done = 0;
        const bk_author author = {.context = &done,
            .fits = anybody_fits,
            .change = anybody_changes,
            .undo = nobody_undoes};
        world self = {
            .document = app_document(&memory, "one \xC3\xB1 two \xE4\xBD\xA0 three\nfour", 8192),
            .is_shared = seed % 2U == 1U};
        if (self.is_shared) TEST_CHECK(bk_author_set(self.document, &author) == BK_OK);
        for (uint32_t at = 0; at < ANCHORS; at += 1) world_anchor(&self, &random, at);
        for (uint32_t step = 0; step < 400; step += 1) {
            const uint32_t action = test_random_next(&random) % 16U;
            bk_answer answer;
            if (action == 0) {
                const uint32_t at = test_random_next(&random) % ANCHORS;
                bk_anchor_remove(self.document, self.anchors[at]);
                world_anchor(&self, &random, at);
            } else if (action < 4) {
                if (bk_document_undo(self.document, &answer) == BK_OK) world_follow(&self, false);
            } else if (action < 6) {
                if (bk_document_redo(self.document, &answer) == BK_OK) world_follow(&self, false);
            } else {
                world_edit(&self, &random);
            }
        }
        document_check(self.document);
        if (self.is_shared) TEST_CHECK(bk_author_set(self.document, NULL) == BK_OK);
        TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    }
}

#define MANY 9000U // More than two groups of blocks.
#define MANY_LETTERS 3000U

typedef struct many {
    bk_document *document;
    bk_anchor anchors[MANY];
    bk_side sides[MANY];
    uint32_t bytes[MANY]; // All its letters are of one byte.
} many;

static uint32_t many_size(const many *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

static void many_add(many *self, test_random *random, uint32_t at, uint32_t byte) {
    self->sides[at] = test_random_next(random) % 2U == 0 ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
    TEST_CHECK(bk_anchor_add(self->document, byte, self->sides[at], &self->anchors[at]) == BK_OK);
    self->bytes[at] = byte;
}

static void many_follow(many *self) {
    const bk_document *document = self->document;
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        for (uint32_t at = 0; at < MANY; at += 1) {
            self->bytes[at] = marker_move(
                self->bytes[at], self->sides[at], &document->changes[index], false);
        }
    }
    for (uint32_t at = 0; at < MANY; at += 1) {
        TEST_CHECK(bk_anchor_place(document, self->anchors[at]).at == self->bytes[at]);
    }
}

// A letter for each cursor of a line and their undo, removed ranges, and anchors that come and go.
static void many_step(many *self, test_random *random) {
    const uint32_t action = test_random_next(random) % 8U;
    bk_answer answer;
    if (action == 0) {
        // The ones of a whole block, and some more, go to one place.
        const uint32_t first = test_random_next(random) % (MANY - 200U);
        const uint32_t byte = test_random_next(random) % (many_size(self) + 1U);
        for (uint32_t at = first; at < first + 200U; at += 1) {
            bk_anchor_remove(self->document, self->anchors[at]);
        }
        for (uint32_t at = first + 200U; at > first; at -= 1) many_add(self, random, at - 1U, byte);
        return;
    }
    if (action < 4U) {
        if (bk_document_undo(self->document, &answer) == BK_OK) many_follow(self);
        return;
    }
    const uint32_t size = many_size(self);
    const uint32_t start = test_random_next(random) % (size + 1U);
    const uint32_t removed = action <= 5U ? test_random_next(random) % 400U : 0U;
    const uint32_t end = removed > size - start ? size : start + removed;
    const uint64_t version = self->document->version;
    app_edit(self->document, start, end, action == 5U ? "" : "abc");
    if (self->document->version != version) many_follow(self);
}

static void many_anchors_move_as_in_monaco(void) {
    static many self;
    static char text[MANY_LETTERS + 1U];
    for (uint32_t at = 0; at < MANY_LETTERS; at += 1) text[at] = 'a';
    for (uint32_t seed = 0; seed < 4U; seed += 1) {
        test_random random = {.state = seed + 522U};
        app_memory memory = {.allocations = 0};
        const bk_document_options options = {
            .allocator = app_allocator(&memory),
            .limits = {.text_bytes_max = 1U << 16U,
                .undo_records_max = 100,
                .edits_max = 8,
                .anchors_max = MANY},
            .text = (const uint8_t *)text,
            .text_bytes = MANY_LETTERS,
        };
        TEST_CHECK(bk_document_create(&options, &self.document) == BK_OK);
        for (uint32_t at = 0; at < MANY; at += 1) {
            many_add(&self, &random, at, (uint32_t)((uint64_t)at * MANY_LETTERS / MANY));
        }
        for (uint32_t step = 0; step < 120U; step += 1) {
            many_step(&self, &random);
            document_check(self.document);
        }
        // Without anybody, a group has no place, and the next one that comes is the first again.
        for (uint32_t at = 0; at < MANY; at += 1) {
            bk_anchor_remove(self.document, self.anchors[at]);
        }
        app_edit(self.document, 0, 1, "abc");
        for (uint32_t at = 0; at < MANY; at += 1) many_add(&self, &random, at, at % 3U);
        app_edit(self.document, 0, 1, "");
        many_follow(&self);
        document_check(self.document);
        TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    }
}

// Monaco would leave it between the two halves of the second one.
static void it_is_never_inside_a_letter(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    bk_anchor anchor;
    TEST_CHECK(bk_anchor_add(document, 3, BK_SIDE_AFTER, &anchor) == BK_OK);
    app_edit(document, 0, 4, "\xF0\x9F\x98\x80\xF0\x9F\x98\x80");
    TEST_CHECK(bk_anchor_place(document, anchor).at == 4);
    TEST_CHECK(bk_anchor_add(document, 5, BK_SIDE_AFTER, &anchor) == BK_INVALID);
    TEST_CHECK(bk_anchor_add(document, 9, BK_SIDE_AFTER, &anchor) == BK_INVALID);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Monaco would put it one unit further with `\r\n`.
static void how_the_file_is_saved_does_not_matter(void) {
    static const char *const texts[] = {"a\nbcd", "a\r\nbcd"};
    for (uint32_t index = 0; index < 2; index += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, texts[index], 4096);
        TEST_CHECK(document->newline_is_pair == (index == 1));
        bk_anchor anchor;
        TEST_CHECK(bk_anchor_add(document, 3, BK_SIDE_AFTER, &anchor) == BK_OK);
        app_edit(document, 0, 5, "123456789");
        TEST_CHECK(bk_anchor_place(document, anchor).at == 3);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void there_is_a_limit(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    bk_anchor anchors[LIMIT + 1U];
    for (uint32_t index = 0; index < LIMIT; index += 1) {
        TEST_CHECK(bk_anchor_add(document, 1, BK_SIDE_AFTER, &anchors[index]) == BK_OK);
    }
    TEST_CHECK(bk_anchor_add(document, 1, BK_SIDE_AFTER, &anchors[LIMIT]) == BK_LIMIT_REACHED);
    bk_anchor_remove(document, anchors[10]);
    TEST_CHECK(bk_anchor_add(document, 1, BK_SIDE_AFTER, &anchors[LIMIT]) == BK_OK);
    TEST_CHECK(anchors[LIMIT].index == anchors[10].index);
    TEST_CHECK(anchors[LIMIT].age != anchors[10].age);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// A change of a text of gigabytes, without the text. An anchor may only touch one of its ends.
static void change_far(bk_document *document, uint32_t start, uint32_t removed, uint32_t added) {
    bk_change change = {.start = {.of = {start}}};
    change.end_old.of[BK_SUM_BYTES] = start + removed;
    change.end_new.of[BK_SUM_BYTES] = start + added;
    bk_anchors_leave(document, &change, false);
    bk_anchors_follow(document, &change);
}

// The last anchor of a block goes away, and then the text where it was. The range of the block
// was still there, and it went around 32 bits when a long text came before it.
static void a_removed_anchor_leaves_no_range_behind(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "0123456789abcdefghijklmnopqrst", 4096);
    bk_anchor near;
    bk_anchor far;
    TEST_CHECK(bk_anchor_add(document, 10, BK_SIDE_AFTER, &near) == BK_OK);
    TEST_CHECK(bk_anchor_add(document, 30, BK_SIDE_AFTER, &far) == BK_OK);
    change_far(document, 20, 0, 2200000000U);
    TEST_CHECK(bk_anchor_place(document, far).at == 2200000030U);
    bk_anchor_remove(document, far);
    change_far(document, 20, 2200000010U, 0);
    change_far(document, 0, 0, 2100000000U);
    TEST_CHECK(bk_anchor_place(document, near).at == 2100000010U);
    change_far(document, 6000000, 2094000010U, 0);
    TEST_CHECK(bk_anchor_place(document, near).at == 6000000);
    change_far(document, 5, 5999990, 0);
    TEST_CHECK(bk_anchor_place(document, near).at == 10);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void use_one_that_was_removed(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    bk_anchor old;
    bk_anchor now;
    TEST_CHECK(bk_anchor_add(document, 1, BK_SIDE_AFTER, &old) == BK_OK);
    bk_anchor_remove(document, old);
    TEST_CHECK(bk_anchor_add(document, 1, BK_SIDE_AFTER, &now) == BK_OK);
    (void)bk_anchor_place(document, old);
}

static void remove_one_twice(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    bk_anchor anchor;
    TEST_CHECK(bk_anchor_add(document, 1, BK_SIDE_AFTER, &anchor) == BK_OK);
    bk_anchor_remove(document, anchor);
    bk_anchor_remove(document, anchor);
}

static void use_one_out_of_range(void) {
    app_memory memory = {.allocations = 0};
    const bk_document *document = app_document(&memory, "abcd", 4096);
    (void)bk_anchor_place(document, (bk_anchor){.index = 0, .age = 1});
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(remove_one_twice, "slot_is_used(slot)");
    TEST_CHECK_ASSERTS(use_one_out_of_range, "anchor.index < anchors->count_top");
    TEST_CHECK_ASSERTS(use_one_that_was_removed, "slot->age == anchor.age");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_anchor_moves_as_in_monaco),
        TEST_CASE(many_anchors_move_as_in_monaco),
        TEST_CASE(it_is_never_inside_a_letter),
        TEST_CASE(how_the_file_is_saved_does_not_matter),
        TEST_CASE(there_is_a_limit),
        TEST_CASE(a_removed_anchor_leaves_no_range_behind),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
