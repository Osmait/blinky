#include "features/find.h"

#include "base/result.h"
#include "base/units.h"
#include "features/find_model.h"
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
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct found {
    bk_finder find;
    bk_pattern pattern;
    bk_word_ends ends;
    uint32_t before;    // Where the text starts in the document.
    char written[1024]; // `start-end` of each match.
    uint32_t calls;
} found;

// Looks in a part of a text, from a place, and writes the matches.
static found *look(const char *source, const char *text, const char *separators,
    const uint32_t places[3], uint32_t steps) {
    static found self;
    workshop *shop = workshop_open();
    const uint32_t size = (uint32_t)strlen(text);
    TEST_CHECK(bk_find_compile(&shop->shop, (const uint8_t *)source, (uint32_t)strlen(source),
                   false, &self.pattern) == BK_PATTERN_GOOD);
    bk_pattern_text put;
    TEST_CHECK(pieces_put((const uint8_t *)text, size, 7, &put));
    self.before = put.pieces_start;
    self.ends = (bk_word_ends){.separators = NULL};
    if (separators != NULL) {
        self.ends = bk_word_ends_of((const uint8_t *)separators, (uint32_t)strlen(separators));
    }
    const bk_finder_options options = {.pattern = &self.pattern,
        .room = &shop->room,
        .ends = separators == NULL ? NULL : &self.ends,
        .text_start = {self.before + places[0]},
        .start = {self.before + places[1]},
        .text_end = {self.before + (places[2] == 0 ? size : places[2])}};
    bk_finder_open(&self.find, put.pieces, &options);
    self.written[0] = 0;
    self.calls = 0;
    bk_search_state state = BK_SEARCH_MORE;
    while (state != BK_SEARCH_END) {
        bk_match match;
        state = bk_finder_next(&self.find, steps, &match);
        self.calls += 1;
        if (state != BK_SEARCH_FOUND) continue;
        const size_t used = strlen(self.written);
        const int32_t more = snprintf(&self.written[used], sizeof(self.written) - used, "%u-%u ",
            match.start.at - self.before, match.end.at - self.before);
        TEST_CHECK(more > 0);
        TEST_CHECK((size_t)more < sizeof(self.written) - used);
    }
    return &self;
}

static void look_check(const char *source, const char *text, const char *expected) {
    static const uint32_t all[3] = {0};
    static const uint32_t steps[] = {1, 100, 100000};
    for (uint32_t index = 0; index < sizeof(steps) / sizeof(steps[0]); index += 1) {
        const found *self = look(source, text, NULL, all, steps[index]);
        if (strcmp(self->written, expected) != 0) (void)printf("%s: %s\n", source, self->written);
        TEST_CHECK(strcmp(self->written, expected) == 0);
        TEST_CHECK(self->find.lines_left == 0);
    }
}

static void each_line_is_a_text_apart(void) {
    look_check("^", "ab\n\ncd", "0-0 3-3 4-4 ");
    look_check("$", "ab\n\ncd", "2-2 3-3 6-6 ");
    look_check("a.*", "ab\nac", "0-2 3-5 ");
    look_check("\\s+", "a \n b", "1-2 3-4 ");
    look_check("[^b]+", "ab\nac", "0-1 3-5 ");
    look_check("b\\s*a", "b\na b a", "4-7 ");
    look_check("(?<!b)a", "b\na", "2-3 ");
    // Only the line breaks of the document are ends of a line.
    look_check("a$", "a\xE2\x80\xA8\na", "5-6 ");
}

static void a_pattern_with_line_breaks_sees_them(void) {
    look_check("b\\na", "b\na b a", "0-3 ");
    look_check("b\\n\\s*a", "b\n  a", "0-5 ");
    look_check("\\W+", "a \n b", "1-4 ");
    look_check("^a\\n|c$", "a\na\nc", "0-2 2-4 4-5 ");
    look_check("a$\\n?", "a\xE2\x80\xA8\na", "0-1 5-6 ");
}

static void empty_matches_go_on_by_letters(void) {
    look_check("x*", "a\xC3\xB1x", "0-0 1-1 3-4 ");
    look_check("b*", "abc", "0-0 1-2 2-2 3-3 ");
    look_check("(?:)", "a\xF0\x9F\x98\x80", "0-0 1-1 5-5 ");
    look_check("b*", "ab\nc", "0-0 1-2 3-3 4-4 ");
}

