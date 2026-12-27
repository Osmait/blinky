#include "edit/snippet_variables.h"

#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "edit/snippet_world.h"
#include "edit/tokens.h"
#include "edit/word_at.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ROOM_USUAL ((bk_snippet_limits){512, 1U << 14U})

static bk_languages *languages_of_tests(void) {
    static app_memory memory;
    static bk_languages *languages;
    if (languages != NULL) return languages;
    const blk_grammar *grammars[] = {blk_grammar_c(), blk_grammar_html()};
    const blk_allocator allocator = app_allocator(&memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 2, &languages) == BK_OK);
    return languages;
}

static bk_selection between(uint32_t anchor_line, uint32_t anchor, uint32_t line, uint32_t place) {
    return (bk_selection){.anchor = {.line = {anchor_line}, .column = anchor},
        .place = {.line = {line}, .column = place}};
}

// The tree of a template with its variables resolved at a place, which may have nothing of the app.
static uint32_t resolve(bk_snippet_room *room, const bk_snippet_place *place, const char *source) {
    static bk_snippet_values nothing;
    bk_snippet_place mine = *place;
    if (mine.values == NULL) mine.values = &nothing;
    const uint32_t root = bk_snippet_parse(room, snippet_name(source), (bk_snippet_final){0});
    const bk_snippet_front front = bk_snippet_front_open();
    bk_snippet_variables(room, &mine, root, 0, &front);
    return root;
}

// What the app does not say is worth what the snippet has inside.
static void nothing_of_the_app(void) {
    static const char *const names[] = {"TM_FILENAME", "TM_FILENAME_BASE", "TM_DIRECTORY",
        "TM_DIRECTORY_BASE", "TM_FILEPATH", "RELATIVE_FILEPATH", "CLIPBOARD", "CURRENT_YEAR",
        "CURRENT_DAY_NAME", "CURRENT_TIMEZONE_OFFSET", "CURRENT_TIMEZONE_NAME", "WORKSPACE_NAME",
        "WORKSPACE_FOLDER", "RANDOM", "RANDOM_HEX", "UUID", "something", "TM_FILENAME_",
        "LINE_COMMENT", "BLOCK_COMMENT_START", "BLOCK_COMMENT_END", "tm_filename"};
    snippet_world world;
    snippet_world_open(&world, "one");
    const bk_snippet_place place = {.editor = &world.editor, .count = 1};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        char source[64] = {0};
        (void)snprintf(source, sizeof(source), "${%s:none}", names[index]);
        bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
        TEST_CHECK(snippet_is(room, resolve(room, &place, source), "none"));
    }
    snippet_world_close(&world);
}

// `More useful environment variables for snippets` and the tests of the workspace.
static void files_and_workspaces(void) {
    static const struct {
        const char *path;
        bool is_windows;
        const char *text;
    } known[] = {
        {"/foo/files/text.txt", false, "text.txt|text|/foo/files|files|/foo/files/text.txt"},
        {"/abc/def/ghi", false, "ghi|ghi|/abc/def|def|/abc/def/ghi"},
        {"fff.ts", false, "fff.ts|fff|||fff.ts"},
        {".git", false, ".git|.git|||.git"},
        {"foo.", false, "foo.|foo|||foo."},
        {"C:\\a\\b.c.d", true, "b.c.d|b.c|C:\\a|a|C:\\a\\b.c.d"},
        {"", false, "||||"},
    };
    snippet_world world;
    snippet_world_open(&world, "one");
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
        bk_snippet_values values = {.path = snippet_name(known[index].path),
            .is_windows = known[index].is_windows,
            .workspace_name = snippet_name("work"),
            .workspace_folder = snippet_name("/")};
        const bk_snippet_place place = {.editor = &world.editor, .values = &values, .count = 1};
        const uint32_t root = resolve(room, &place,
            "$TM_FILENAME|$TM_FILENAME_BASE|$TM_DIRECTORY|$TM_DIRECTORY_BASE|$TM_FILEPATH");
        TEST_CHECK(snippet_is(room, root, known[index].text));
        const uint32_t other = resolve(room, &place, "$WORKSPACE_NAME $WORKSPACE_FOLDER");
        TEST_CHECK(snippet_is(room, other, "work /"));
    }
    snippet_world_close(&world);
}

