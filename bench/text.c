// How fast the text is, with the protocol of section 10 of PLAN.md.
//
// Usage: text_bench KIND MIB [FILE]
//
// One process is one run. Five are needed, pinned to one core, while the computer does nothing
// else. `docs/benchmarks/` has the results.
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "corpus.h"
#include "report.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "text/search.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MIB (1U << 20U)
#define KEYS 100000U
#define LOOKUPS 50000U
#define SESSION_EDITS 50000U
#define OPENINGS 5U
#define PASTE_BYTES (1U << 14U)

typedef struct bench {
    report_about about;
    corpus text;
    blk_document *document;
    test_random random;
    uint32_t allocations;
    bool touches; // The app decides when the system clears the pages. Not while somebody types.
} bench;

static void *bench_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    bench *self = context;
    self->allocations += 1;
    void *memory = NULL;
    const size_t alignment = alignment_bytes < 64 ? 64 : (size_t)alignment_bytes;
    TEST_CHECK(posix_memalign(&memory, alignment, (size_t)size_bytes) == 0);
    if (self->touches) memset(memory, 0, (size_t)size_bytes);
    return memory;
}

static void bench_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static uint64_t resident_bytes(void) {
    FILE *file = fopen("/proc/self/statm", "r");
    TEST_CHECK(file != NULL);
    char line[128] = "";
    TEST_CHECK(fgets(line, sizeof(line), file) != NULL);
    TEST_CHECK(fclose(file) == 0);
    const char *second = strchr(line, ' ');
    TEST_CHECK(second != NULL);
    return strtoull(second, NULL, 10) * (uint64_t)sysconf(_SC_PAGESIZE);
}

static void bench_open(bench *self) {
    const uint32_t records = self->about.size_mib * 2000U;
    // All the keys below have to fit, also in a small text.
    const uint32_t room_bytes = self->text.size_bytes / 100U * 13U;
    const blk_document_options options = {
        .allocator = {.context = self, .allocate = bench_allocate, .release = bench_release},
        .limits = {.text_bytes_max = (uint64_t)self->text.size_bytes +
                                     (room_bytes > 2U * MIB ? room_bytes : 2U * MIB),
            .undo_records_max = records < 200000U ? records : 200000U,
            .edits_max = 16,
            .anchors_max = 64},
        .text = self->text.text,
        .text_bytes = self->text.size_bytes,
    };
    TEST_CHECK(blk_document_create(&options, &self->document) == BLK_OK);
}

static uint32_t below(bench *self, uint32_t limit) {
    return limit == 0 ? 0 : test_random_next(&self->random) % limit;
}

static uint32_t text_bytes(const bench *self) {
    const blk_reader reader = blk_document_reader(self->document);
    return blk_reader_end(&reader).of[BLK_SUM_BYTES];
}

static uint32_t place_before(const bench *self, uint32_t byte) {
    const blk_reader reader = blk_document_reader(self->document);
    uint32_t place = byte;
    while (!blk_reader_is_place(&reader, place)) place -= 1;
    return place;
}

static uint32_t corpus_place(const corpus *text, uint32_t byte) {
    uint32_t place = byte;
    while (place > 0 && (text->text[place] & 0xC0U) == 0x80U) place -= 1;
    return place;
}

// Nobody measures it. It may forget undo.
static void replace_some(bench *self, uint32_t size_bytes) {
    const uint32_t start = place_before(self, below(self, text_bytes(self) - size_bytes));
    const uint32_t end = place_before(self, start + size_bytes);
    const uint32_t from = corpus_place(
        &self->text, below(self, self->text.size_bytes - size_bytes));
    const uint32_t to = corpus_place(&self->text, from + size_bytes);
    const blk_edit edit = {
        .start = start, .end = end, .text = self->text.text + from, .text_bytes = to - from};
    const blk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    blk_answer answer;
    TEST_CHECK(blk_document_edit(self->document, &batch, &answer) == BLK_OK);
}

static void bench_opening(bench *self) {
    const uint64_t resident_before = resident_bytes();
    bench_open(self);
    const uint64_t used_bytes = resident_bytes() - resident_before;
    const uint64_t reserved_bytes = blk_document_reserved_bytes(self->document);
    const double text_size = self->text.size_bytes;
    report_value(&self->about, "memory in use / text", (double)used_bytes / text_size);
    report_value(&self->about, "memory reserved / text", (double)reserved_bytes / text_size);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    for (uint32_t index = 0; index < OPENINGS; index += 1) {
        const uint64_t start = report_now();
        bench_open(self);
        report_add(report_now() - start);
        TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    }
    report_times(&self->about, "open");
}

