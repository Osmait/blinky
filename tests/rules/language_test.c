#include "rules/language.h"

#include "blinky.h"

#include "base/result.h"
#include "json.h"
#include "parity/grammar_record.h"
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

#define RECORD_BYTES_MAX (1U << 22U)
#define NODES_MAX (1U << 18U)
#define TEXT_BYTES_MAX 16384U

static app_memory memory;
static const bk_languages *languages;
static bk_lexer lexer;
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

static void languages_open(void) {
    if (languages == NULL) languages = colours_languages(&memory);
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    colours_lexer(languages, &limits, 0, &lexer);
}

// Text number `index` of a list. There are four places for them, so that some can be together.
static bk_name text_at(const json *record, uint32_t list, uint32_t index, uint32_t place) {
    static char texts[4][TEXT_BYTES_MAX];
    const uint32_t size = json_text(
        record, json_item(record, list, index), texts[place], TEXT_BYTES_MAX);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    return (bk_name){.text = (const uint8_t *)texts[place], .size = size};
}

static int64_t number_at(const json *record, uint32_t list, uint32_t index) {
    int64_t number = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, index), &number));
    return number;
}

static bool name_is(uint32_t id, bk_name text) {
    const bk_name name = bk_names_at(&languages->names, id);
    return name.size == text.size && memcmp(name.text, text.text, text.size) == 0;
}

static void words_check(const json *record, const bk_language *language) {
    const uint32_t list = json_member(record, 0, "words");
    uint32_t each = list + 1U;
    for (uint32_t left = record->nodes[list].count; left > 0; left -= 1) {
        const bk_name line = text_at(record, each, 0, 0);
        const int64_t start = number_at(record, each, 2);
        bk_word word = {.start = 0};
        const bool has_word = bk_language_word(
            language, &lexer.room, line, (uint32_t)number_at(record, each, 1), &word);
        TEST_CHECK(has_word == (start >= 0));
        if (has_word) {
            TEST_CHECK(word.start == start);
            TEST_CHECK(word.end == number_at(record, each, 3));
        }
        each = record->nodes[each].next;
    }
}

static void indents_check(const json *record, const bk_language *language) {
    const uint32_t list = json_member(record, 0, "indents");
    uint32_t each = list + 1U;
    for (uint32_t left = record->nodes[list].count; left > 0; left -= 1) {
        const bk_name line = text_at(record, each, 0, 0);
        TEST_CHECK(bk_language_indent(language, &lexer.room, line) == number_at(record, each, 1));
        each = record->nodes[each].next;
    }
}

static void enters_check(const json *record, uint32_t language) {
    const uint32_t list = json_member(record, 0, "enters");
    uint32_t each = list + 1U;
    for (uint32_t left = record->nodes[list].count; left > 0; left -= 1) {
        const bk_enter_text text = {.previous = text_at(record, each, 0, 0),
            .before = text_at(record, each, 1, 1),
            .after = text_at(record, each, 2, 2)};
        const int64_t level = number_at(record, each, 3);
        const int64_t action = number_at(record, each, 4);
        bk_enter enter;
        const bool has_enter = bk_language_enter(
            languages, language, &lexer.room, &text, (bk_indent_level)level, &enter);
        TEST_CHECK(has_enter == (action >= 0));
        if (has_enter) {
            TEST_CHECK(enter.action == (bk_indent_action)action);
            TEST_CHECK(name_is(enter.append, text_at(record, each, 5, 3)));
            TEST_CHECK(enter.remove == number_at(record, each, 6));
        }
        each = record->nodes[each].next;
    }
}

static void pairs_check(
    const json *record, const bk_language *language, const char *member, bk_pair_kind kind) {
    const uint32_t list = json_member(record, 0, member);
    uint32_t count = 0;
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != kind) continue;
        const uint32_t each = json_item(record, list, count);
        TEST_CHECK(name_is(pair->open, text_at(record, each, 0, 0)));
        TEST_CHECK(name_is(pair->close, text_at(record, each, 1, 1)));
        if (kind == BK_PAIR_CLOSING) TEST_CHECK(pair->not_in == number_at(record, each, 2));
        count += 1;
    }
    TEST_CHECK(count == record->nodes[list].count);
}

static void files_check(const json *record, uint32_t list) {
    uint32_t each = list + 1U;
    for (uint32_t left = record->nodes[list].count; left > 0; left -= 1) {
        const bk_name path = text_at(record, each, 0, 0);
        const bk_name line = text_at(record, each, 1, 1);
        const uint32_t found = bk_languages_of_file(languages, &lexer.room, path, line);
        const uint32_t expected = json_item(record, each, 2);
        if (record->nodes[expected].kind == JSON_NULL) {
            TEST_CHECK(found == BK_INDEX_NONE);
        } else {
            TEST_CHECK(found != BK_INDEX_NONE);
            TEST_CHECK(name_is(languages->languages[found].name, text_at(record, each, 2, 2)));
        }
        each = record->nodes[each].next;
    }
}