// `TM_SELECTED_TEXT` of what the user typed over, that each cursor has its own.
static void what_was_typed_over(void) {
    const bk_name typed[] = {snippet_name("one\n  two"), snippet_name(""), snippet_name("three")};
    static const char *const wanted[] = {"<one\n  two>", "<>", "<three>", "<none>"};
    snippet_world world;
    snippet_world_open(&world, "  ab");
    bk_snippet_values values = {.typed = typed, .typed_count = 3};
    for (uint32_t index = 0; index < 4; index += 1) {
        const bk_snippet_place place = {.editor = &world.editor,
            .values = &values,
            .selection = between(0, 2, 0, 2),
            .index = index,
            .count = 4};
        bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
        const uint32_t root = resolve(room, &place, "<${TM_SELECTED_TEXT:none}>");
        TEST_CHECK(snippet_is(room, root, wanted[index]));
    }
    // Many lines take the indentation of the variable that the line does not have.
    bk_snippet_place place = {
        .editor = &world.editor, .values = &values, .selection = between(0, 2, 0, 2), .count = 1};
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    TEST_CHECK(
        snippet_is(room, resolve(room, &place, "    $TM_SELECTED_TEXT"), "    one\n    two"));
    // What is selected goes first.
    place.selection = between(0, 2, 0, 4);
    room = snippet_room_open(ROOM_USUAL);
    TEST_CHECK(snippet_is(room, resolve(room, &place, "$TM_SELECTED_TEXT"), "ab"));
    snippet_world_close(&world);
}

