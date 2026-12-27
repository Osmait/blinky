#include "rules/pattern_match.h"

#include "json.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"
#include "rules/pieces.h"
#include "rules/workshop.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_BYTES_MAX 65536U
#define NODES_MAX 8192U
#define TEXT_BYTES_MAX 4096U
#define STEPS 10000000U
#define RANDOM_STEPS 4000U // Of one match of a random pattern, which may go back for ever.

static char line[LINE_BYTES_MAX];
static json_node nodes[NODES_MAX];

static bk_match_result match_try(const bk_pattern *pattern, bk_pattern_room *room, const char *text,
    uint32_t size, uint32_t *places) {
    const bk_pattern_text where = {.text = (const uint8_t *)text, .size_bytes = size};
    room->steps_left = STEPS;
    return bk_pattern_match(pattern, room, &where, places);
}

// The same in pieces, and in parts of a few steps.
static bk_match_result match_in_parts(const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t steps, uint32_t *places) {
    bk_pattern_run run;
    bk_pattern_run_open(&run, pattern, room, text, places);
    bk_match_result result = BK_MATCH_MORE;
    for (uint32_t part = 0; part < STEPS && result == BK_MATCH_MORE; part += 1) {
        result = bk_pattern_run_go(&run, steps);
    }
    TEST_CHECK(result != BK_MATCH_MORE);
    return result;
}

static bk_match_result match_turn(const bk_pattern *pattern, workshop *self, const char *text,
    uint32_t size, uint32_t turn, uint32_t *places) {
    if (turn == 0) return match_try(pattern, &self->room, text, size, places);
    if (turn == 1) return match_try(pattern, &self->room_small, text, size, places);
    bk_pattern_text put = {.text = (const uint8_t *)text, .size_bytes = size};
    if (turn > 2) (void)pieces_put((const uint8_t *)text, size, turn == 3 ? 1 : 5, &put);
    return match_in_parts(pattern, &self->room, &put, turn == 4 ? 1000 : turn - 1U, places);
}

// The same answer as V8, and the same without marks, in pieces, and with stops in the middle.
static void answer_check(
    const json *record, uint32_t answer, const bk_pattern *pattern, workshop *self) {
    static char text[TEXT_BYTES_MAX];
    const uint32_t size = json_text(record, json_item(record, answer, 0), text, sizeof(text));
    TEST_CHECK(size <= sizeof(text));
    const uint32_t expected = json_item(record, answer, 1);
    const bool is_expected = record->nodes[expected].kind == JSON_ARRAY;
    for (uint32_t turn = 0; turn < 5; turn += 1) {
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const bk_match_result result = match_turn(pattern, self, text, size, turn, places);
        TEST_CHECK(result != BK_MATCH_GAVE_UP || turn == 1);
        if (result == BK_MATCH_GAVE_UP) continue;
        if ((result == BK_MATCH_FOUND) != is_expected) {
            (void)fprintf(stderr, "%.*s\n", (int32_t)record->text_bytes, record->text);
        }
        TEST_CHECK((result == BK_MATCH_FOUND) == is_expected);
        for (uint32_t index = 0; is_expected && index < 2U * pattern->groups; index += 1) {
            int64_t place = 0;
            TEST_CHECK(json_integer(record, json_item(record, expected, index), &place));
            TEST_CHECK(places[index] == (place < 0 ? BK_PLACE_NONE : (uint32_t)place));
        }
    }
}

static uint32_t flags_read(const json *record) {
    const json_node *node = &record->nodes[json_member(record, 0, "flags")];
    uint32_t flags = 0;
    for (uint32_t at = node->start; at < node->end; at += 1) {
        const char flag = record->text[at];
        TEST_CHECK(flag == 'i' || flag == 'u' || flag == 'm' || flag == 's');
        if (flag == 'i') flags |= BK_PATTERN_IGNORES_CASE;
        if (flag == 'u') flags |= BK_PATTERN_UNICODE;
        if (flag == 'm') flags |= BK_PATTERN_LINES;
        if (flag == 's') flags |= BK_PATTERN_DOT_ALL;
    }
    return flags;
}

