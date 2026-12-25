#include "treesitter/paint.h"

#include "blinky.h"
#include "test.h"
#include "treesitter/parse.h"

#include <stdint.h>

#define TEXT_BYTES 200U
#define NODES_MAX 40U

// The model paints letter by letter: each one has the value of the shortest node over it, and of
// two that are equal the last one.
typedef struct model {
    uint32_t values[TEXT_BYTES];
    uint32_t sizes[TEXT_BYTES];
} model;

static void model_add(model *self, bk_ts_part node, uint32_t value) {
    for (uint32_t at = node.start; at < node.end; at += 1) {
        const uint32_t size = node.end - node.start;
        if (self->values[at] != 0 && self->sizes[at] < size) continue;
        self->values[at] = value;
        self->sizes[at] = size;
    }
}

static void tokens_check(const model *self, const bk_ts_flat *flat, uint32_t start) {
    uint32_t place = start;
    for (uint32_t index = 0; index < flat->count; index += 1) {
        const blk_given_token *token = &flat->tokens[index];
        TEST_CHECK(token->start >= place && token->start < token->end);
        for (; place < token->start; place += 1) TEST_CHECK(self->values[place] == 0);
        for (; place < token->end; place += 1) TEST_CHECK(self->values[place] == token->value);
    }
    for (; place < flat->place; place += 1) TEST_CHECK(self->values[place] == 0);
}

// Nodes as a tree has them: each one inside of another one, or after it. A query may give a longer
// one after the one that starts it.
static void random_nodes(void) {
    test_random random = {.state = 9};
    uint32_t cut = 0;
    uint32_t both = 0; // Two that go on after the part.
    for (uint32_t round = 0; round < 5000U; round += 1) {
        bk_ts_part open[NODES_MAX];
        uint32_t open_count = 1;
        open[0] = (bk_ts_part){.start = 0, .end = TEXT_BYTES};
        model expected = {.values = {0}};
        blk_given_token tokens[NODES_MAX * 2U];
        const uint32_t part_start = test_random_next(&random) % 50U;
        const bk_ts_part part = {
            .start = part_start, .end = part_start + 1U + (test_random_next(&random) % 150U)};
        const uint32_t max = 1U + (test_random_next(&random) % (NODES_MAX * 2U));
        bk_ts_flat flat;
        bk_ts_flat_open(&flat, part, tokens, max);
        uint32_t place = 0;
        for (uint32_t index = 0; index < NODES_MAX; index += 1) {
            place += test_random_next(&random) % 8U;
            while (open_count > 1U && open[open_count - 1U].end <= place) open_count -= 1;
            const uint32_t left = open[open_count - 1U].end - place;
            if (place >= TEXT_BYTES || left == 0) break;
            const bk_ts_part node = {
                .start = place, .end = place + 1U + (test_random_next(&random) % left)};
            bk_ts_part outer = node;
            if (test_random_next(&random) % 3U == 0) {
                outer.end = place + 1U + (test_random_next(&random) % left);
            }
            if (outer.end > node.end && open_count + 2U < NODES_MAX) {
                open[open_count] = outer;
                open_count += 1;
            }
            open[open_count] = node;
            if (open_count + 1U < NODES_MAX) open_count += 1;
            const uint32_t value = 1U + (test_random_next(&random) % 5U);
            model_add(&expected, node, value);
            bk_ts_flat_add(&flat, node, value);
            if (outer.end <= node.end) continue;
            model_add(&expected, outer, value + 1U);
            bk_ts_flat_add(&flat, outer, value + 1U);
            if (outer.end > part.end && node.end > part.end) both += 1;
        }
        bk_ts_flat_close(&flat);
        tokens_check(&expected, &flat, part.start);
        TEST_CHECK(flat.place == part.end || flat.count == max);
        TEST_CHECK(flat.place > part.start);
        if (flat.is_full) cut += 1;
    }
    TEST_CHECK(cut > 500U);
    TEST_CHECK(both > 500U);
}

static void a_longer_one_may_come_later(void) {
    blk_given_token tokens[8];
    bk_ts_flat flat;
    bk_ts_flat_open(&flat, (bk_ts_part){.start = 0, .end = 20}, tokens, 8);
    bk_ts_flat_add(&flat, (bk_ts_part){.start = 2, .end = 5}, 1);
    bk_ts_flat_add(&flat, (bk_ts_part){.start = 2, .end = 9}, 2);
    bk_ts_flat_add(&flat, (bk_ts_part){.start = 2, .end = 5}, 3);
    bk_ts_flat_close(&flat);
    TEST_CHECK(flat.count == 2);
    TEST_CHECK(tokens[0].start == 2 && tokens[0].end == 5 && tokens[0].value == 3);
    TEST_CHECK(tokens[1].start == 5 && tokens[1].end == 9 && tokens[1].value == 2);
}

// Which one is longer does not depend on where the part ends.
static void both_go_on_after_the_part(void) {
    blk_given_token tokens[8];
    bk_ts_flat flat;
    bk_ts_flat_open(&flat, (bk_ts_part){.start = 0, .end = 20}, tokens, 8);
    bk_ts_flat_add(&flat, (bk_ts_part){.start = 2, .end = 30}, 1);
    bk_ts_flat_add(&flat, (bk_ts_part){.start = 2, .end = 40}, 2);
    bk_ts_flat_add(&flat, (bk_ts_part){.start = 20, .end = 25}, 3);
    bk_ts_flat_close(&flat);
    TEST_CHECK(flat.count == 1);
    TEST_CHECK(tokens[0].start == 2 && tokens[0].end == 20 && tokens[0].value == 1);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_nodes),
        TEST_CASE(a_longer_one_may_come_later),
        TEST_CASE(both_go_on_after_the_part),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