static bool is_hex(uint8_t letter) {
    return (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f');
}

// Each one is another, and each one has its shape.
static void random_ones_have_their_shape(void) {
    snippet_world world;
    snippet_world_open(&world, "one");
    bk_snippet_values values = {.has_random = true, .random = {1, 2}};
    const bk_snippet_place place = {.editor = &world.editor, .values = &values, .count = 1};
    char before[64] = {0};
    for (uint32_t round = 0; round < 500; round += 1) {
        uint8_t made[64] = {0};
        bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
        const uint32_t root = resolve(room, &place, "$RANDOM $RANDOM_HEX $UUID");
        TEST_CHECK(bk_snippet_write(room, root, NULL) == 6 + 1 + 6 + 1 + 36);
        (void)bk_snippet_write(room, root, made);
        for (uint32_t at = 0; at < 6; at += 1) {
            TEST_CHECK(made[at] >= '0' && made[at] <= '9');
            TEST_CHECK(is_hex(made[7 + at]));
        }
        const uint8_t *uuid = &made[14];
        for (uint32_t at = 0; at < 36; at += 1) {
            const bool is_dash = at == 8 || at == 13 || at == 18 || at == 23;
            TEST_CHECK(is_dash ? uuid[at] == '-' : is_hex(uuid[at]));
        }
        TEST_CHECK(uuid[14] == '4');
        TEST_CHECK(strchr("89ab", uuid[19]) != NULL);
        TEST_CHECK(memcmp(made, before, 6) != 0);
        TEST_CHECK(memcmp(uuid, &before[14], 36) != 0);
        (void)memcpy(before, made, sizeof(before));
    }
    snippet_world_close(&world);
}

// The marks are the ones of the language of the text, and a language may have none of a kind.
static void comments_of_a_language(void) {
    const char *source = "${LINE_COMMENT:no} ${BLOCK_COMMENT_START:no} ${BLOCK_COMMENT_END:no}";
    bk_languages *languages = languages_of_tests();
    snippet_world world;
    snippet_world_open(&world, "one");
    const bk_snippet_place place = {.editor = &world.editor, .count = 1};
    bk_editor_language(&world.editor, languages, bk_languages_find(languages, snippet_name("c")));
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    TEST_CHECK(snippet_is(room, resolve(room, &place, source), "// /* */"));
    bk_editor_language(
        &world.editor, languages, bk_languages_find(languages, snippet_name("html")));
    room = snippet_room_open(ROOM_USUAL);
    TEST_CHECK(snippet_is(room, resolve(room, &place, source), "no <!-- -->"));
    snippet_world_close(&world);
}

// `getWordAtPosition` looks in the part of the line that has the language of the place, and in the
// one before if the place is between both.
static void words_of_two_languages(void) {
    static const char *const words[] = {"one", "one", "one", "one", "two", "two", "two"};
    bk_languages *languages = languages_of_tests();
    snippet_world world;
    snippet_world_open(&world, "onetwo\n one");
    const uint32_t c = bk_languages_find(languages, snippet_name("c"));
    const uint32_t html = bk_languages_find(languages, snippet_name("html"));
    const bk_token tokens[] = {{.start = 0, .language = c}, {.start = 1, .language = c},
        {.start = 3, .language = html}, {.start = 0, .language = c},
        {.start = 1, .language = html}};
    const uint32_t line_first[] = {0, 3, 5};
    bk_editor_language(&world.editor, languages, c);
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = world.document->version,
        .tokens = tokens,
        .line_first = line_first,
        .lines_count = 2};
    for (uint32_t at = 0; at < 7; at += 1) {
        // Between both, the one of the right goes first.
        const char *word = at == 3 ? "two" : words[at];
        bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
        const bk_snippet_place place = {
            .editor = &world.editor, .count = 1, .selection = between(0, 0, 0, at)};
        TEST_CHECK(snippet_is(room, resolve(room, &place, "$TM_CURRENT_WORD"), word));
        // The marks are the ones at the start of the selection.
        const bk_snippet_place comment = {
            .editor = &world.editor, .count = 1, .selection = between(0, at, 0, 0)};
        const uint32_t root = resolve(room, &comment, "$BLOCK_COMMENT_START");
        TEST_CHECK(snippet_is(room, root, at < 3 ? "/*" : "<!--"));
    }
    // A blank of one language, and then the word of the other.
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    const bk_snippet_place place = {
        .editor = &world.editor, .count = 1, .selection = between(1, 0, 1, 1)};
    TEST_CHECK(snippet_is(room, resolve(room, &place, "$TM_CURRENT_WORD"), "one"));
    snippet_world_close(&world);
}

#define LONG_BYTES 20000U
#define LONG_TOKENS 400U