static void the_limits_of_the_text_are_its_ends(void) {
    const uint32_t part[3] = {1, 1, 3};
    TEST_CHECK(strcmp(look("^b|c$", "abcd", NULL, part, 100)->written, "1-2 2-3 ") == 0);
    // From the middle of a line, what is before is still there.
    const uint32_t middle[3] = {0, 1, 0};
    TEST_CHECK(strcmp(look("^b|(?<=a)b", "abab", NULL, middle, 100)->written, "1-2 3-4 ") == 0);
    TEST_CHECK(strcmp(look("^b", "abab", NULL, middle, 100)->written, "") == 0);
    const uint32_t end[3] = {0, 4, 0};
    TEST_CHECK(strcmp(look("$", "abab", NULL, end, 100)->written, "4-4 ") == 0);
}

static void whole_words(void) {
    static const uint32_t all[3] = {0};
    TEST_CHECK(strcmp(look("a+", "aa baa a-aa", "-", all, 100)->written, "0-2 7-8 9-11 ") == 0);
    TEST_CHECK(strcmp(look("a+-", "a-b", "-", all, 100)->written, "0-2 ") == 0);
    TEST_CHECK(strcmp(look("a", "b\na\nb", "-", all, 100)->written, "2-3 ") == 0);
    // A line break is not the end of a word if it is in the match.
    TEST_CHECK(strcmp(look("\\n", "a\nb", "-", all, 100)->written, "") == 0);
    TEST_CHECK(strcmp(look("\\n", "a\n b", "-", all, 100)->written, "") == 0);
    TEST_CHECK(strcmp(look("\\n", "a \n b", "-", all, 100)->written, "2-3 ") == 0);
}

static void the_groups_of_the_last_match(void) {
    static const uint32_t part[3] = {2, 2, 0};
    found *self = look("(b)|(c)", "xxab", NULL, part, 100);
    TEST_CHECK(strcmp(self->written, "3-4 ") == 0);
    bk_match group;
    TEST_CHECK(bk_finder_group(&self->find, 1, &group));
    TEST_CHECK(group.start.at - self->before == 3);
    TEST_CHECK(group.end.at - self->before == 4);
    TEST_CHECK(!bk_finder_group(&self->find, 2, &group));
}

static void a_line_that_takes_too_long_is_left(void) {
    static const uint32_t all[3] = {0};
    // With a reference there are no marks, and it tries every way to split each line. The last
    // letter is one of too many to look for it first.
    const char *text = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac\n"
                       "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac\naax aax\nx";
    const found *self = look("(a?)(?:a+)+(?:a+)+\\1[g-z]", text, NULL, all, 10000);
    TEST_CHECK(strcmp(self->written, "94-97 98-101 ") == 0);
    TEST_CHECK(self->find.lines_left == 2);
    // No call does much more than what it was asked for.
    // Each one of the two lines has its own limit.
    TEST_CHECK(self->calls > 390);
}

typedef struct tally {
    uint32_t count;
    uint32_t last; // Where the last one ends.
    uint32_t lines_left;
    uint64_t steps;
} tally;

// Counts the matches of a text of any size.
static tally count_all(const char *source, const char *text, uint32_t work) {
    static bk_finder find;
    workshop *shop = workshop_open();
    const uint32_t size = (uint32_t)strlen(text);
    bk_pattern pattern;
    TEST_CHECK(bk_find_compile(&shop->shop, (const uint8_t *)source, (uint32_t)strlen(source),
                   false, &pattern) == BK_PATTERN_GOOD);
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, size);
    const bk_reader reader = bk_document_reader(document);
    const bk_finder_options options = {
        .pattern = &pattern, .room = &shop->room, .text_end = {size}};
    bk_finder_open(&find, &reader, &options);
    tally self = {.count = 0};
    bk_search_state state = BK_SEARCH_MORE;
    while (state != BK_SEARCH_END) {
        bk_match match = {.end = {0}};
        state = bk_finder_next(&find, work, &match);
        if (state != BK_SEARCH_FOUND) continue;
        self.count += 1;
        self.last = match.end.at;
    }
    self.lines_left = find.lines_left;
    self.steps = find.run.steps;
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return self;
}

// A line that goes over its limit in the middle has the same matches however it is cut (#89).
static void the_work_of_a_call_does_not_change_the_answer(void) {
    const char *pattern = "(a?)(?:a+)+(?:a+)+\\1[g-z]";
    const char *text = "aax aaaax aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac aax\naax x";
    const tally all = count_all(pattern, text, 1000000);
    TEST_CHECK(all.count == 3);
    TEST_CHECK(all.lines_left == 1);
    for (uint32_t work = 1; work <= 1000; work *= 1000) {
        const tally part = count_all(pattern, text, work);
        TEST_CHECK(part.count == all.count);
        TEST_CHECK(part.last == all.last);
        TEST_CHECK(part.lines_left == all.lines_left);
        TEST_CHECK(part.steps == all.steps);
    }
}

