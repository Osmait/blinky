#include "features/outline.h"

#include "blinky.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SYMBOLS_MAX 64U
#define MARKS_MAX 64U

// Lines of Monaco have a thousand bytes here, which keeps the order.
#define AT(line, column) ((line) * 1000U + (column))

static blk_symbol symbol(uint32_t depth, uint64_t start, uint64_t end) {
    return (blk_symbol){.start = start, .end = end, .depth = depth};
}

static blk_outline_mark mark(uint64_t start, uint64_t end) {
    return (blk_outline_mark){.start = start, .end = end, .severity = 8};
}

static void where_a_place_is(void) {
    const blk_symbol symbols[] = {symbol(0, 0, 10), symbol(1, 2, 4), symbol(2, 3, 4),
        symbol(1, 4, 8), symbol(0, 12, 20), symbol(1, 13, 14)};
    const struct {
        uint64_t place;
        uint32_t found;
    } cases[] = {{0, 0}, {2, 1}, {3, 2}, {4, 2}, {5, 3}, {8, 3}, {10, 0}, {11, UINT32_MAX}, {12, 4},
        {14, 5}, {20, 4}, {21, UINT32_MAX}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        TEST_CHECK(bk_outline_at(symbols, 6, cases[index].place) == cases[index].found);
    }
    TEST_CHECK(bk_outline_at(NULL, 0, 0) == UINT32_MAX);
}

// Where one ends and the next one starts, or where both are, Monaco stays in the first one: also if
// only the other one has something inside.
static void between_two_symbols(void) {
    const blk_symbol after[] = {symbol(0, 0, 4), symbol(0, 4, 10), symbol(1, 4, 8)};
    TEST_CHECK(bk_outline_at(after, 3, 4) == 0);
    TEST_CHECK(bk_outline_at(after, 3, 5) == 2);
    const blk_symbol before[] = {symbol(0, 0, 4), symbol(1, 2, 4), symbol(0, 4, 10)};
    TEST_CHECK(bk_outline_at(before, 3, 4) == 1);
    const blk_symbol over[] = {symbol(0, 0, 6), symbol(0, 4, 10), symbol(1, 4, 8)};
    TEST_CHECK(bk_outline_at(over, 3, 6) == 0);
    TEST_CHECK(bk_outline_at(over, 3, 7) == 2);
}

// "OutlineElement - updateMarker".
static void problems_of_each(void) {
    blk_symbol symbols[] = {symbol(0, AT(1, 1), AT(1, 10)), symbol(0, AT(2, 1), AT(5, 1)),
        symbol(0, AT(6, 1), AT(10, 10))};
    blk_outline_mark marks[] = {
        mark(AT(1, 1), AT(1, 4)), mark(AT(6, 1), AT(6, 7)), mark(AT(10, 2), AT(14, 1))};
    (void)bk_outline_mark(symbols, 3, marks, 3);
    TEST_CHECK(symbols[0].marks == 1);
    TEST_CHECK(symbols[1].marks == 0);
    TEST_CHECK(symbols[1].severity == 0);
    TEST_CHECK(symbols[2].marks == 2);
    TEST_CHECK(marks[2].symbol == 2);
    (void)bk_outline_mark(symbols, 3, marks, 0);
    for (uint32_t index = 0; index < 3; index += 1) TEST_CHECK(symbols[index].severity == 0);
}

// "OutlineElement - updateMarker, 2".
static void problems_inside(void) {
    blk_symbol symbols[] = {symbol(0, AT(1, 1), AT(11, 1)), symbol(1, AT(2, 4), AT(5, 4)),
        symbol(1, AT(6, 4), AT(9, 4))};
    blk_outline_mark one[] = {mark(AT(2, 4), AT(5, 4))};
    (void)bk_outline_mark(symbols, 3, one, 1);
    TEST_CHECK(symbols[0].marks == 0);
    TEST_CHECK(symbols[0].severity == 8);
    TEST_CHECK(symbols[1].marks == 1);
    TEST_CHECK(symbols[1].parent == 0);
    TEST_CHECK(symbols[2].severity == 0);
    blk_outline_mark three[] = {
        mark(AT(2, 4), AT(5, 4)), mark(AT(2, 6), AT(2, 8)), mark(AT(7, 6), AT(7, 8))};
    (void)bk_outline_mark(symbols, 3, three, 3);
    TEST_CHECK(symbols[0].marks == 0);
    TEST_CHECK(symbols[1].marks == 2);
    TEST_CHECK(symbols[2].marks == 1);
    blk_outline_mark two[] = {mark(AT(1, 4), AT(1, 11)), mark(AT(7, 6), AT(7, 8))};
    (void)bk_outline_mark(symbols, 3, two, 2);
    TEST_CHECK(symbols[0].marks == 1);
    TEST_CHECK(symbols[1].severity == 0);
    TEST_CHECK(symbols[2].marks == 1);
}