static void every_pattern_of_monaco_answers_as_in_v8(void) {
    workshop *self = workshop_open();
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/patterns.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t patterns = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        json record = {.text = line,
            .text_bytes = (uint32_t)strlen(line),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        static char source[LINE_BYTES_MAX];
        const uint32_t size = json_text(
            &record, json_member(&record, 0, "source"), source, sizeof(source));
        bk_pattern pattern;
        const bk_pattern_error error = bk_pattern_compile(
            &self->shop, (const uint8_t *)source, size, flags_read(&record), &pattern);
        TEST_CHECK(error == BK_PATTERN_GOOD);
        int64_t groups = 0;
        TEST_CHECK(json_integer(&record, json_member(&record, 0, "groups"), &groups));
        TEST_CHECK(groups == pattern.groups);
        const uint32_t answers = json_member(&record, 0, "answers");
        uint32_t answer = answers + 1U;
        for (uint32_t index = 0; index < record.nodes[answers].count; index += 1) {
            answer_check(&record, answer, &pattern, self);
            answer = record.nodes[answer].next;
        }
        patterns += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(patterns > 2000);
}

// Each one takes longer than the age of the universe to who only goes back.
static void hostile_patterns_end(void) {
    static const char *const patterns[] = {
        "(?:a|a)*b", "(?:a*)*b", "(a+)+b", "(?:a|aa)+$", "(?:.*a){20}b", "(a|b|ab)*c", "(x+x+)+y"};
    workshop *self = workshop_open();
    char text[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    text[sizeof(text) - 1U] = '\0';
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, patterns[index], 0);
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        for (uint32_t steps = 1; steps <= 1000000; steps *= 1000) {
            const bk_pattern_text where = {
                .text = (const uint8_t *)text, .size_bytes = sizeof(text) - 1U};
            self->room.steps_left = steps;
            const bk_match_result result = bk_pattern_match(&pattern, &self->room, &where, places);
            // If not for the steps, it gave up because there was no room for more ways.
            TEST_CHECK(result != BK_MATCH_GAVE_UP || steps > 1 || self->room.steps_left == 0);
            TEST_CHECK(self->room.steps_left <= steps);
        }
    }
}

// With less room, the marks are only for the first letters after a start.
static void marks_for_a_part_of_a_text(void) {
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, "a*a*a*b", 0);
    char text[262];
    (void)memset(text, 'a', sizeof(text));
    text[60] = 'c';
    text[261] = 'b';
    bk_pattern_room room = self->room;
    room.marks_words = 8;
    room.steps_left = 1000000;
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text where = {.text = (const uint8_t *)text, .size_bytes = sizeof(text)};
    TEST_CHECK(bk_pattern_match(&pattern, &room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[0] == 61);
    TEST_CHECK(places[1] == 262);
}

static uint32_t pick(test_random *random, uint32_t count) {
    TEST_CHECK(count > 0);
    return (test_random_next(random) >> 8U) % count;
}

// Some repetitions, choices and lookaheads one after the other.
static void source_random(test_random *random, char *source, size_t size_bytes) {
    static const char *const letters[] = {
        "a", "b", "[ab]", "[^c]", ".", "\\w", "(a)", "(?:a|ab)", "(?:ab?|b)", "\xC3\xA9"};
    static const char *const times[] = {"", "", "*", "+", "+", "?", "*?", "+?", "{2,}", "{1,3}"};
    static const char *const forms[] = {
        "%s", "%s", "%s", "(?:%s|c)+", "(%s)*", "(?=%s)", "(?!%s)", "\\b%s", "%s$", "(?<=%s)"};
    size_t used = 0;
    source[0] = '\0';
    const uint32_t parts = 1U + pick(random, 4);
    for (uint32_t part = 0; part < parts; part += 1) {
        char inside[64];
        const int written = snprintf(inside, sizeof(inside), "%s%s%s%s", letters[pick(random, 10)],
            times[pick(random, 10)], letters[pick(random, 10)], times[pick(random, 10)]);
        TEST_CHECK(written > 0 && (size_t)written < sizeof(inside));
        for (const char *at = forms[pick(random, 10)]; *at != '\0'; at += 1) {
            const bool is_inside = at[0] == '%';
            const size_t more = is_inside ? strlen(inside) : 1U;
            TEST_CHECK(used + more < size_bytes);
            memcpy(&source[used], is_inside ? inside : at, more);
            used += more;
            if (is_inside) at += 1;
        }
    }
    source[used] = '\0';
}