#define LONG_BYTES (3U << 20U)
#define MANY_BYTES (1U << 20U) // Of short lines.

// A line has its own steps, and not the ones that the lines above it left (#183).
static void a_slow_line_takes_the_same_anywhere(void) {
    static const char slow[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n";
    static const char plain[] = "value_1 = 7\n";
    static char text[MANY_BYTES + sizeof(slow) + sizeof(plain)];
    uint64_t steps[3];
    for (uint32_t where = 0; where < 3; where += 1) {
        size_t size = 0;
        for (uint32_t line = 0; size < MANY_BYTES; line += 1) {
            // None, then the first one, and then the last one.
            const bool is_slow = (where == 1 && line == 0) ||
                                 (where == 2 && size + sizeof(plain) > MANY_BYTES);
            const char *added = is_slow ? slow : plain;
            memcpy(&text[size], added, strlen(added));
            size += strlen(added);
        }
        text[size] = 0;
        const tally all = count_all("(a?)(?:a+)+(?:a+)+\\1[g-z]", text, 65536);
        TEST_CHECK(all.lines_left == (where == 0 ? 0 : 1));
        steps[where] = all.steps;
    }
    const uint64_t first = steps[1] - steps[0];
    const uint64_t last = steps[2] - steps[0];
    TEST_CHECK(first > 1000000);
    // It is looked at each 65,536 steps, so it may be one more look and one less.
    TEST_CHECK(last < first + 131072U);
    TEST_CHECK(first < last + 131072U);
}

// One object of each thousand has what the patterns look for.
static uint32_t json_write(char *text) {
    static const char *const objects[] = {"{\"name\":\"value here\",\"other_key\":true},",
        "{\"name\":\"value here\",\"number1\":123456},"};
    uint32_t count = 0;
    size_t size = 0;
    for (uint32_t index = 0; size + 64U < LONG_BYTES; index += 1) {
        const bool is_there = index % 1000U == 500U;
        const size_t more = strlen(objects[is_there ? 1 : 0]);
        memcpy(&text[size], objects[is_there ? 1 : 0], more);
        size += more;
        count += is_there ? 1U : 0U;
    }
    text[size] = 0;
    return count;
}

// The limit of a line grows with it, so a pattern that only goes on gets to its end (#89).
static void a_long_line_has_all_its_matches(void) {
    static const char *const patterns[] = {
        "\\w+\\d\"", "[a-z]+[0-9]", "(\\w+)\":\\d{6}", "\"(\\w+)\":\\d{6}"};
    static char text[LONG_BYTES];
    const uint32_t count = json_write(text);
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        const tally all = count_all(patterns[index], text, 10000);
        TEST_CHECK(all.count == count);
        TEST_CHECK(all.lines_left == 0);
    }
}

// A repetition of a choice takes no room if only one of its options can go on (#91).
static void a_match_may_be_very_long(void) {
    static const char *const patterns[] = {"/\\*(.|\\n)*?\\*/", "/\\*(.|\\n)*\\*/",
        "/\\*(?:.|\\n)*?\\*/", "/([^/\\\\]|\\\\.)*/", "/(?:[^/\\\\]|\\\\.)*/"};
    static char text[(1U << 20U) + 5U];
    uint32_t size = sizeof(text) - 1U;
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        // The last ones do not say that they go over lines.
        const char blank = index < 3 ? '\n' : ' ';
        for (uint32_t at = 0; at < size; at += 1) {
            text[at] = at % 61U == 60U ? blank : 'a';
        }
        text[size] = 0;
        text[0] = '/';
        text[1] = '*';
        text[size - 2U] = '*';
        text[size - 1U] = '/';
        const tally all = count_all(patterns[index], text, 65536);
        TEST_CHECK(all.count == 1);
        TEST_CHECK(all.last == size);
        TEST_CHECK(all.lines_left == 0);
        size = sizeof(text) / 8U; // One of a megabyte is enough.
    }
}

