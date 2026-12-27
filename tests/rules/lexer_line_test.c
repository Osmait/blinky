#include "rules/lexer_line.h"

#include "blinky.h"

#include "base/utf8.h"
#include "json.h"
#include "rules/colours.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 20U)
#define NODES_MAX (1U << 17U)
#define TOKENS_MAX 4096U

static app_memory memory;
static bk_languages *languages;
static bk_lexer lexer;
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static blk_token tokens[TOKENS_MAX];

static void lexer_open(const bk_lexer_limits *limits) {
    if (languages == NULL) languages = colours_languages(&memory);
    colours_lexer(languages, limits, 0, &lexer);
}

static bool text_is(const json *record, uint32_t list, uint32_t index, bk_name name) {
    char text[256];
    const uint32_t size = json_text(record, json_item(record, list, index), text, sizeof(text));
    return size == name.size && memcmp(text, name.text, size) == 0;
}

static bk_name language_name(uint32_t language) {
    if ((language & BK_LANGUAGE_UNKNOWN) != 0) {
        return bk_lexer_name(&lexer, language & ~BK_LANGUAGE_UNKNOWN);
    }
    return bk_names_at(&languages->names, languages->languages[language].name);
}

static void line_check(const json *record, uint32_t expected, const bk_line_colours *colours) {
    const uint32_t types = json_member(record, 0, "types");
    const uint32_t names = json_member(record, 0, "languages");
    TEST_CHECK(record->nodes[expected].count == 3U * colours->tokens_count);
    for (uint32_t index = 0; index < colours->tokens_count; index += 1) {
        int64_t numbers[3] = {0};
        for (uint32_t each = 0; each < 3; each += 1) {
            const uint32_t node = json_item(record, expected, (3U * index) + each);
            TEST_CHECK(json_integer(record, node, &numbers[each]));
        }
        const blk_token *token = &colours->tokens[index];
        TEST_CHECK(token->start == numbers[0]);
        TEST_CHECK(
            text_is(record, types, (uint32_t)numbers[1], bk_lexer_name(&lexer, token->type)));
        TEST_CHECK(text_is(record, names, (uint32_t)numbers[2], language_name(token->language)));
    }
}

// With `is_forgetful`, after each line everything but its state is forgotten.
static void record_check(const json *record, bool is_forgetful) {
    char name[64] = "";
    (void)json_text(record, json_member(record, 0, "language"), name, sizeof(name) - 1U);
    const uint32_t language = colours_language(languages, name);
    uint32_t state = bk_lexer_start(&lexer, language);
    const uint32_t lines = json_member(record, 0, "lines");
    const uint32_t expected = json_member(record, 0, "tokens");
    uint32_t line = lines + 1U;
    uint32_t answer = expected + 1U;
    for (uint32_t index = 0; index < record->nodes[lines].count; index += 1) {
        static char text[4096];
        const uint32_t size = json_text(record, line, text, sizeof(text));
        TEST_CHECK(size <= sizeof(text));
        bk_line_colours colours = {.tokens = tokens, .tokens_max = TOKENS_MAX};
        const bk_line_text where = {
            .text = (const uint8_t *)text, .size_bytes = size, .has_newline = true};
        bk_lexer_colour(&lexer, language, state, &where, &colours);
        if (colours.outcome == BK_LINE_FULL) {
            bk_lexer_keep_open(&lexer);
            bk_lexer_keep_state(&lexer, state);
            bk_lexer_keep_close(&lexer);
            bk_lexer_colour(&lexer, language, state, &where, &colours);
        }
        TEST_CHECK(colours.outcome == BK_LINE_GOOD || colours.outcome == BK_LINE_WRONG);
        line_check(record, answer, &colours);
        if (!is_forgetful) colours_columns_check(&lexer, state, &where, &colours);
        state = colours.state;
        line = record->nodes[line].next;
        answer = record->nodes[answer].next;
        if (!is_forgetful) continue;
        bk_lexer_keep_open(&lexer);
        bk_lexer_keep_state(&lexer, state);
        bk_lexer_keep_close(&lexer);
    }
}

static void file_check(const char *path, bool is_forgetful) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        record_check(&record, is_forgetful);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == languages->count);
}

static void every_colour_is_the_one_of_monaco(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    file_check(TEST_PARITY_FOLDER "/recorded/tokens.jsonl", false);
}

static void forgetting_changes_no_colour(void) {
    bk_lexer_limits limits = bk_lexer_limits_usual();
    limits.stacks_max = 64;
    limits.lines_max = 16;
    limits.names_max = 64;
    limits.names_bytes_max = 2048;
    lexer_open(&limits);
    file_check(TEST_PARITY_FOLDER "/recorded/tokens.jsonl", true);
}

