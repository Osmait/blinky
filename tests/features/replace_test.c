#include "features/replace.h"

#include "base/arena.h"
#include "base/units.h"
#include "rules/pattern_match.h"
#include "rules/pieces.h"
#include "test.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SOURCE_BYTES_MAX 256U
#define GROUPS_MAX 12U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[(SOURCE_BYTES_MAX * 14U) + 128U];

#define IS_PATTERN 1U
#define IS_KEEPING_CASE 2U

typedef struct wrote {
    char text[256];
    uint32_t size; // Or BK_REPLACE_FULL.
} wrote;

// What goes in the place of a match, whose groups are parts of its own text.
static wrote write(const char *match, const bk_match *groups, uint32_t groups_count,
    const char *source, uint32_t flags, uint32_t room) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_replacement self = bk_replacement_create(&arena, SOURCE_BYTES_MAX);
    bk_replacement_set(&self, (const uint8_t *)source, (uint32_t)strlen(source),
        (flags & IS_PATTERN) != 0, (flags & IS_KEEPING_CASE) != 0);
    bk_pattern_text put;
    TEST_CHECK(pieces_put((const uint8_t *)match, (uint32_t)strlen(match), 3, &put));
    bk_match moved[GROUPS_MAX];
    TEST_CHECK(groups_count <= GROUPS_MAX);
    for (uint32_t index = 0; index < groups_count; index += 1) {
        moved[index].start.at = groups[index].start.at + put.pieces_start;
        moved[index].end.at = groups[index].end.at + put.pieces_start;
        if (groups[index].start.at > groups[index].end.at) moved[index] = groups[index];
    }
    wrote made = {.size = 0};
    TEST_CHECK(room < sizeof(made.text));
    made.size = bk_replacement_write(
        &self, put.pieces, moved, groups_count, (uint8_t *)made.text, room);
    if (made.size != BK_REPLACE_FULL) {
        TEST_CHECK(made.size <= room);
        made.text[made.size] = 0;
    }
    return made;
}

// It writes `text` with any room from just what it needs, and with any less it says so (#629).
static void check_as(const char *match, const char *source, uint32_t flags, const char *text) {
    const bk_match all = {.start = {0}, .end = {(uint32_t)strlen(match)}};
    const uint32_t size = (uint32_t)strlen(text);
    for (uint32_t room = 0; room < 4U * size + 8U; room += 1) {
        const wrote made = write(match, &all, 1, source, flags, room);
        const bool is_good = room < size ? made.size == BK_REPLACE_FULL
                                         : made.size == size && strcmp(made.text, text) == 0;
        if (!is_good) (void)printf("%s of %s with %u: %s\n", source, match, room, made.text);
        TEST_CHECK(is_good);
    }
}

static void check(const char *match, const char *source, const char *text) {
    check_as(match, source, IS_PATTERN, text);
}

static void what_a_backslash_means(void) {
    static const char *const cases[][2] = {{"hello", "hello"}, {"\\thello", "\thello"},
        {"h\\tello", "h\tello"}, {"\\nhello", "\nhello"}, {"\\\\thello", "\\thello"},
        {"\\\\\\thello", "\\\thello"}, {"\\\\\\\\thello", "\\\\thello"}, {"hello\\", "hello\\"},
        {"hello\\x", "hello\\x"}, {"hello\\0", "hello\\0"}, {"\\$0", "\\$0"}, {"", ""}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        check("hi", cases[index][0], cases[index][1]);
    }
}