// Long stretches of the same letter, whole letters only.
static uint32_t text_random(test_random *random, char *text, uint32_t size_max) {
    static const char *const letters[] = {"a", "a", "b", "c", "\xC3\xA9", " "};
    uint32_t size = 0;
    while (size + 2U <= size_max) {
        const char *letter = letters[pick(random, 6)];
        const uint32_t bytes = (uint32_t)strlen(letter);
        const uint32_t count = pick(random, 3) == 0 ? 1U + pick(random, 60) : 1U;
        for (uint32_t index = 0; index < count && size + bytes <= size_max; index += 1) {
            for (uint32_t at = 0; at < bytes; at += 1) text[size + at] = letter[at];
            size += bytes;
        }
    }
    return size;
}

// Going back over every way, without knowing anything of what was tried.
static bk_match_result match_plain(
    const bk_pattern *pattern, workshop *self, const bk_pattern_text *text, uint32_t *places) {
    bk_pattern_run run;
    bk_pattern_room_forget(&self->room_small);
    bk_pattern_run_open(&run, pattern, &self->room_small, text, places);
    run.can_mark = false;
    return bk_pattern_run_go(&run, RANDOM_STEPS);
}

static uint32_t compared; // Answers of two that were both complete.

static bool answer_is_same(const bk_pattern *pattern, workshop *self, const bk_pattern_text *text) {
    uint32_t places[2][2U * BK_PATTERN_GROUPS_MAX];
    bk_pattern_text plain = *text;
    plain.is_rest = false;
    const bk_match_result expected = match_plain(pattern, self, &plain, places[0]);
    self->room.steps_left = RANDOM_STEPS;
    const bk_match_result result = bk_pattern_match(pattern, &self->room, text, places[1]);
    if (expected == BK_MATCH_MORE || expected == BK_MATCH_GAVE_UP) return true;
    if (result == BK_MATCH_GAVE_UP) return true;
    compared += 1;
    if (result != expected) return false;
    const size_t size = sizeof(uint32_t) * 2U * pattern->groups;
    return result == BK_MATCH_NONE || memcmp(places[0], places[1], size) == 0;
}

// From each letter of a text, one start after the other, and once more from the first one.
static bool starts_are_same(const bk_pattern *pattern, workshop *self, const char *text) {
    const uint32_t size = (uint32_t)strlen(text);
    bk_pattern_room_forget(&self->room);
    for (uint32_t turn = 0; turn < 2U * (size + 1U); turn += 1) {
        const uint32_t at = turn % (size + 1U);
        if (((uint8_t)text[at] & 0xC0U) == 0x80U) continue;
        const bk_pattern_text where = {.text = (const uint8_t *)&text[at],
            .size_bytes = size - at,
            .is_anchored = true,
            .is_rest = true};
        if (!answer_is_same(pattern, self, &where)) return false;
    }
    return true;
}