static bk_line_colours colour(const char *language, const char *text, uint32_t size) {
    const uint32_t index = colours_language(languages, language);
    bk_line_colours colours = {.tokens = tokens, .tokens_max = TOKENS_MAX};
    const bk_line_text where = {.text = (const uint8_t *)text, .size_bytes = size};
    bk_lexer_colour(&lexer, index, bk_lexer_start(&lexer, index), &where, &colours);
    return colours;
}

static void what_is_too_much_has_no_colours(void) {
    bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    static char text[BK_LINE_BYTES_MAX + 8U];
    (void)memset(text, 'a', sizeof(text));
    TEST_CHECK(colour("cpp", text, BK_LINE_UNITS_MAX - 1U).outcome == BK_LINE_GOOD);
    bk_line_colours colours = colour("cpp", text, BK_LINE_UNITS_MAX);
    TEST_CHECK(colours.outcome == BK_LINE_TOO_LONG);
    TEST_CHECK(colours.tokens_count == 1);
    TEST_CHECK(bk_lexer_name(&lexer, colours.tokens[0].type).size == 0);
    TEST_CHECK(colour("cpp", text, sizeof(text)).outcome == BK_LINE_TOO_LONG);

    limits.steps_per_line = 5;
    lexer_open(&limits);
    colours = colour("cpp", "int a = 1;", 10);
    TEST_CHECK(colours.outcome == BK_LINE_SLOW);
    TEST_CHECK(colours.tokens_count == 1);

    limits = bk_lexer_limits_usual();
    limits.lines_max = 1;
    lexer_open(&limits);
    TEST_CHECK(colour("cpp", "/* a", 4).outcome == BK_LINE_FULL);
}

#define LONG_UNITS 19000U

// `before`, so many letters, and `after`.
static bk_line_colours colour_long(
    const char *language, const char *before, uint32_t letters, const char *after) {
    static char text[LONG_UNITS + 64U];
    const int written = snprintf(text, sizeof(text), "%s%*s%s", before, (int)letters, "", after);
    TEST_CHECK(written > 0 && (uint32_t)written < sizeof(text));
    (void)memset(&text[strlen(before)], 'a', letters);
    return colour(language, text, (uint32_t)written);
}

// As an image in base64.
static void a_long_string_has_its_colours(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    for (uint32_t language = 0; language < languages->count; language += 1) {
        char name[64] = "";
        const bk_name of = bk_names_at(&languages->names, languages->languages[language].name);
        TEST_CHECK(of.size < sizeof(name));
        for (uint32_t at = 0; at < of.size; at += 1) name[at] = (char)of.text[at];
        TEST_CHECK(colour_long(name, "x = \"", LONG_UNITS, "\";").outcome == BK_LINE_GOOD);
        TEST_CHECK(colour_long(name, "x = '", LONG_UNITS, "';").outcome == BK_LINE_GOOD);
    }
}

// The rule of a key fails at each letter of the value.
static void a_long_value_has_its_colours(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    const bk_line_colours good = colour_long("ini", "key=", LONG_UNITS, "");
    TEST_CHECK(good.outcome == BK_LINE_GOOD);
    TEST_CHECK(good.tokens_count == 3);
    TEST_CHECK(good.tokens[1].start == 3);
    TEST_CHECK(good.tokens[2].start == 4);
}

// Rules that go over the rest of a word or of the line at each letter, and that do not start with
// one repetition: an address, a number, a text without line breaks.
static void a_long_line_has_its_colours(void) {
    static const char *const lines[][4] = {
        {"restructuredtext", "See https://example.com/login?token=", "aGVsbG8gd29ybGQ", "."},
        {"verilog", "assign a = ", "1234567890", ";"}, {"cpp", "x = ", "1234567890", ";"},
        {"go", "x = ", "1234567890", ""}, {"lua", "x = ", "1234567890", ""},
        {"mdx", "Some ", "text with [link](a) and ", "."},
        {"less", "", ".btn-a:hover{color:red;margin:0 auto}", ""}};
    static char text[LONG_UNITS];
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    for (uint32_t index = 0; index < sizeof(lines) / sizeof(lines[0]); index += 1) {
        const char *const *line = lines[index];
        const uint32_t before = (uint32_t)strlen(line[1]);
        const uint32_t piece = (uint32_t)strlen(line[2]);
        const uint32_t after = (uint32_t)strlen(line[3]);
        for (uint32_t at = 0; at < sizeof(text); at += 1) {
            text[at] = at < before ? line[1][at] : line[2][(at - before) % piece];
        }
        memcpy(&text[sizeof(text) - after], line[3], after);
        const bk_line_colours good = colour(line[0], text, sizeof(text));
        TEST_CHECK(good.outcome == BK_LINE_GOOD);
        // Far from the limit too.
        TEST_CHECK(lexer.room.steps_left > limits.steps_per_line / 2U);
    }
}