// What comes after a match that needs too much room is found (#91).
static void only_the_place_is_left_without_room(void) {
    static char text[300001];
    memset(text, 'a', sizeof(text));
    static const char end[] = "\", \"b\", \"c\"\n\"d\"";
    text[0] = '"';
    memcpy(&text[sizeof(text) - sizeof(end)], end, sizeof(end));
    // Both options take the same letters, so each one leaves a way open.
    const tally all = count_all("\"(?:\\w|[a-z])*\"", text, 65536);
    TEST_CHECK(all.count == 3);
    TEST_CHECK(all.last == sizeof(text) - 1U);
    TEST_CHECK(all.lines_left == 1);
}

static void a_repetition_gives_back_what_it_has_to(void) {
    look_check("a*b*a", "aaa abba", "0-3 4-8 ");
    look_check("a+(b?)a", "aaa", "0-3 ");
    look_check("a+b*c*a", "aaa aabca", "0-3 4-9 ");
    // From another letter the group is another one.
    look_check("(\\w+)=\\1", "ab=b ab=ab", "1-4 5-10 ");
    look_check("a\\s+$(?:\\n)?", "a \n b", "0-3 ");
    look_check("\\w+$", "a b1\nc d", "2-4 7-8 ");
}

// A paragraph is one line, and what is written twice in it is found (#586). Each letter may start
// the group, with any size, and nearly none is the same again.
static void a_group_again_in_a_paragraph(void) {
    static const char *const words[] = {"the ", "room ", "of ", "a ", "text ", "is ", "reserved ",
        "once, ", "and ", "nobody ", "asks ", "for ", "more ", "later. "};
    static char text[1001] = "";
    test_random random = {.state = 586};
    while (strlen(text) < 850) {
        test_text_add(text, sizeof(text), words[test_random_next(&random) % 14U]);
    }
    const uint32_t start = (uint32_t)strlen(text);
    test_text_add(text, sizeof(text), "it reads all it reads all");
    const tally all = count_all("(.{8,})\\1", text, 65536);
    TEST_CHECK(all.count == 1);
    TEST_CHECK(all.last > start);
    TEST_CHECK(all.lines_left == 0);
}

static void a_long_repetition_is_not_tried_from_each_letter(void) {
    static const uint32_t all[3] = {0};
    static char text[4001];
    (void)memset(text, 'a', sizeof(text) - 2U);
    text[sizeof(text) - 2U] = '-';
    const found *self = look("\\w+$", text, NULL, all, 100);
    TEST_CHECK(strcmp(self->written, "") == 0);
    TEST_CHECK(self->find.run.steps < 1000);
}

// The cases of `parseSearchRequest regex` of Monaco.
static void how_a_pattern_is_read(void) {
    static const struct {
        const char *source;
        bool ignores_case;
        uint32_t flags;
    } cases[] = {
        {"foo", true, BK_PATTERN_IGNORES_CASE | BK_PATTERN_LINE_BY_LINE},
        {"foo", false, BK_PATTERN_LINE_BY_LINE},
        {"foo\\n", true, BK_PATTERN_IGNORES_CASE | BK_PATTERN_LINES},
        {"foo\\\\n", true, BK_PATTERN_IGNORES_CASE | BK_PATTERN_LINE_BY_LINE},
        {"foo\\r", true, BK_PATTERN_IGNORES_CASE | BK_PATTERN_LINES},
        {"foo\\\\r", true, BK_PATTERN_IGNORES_CASE | BK_PATTERN_LINE_BY_LINE},
    };
    workshop *shop = workshop_open();
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const char *source = cases[index].source;
        bk_pattern made;
        TEST_CHECK(bk_find_compile(&shop->shop, (const uint8_t *)source, (uint32_t)strlen(source),
                       cases[index].ignores_case, &made) == BK_PATTERN_GOOD);
        TEST_CHECK(made.flags == (cases[index].flags | BK_PATTERN_UNICODE));
    }
}

static void what_is_not_a_pattern(void) {
    static const char *const sources[] = {"", "(", "a\\", "(a)\\2", "a**", "[b-a]"};
    workshop *shop = workshop_open();
    for (uint32_t index = 0; index < sizeof(sources) / sizeof(sources[0]); index += 1) {
        const uint8_t *source = (const uint8_t *)sources[index];
        bk_pattern made;
        TEST_CHECK(bk_find_compile(&shop->shop, source, (uint32_t)strlen(sources[index]), false,
                       &made) == BK_PATTERN_WRONG);
    }
}

// Random ------------------------------------------------------------------------------------------

#define TEXT_LETTERS_MAX 300U

static uint32_t pick(test_random *random, uint32_t count) {
    return test_random_next(random) % count;
}

static uint32_t part_copy(char *to, const char *part) {
    const size_t size = strlen(part);
    memcpy(to, part, size + 1U);
    return (uint32_t)size;
}