static void bench_lookups(bench *self) {
    const blk_reader reader = blk_document_reader(self->document);
    const blk_tree_sums end = blk_reader_end(&reader);
    uint64_t sum = 0; // Used at the end, so that the compiler cannot remove the work.
    for (uint32_t index = 0; index < LOOKUPS; index += 1) {
        const blk_line line = {below(self, blk_line_count(&reader))};
        const uint64_t start = report_now();
        sum += blk_line_start(&reader, line).of[BLK_SUM_BYTES];
        report_add(report_now() - start);
    }
    report_times(&self->about, "start of a line");
    for (uint32_t index = 0; index < LOOKUPS; index += 1) {
        const blk_unit unit = {below(self, end.of[BLK_SUM_UNITS])};
        const uint64_t start = report_now();
        sum += blk_unit_find(&reader, unit).of[BLK_SUM_BYTES];
        report_add(report_now() - start);
    }
    report_times(&self->about, "UTF-16 to byte");
    for (uint32_t index = 0; index < LOOKUPS; index += 1) {
        const blk_byte byte = {place_before(self, below(self, end.of[BLK_SUM_BYTES]))};
        const uint64_t start = report_now();
        const blk_tree_sums place = blk_reader_place(&reader, byte);
        sum += blk_position_of(&reader, &place, BLK_ENCODING_UTF16).column;
        report_add(report_now() - start);
    }
    report_times(&self->about, "byte to line and column");
    TEST_CHECK(sum > 0);
}

#define SEARCH_WORK_BYTES (1U << 20U) // In each call, as an app between two frames.

// All the text, with a pattern that is not there but whose first and last letters are common.
static void bench_search(bench *self, bool ignores_case, const char *name) {
    static const char pattern[] = "editor core is not here";
    const blk_reader reader = blk_document_reader(self->document);
    const blk_search_options options = {
        .pattern = (const uint8_t *)pattern,
        .pattern_bytes = sizeof(pattern) - 1U,
        .ignores_case = ignores_case,
        .end = {blk_reader_end(&reader).of[BLK_SUM_BYTES]},
    };
    for (uint32_t index = 0; index < OPENINGS; index += 1) {
        blk_search search;
        TEST_CHECK(blk_search_open(&reader, &options, &search) == BLK_OK);
        blk_match match;
        blk_search_state state = BLK_SEARCH_MORE;
        const uint64_t start = report_now();
        while (state == BLK_SEARCH_MORE) {
            state = blk_search_next(&search, SEARCH_WORK_BYTES, &match);
        }
        report_add(report_now() - start);
        TEST_CHECK(state == BLK_SEARCH_END);
    }
    report_times(&self->about, name);
}

typedef enum key_around {
    AROUND_NOTHING,
    AROUND_SNAPSHOT, // One is taken before each key, as an app with a syntax thread does.
    AROUND_RECOVERY, // Only keys while memory is being recovered.
} key_around;

typedef struct key_place {
    uint32_t byte;
    bool jumps; // Each key is in another place.
} key_place;

static const char *const letters[] = {"e", " ", "\xE4\xB8\xAD", "t", "\n", "\xF0\x9F\x98\x80"};

// One in eight removes a letter.
static blk_edit key_next(bench *self, key_place *place, uint32_t turn) {
    if (place->jumps || turn % 256U == 0) {
        place->byte = place_before(self, below(self, text_bytes(self)));
    }
    if (turn % 8U == 7U && place->byte > 0) {
        const uint32_t end = place->byte;
        place->byte = place_before(self, end - 1U);
        return (blk_edit){.start = place->byte, .end = end};
    }
    const char *letter = letters[turn % 6U];
    const uint32_t start = place->byte;
    place->byte += (uint32_t)strlen(letter);
    return (blk_edit){.start = start,
        .end = start,
        .text = (const uint8_t *)letter,
        .text_bytes = strlen(letter)};
}

static void bench_keys(bench *self, key_around around, bool jumps, const char *name) {
    key_place place = {.byte = 0, .jumps = jumps};
    blk_snapshot *held = NULL;
    uint32_t refused = 0;
    const uint32_t count = around == AROUND_RECOVERY ? KEYS / 4U : KEYS;
    for (uint32_t turn = 0; turn < count; turn += 1) {
        if (around == AROUND_RECOVERY) {
            uint32_t replaced = 0;
            while (self->document->recovery.phase == BLK_RECOVERY_NONE) {
                replace_some(self, PASTE_BYTES);
                replaced += 1;
                TEST_CHECK(replaced < 100000U);
            }
        }
        const blk_edit edit = key_next(self, &place, turn);
        const blk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = !jumps && turn % 20U != 0, .forgets = true};
        blk_answer answer;
        const uint64_t start = report_now();
        if (around == AROUND_SNAPSHOT) {
            blk_snapshot *next = blk_snapshot_take(self->document);
            if (held != NULL) blk_snapshot_release(held);
            held = next;
        }
        const blk_result result = blk_document_edit(self->document, &batch, &answer);
        report_add(report_now() - start);
        if (result == BLK_SNAPSHOT_HOLDS_MEMORY && held != NULL) {
            // What an app has to do: its other thread lets the old text go.
            blk_snapshot_release(held);
            held = NULL;
            refused += 1;
            TEST_CHECK(blk_document_edit(self->document, &batch, &answer) == BLK_OK);
        } else {
            TEST_CHECK(result == BLK_OK);
        }
    }
    if (held != NULL) blk_snapshot_release(held);
    if (refused > 0) report_value(&self->about, "keys refused by a snapshot", refused);
    report_times(&self->about, name);
}