// What fails from one start and not from a later one, because a pattern sees nothing before its
// start, or because it counts, or because it compares with a group.
static void a_later_start_may_have_another_answer(void) {
    static const char *const patterns[] = {"a*\\ba{3}b", "a*\\Ba{3}b", "a*^a{3}b",
        "(?:a|ab)*?^a{3}b", "(?:a|aa)*\\ba{3}b", "a*(?<!a)a{3}b", "a*(?<=^a)a{3}b",
        "(?:a|aa){2,40}b", "(?:a|aa){20}b", "(a|aa)a*\\1b", "(a*)a*\\1ab", "(?:a*?a){3,9}b",
        "a*a*a*b", "a*(?=a{3}b)a", "a*(?!a{3}b)c"};
    static const char *const texts[] = {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab",
        "caaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaabaaaaaaaaaaaaaaaaaaaaaaac",
        "aaaaaaaaaaaaaaaaaaaaaaaa aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab"};
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, patterns[index], 0);
        for (uint32_t text = 0; text < sizeof(texts) / sizeof(texts[0]); text += 1) {
            const bool is_same = starts_are_same(&pattern, self, texts[text]);
            if (!is_same) (void)fprintf(stderr, "%s over %s\n", patterns[index], texts[text]);
            TEST_CHECK(is_same);
        }
    }
}

// What is remembered of a repetition, and of the starts before in the same text, only saves work.
static void what_is_remembered_changes_no_answer(void) {
    workshop *self = workshop_open();
    test_random random = {.state = 11};
    uint32_t good = 0;
    for (uint32_t turn = 0; turn < 600; turn += 1) {
        char source[512];
        char text[161];
        source_random(&random, source, sizeof(source));
        const uint32_t size = text_random(&random, text, sizeof(text) - 1U);
        text[size] = '\0';
        bk_pattern pattern;
        if (bk_pattern_compile(&self->shop, (const uint8_t *)source, (uint32_t)strlen(source), 0,
                &pattern) != BK_PATTERN_GOOD) {
            continue;
        }
        good += 1;
        const bk_pattern_text where = {.text = (const uint8_t *)text, .size_bytes = size};
        bool is_same = answer_is_same(&pattern, self, &where);
        is_same = is_same && starts_are_same(&pattern, self, text);
        if (!is_same) (void)fprintf(stderr, "%s over %.*s\n", source, (int)size, text);
        TEST_CHECK(is_same);
    }
    TEST_CHECK(good > 400);
    TEST_CHECK(compared > 30000);
}

static uint64_t steps_of(const bk_pattern *pattern, workshop *self, uint32_t size) {
    static char text[TEXT_BYTES_MAX];
    TEST_CHECK(size <= sizeof(text));
    (void)memset(text, '1', size);
    self->room.steps_left = STEPS;
    bk_pattern_room_forget(&self->room);
    for (uint32_t at = 0; at < size; at += 1) {
        const bk_pattern_text where = {.text = (const uint8_t *)&text[at],
            .size_bytes = size - at,
            .is_anchored = true,
            .is_rest = true};
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        TEST_CHECK(bk_pattern_match(pattern, &self->room, &where, places) == BK_MATCH_NONE);
    }
    return STEPS - self->room.steps_left;
}

// Twice the text is twice the work, for a pattern that fails from each letter of it.
static void what_failed_is_not_done_again(void) {
    static const char *const patterns[] = {"\\d+?[\\d_]*e\\d", "(?:\\d[-_.]*\\d)+_",
        "\\d*\\d*\\d*x", "[*_]?[\\d-]+(?=:.*;)", "(?:\\d|1)+x", "\\d.*?x", "(\\d+)?.*?x"};
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, patterns[index], 0);
        const uint64_t half = steps_of(&pattern, self, 2000);
        const uint64_t whole = steps_of(&pattern, self, 4000);
        TEST_CHECK(whole < (2U * half) + (half / 4U));
        TEST_CHECK(whole < 400000U);
    }
}

// What a lazy repetition looks at is counted, or no limit would see it: the letters that it has to
// take, also when there are not enough of them, and each one more, also where somebody was before.
static void every_letter_that_is_looked_at_is_a_step(void) {
    static const struct {
        const char *source;
        uint32_t size;
        uint32_t letters; // The least that it looks at, from all the places where it may start.
    } cases[] = {{"1.{1000,}?x", 4000, 2999U * 1000U}, {"1.{1000,}?x", 1000, 999U * 1000U / 2U},
        {"1.{0,1000}?x", 4000, 2999U * 1000U}};
    static char text[TEXT_BYTES_MAX];
    (void)memset(text, '1', sizeof(text));
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, cases[index].source, 0);
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        TEST_CHECK(
            match_try(&pattern, &self->room, text, cases[index].size, places) == BK_MATCH_NONE);
        const uint64_t steps = STEPS - self->room.steps_left;
        TEST_CHECK(steps >= cases[index].letters >> BK_RUN_SHIFT_USUAL);
    }
}