// An empty line may come without a text.
// A line with long repetitions of something, and a letter that is typed at any column of it. What
// the other columns leave changes no answer, and the answer is the one of the whole line.
static void what_other_columns_leave_changes_no_type(void) {
    static const char *const pieces[] = {
        " ", "a", "7", "\t", "=", "\"", "/", "é", "* ", "(", "'", " a", "\\", "#"};
    static const char typed[] = "\"'(x /`";
    static bk_lexer_places left;
    static bk_lexer_places none;
    static uint8_t line[1200];
    static uint8_t changed[sizeof(line) + 1U];
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    test_random random = {.state = 540};
    for (uint32_t round = 0; round < 4U * languages->count; round += 1) {
        const uint32_t language = round % languages->count;
        uint32_t size = 0;
        for (uint32_t run = 0; run < 3U; run += 1) {
            const char *piece = pieces[test_random_next(&random) % 14U];
            const uint32_t bytes = (uint32_t)strlen(piece);
            const uint32_t times = 1U + (test_random_next(&random) % (run == 1U ? 390U : 90U));
            for (uint32_t at = 0; at < times; at += 1) {
                for (uint32_t byte = 0; byte < bytes; byte += 1)
                    line[size + byte] = (uint8_t)piece[byte];
                size += bytes;
            }
        }
        const uint32_t state = bk_lexer_start(&lexer, language);
        bk_lexer_places_open(&left, size);
        for (uint32_t step = 0; step < 40U; step += 1) {
            uint32_t column = round % 2U == 0 ? step * size / 40U
                                              : test_random_next(&random) % size;
            while (bk_utf8_is_tail(line[column])) column -= 1U;
            (void)memcpy(changed, line, column);
            changed[column] = (uint8_t)typed[test_random_next(&random) % (sizeof(typed) - 1U)];
            (void)memcpy(&changed[column + 1U], &line[column], size - column);
            const bk_line_text text = {
                .text = changed, .size_bytes = size + 1U, .has_newline = true};
            uint32_t types[2] = {0, 0};
            const bk_line_outcome outcome = bk_lexer_type_at(
                &lexer, state, &text, column, &left, &types[0]);
            bk_lexer_places_open(&none, size);
            TEST_CHECK(bk_lexer_type_at(&lexer, state, &text, column, &none, &types[1]) == outcome);
            TEST_CHECK(types[0] == types[1]);
            bk_line_colours whole = {.tokens = tokens, .tokens_max = TOKENS_MAX};
            bk_lexer_colour(&lexer, language, state, &text, &whole);
            if (whole.outcome != BK_LINE_GOOD) continue;
            TEST_CHECK(outcome == BK_LINE_GOOD);
            uint32_t token = 0;
            while (token + 1U < whole.tokens_count && tokens[token + 1U].start <= column)
                token += 1;
            TEST_CHECK(types[0] == tokens[token].type);
        }
        bk_lexer_clear(&lexer);
    }
}

static void a_line_without_a_text(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    static const char *const names[] = {"typescript", "python", "markdown", "html"};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        const bk_line_colours without = colour(names[index], NULL, 0);
        const uint32_t state = without.state;
        TEST_CHECK(without.outcome == BK_LINE_GOOD);
        TEST_CHECK(colour(names[index], "", 0).state == state);
    }
}

// The rule that failed in a long repetition is tried again after it.
static void a_rule_that_failed_comes_back_after_the_repetition(void) {
    static const char after[] = " b = 1 \"c\" d = e";
    static blk_token kept[32];
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    for (uint32_t language = 0; language < languages->count; language += 1) {
        char name[64] = "";
        const bk_name of = bk_names_at(&languages->names, languages->languages[language].name);
        TEST_CHECK(of.size < sizeof(name));
        for (uint32_t at = 0; at < of.size; at += 1) name[at] = (char)of.text[at];
        // One is remembered, and the other one takes too few steps for that.
        const bk_line_colours few = colour_long(name, "= ", 7, after);
        TEST_CHECK(few.tokens_count <= sizeof(kept) / sizeof(kept[0]));
        for (uint32_t at = 0; at < few.tokens_count; at += 1) kept[at] = few.tokens[at];
        const bk_line_colours many = colour_long(name, "= ", 107, after);
        TEST_CHECK(many.outcome == few.outcome);
        TEST_CHECK(many.tokens_count == few.tokens_count);
        for (uint32_t at = 0; at < few.tokens_count; at += 1) {
            const uint32_t moved = kept[at].start < 9 ? 0 : 100;
            TEST_CHECK(many.tokens[at].start == kept[at].start + moved);
            TEST_CHECK(many.tokens[at].type == kept[at].type);
        }
    }
}