// Parts of patterns one after another. Some are wrong, and those do not count.
static void source_write(test_random *random, char source[256]) {
    static const char *const parts[] = {"a", "b", "ab", "foo", "[ab]", "[^a]", "\\w", "\\d", "\\s",
        ".", "^", "$", "\\b", "\\B", "(", ")", "(?:", ")", "|", "*", "+", "?", "{2}", "+?", "\\n",
        "\\W", "(?=", ")", "(?<!", ")", "\\1", "x", "\xC3\xB1", "1", "(a|b)+", "foo\\w*", ".*b"};
    const uint32_t count = 1U + pick(random, 7);
    uint32_t used = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        used += part_copy(&source[used], parts[pick(random, sizeof(parts) / sizeof(parts[0]))]);
    }
}

static uint32_t text_write(test_random *random, char *text) {
    static const char *const parts[] = {"a", "b", "ab", "foo", "foo1", " ", "\n", "\xC3\xB1", "x",
        "1", "aaaa", "-", "\xF0\x9F\x98\x80", "\n\n", "bar foo", "("};
    text[0] = 0;
    const uint32_t count = pick(random, TEXT_LETTERS_MAX / 8U);
    uint32_t used = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        used += part_copy(&text[used], parts[pick(random, sizeof(parts) / sizeof(parts[0]))]);
    }
    return used;
}

static void as_the_model(void) {
    static find_model model;
    static const uint32_t all[3] = {0};
    test_random random = {.state = 20261222};
    uint32_t good = 0;
    uint32_t matches = 0;
    for (uint32_t round = 0; round < 9000; round += 1) {
        char source[256];
        char text[TEXT_LETTERS_MAX];
        source_write(&random, source);
        const uint32_t size = text_write(&random, text);
        const uint32_t steps = 1U + pick(&random, 200);
        const char *separators = pick(&random, 4) == 0 ? "-(" : NULL;
        workshop *shop = workshop_open();
        bk_pattern pattern;
        const uint8_t *bytes = (const uint8_t *)source;
        const uint32_t source_bytes = (uint32_t)strlen(source);
        if (bk_find_compile(&shop->shop, bytes, source_bytes, false, &pattern) != BK_PATTERN_GOOD) {
            continue;
        }
        const uint32_t flags = pattern.flags & ~BK_PATTERN_LINE_BY_LINE;
        const bk_pattern plain = workshop_compile(shop, source, flags);
        const find_model_text model_text = {.text = text,
            .size = size,
            .separators = separators,
            .is_by_lines = flags != pattern.flags};
        find_model_run(&model, &shop->room, &plain, &model_text);
        if (model.has_given_up) continue;
        char expected[1024] = "";
        size_t used = 0;
        for (uint32_t index = 0; index < model.count && used < sizeof(expected) - 32U; index += 1) {
            used += (size_t)snprintf(&expected[used], sizeof(expected) - used, "%u-%u ",
                model.starts[index], model.ends[index]);
        }
        if (used >= sizeof(expected) - 32U) continue;
        const found *self = look(source, text, separators, all, steps);
        if (strcmp(self->written, expected) != 0) {
            (void)printf("%s\n%s\n%s\n%s\n", source, text, self->written, expected);
        }
        TEST_CHECK(strcmp(self->written, expected) == 0);
        good += 1;
        matches += model.count;
    }
    TEST_CHECK(good > 2000);
    TEST_CHECK(matches > 10000);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(each_line_is_a_text_apart),
        TEST_CASE(a_pattern_with_line_breaks_sees_them),
        TEST_CASE(empty_matches_go_on_by_letters),
        TEST_CASE(the_limits_of_the_text_are_its_ends),
        TEST_CASE(whole_words),
        TEST_CASE(the_groups_of_the_last_match),
        TEST_CASE(a_line_that_takes_too_long_is_left),
        TEST_CASE(the_work_of_a_call_does_not_change_the_answer),
        TEST_CASE(a_slow_line_takes_the_same_anywhere),
        TEST_CASE(a_long_line_has_all_its_matches),
        TEST_CASE(a_match_may_be_very_long),
        TEST_CASE(only_the_place_is_left_without_room),
        TEST_CASE(a_repetition_gives_back_what_it_has_to),
        TEST_CASE(a_group_again_in_a_paragraph),
        TEST_CASE(a_long_repetition_is_not_tried_from_each_letter),
        TEST_CASE(how_a_pattern_is_read),
        TEST_CASE(what_is_not_a_pattern),
        TEST_CASE(as_the_model),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