static void what_a_dollar_means(void) {
    static const char *const cases[][2] = {{"a$&b", "ahib"}, {"a$0b", "ahib"}, {"$02", "hi2"},
        {"$$0", "$0"}, {"$", "$"}, {"a$$", "a$"}, {"$`", "$`"}, {"$'", "$'"}, {"$1", "$1"},
        {"$12", "$12"}, {"$123", "$123"}, {"$\\n", "$\\n"}, {"$0$0", "hihi"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        check("hi", cases[index][0], cases[index][1]);
    }
    // Without regular expressions nothing means anything.
    const bk_match all = {.start = {0}, .end = {2}};
    const wrote made = write("hi", &all, 1, "$0\\n", 0, 200);
    TEST_CHECK(strcmp(made.text, "$0\\n") == 0);
}

static void groups_are_written(void) {
    // `(b)(c)?(d)`, and the second one took no part.
    const bk_match groups[] = {{{0}, {4}}, {{1}, {2}}, {{1}, {0}}, {{3}, {4}}};
    static const char *const cases[][2] = {{"$1$3", "bd"}, {"<$2>", "<>"}, {"$10", "b0"},
        {"$39", "d9"}, {"$45", "$45"}, {"$4", "$4"}, {"$100a", "b00a"}, {"$10a0", "b0a0"},
        {"$99a", "$99a"}, {"\\U$1\\l$3x", "Bdx"}, {"\\U$45", "$45"}, {"$0\\U", "abcd"},
        {"\\u$0$0", "Abcdabcd"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const wrote made = write("abcd", groups, 4, cases[index][0], IS_PATTERN, 200);
        TEST_CHECK(strcmp(made.text, cases[index][1]) == 0);
    }
}

static void the_case_of_a_group_changes(void) {
    check("privateFunc", "\\U$0", "PRIVATEFUNC");
    check("privateFunc", "\\u$0", "PrivateFunc");
    check("privateFunc", "\\L$0", "privatefunc");
    check("PrivateFunc", "\\l$0", "privateFunc");
    check("gooDbye", "\\u\\u\\l\\l\\U$0", "GOodBYE");
    check("goodbye", "a\\ub$0", "abGoodbye");
    // One letter becomes two, and one that is two units counts twice.
    check("ßa", "\\U$0", "SSA");
    check("😀ab", "\\u\\u\\u$0", "😀Ab");
    // One letter becomes three, or one that takes more or less bytes.
    check("ΐ", "\\U$0", "\xCE\x99\xCC\x88\xCC\x81");
    check("ɐ", "\\U$0", "Ɐ");
    check("ẞ", "\\L$0", "ß");
}

static void the_case_of_the_match_is_kept(void) {
    static const char *const cases[][3] = {{"abc", "Def", "def"}, {"Abc", "Def", "Def"},
        {"ABC", "Def", "DEF"}, {"aBc", "Def", "def"}, {"AbC", "Def", "Def"}, {"aBC", "Def", "def"},
        {"aBc", "DeF", "deF"}, {"Foo-Bar", "newfoo-newbar", "Newfoo-Newbar"},
        {"Foo-Bar-Abc", "newfoo-newbar-newabc", "Newfoo-Newbar-Newabc"},
        {"Foo-Bar-abc", "newfoo-newbar", "Newfoo-newbar"},
        {"foo-Bar", "newfoo-newbar", "newfoo-Newbar"},
        {"Foo_Bar", "newfoo_newbar", "Newfoo_Newbar"},
        {"foo_Bar", "newfoo_newbar", "newfoo_Newbar"},
        {"foo_BAR", "newfoo_newbar", "newfoo_NEWBAR"},
        {"Foo_Bar_Abc", "newfoo_newbar_newabc", "Newfoo_Newbar_Newabc"},
        {"foo-BAR", "newfoo-newbar", "newfoo-NEWBAR"},
        {"foO-BAR", "NewFoo-NewBar", "newFoo-NEWBAR"},
        {"Foo_Bar_abc", "newfoo_newbar", "Newfoo_newbar"},
        {"Foo_Bar-abc", "newfoo_newbar-abc", "Newfoo_newbar-abc"},
        {"Foo_BAR", "newfoo_newbar", "Newfoo_NEWBAR"}, {"1", "ab", "AB"}, {"", "Ab", "Ab"},
        {"😀aB", "Ab", "Ab"}, {"aB-c_D-E", "x-y_z-w", "x-y_z-w"},
        {"Foo-bar_Baz-QUX_z", "a-b_c-d", "A-b_C-D"}, {"-", "a-b", "a-b"},
        // With a group the case is not kept.
        {"ABC", "x$0", "xABC"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        check_as(cases[index][0], cases[index][1], IS_PATTERN | IS_KEEPING_CASE, cases[index][2]);
    }
    // One letter in, one letter out.
    check_as("A", "b", IS_PATTERN | IS_KEEPING_CASE, "B");
    check_as("ABC", "aßb", IS_PATTERN | IS_KEEPING_CASE, "ASSB");
    check_as("Abc", "ßb", IS_PATTERN | IS_KEEPING_CASE, "SSb");
    check_as("ABC-abc", "ΐ-ΑΣ", IS_PATTERN | IS_KEEPING_CASE, "\xCE\x99\xCC\x88\xCC\x81-ας");
}

static void write_more_than_it_was_made_for(void) {
    static const uint8_t source[SOURCE_BYTES_MAX + 1U] = {0};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_replacement self = bk_replacement_create(&arena, SOURCE_BYTES_MAX);
    bk_replacement_set(&self, source, sizeof(source), true, false);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(write_more_than_it_was_made_for, "source_bytes <= self->bytes_max");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_a_backslash_means),
        TEST_CASE(what_a_dollar_means),
        TEST_CASE(groups_are_written),
        TEST_CASE(the_case_of_a_group_changes),
        TEST_CASE(the_case_of_the_match_is_kept),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