static uint64_t steps_of_again(const char *source, char again, uint32_t flags, bool is_found) {
    static char text[2002];
    (void)memset(text, 'k', 1000);
    text[1000] = '=';
    (void)memset(&text[1001], again, 1000);
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, source, flags);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_match_result result = match_try(&pattern, &self->room, text, 2001, places);
    TEST_CHECK(result == (is_found ? BK_MATCH_FOUND : BK_MATCH_NONE));
    return STEPS - self->room.steps_left;
}

// The text of a group again: what was the same are steps, and in any case each letter is one
// (#586).
static void a_group_again_is_what_was_the_same(void) {
    static const char same[] = "^(k{1000})=\\1$";
    static const char behind[] = "^k{1000}=k{1000}(?<=^\\1=(k{1000}))";
    const uint32_t flags = BK_PATTERN_IGNORES_CASE;
    TEST_CHECK(steps_of_again(same, 'k', 0, true) >= 1000U / 64U);
    TEST_CHECK(steps_of_again(same, 'k', 0, true) < 200);
    TEST_CHECK(steps_of_again(same, 'K', flags, true) >= 1000);
    TEST_CHECK(steps_of_again(behind, 'K', flags, true) >= 1000);
    // When nothing is the same, it is as one letter that is not there: it had been 125 steps more.
    for (uint32_t which = 0; which < 2; which += 1) {
        const uint64_t other = steps_of_again("^(k{1000})=x", 'j', which * flags, false);
        TEST_CHECK(steps_of_again(same, 'j', which * flags, false) < other + 10U);
    }
}

// Its sets have no ranges, and a letter that is not ASCII is looked for in them (#182).
static void a_set_of_only_ascii(void) {
    static const char *const patterns[] = {"[0-9]+(?=[a-z])", "\\d+?[a-z]",
        "(?:[0-9]|[a-f]x)+[g-z]", "\\d\\b[a-z]", "(?<=[a-z])[0-9]"};
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        bk_pattern pattern = workshop_compile(self, patterns[index], 0);
        // As in a copy, where a pattern without ranges has nowhere to have them.
        pattern.ranges = NULL;
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const char *text = "111\xC3\xA9";
        for (uint32_t set = 0; set < pattern.ops_count; set += 1) {
            if (pattern.ops[set].kind != BK_OP_SET) continue;
            TEST_CHECK(!bk_pattern_set_has(&pattern, pattern.ops[set].value, 0xE9));
        }
        TEST_CHECK(match_try(&pattern, &self->room, text, 5, places) == BK_MATCH_NONE);
    }
}

static void it_starts_where_it_is_told(void) {
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, "\\bb(?<=ab|\\Bb|^b|.b)", 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    bk_pattern_text where = {.text = (const uint8_t *)"a b b", .size_bytes = 5, .from = 1};
    self->room.steps_left = STEPS;
    TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[0] == 2);
    where.is_anchored = true;
    TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) == BK_MATCH_NONE);
    where.from = 4;
    TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) == BK_MATCH_FOUND);
    TEST_CHECK(places[1] == 5);
}