static void language_check(const json *record, uint32_t index) {
    const bk_language *language = &languages->languages[index];
    const uint32_t comments = json_member(record, 0, "comments");
    TEST_CHECK(name_is(language->own.comment, text_at(record, comments, 0, 0)));
    TEST_CHECK(name_is(language->own.comment_open, text_at(record, comments, 1, 0)));
    TEST_CHECK(name_is(language->own.comment_close, text_at(record, comments, 2, 0)));
    pairs_check(record, language, "closing", BK_PAIR_CLOSING);
    pairs_check(record, language, "surrounding", BK_PAIR_SURROUNDING);
    words_check(record, language);
    indents_check(record, language);
    enters_check(record, index);
}

static void file_check(const char *path) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        const uint32_t files = json_member(&record, 0, "files");
        if (files == JSON_NONE) {
            char name[64] = "";
            (void)json_text(&record, json_member(&record, 0, "language"), name, sizeof(name) - 1U);
            language_check(&record, colours_language(languages, name));
        } else {
            files_check(&record, files);
        }
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == languages->count + 1U);
}

static void every_answer_is_the_one_of_monaco(void) {
    languages_open();
    file_check(TEST_PARITY_FOLDER "/recorded/rules.jsonl");
}

// Each test of VS Code has a small language of its own.
static void enter_and_pairs_as_in_the_tests_of_vscode(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/supports.jsonl", "r");
    TEST_CHECK(file != NULL);
    languages_open();
    const bk_languages *all = languages;
    const blk_allocator allocator = app_allocator(&memory);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        blk_grammar grammar;
        grammar_record_read(&record, json_member(&record, 0, "grammar"), 0, &grammar);
        const blk_grammar *pointer = &grammar;
        bk_languages *one = NULL;
        TEST_CHECK(bk_languages_create(&allocator, &pointer, 1, &one) == BK_OK);
        languages = one;
        language_check(&record, 0);
        bk_languages_destroy(one);
        count += 1;
    }
    languages = all;
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 17);
}

static void colours_say_what_they_are_for(void) {
    static const struct {
        const char *type;
        bk_code_kind kind;
    } known[] = {{"", BK_CODE_PLAIN}, {"comment.doc.cpp", BK_CODE_COMMENT},
        {"string", BK_CODE_STRING}, {"variable.string-x", BK_CODE_STRING},
        {"strings.js", BK_CODE_PLAIN}, {"string_a", BK_CODE_PLAIN}, {"regexp.js", BK_CODE_REGEX},
        {"a.regex.comment", BK_CODE_REGEX}, {"keyword.comments", BK_CODE_PLAIN}};
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        const char *type = known[index].type;
        const bk_name name = {.text = (const uint8_t *)type, .size = (uint32_t)strlen(type)};
        TEST_CHECK(bk_code_kind_of(name) == known[index].kind);
    }
}

static void the_words_of_a_line_one_by_one(void) {
    languages_open();
    const char *text = "a-b \u00E9  1.5x";
    const bk_name line = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    static const bk_word expected[] = {{0, 1}, {2, 3}, {4, 6}, {8, 12}};
    bk_word word = {.end = 0};
    for (uint32_t at = 0; at < sizeof(expected) / sizeof(expected[0]); at += 1) {
        TEST_CHECK(bk_language_word_next(NULL, &lexer.room, line, word.end, &word));
        TEST_CHECK(word.start == expected[at].start);
        TEST_CHECK(word.end == expected[at].end);
    }
    TEST_CHECK(!bk_language_word_next(NULL, &lexer.room, line, word.end, &word));
    // In CSS a word may have a `-`.
    const uint32_t css = bk_languages_find(
        languages, (bk_name){.text = (const uint8_t *)"css", .size = 3});
    TEST_CHECK(bk_language_word_next(&languages->languages[css], &lexer.room, line, 0, &word));
    TEST_CHECK(word.end == 3);
}

static void look_for_a_word_outside_of_the_line(void) {
    languages_open();
    bk_word word;
    const bk_name line = {.text = (const uint8_t *)"ab", .size = 2};
    (void)bk_language_word(&languages->languages[0], &lexer.room, line, 3, &word);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(look_for_a_word_outside_of_the_line, "at <= line.size");
}

// With files, only those. There can be many more than the one of the repository.
int main(int argc, char **argv) {
    languages_open();
    for (int32_t index = 1; index < argc; index += 1) file_check(argv[index]);
    if (argc > 1) return EXIT_SUCCESS;
    static const test_case cases[] = {
        TEST_CASE(every_answer_is_the_one_of_monaco),
        TEST_CASE(enter_and_pairs_as_in_the_tests_of_vscode),
        TEST_CASE(colours_say_what_they_are_for),
        TEST_CASE(the_words_of_a_line_one_by_one),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
