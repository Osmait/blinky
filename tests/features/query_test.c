#include "features/query.h"

#include "base/result.h"
#include "features/find.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "rules/pieces.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NONE UINT32_MAX

static bk_query query_of(const char *source, bool is_regex) {
    static bk_pattern pattern;
    workshop *self = workshop_open();
    const uint32_t size = (uint32_t)strlen(source);
    if (!is_regex) return (bk_query){.text = (const uint8_t *)source, .text_bytes = size};
    TEST_CHECK(bk_find_compile(&self->shop, (const uint8_t *)source, size, false, &pattern) ==
               BK_PATTERN_GOOD);
    return (bk_query){.pattern = &pattern, .room = &self->room};
}

// Where the match starts, and its size. Without areas, in all the text.
static uint32_t hunt(const char *text, const bk_query *query, bk_query_places places, uint32_t work,
    uint32_t *size) {
    static bk_query_hunt self;
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 64);
    const bk_reader reader = bk_document_reader(document);
    const bk_match all = {.start = {0}, .end = {(uint32_t)strlen(text)}};
    if (places.areas_count == 0) places.areas = &all;
    if (places.areas_count == 0) places.areas_count = 1;
    bk_query_hunt_open(&self, query, &reader, &places);
    bk_match match = {.start = {0}, .end = {0}};
    bk_search_state state = BK_SEARCH_MORE;
    for (uint32_t call = 0; call < 10000 && state == BK_SEARCH_MORE; call += 1) {
        uint32_t left = work;
        state = bk_query_hunt_next(&self, &left, &match);
        TEST_CHECK(left < work);
        TEST_CHECK(state != BK_SEARCH_MORE || left == 0);
    }
    TEST_CHECK(state != BK_SEARCH_MORE);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    *size = match.end.at - match.start.at;
    return state == BK_SEARCH_FOUND ? match.start.at : NONE;
}

typedef struct wanted {
    uint32_t start; // Or NONE.
    uint32_t end;
} wanted;

static void check(const char *text, bk_query query, uint32_t from, bool is_back, wanted match) {
    uint32_t size = 0;
    const bk_query_places places = {.from = from, .is_back = is_back};
    TEST_CHECK(hunt(text, &query, places, 1, &size) == match.start);
    TEST_CHECK(match.start == NONE || size == match.end - match.start);
    TEST_CHECK(hunt(text, &query, places, 1000, &size) == match.start);
}

static void it_goes_around_the_text(void) {
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        const bool is_regex = kind == 1;
        check("a foo\nfoo b", query_of("foo", is_regex), 0, false, (wanted){2, 5});
        check("a foo\nfoo b", query_of("foo", is_regex), 3, false, (wanted){6, 9});
        check("a foo\nfoo b", query_of("foo", is_regex), 7, false, (wanted){2, 5});
        check("a foo\nfoo b", query_of("foo", is_regex), 9, true, (wanted){6, 9});
        check("a foo\nfoo b", query_of("foo", is_regex), 8, true, (wanted){2, 5});
        check("a foo\nfoo b", query_of("foo", is_regex), 2, true, (wanted){6, 9});
        check("a foo\nfoo b", query_of("bar", is_regex), 2, true, (wanted){NONE, 0});
        check("a foo\nfoo b", query_of("bar", is_regex), 2, false, (wanted){NONE, 0});
        check("", query_of("bar", is_regex), 0, true, (wanted){NONE, 0});
    }
}

static void one_of_several_lines(void) {
    check("ab\nab\nab", query_of("b\na", false), 0, true, (wanted){4, 7});
    check("ab\nab\nab", query_of("b\na", false), 2, false, (wanted){4, 7});
    check("ab\nab\nab", query_of("b\\na", true), 6, true, (wanted){1, 4});
    check("ab\nab\nab", query_of("b\\na", true), 5, false, (wanted){1, 4});
}