// So the limit of steps is near the time that a line takes.
static void a_long_repetition_counts_what_it_costs(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    TEST_CHECK(colour_long("python", "#", LONG_UNITS, "").outcome == BK_LINE_GOOD);
    TEST_CHECK(limits.steps_per_line - lexer.room.steps_left >= LONG_UNITS / 2U);
}

// How many steps a line takes that has the same piece many times.
static uint64_t steps_of(const char *language, const char *piece, uint32_t size) {
    static char text[BK_LINE_BYTES_MAX];
    const uint32_t bytes = (uint32_t)strlen(piece);
    TEST_CHECK(size <= sizeof(text));
    for (uint32_t at = 0; at < size; at += 1) {
        text[at] = piece[at % bytes];
    }
    const bk_line_colours colours = colour(language, text, size - (size % bytes));
    TEST_CHECK(colours.outcome == BK_LINE_GOOD);
    return lexer.limits.steps_per_line - lexer.room.steps_left;
}

// Entering a language thousands of times does not look for its end up to the end of the line each
// time.
static void many_languages_in_a_line_cost_what_they_are(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    static const char *const pieces[] = {"<script></script>", "<style></style>",
        "<script>a</script>", "<script>var a = 1;</script>"};
    for (uint32_t index = 0; index < sizeof(pieces) / sizeof(pieces[0]); index += 1) {
        const uint64_t half = steps_of("razor", pieces[index], 9900);
        const uint64_t whole = steps_of("razor", pieces[index], 19800);
        TEST_CHECK(whole <= (2U * half) + (half / 10U));
    }
}

// More than anybody writes. The state of a line has a limit.
static void what_is_too_deep_has_no_colours(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    static char text[2500];
    (void)memset(text, '[', sizeof(text));
    const bk_line_colours good = colour("json", text, 1900);
    TEST_CHECK(good.outcome == BK_LINE_GOOD);
    const bk_line_colours deep = colour("json", text, sizeof(text));
    TEST_CHECK(deep.outcome == BK_LINE_WRONG);
    TEST_CHECK(deep.state == bk_lexer_start(&lexer, colours_language(languages, "json")));
}

static void tokens_that_do_not_fit_are_said(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    const uint32_t language = colours_language(languages, "cpp");
    const uint32_t state = bk_lexer_start(&lexer, language);
    bk_line_colours colours = {.tokens = tokens, .tokens_max = 2};
    const bk_line_text where = {.text = (const uint8_t *)"a = 1; /*", .size_bytes = 9};
    bk_lexer_colour(&lexer, language, state, &where, &colours);
    TEST_CHECK(colours.is_cut);
    TEST_CHECK(colours.tokens_count == 2);
    TEST_CHECK(colours.outcome == BK_LINE_GOOD);
    TEST_CHECK(colours.state != state);
}

static void colour_from_a_state_that_is_not_there(void) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    lexer_open(&limits);
    bk_line_colours colours = {.tokens = tokens, .tokens_max = 1};
    bk_lexer_colour(&lexer, 0, 5, &(bk_line_text){.text = NULL}, &colours);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(colour_from_a_state_that_is_not_there, "lines_table.count_top");
}

// With files, only those. There can be many more lines than the ones that are in the repository.
int main(int argc, char **argv) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    for (int32_t index = 1; index < argc; index += 1) {
        lexer_open(&limits);
        file_check(argv[index], false);
    }
    if (argc > 1) return EXIT_SUCCESS;
    static const test_case cases[] = {
        TEST_CASE(every_colour_is_the_one_of_monaco),
        TEST_CASE(forgetting_changes_no_colour),
        TEST_CASE(what_is_too_much_has_no_colours),
        TEST_CASE(a_long_value_has_its_colours),
        TEST_CASE(a_long_string_has_its_colours),
        TEST_CASE(a_long_line_has_its_colours),
        TEST_CASE(what_other_columns_leave_changes_no_type),
        TEST_CASE(a_line_without_a_text),
        TEST_CASE(a_rule_that_failed_comes_back_after_the_repetition),
        TEST_CASE(a_long_repetition_counts_what_it_costs),
        TEST_CASE(many_languages_in_a_line_cost_what_they_are),
        TEST_CASE(what_is_too_deep_has_no_colours),
        TEST_CASE(tokens_that_do_not_fit_are_said),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
