#include "edit/cases.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WAYS 7U
#define TEXT_MAX 256U

// What `_modifyText` of each action of Monaco writes, computed with JavaScript: upper, lower,
// title, snake, camel, pascal and kebab case.
static const struct {
    const char *text;
    const char *ways[WAYS];
} expected[] = {
    {"hello wORLD", {"HELLO WORLD", "hello world", "Hello World", "hello w_orld", "helloWORLD",
                        "HelloWorld", "hello w-orld"}},
    {"stra\xC3\x9F"
     "e",
        {"STRASSE",
            "stra\xC3\x9F"
            "e",
            "Stra\xC3\x9F"
            "e",
            "stra\xC3\x9F"
            "e",
            "stra\xC3\x9F"
            "e",
            "Stra\xC3\x9F"
            "e",
            "stra\xC3\x9F"
            "e"}},
    {"\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3 \xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3.",
        {"\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3 \xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3.",
            "\xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82 \xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82.",
            "\xCE\x9F\xCE\xB4\xCE\xBF\xCF\x82 \xCE\x9F\xCE\xB4\xCE\xBF\xCF\x82.",
            "\xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82 \xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82.",
            "\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3.",
            "\xCE\x9F\xCE\xB4\xCE\xBF\xCF\x82\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3.",
            "\xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82 \xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82."}},
    {"\xC4\xB0stanbul",
        {"\xC4\xB0STANBUL", "i\xCC\x87stanbul", "I\xCC\x87Stanbul", "i\xCC\x87stanbul",
            "i\xCC\x87stanbul", "\xC4\xB0stanbul", "i\xCC\x87stanbul"}},
    {"a_b_c d-e",
        {"A_B_C D-E", "a_b_c d-e", "A_B_C D-E", "a_b_c d-e", "aBCDE", "ABCDE", "a-b_c d-e"}},
    {"parseHTMLString",
        {"PARSEHTMLSTRING", "parsehtmlstring", "Parsehtmlstring", "parse_html_string",
            "parseHTMLString", "ParseHTMLString", "parse-html-string"}},
    {"it's o'neil ''x", {"IT'S O'NEIL ''X", "it's o'neil ''x", "It's O'neil ''X", "it's o'neil ''x",
                            "it'sO'neil''x", "It'sO'neil''x", "it's o'neil ''x"}},
    {"\xC7\x85"
     "emal",
        {"\xC7\x84"
         "EMAL",
            "\xC7\x86"
            "emal",
            "\xC7\x84"
            "emal",
            "\xC7\x86"
            "emal",
            "\xC7\x85"
            "emal",
            "\xC7\x84"
            "emal",
            "\xC7\x86"
            "emal"}},
    {"\xF0\x90\x90\xA8"
     "bc \xF0\x90\x90\x80"
     "B",
        {"\xF0\x90\x90\x80"
         "BC \xF0\x90\x90\x80"
         "B",
            "\xF0\x90\x90\xA8"
            "bc \xF0\x90\x90\xA8"
            "b",
            "\xF0\x90\x90\x80"
            "bc \xF0\x90\x90\x80"
            "b",
            "\xF0\x90\x90\xA8"
            "bc \xF0\x90\x90\xA8"
            "b",
            "\xF0\x90\x90\xA8"
            "bc\xF0\x90\x90\x80"
            "B",
            "\xF0\x90\x90\xA8"
            "bc\xF0\x90\x90\x80"
            "b",
            "\xF0\x90\x90\xA8"
            "bc \xF0\x90\x90\xA8"
            "b"}},
    {"ABC.def ghi-JKL", {"ABC.DEF GHI-JKL", "abc.def ghi-jkl", "Abc.Def Ghi-Jkl", "abc.def ghi-jkl",
                            "ABC.defGhiJKL", "ABC.DefGhiJkl", "abc.def ghi-jkl"}},
    {"\xCE\xA3",
        {"\xCE\xA3", "\xCF\x83", "\xCE\xA3", "\xCF\x83", "\xCE\xA3", "\xCE\xA3", "\xCF\x83"}},
    {"a\xCE\xA3", {"A\xCE\xA3", "a\xCF\x82", "A\xCF\x82", "a_\xCF\x83", "a\xCE\xA3", "A\xCF\x83",
                      "a-\xCF\x83"}},
    {"a\xCE\xA3"
     "b",
        {"A\xCE\xA3"
         "B",
            "a\xCF\x83"
            "b",
            "A\xCF\x83"
            "b",
            "a_\xCF\x83"
            "b",
            "a\xCE\xA3"
            "b",
            "A\xCE\xA3"
            "b",
            "a-\xCF\x83"
            "b"}},
    {"a\xCA\xB0\xCE\xA3",
        {"A\xCA\xB0\xCE\xA3", "a\xCA\xB0\xCF\x82", "A\xCA\xB0\xCF\x82", "a\xCA\xB0\xCF\x82",
            "a\xCA\xB0\xCE\xA3", "A\xCA\xB0\xCE\xA3", "a\xCA\xB0\xCF\x82"}},
};