static void what_is_not_a_tree(void) {
    const blk_symbol deep[] = {symbol(0, 0, 9), symbol(2, 1, 2)};
    const blk_symbol child[] = {symbol(1, 0, 9)};
    const blk_symbol back[] = {symbol(0, 9, 0)};
    TEST_CHECK(!bk_outline_is_good(deep, 2));
    TEST_CHECK(!bk_outline_is_good(child, 1));
    TEST_CHECK(!bk_outline_is_good(back, 1));
    TEST_CHECK(bk_outline_is_good(NULL, 0));
    const blk_outline_mark order[] = {mark(1, 3), mark(1, 2)};
    TEST_CHECK(!bk_outline_marks_are_good(order, 2));
    TEST_CHECK(bk_outline_marks_are_good(order, 1));
}

typedef struct model {
    blk_symbol symbols[SYMBOLS_MAX];
    uint32_t count;
    uint32_t owners[MARKS_MAX];
} model;

// Monaco, step by step: the list of each symbol loses what the ones inside of it take.
static void model_take(model *self, const blk_outline_mark *marks, uint32_t count, uint32_t at) {
    blk_symbol *one = &self->symbols[at];
    uint32_t list[MARKS_MAX];
    uint32_t size = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        if (self->owners[index] == one->parent) list[size++] = index;
    }
    uint32_t start = 0;
    while (start < size &&
           (marks[list[start]].start < one->start ||
               (marks[list[start]].start == one->start && marks[list[start]].end < one->end))) {
        start += 1;
    }
    const bool is_same = start < size && marks[list[start]].start == one->start &&
                         marks[list[start]].end == one->end;
    if (!is_same && start > 0 && marks[list[start - 1U]].end > one->start &&
        marks[list[start - 1U]].start < one->end) {
        start -= 1;
    }
    for (; start < size; start += 1) {
        const blk_outline_mark *taken = &marks[list[start]];
        if (taken->end <= one->start || one->end <= taken->start) break;
        self->owners[list[start]] = at;
        if (taken->severity > one->severity) one->severity = taken->severity;
    }
}

static uint32_t below(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(random) % limit;
}

// `_getItemEnclosingPosition`, step by step: the first child with the place, and then its children.
static uint32_t model_at(const blk_symbol *symbols, uint32_t count, uint64_t place) {
    uint32_t parents[SYMBOLS_MAX];
    for (uint32_t index = 0; index < count; index += 1) {
        parents[index] = index == 0 ? UINT32_MAX : index - 1U;
        while (
            parents[index] != UINT32_MAX && symbols[parents[index]].depth >= symbols[index].depth) {
            parents[index] = parents[parents[index]];
        }
    }
    uint32_t found = UINT32_MAX;
    uint32_t index = 0;
    while (index < count) {
        const bool is_in = symbols[index].start <= place && place <= symbols[index].end;
        const bool is_found = parents[index] == found && is_in;
        if (is_found) found = index;
        index = is_found ? 0 : index + 1U; // Its children, from the start again.
    }
    return found;
}

static uint32_t random_tree(test_random *random, blk_symbol *symbols) {
    const uint32_t count = below(random, SYMBOLS_MAX);
    uint32_t depth_max = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t start = below(random, 60);
        symbols[index] = symbol(below(random, depth_max + 1U), start, start + below(random, 20));
        depth_max = symbols[index].depth + 1U;
    }
    return count;
}

static void random_places(void) {
    test_random random = {.state = 482};
    uint32_t deeper = 0;
    for (uint32_t round = 0; round < 5000; round += 1) {
        blk_symbol symbols[SYMBOLS_MAX];
        const uint32_t count = random_tree(&random, symbols);
        for (uint32_t index = 0; index < count; index += 1) symbols[index].end += 30;
        const uint64_t place = below(&random, 110);
        const uint32_t found = bk_outline_at(symbols, count, place);
        TEST_CHECK(found == model_at(symbols, count, place));
        deeper += found != UINT32_MAX && symbols[found].depth > 1;
    }
    TEST_CHECK(deeper > 100);
}

