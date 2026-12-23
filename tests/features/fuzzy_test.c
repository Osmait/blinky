// By hand, the small cases that say why. The tests of Monaco, and others made by chance, are in
// `tests/parity/fuzzy_replay.c`.
#include "features/fuzzy.h"

#include "base/arena.h"
#include "features/fuzzy_text.h"
#include "rules/names.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ROOM_BYTES (1U << 17U)
#define NO_MATCH INT32_MIN

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[ROOM_BYTES];
static bk_fuzzy_room room;
static bk_fuzzy_pattern pattern_read;
static bk_fuzzy_text word_read;

static void room_open(void) {
    bk_arena measured = bk_arena_measure();
    (void)bk_fuzzy_room_create(&measured);
    TEST_CHECK(measured.used_bytes <= sizeof(memory));
    bk_arena arena = bk_arena_open(memory, measured.used_bytes);
    room = bk_fuzzy_room_create(&arena);
    bk_arena_seal(&arena);
}

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static int32_t score_of(const char *pattern, const char *word, bk_fuzzy_places *places) {
    room_open();
    bk_fuzzy_pattern_read(&pattern_read, name(pattern), true);
    bk_fuzzy_read(&word_read, name(word));
    const bk_fuzzy_ask ask = {.word = &word_read, .options = {.is_whole_better = true}};
    int32_t score = 0;
    if (!bk_fuzzy_score(&room, &pattern_read.text, &ask, &score, places)) return NO_MATCH;
    return score;
}

// The letters of the word that matched, in order, with the others as dots.
static void matched(const char *pattern, const char *word, const char *expected) {
    bk_fuzzy_places places = {.count = 0};
    TEST_CHECK(score_of(pattern, word, &places) != NO_MATCH);
    char seen[BK_FUZZY_LETTERS_MAX + 1U] = {0};
    const size_t size = strlen(word);
    TEST_CHECK(size <= BK_FUZZY_LETTERS_MAX);
    memset(seen, '.', size);
    TEST_CHECK(places.count == strlen(pattern));
    for (uint32_t at = 0; at < places.count; at += 1U) {
        TEST_CHECK(places.at[at] < size);
        seen[places.at[at]] = word[places.at[at]];
    }
    TEST_CHECK(strcmp(seen, expected) == 0);
}

static void letters_in_order_match(void) {
    TEST_CHECK(score_of("log", "console.log", NULL) != NO_MATCH);
    TEST_CHECK(score_of("gol", "console.log", NULL) == NO_MATCH);
    TEST_CHECK(score_of("logs", "log", NULL) == NO_MATCH);
    TEST_CHECK(score_of("", "log", NULL) == NO_MATCH);
    TEST_CHECK(score_of("log", "", NULL) == NO_MATCH);
}

static void the_first_letter_starts_a_word(void) {
    // `ccm` would have to start in the middle of `cacmelCase`, or at its start, which is fine.
    TEST_CHECK(score_of("bti", "the_black_knight", NULL) == NO_MATCH);
    TEST_CHECK(score_of("bkn", "the_black_knight", NULL) != NO_MATCH);
    TEST_CHECK(score_of("lack", "the_black_knight", NULL) == NO_MATCH);
}

static void letters_go_where_a_person_reads_them(void) {
    matched("LLL", "SVisualLoggerLogsList", ".......L.....L...L...");
    matched("cno", "console", "c.n.o..");
    matched("foobar", "foobar", "foobar");
    matched("fbb", "foo_bar_baz", "f...b...b..");
}

static void what_is_better_has_more(void) {
    TEST_CHECK(score_of("log", "log", NULL) > score_of("log", "logger", NULL));
    TEST_CHECK(score_of("log", "logger", NULL) > score_of("log", "l_o_g", NULL));
    TEST_CHECK(score_of("Log", "Log", NULL) > score_of("log", "Log", NULL));
}

static void only_128_letters_are_looked_at(void) {
    char word[200];
    memset(word, 'a', sizeof(word));
    word[127] = 'b';
    word[199] = '\0';
    bk_fuzzy_places places = {.count = 0};
    TEST_CHECK(score_of("ab", word, &places) != NO_MATCH);
    TEST_CHECK(places.at[0] == 127);
    word[127] = 'a';
    word[128] = 'b';
    TEST_CHECK(score_of("ab", word, NULL) == NO_MATCH);
    char pattern[200];
    memset(pattern, 'a', sizeof(pattern));
    pattern[199] = '\0';
    word[128] = 'a';
    TEST_CHECK(score_of(pattern, word, &places) != NO_MATCH);
    TEST_CHECK(places.count == BK_FUZZY_LETTERS_MAX);
}

static void two_neighbours_may_be_swapped(void) {
    room_open();
    bk_fuzzy_pattern_read(&pattern_read, name("lgo"), true);
    bk_fuzzy_read(&word_read, name("log"));
    const bk_fuzzy_ask ask = {.word = &word_read, .options = {.is_whole_better = true}};
    int32_t score = 0;
    TEST_CHECK(!bk_fuzzy_score(&room, &pattern_read.text, &ask, &score, NULL));
    TEST_CHECK(bk_fuzzy_graceful(&room, &pattern_read, &ask, true, &score, NULL));
    // Three less than without the mistake.
    TEST_CHECK(score == score_of("log", "log", NULL) - 3);
}

static void an_empty_answer_is_zero(void) {
    room_open();
    bk_fuzzy_pattern_read(&pattern_read, name("xyz"), false);
    bk_fuzzy_read(&word_read, name("log"));
    const bk_fuzzy_ask ask = {.word = &word_read};
    bk_fuzzy_places places = {.count = 7};
    TEST_CHECK(bk_fuzzy_any(&room, &pattern_read.text, &ask, &places) == 0);
    TEST_CHECK(places.count == 0);
    // The first letters may be left out.
    bk_fuzzy_pattern_read(&pattern_read, name("xlog"), false);
    TEST_CHECK(bk_fuzzy_any(&room, &pattern_read.text, &ask, &places) > 0);
    TEST_CHECK(places.count == 3);
}

static void swaps_have_to_be_read(void) {
    room_open();
    bk_fuzzy_pattern_read(&pattern_read, name("lgo"), false);
    bk_fuzzy_read(&word_read, name("log"));
    const bk_fuzzy_ask ask = {.word = &word_read};
    int32_t score = 0;
    (void)bk_fuzzy_graceful(&room, &pattern_read, &ask, true, &score, NULL);
}

static void a_mistake_stops(void) {
    TEST_CHECK_ASSERTS(swaps_have_to_be_read, "has_swaps");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(letters_in_order_match),
        TEST_CASE(the_first_letter_starts_a_word),
        TEST_CASE(letters_go_where_a_person_reads_them),
        TEST_CASE(what_is_better_has_more),
        TEST_CASE(only_128_letters_are_looked_at),
        TEST_CASE(two_neighbours_may_be_swapped),
        TEST_CASE(an_empty_answer_is_zero),
        TEST_CASE(a_mistake_stops),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