static void a_pattern_sees_what_is_at_both_sides_of_the_place(void) {
    // The start of a line, and not of what is searched.
    check("aa\naa", query_of("^a", true), 1, false, (wanted){3, 4});
    check("aa\naa", query_of("(?<=a)a", true), 1, false, (wanted){1, 2});
    // Going back too: nothing ends at the place but at the end of a line (#627).
    check("aa\naa", query_of("a$", true), 4, true, (wanted){1, 2});
    check("aa\naa", query_of("a$", true), 5, true, (wanted){4, 5});
    check("aaa", query_of("^|$", true), 2, true, (wanted){0, 0});
    check("aaa", query_of("\\b", true), 2, true, (wanted){0, 0});
    check("aaa", query_of("a(?!a)", true), 2, true, (wanted){2, 3});
    // With line breaks the pattern goes over all of the text at once.
    check("aa\naa", query_of("a$|\\n\\n", true), 4, true, (wanted){1, 2});
    // What goes over the place is not before it.
    check("b aab", query_of("a+|b", true), 3, true, (wanted){0, 1});
}

// Neither for a literal, where Monaco cuts the text (#464), nor going back.
static void a_word_does_not_start_nor_end_at_the_place(void) {
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        bk_query query = query_of("oo", kind == 1);
        query.ends = bk_word_ends_of((const uint8_t *)"-", 1);
        check("foo oo", query, 1, false, (wanted){4, 6});
        check("foo oo", query, 0, false, (wanted){4, 6});
        check("oo oof", query, 5, true, (wanted){0, 2});
        check("oo\nfoo", query, 4, false, (wanted){0, 2});
        // It does at the end of a line, and where the text ends.
        check("a oo\nfoo", query, 4, true, (wanted){2, 4});
        check("foo\noo", query, 4, false, (wanted){4, 6});
        check("foo\noo", query, 6, true, (wanted){4, 6});
    }
}

static void a_part_is_a_text_apart(void) {
    static bk_query_run run;
    const bk_query query = query_of("(b)|^(a)", true);
    bk_pattern_text put;
    TEST_CHECK(pieces_put((const uint8_t *)"aabab", 5, 2, &put));
    const bk_match range = {.start = {put.pieces_start + 1U}, .end = {put.pieces_start + 4U}};
    bk_query_open(&run, &query, put.pieces, range);
    bk_match match;
    uint32_t work = 1000;
    TEST_CHECK(bk_query_next(&run, &work, &match) == BK_SEARCH_FOUND);
    TEST_CHECK(match.start.at == range.start.at);
    bk_match groups[3];
    TEST_CHECK(bk_query_groups(&run, &query, &match, groups, 3) == 3);
    TEST_CHECK(groups[1].start.at > groups[1].end.at);
    TEST_CHECK(groups[2].start.at == match.start.at);
    TEST_CHECK(bk_query_groups(&run, &query, &match, groups, 1) == 1);
    TEST_CHECK(bk_query_next(&run, &work, &match) == BK_SEARCH_FOUND);
    TEST_CHECK(match.start.at == range.start.at + 1U);
    TEST_CHECK(bk_query_next(&run, &work, &match) == BK_SEARCH_END);
    // Nothing is nowhere.
    const bk_query nothing = query_of("", false);
    bk_query_open(&run, &nothing, put.pieces, range);
    TEST_CHECK(bk_query_next(&run, &work, &match) == BK_SEARCH_END);
}

// From any place it goes over the parts, in order, and around them once (#461).
static void only_in_some_parts(void) {
    static const char text[] = "ba a\na aa a a";
    static const bk_match areas[] = {
        {.start = {0}, .end = {1}}, {.start = {3}, .end = {6}}, {.start = {8}, .end = {9}}};
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        const bk_query query = query_of(kind == 0 ? "a" : "[a]", kind == 1);
        for (uint32_t from = 0; from < sizeof(text); from += 1) {
            bk_query_places places = {.areas = areas, .areas_count = 3, .from = from};
            const uint32_t next = from <= 3 || from > 8 ? 3 : (from <= 5 ? 5 : 8);
            uint32_t size = 0;
            TEST_CHECK(hunt(text, &query, places, 1, &size) == next);
            places.is_back = true;
            const uint32_t before = from <= 3 || from >= 9 ? 8 : (from <= 5 ? 3 : 5);
            TEST_CHECK(hunt(text, &query, places, 1, &size) == before);
            // What is after a place is not in the part that ends there.
            places = (bk_query_places){
                .areas = areas, .areas_count = 1, .from = from, .is_past = true};
            TEST_CHECK(hunt(text, &query, places, 9, &size) == NONE);
        }
    }
    // Each part is a text by itself.
    const bk_match part = {.start = {1}, .end = {3}};
    const bk_query_places places = {.areas = &part, .areas_count = 1, .from = 3};
    uint32_t size = 0;
    const bk_query start = query_of("^a", true);
    TEST_CHECK(hunt("aaaa", &start, places, 9, &size) == 1);
    const bk_query end = query_of("a$", true);
    TEST_CHECK(hunt("aaaa", &end, places, 9, &size) == 2);
}