// What JavaScript answers for each one, where it was not the same (#39).
static void as_in_javascript(void) {
    static const struct {
        const char *source;
        const char *text;
        uint32_t flags;
        bool is_found;
    } cases[] = {
        {"^(\xC3\xA9)\\1$", "\xC3\xA9\xC3\x89", BK_PATTERN_IGNORES_CASE, true},
        {"^(\xC3\xA9)\\1$", "\xC3\xA9\xC3\x89", 0, false},
        // The Kelvin sign and `k`, and then `ß` and its capital, are the same only with `u`.
        {"^(k)\\1$", "k\xE2\x84\xAA", BK_PATTERN_IGNORES_CASE, false},
        {"^(k)\\1$", "k\xE2\x84\xAA", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, true},
        {"^(\xC3\x9F)\\1$", "\xC3\x9F\xE1\xBA\x9E", BK_PATTERN_IGNORES_CASE, false},
        {"\\W", "s", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, false},
        {"\\W", "K", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, false},
        {"a\\b", "a\xC5\xBF", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, false},
        {"a\\b", "a\xC5\xBF", BK_PATTERN_IGNORES_CASE, true},
        {"a\\B", "a\xE2\x84\xAA", BK_PATTERN_IGNORES_CASE | BK_PATTERN_UNICODE, true},
        {"^[\\c1]$", "\x11", 0, true},
        {"[\\c1]", "\\c1", 0, false},
        {"^[\\c_]$", "\x1F", 0, true},
        {"^[\\c!]$", "c", 0, true},
        {"^\\c1$", "\\c1", 0, true},
    };
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, cases[index].source, cases[index].flags);
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        const char *text = cases[index].text;
        const bk_match_result result = match_try(
            &pattern, &self->room, text, (uint32_t)strlen(text), places);
        if ((result == BK_MATCH_FOUND) != cases[index].is_found) (void)printf("case %u\n", index);
        TEST_CHECK((result == BK_MATCH_FOUND) == cases[index].is_found);
    }
}

// What comes after the last letter that it says does not matter, and `reach` is the least that it
// may say.
static void it_says_how_far_it_looked(void) {
    static const struct {
        const char *source;
        const char *text;
        uint32_t reach;
    } cases[] = {
        {"ab", "abc", 1},
        {"a{3}", "aabbb", 2}, // The letter that is not one more.
        {"a+", "aabbb", 2},
        {"a+", "aa", 2}, // The end of the text.
        {"a*?c", "aabbb", 2},
        {"a(?=bc)", "abcd", 2},
        {"a(?!bc)", "abdd", 2},
        {"ab(?:c|(?<=xb))", "abdd", 2}, // Before it looked behind.
        {"(ab)\\1", "abacb", 3},
        {"b", "abc", 0},
    };
    workshop *self = workshop_open();
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const bk_pattern pattern = workshop_compile(self, cases[index].source, 0);
        const bk_pattern_text where = {.text = (const uint8_t *)cases[index].text,
            .size_bytes = (uint32_t)strlen(cases[index].text),
            .is_anchored = true};
        uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
        self->room.steps_left = STEPS;
        TEST_CHECK(bk_pattern_match(&pattern, &self->room, &where, places) != BK_MATCH_GAVE_UP);
        TEST_CHECK(self->room.reach >= cases[index].reach);
        TEST_CHECK(self->room.reach <= where.size_bytes);
    }
}

static void start_after_the_end(void) {
    workshop *self = workshop_open();
    const bk_pattern pattern = workshop_compile(self, "a", 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text where = {.text = (const uint8_t *)"a", .size_bytes = 1, .from = 2};
    (void)bk_pattern_match(&pattern, &self->room, &where, places);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(start_after_the_end, "text->from <= text->size_bytes");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_pattern_of_monaco_answers_as_in_v8),
        TEST_CASE(hostile_patterns_end),
        TEST_CASE(marks_for_a_part_of_a_text),
        TEST_CASE(a_later_start_may_have_another_answer),
        TEST_CASE(what_is_remembered_changes_no_answer),
        TEST_CASE(what_failed_is_not_done_again),
        TEST_CASE(every_letter_that_is_looked_at_is_a_step),
        TEST_CASE(a_group_again_is_what_was_the_same),
        TEST_CASE(a_set_of_only_ascii),
        TEST_CASE(it_starts_where_it_is_told),
        TEST_CASE(as_in_javascript),
        TEST_CASE(it_says_how_far_it_looked),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