// A line that is longer than the room: its word is the one that the whole line says, and nothing
// else stays in the room, which is one for all the cursors (#585).
static void words_of_a_long_line(void) {
    static const char *const parts[] = {
        "one", " ", "\xC3\xA9t\xC3\xA9", "\xF0\x9F\x98\x80", "-3.5", "\xE6\xBC\xA2", "a_b", "("};
    static char line[LONG_BYTES + 4000];
    static bk_token tokens[LONG_TOKENS];
    bk_languages *languages = languages_of_tests();
    const uint32_t known[] = {bk_languages_find(languages, snippet_name("c")),
        bk_languages_find(languages, snippet_name("html"))};
    uint32_t size = 0;
    uint32_t tokens_count = 0;
    for (uint32_t step = 0; size < LONG_BYTES; step += 1) {
        const char *part = parts[(step * step + step / 7U) % 8U];
        if (step % 50U == 0 && tokens_count < LONG_TOKENS) {
            tokens[tokens_count] = (bk_token){.start = size, .language = known[tokens_count % 2U]};
            tokens_count += 1;
        }
        // One word that is longer than what is looked at.
        const bool is_long = step == 3000;
        const size_t bytes = is_long ? 3500U : strlen(part);
        if (is_long) (void)memset(&line[size], 'x', bytes);
        if (!is_long) (void)memcpy(&line[size], part, bytes);
        size += (uint32_t)bytes;
    }
    line[size] = 0;
    snippet_world world;
    snippet_world_open(&world, line);
    for (uint32_t with_tokens = 0; with_tokens < 2; with_tokens += 1) {
        const uint32_t line_first[] = {0, tokens_count};
        if (with_tokens > 0) {
            bk_editor_language(&world.editor, languages, known[0]);
            world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
                .version = world.document->version,
                .tokens = tokens,
                .line_first = line_first,
                .lines_count = 1};
        }
        uint32_t words = 0;
        for (uint32_t at = 0; at <= size; at += at % 97U == 0 ? 1U : 13U) {
            if (((uint8_t)line[at] & 0xC0U) == 0x80U) continue;
            const bk_snippet_place place = {
                .editor = &world.editor, .count = 1, .selection = between(0, at, 0, at)};
            char expected[4000] = {0};
            bk_word word = {.start = 0};
            const bk_name all = {.text = (const uint8_t *)line, .size = size};
            if (bk_word_at(&world.editor, all, 0, place.selection.place, &word)) {
                (void)memcpy(expected, &line[word.start], word.end - word.start);
                words += 1;
            }
            bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
            const size_t before = strlen("$TM_CURRENT_WORD");
            const uint32_t root = resolve(room, &place, "$TM_CURRENT_WORD");
            TEST_CHECK(room->result == BK_OK);
            TEST_CHECK(snippet_is(room, root, expected[0] == 0 ? "" : expected));
            TEST_CHECK(room->text_count <= before + before + strlen(expected));
        }
        TEST_CHECK(words > 500);
    }
    snippet_world_close(&world);
}

// Of the line where a selection starts only its whitespace is wanted, and not all that is before.
static void a_selection_far_in_its_line(void) {
    static char text[LONG_BYTES + 16];
    static char before[LONG_BYTES - 1];
    (void)memset(before, 'x', LONG_BYTES - 2);
    (void)snprintf(text, sizeof(text), "  %sab\n  cd", before);
    snippet_world world;
    snippet_world_open(&world, text);
    const bk_snippet_place place = {
        .editor = &world.editor, .count = 1, .selection = between(0, LONG_BYTES, 1, 4)};
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    TEST_CHECK(snippet_is(room, resolve(room, &place, "    $TM_SELECTED_TEXT"), "    ab\n    cd"));
    TEST_CHECK(room->result == BK_OK);
    snippet_world_close(&world);
}

// Tokens that are not ready: the ask of the editor says which line, and nothing else goes on.
static void tokens_that_are_not_ready(void) {
    bk_languages *languages = languages_of_tests();
    snippet_world world;
    snippet_world_open(&world, "one\ntwo");
    bk_editor_language(&world.editor, languages, bk_languages_find(languages, snippet_name("c")));
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN, .version = 99};
    const bk_snippet_place place = {
        .editor = &world.editor, .count = 1, .selection = between(1, 0, 1, 0)};
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    (void)resolve(room, &place, "$TM_LINE_NUMBER $LINE_COMMENT");
    TEST_CHECK(world.editor.ask.has_need);
    TEST_CHECK(world.editor.ask.need.line == 1);
    world.editor.ask = (bk_tokens_ask){
        .tokens = &world.editor.tokens, .document = world.document, .is_without_tokens = true};
    const uint32_t root = resolve(room, &place, "$LINE_COMMENT");
    TEST_CHECK(!world.editor.ask.has_need);
    TEST_CHECK(snippet_is(room, root, "//"));
    snippet_world_close(&world);
}