// The next `a`, or the one before, going letter by letter.
static uint32_t plain_hunt(const char *text, uint32_t size, uint32_t from, bool is_back) {
    for (uint32_t step = 0; step < size; step += 1) {
        const uint32_t at = is_back ? (from + size - 1U - step) % size : (from + step) % size;
        if (text[at] == 'a') return at;
    }
    return NONE;
}

static void it_finds_what_is_found_letter_by_letter(void) {
    test_random random = {.state = 77};
    for (uint32_t run = 0; run < 4000; run += 1) {
        char text[40];
        const uint32_t size = 1U + (test_random_next(&random) % (uint32_t)(sizeof(text) - 1U));
        for (uint32_t at = 0; at < size; at += 1) {
            text[at] = "a\nbbbbbb"[test_random_next(&random) % 8U];
        }
        text[size] = 0;
        const bk_query query = query_of(run % 2U == 0 ? "a" : "[a]", run % 2U == 1);
        const uint32_t from = test_random_next(&random) % (size + 1U);
        const uint32_t work = 1U + (test_random_next(&random) % 40U);
        const bool is_back = run % 4U < 2U;
        uint32_t bytes = 0;
        const bk_query_places places = {.from = from, .is_back = is_back};
        const uint32_t start = hunt(text, &query, places, work, &bytes);
        TEST_CHECK(start == plain_hunt(text, size, from % size, is_back));
    }
}

#define LINES 5000U

// The only match is in the first line, and each call goes over as many lines as its work is for.
static void going_back_uses_all_the_work(void) {
    static char text[(LINES * 2U) + 1U];
    for (uint32_t at = 0; at < LINES * 2U; at += 1) text[at] = at % 2U == 0 ? 'b' : '\n';
    text[0] = 'a';
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, sizeof(text));
    const bk_reader reader = bk_document_reader(document);
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        const bk_query query = query_of(kind == 0 ? "a" : "[a]", kind == 1);
        uint32_t last = UINT32_MAX;
        for (uint32_t work = 100; work <= 10000; work *= 10) {
            static bk_query_hunt self;
            const bk_match all = {.start = {0}, .end = {LINES * 2U}};
            const bk_query_places places = {
                .areas = &all, .areas_count = 1, .from = LINES * 2U, .is_back = true};
            bk_query_hunt_open(&self, &query, &reader, &places);
            uint32_t calls = 0;
            bk_match match;
            bk_search_state state = BK_SEARCH_MORE;
            while (state == BK_SEARCH_MORE) {
                uint32_t left = work;
                state = bk_query_hunt_next(&self, &left, &match);
                calls += 1;
            }
            TEST_CHECK(state == BK_SEARCH_FOUND && match.start.at == 0);
            TEST_CHECK(calls < last / 5U);
            last = calls;
        }
        TEST_CHECK(last < 20);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_goes_around_the_text),
        TEST_CASE(one_of_several_lines),
        TEST_CASE(a_pattern_sees_what_is_at_both_sides_of_the_place),
        TEST_CASE(a_word_does_not_start_nor_end_at_the_place),
        TEST_CASE(a_part_is_a_text_apart),
        TEST_CASE(only_in_some_parts),
        TEST_CASE(it_finds_what_is_found_letter_by_letter),
        TEST_CASE(going_back_uses_all_the_work),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