static void random_ones(void) {
    test_random random = {.state = 20261223};
    for (uint32_t round = 0; round < 20000; round += 1) {
        static model self;
        blk_symbol symbols[SYMBOLS_MAX];
        blk_outline_mark marks[MARKS_MAX];
        const uint32_t count = random_tree(&random, symbols);
        const uint32_t marks_count = below(&random, MARKS_MAX);
        uint64_t start = 0;
        for (uint32_t index = 0; index < marks_count; index += 1) {
            const uint32_t longest = below(&random, 8) == 0 ? 80 : 9;
            uint64_t end = start + below(&random, longest);
            const uint64_t next = start + below(&random, 3);
            if (index > 0 && marks[index - 1U].start == start && end < marks[index - 1U].end) {
                end = marks[index - 1U].end;
            }
            marks[index] = mark(start, end);
            marks[index].severity = 1U + below(&random, 8);
            start = next;
        }
        (void)bk_outline_mark(symbols, count, marks, marks_count);
        for (uint32_t index = 0; index < marks_count; index += 1) self.owners[index] = UINT32_MAX;
        for (uint32_t at = 0; at < count; at += 1) {
            self.symbols[at] = symbols[at];
            self.symbols[at].severity = 0;
            model_take(&self, marks, marks_count, at);
            TEST_CHECK(self.symbols[at].severity == symbols[at].severity);
        }
        uint32_t counts[SYMBOLS_MAX] = {0};
        for (uint32_t index = 0; index < marks_count; index += 1) {
            TEST_CHECK(self.owners[index] == marks[index].symbol);
            if (marks[index].symbol != UINT32_MAX) counts[marks[index].symbol] += 1;
        }
        for (uint32_t at = 0; at < count; at += 1) TEST_CHECK(counts[at] == symbols[at].marks);
    }
}

#define MANY 4000U
#define DEPTH_MAX 40U

// One function after another, with a problem in each one, and some that start before all of them.
// All of it is inside of as many symbols as `depth`.
static uint64_t looks_of_many(uint32_t long_ones, uint32_t depth) {
    static blk_symbol symbols[MANY + DEPTH_MAX];
    static blk_outline_mark marks[2U * MANY];
    const uint64_t last = (uint64_t)10U * (MANY + 1U);
    TEST_CHECK(long_ones <= MANY);
    TEST_CHECK(depth <= DEPTH_MAX);
    for (uint32_t index = 0; index < depth; index += 1) symbols[index] = symbol(index, 0, 2 * last);
    // The last ones are the longest, so they are in order.
    for (uint32_t index = 0; index < long_ones; index += 1) marks[index] = mark(1, last + index);
    for (uint32_t index = 0; index < MANY; index += 1) {
        const uint64_t start = (uint64_t)10U * (index + 1U);
        symbols[depth + index] = symbol(depth, start, start + 8U);
        marks[long_ones + index] = mark(start + 2U, start + 4U);
    }
    const uint64_t looks = bk_outline_mark(symbols, depth + MANY, marks, long_ones + MANY);
    for (uint32_t index = 0; index < MANY; index += 1) {
        TEST_CHECK(symbols[depth + index].marks == (index < long_ones ? 2U : 1U));
        TEST_CHECK(symbols[depth + index].severity == 8);
    }
    return looks;
}

// A problem that starts before all the symbols does not make each one look at all the others.
static void one_over_all_of_them(void) {
    const uint64_t without = looks_of_many(0, 0);
    TEST_CHECK(without / 4U <= MANY);
    TEST_CHECK(looks_of_many(1, 0) <= 2U * without);
    TEST_CHECK(looks_of_many(100, 0) <= 2U * without);
    TEST_CHECK(looks_of_many(MANY, 0) <= 3U * without);
    // Inside of others too, and each one of those looks at all of them once.
    TEST_CHECK(looks_of_many(1, 3) <= (3U + 4U) * without);
    TEST_CHECK(looks_of_many(1, DEPTH_MAX) <= (DEPTH_MAX + 4U) * without);
}

// All the symbols and all the problems are in the same place, and each symbol has `depth` others
// inside, one in another. The first ones take all the problems.
static uint64_t looks_of_the_same(uint32_t count, uint32_t depth) {
    static blk_symbol symbols[MANY];
    static blk_outline_mark marks[MANY];
    TEST_CHECK(count <= MANY);
    for (uint32_t index = 0; index < count; index += 1) {
        symbols[index] = symbol(index % (depth + 1U), 0, 10);
        marks[index] = mark(0, 10);
    }
    const uint64_t looks = bk_outline_mark(symbols, count, marks, count);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(symbols[index].marks == (index == depth ? count : 0));
        TEST_CHECK(marks[index].symbol == depth);
    }
    return looks;
}

static void all_in_the_same_place(void) {
    for (uint32_t depth = 0; depth < 3; depth += 1) {
        const uint64_t some = looks_of_the_same(MANY / 4U, depth);
        TEST_CHECK(some <= (uint64_t)(depth + 4U) * (MANY / 4U));
        TEST_CHECK(looks_of_the_same(MANY, depth) <= 5U * some);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(where_a_place_is),
        TEST_CASE(between_two_symbols),
        TEST_CASE(random_places),
        TEST_CASE(problems_of_each),
        TEST_CASE(problems_inside),
        TEST_CASE(what_is_not_a_tree),
        TEST_CASE(random_ones),
        TEST_CASE(one_over_all_of_them),
        TEST_CASE(all_in_the_same_place),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