// Each way, one step after the other, as the action takes them: counting first, then writing.
static void ways_write_what_javascript_writes(void) {
    for (size_t index = 0; index < sizeof(expected) / sizeof(expected[0]); index += 1) {
        for (uint32_t way = 0; way < WAYS; way += 1) {
            uint8_t texts[2][TEXT_MAX];
            const size_t size = strlen(expected[index].text);
            (void)memcpy(texts[0], expected[index].text, size);
            bk_name text = {.text = texts[0], .size = (uint32_t)size};
            for (uint32_t step = 0; step < bk_case_steps((bk_case_way)way); step += 1) {
                uint8_t *to = texts[(step + 1U) % 2U];
                const uint32_t bytes = bk_case_write((bk_case_way)way, step, text, NULL);
                TEST_CHECK(bytes <= TEXT_MAX);
                TEST_CHECK(bk_case_write((bk_case_way)way, step, text, to) == bytes);
                text = (bk_name){.text = to, .size = bytes};
            }
            const char *wanted = expected[index].ways[way];
            TEST_CHECK(text.size == strlen(wanted));
            TEST_CHECK(memcmp(text.text, wanted, text.size) == 0);
        }
    }
}

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(world *self, const char *text, uint32_t text_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 4096);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 32,
        .text_bytes_max = text_bytes_max,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 128,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_selection on(uint32_t line, uint32_t anchor, uint32_t place) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = anchor}, .place = {.line = {line}, .column = place}};
}

static bk_result world_case(
    world *self, const bk_selection *selections, uint32_t count, bk_case_way way) {
    (void)bk_editor_select(&self->editor, selections, count);
    const bk_do command = {.kind = BK_DO_CASE, .case_way = way};
    return bk_editor_do(&self->editor, &command).result;
}

// A selection takes its text, an empty one the word around it, and one between blanks nothing.
// The selections stay around what changed.
static void the_action_takes_selections_and_words(void) {
    world wide;
    world_open(&wide, "one two  three", 512);
    const bk_selection selections[] = {on(0, 0, 3), on(0, 5, 5), on(0, 8, 8)};
    TEST_CHECK(world_case(&wide, selections, 3, BK_CASE_UPPER) == BK_OK);
    const bk_reader reader = bk_document_reader(wide.document);
    app_text_check(&reader, "ONE TWO  three");
    const bk_selection first = bk_cursor_selection(&wide.editor.cursors.cursors[0]);
    TEST_CHECK(bk_spot_is_same(first.anchor, (bk_spot){{0}, 0}));
    TEST_CHECK(bk_spot_is_same(first.place, (bk_spot){{0}, 3}));
    const bk_do undo = {.kind = BK_DO_UNDO};
    (void)bk_editor_do(&wide.editor, &undo);
    app_text_check(&reader, "one two  three");
    world_close(&wide);
}

// The room of the longest two texts in a row, and `after` is the last one.
static uint32_t two_texts(const char *text, bk_case_way way, char after[TEXT_MAX]) {
    uint32_t room = 0;
    uint32_t bytes = (uint32_t)strlen(text);
    memcpy(after, text, bytes);
    for (uint32_t step = 0; step < bk_case_steps(way); step += 1) {
        uint8_t before[TEXT_MAX];
        memcpy(before, after, bytes);
        const uint32_t next = bk_case_write(
            way, step, (bk_name){.text = before, .size = bytes}, (uint8_t *)after);
        TEST_CHECK(next < TEXT_MAX);
        if (bytes + next > room) room = bytes + next;
        bytes = next;
    }
    after[bytes] = '\0';
    return room;
}

// Whatever steps it has, it takes the room of two texts: the one of a step and the one before. With
// one byte less nothing changes.
static void it_takes_the_room_of_two_texts(void) {
    const char *text = "ab_cD_efG hIJk";
    for (uint32_t way = 0; way < WAYS; way += 1) {
        char after[TEXT_MAX];
        const uint32_t room = two_texts(text, (bk_case_way)way, after);
        TEST_CHECK(strcmp(text, after) != 0);
        for (uint32_t less = 0; less < 2; less += 1) {
            world self;
            world_open(&self, text, room - less);
            const bk_selection all = on(0, 0, (uint32_t)strlen(text));
            const bk_result result = world_case(&self, &all, 1, (bk_case_way)way);
            TEST_CHECK(result == (less == 0 ? BK_OK : BK_LIMIT_REACHED));
            const bk_reader reader = bk_document_reader(self.document);
            app_text_check(&reader, less == 0 ? after : text);
            world_close(&self);
        }
    }
}

// Two cursors in one word are refused, and the text stays. The word below in the same columns is
// another one (#521).
static void two_in_one_word_are_refused(void) {
    world self;
    world_open(&self, "one two\none two", 64);
    const bk_selection two[] = {on(0, 1, 1), on(0, 4, 4), on(0, 5, 5)};
    TEST_CHECK(world_case(&self, two, 3, BK_CASE_UPPER) == BK_INVALID);
    const bk_reader before = bk_document_reader(self.document);
    app_text_check(&before, "one two\none two");
    const bk_selection apart[] = {on(0, 1, 1), on(0, 5, 5), on(1, 5, 5)};
    TEST_CHECK(world_case(&self, apart, 3, BK_CASE_UPPER) == BK_OK);
    const bk_reader after = bk_document_reader(self.document);
    app_text_check(&after, "ONE TWO\none TWO");
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(ways_write_what_javascript_writes),
        TEST_CASE(the_action_takes_selections_and_words),
        TEST_CASE(it_takes_the_room_of_two_texts),
        TEST_CASE(two_in_one_word_are_refused),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