// What does not fit is a limit, wherever it stops.
static void rooms_that_are_too_small(void) {
    const char *source = "\t\t$TM_SELECTED_TEXT ${CLIPBOARD/(.*)/$1$1/} $TM_CURRENT_WORD $UUID";
    snippet_world world;
    snippet_world_open(&world, "one\ntwo\nthree four");
    bk_snippet_values values = {.clipboard = snippet_name("some text"), .has_random = true};
    const bk_snippet_place place = {
        .editor = &world.editor, .values = &values, .count = 1, .selection = between(0, 0, 2, 7)};
    bool is_whole = false;
    for (uint32_t bytes = 1; !is_whole; bytes += 1) {
        TEST_CHECK(bytes < 1024);
        bk_snippet_room *room = snippet_room_open((bk_snippet_limits){64, bytes});
        const uint32_t root = resolve(room, &place, source);
        is_whole = room->result == BK_OK;
        TEST_CHECK(is_whole || room->result == BK_LIMIT_REACHED);
        if (is_whole) {
            TEST_CHECK(bk_snippet_write(room, root, NULL) ==
                       2 + 3 + 3 + 3 + 3 + 7 + 1 + 18 + 1 + 4 + 1 + 36);
        }
    }
    snippet_world_close(&world);
}

static void resolve_far_away(void) {
    snippet_world world;
    snippet_world_open(&world, "one");
    bk_snippet_values values = {.has_time = true, .time_ms = BK_SNIPPET_TIME_MAX + 1};
    const bk_snippet_place place = {.editor = &world.editor, .values = &values, .count = 1};
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    (void)resolve(room, &place, "$CURRENT_YEAR");
}

// The first and the last day of `Date`.
static void the_ends_of_time(void) {
    snippet_world world;
    snippet_world_open(&world, "one");
    bk_snippet_values values = {.has_time = true, .time_ms = BK_SNIPPET_TIME_MAX};
    const bk_snippet_place place = {.editor = &world.editor, .values = &values, .count = 1};
    const char *source = "$CURRENT_YEAR-$CURRENT_MONTH-$CURRENT_DATE $CURRENT_DAY_NAME";
    bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
    TEST_CHECK(snippet_is(room, resolve(room, &place, source), "275760-09-13 Saturday"));
    values.time_ms = -BK_SNIPPET_TIME_MAX;
    TEST_CHECK(snippet_is(room, resolve(room, &place, source), "-271821-04-20 Tuesday"));
    snippet_world_close(&world);
}

static uint32_t days_of(uint32_t year, uint32_t month) {
    static const uint32_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool is_leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return days[month] + (month == 1 && is_leap ? 1U : 0U);
}

// The ends of each month from 1970 to 2470, counted day by day.
static void every_month_of_five_centuries(void) {
    snippet_world world;
    snippet_world_open(&world, "one");
    bk_snippet_values values = {.has_time = true};
    const bk_snippet_place place = {.editor = &world.editor, .values = &values, .count = 1};
    int64_t day = 0;
    for (uint32_t month = 0; month < 500U * 12U; month += 1) {
        const uint32_t year = 1970U + (month / 12U);
        const uint32_t dates[] = {1, days_of(year, month % 12U)};
        for (uint32_t end = 0; end < 2; end += 1) {
            char expected[32] = {0};
            (void)snprintf(
                expected, sizeof(expected), "%u-%02u-%02u", year, (month % 12U) + 1U, dates[end]);
            // The last millisecond of the day.
            values.time_ms = ((day + dates[end]) * 86400000) - 1;
            bk_snippet_room *room = snippet_room_open(ROOM_USUAL);
            const char *source = "$CURRENT_YEAR-$CURRENT_MONTH-$CURRENT_DATE";
            TEST_CHECK(snippet_is(room, resolve(room, &place, source), expected));
        }
        day += dates[1];
    }
    snippet_world_close(&world);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(resolve_far_away, "values->time_ms <= BK_SNIPPET_TIME_MAX");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(nothing_of_the_app),
        TEST_CASE(files_and_workspaces),
        TEST_CASE(what_was_typed_over),
        TEST_CASE(random_ones_have_their_shape),
        TEST_CASE(comments_of_a_language),
        TEST_CASE(words_of_two_languages),
        TEST_CASE(words_of_a_long_line),
        TEST_CASE(a_selection_far_in_its_line),
        TEST_CASE(tokens_that_are_not_ready),
        TEST_CASE(rooms_that_are_too_small),
        TEST_CASE(the_ends_of_time),
        TEST_CASE(every_month_of_five_centuries),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