// What a person does in a long day: mostly keys, some words removed, and a paste now and then.
static void bench_session(bench *self) {
    key_place place = {.byte = 0, .jumps = false};
    for (uint32_t turn = 0; turn < SESSION_EDITS; turn += 1) {
        blk_edit edit = key_next(self, &place, turn);
        if (turn % 16U == 15U) {
            const uint32_t size = below(self, turn % 256U == 255U ? 4096U : 32U);
            const uint32_t from = corpus_place(
                &self->text, below(self, self->text.size_bytes - size));
            edit.start = place_before(self, below(self, text_bytes(self) - 64U));
            edit.end = place_before(self, (uint32_t)edit.start + below(self, 64U));
            edit.text = self->text.text + from;
            const uint32_t to = corpus_place(&self->text, from + size);
            edit.text_bytes = to - from;
            place.byte = (uint32_t)edit.start + to - from;
        }
        const blk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = turn % 4U != 0, .forgets = true};
        blk_answer answer;
        const uint64_t start = report_now();
        const blk_result result = blk_document_edit(self->document, &batch, &answer);
        report_add(report_now() - start);
        TEST_CHECK(result == BLK_OK);
        // The text has `\r\n` in the corpus and `\n` inside, so the place may have moved.
        place.byte = place_before(self, place.byte < text_bytes(self) ? place.byte : 0);
    }
    report_times(&self->about, "edit of the session");
    report_value(&self->about, "nodes in use",
        self->document->nodes.count_total - self->document->nodes.count_free);
}

static void bench_undo(bench *self) {
    blk_answer answer;
    uint32_t count = 0;
    for (; count < SESSION_EDITS; count += 1) {
        const uint64_t start = report_now();
        const blk_result result = blk_document_undo(self->document, &answer);
        const uint64_t time = report_now() - start;
        if (result != BLK_OK) break;
        report_add(time);
    }
    report_times(&self->about, "undo");
    for (; count > 0; count -= 1) {
        const uint64_t start = report_now();
        const blk_result result = blk_document_redo(self->document, &answer);
        report_add(report_now() - start);
        TEST_CHECK(result == BLK_OK);
    }
    report_times(&self->about, "redo");
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 3 || argc == 4);
    const uint32_t size_mib = (uint32_t)strtoul(argv[2], NULL, 10);
    TEST_CHECK(size_mib > 0);
    TEST_CHECK(size_mib <= 1024);
    bench self = {.about = {.kind = argv[1], .size_mib = size_mib, .state = "new"}};
    self.random.state = 7;
    self.text = argc == 4 ? corpus_read(argv[3], size_mib * MIB)
                          : corpus_create(argv[1], size_mib * MIB);
    bench_opening(&self);

    self.touches = true;
    bench_open(&self);
    const uint32_t allocations = self.allocations;
    bench_lookups(&self);
    bench_search(&self, false, "search without a match");
    bench_search(&self, true, "search without a match, ignoring the case");
    bench_keys(&self, AROUND_NOTHING, false, "key, typing");
    bench_keys(&self, AROUND_NOTHING, true, "key, each in another place");
    TEST_CHECK(self.allocations == allocations);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);

    self.about.state = "edited";
    bench_open(&self);
    self.allocations = 0;
    bench_session(&self);
    bench_undo(&self);
    bench_lookups(&self);
    bench_search(&self, false, "search without a match");
    bench_search(&self, true, "search without a match, ignoring the case");
    bench_keys(&self, AROUND_NOTHING, false, "key, typing");
    bench_keys(&self, AROUND_NOTHING, true, "key, each in another place");
    bench_keys(&self, AROUND_SNAPSHOT, false, "key after a snapshot, typing");
    bench_keys(&self, AROUND_SNAPSHOT, true, "key after a snapshot, another place");
    bench_keys(&self, AROUND_RECOVERY, true, "key while memory is recovered");
    report_value(&self.about, "recoveries", (double)self.document->recovery.cycles);
    report_value(&self.about, "allocations after creation", self.allocations);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    corpus_destroy(&self.text);
    return 0;
}
