// Any text, any edits and blocks of any size, in the ten languages. The module always ends, takes
// back what it had when its block is full, and gives tokens that are in the text and in order.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_treesitter.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define QUERY_BYTES_MAX (64U << 10U)
#define TEXT_BYTES_MAX (256U << 10U)
#define TURNS_MAX 4000000U
#define LANGUAGES 10U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

typedef struct source {
    const uint8_t *bytes;
    size_t count;
} source;

typedef struct session {
    app_memory memory;
    blk_document *document;
    blk_ts_parse *parse;
    blk_given *given;
    blk_snapshot *older; // From before the command before the last one, or NULL.
} session;

static uint32_t take(source *from, uint32_t limit) {
    if (from->count == 0) return 0;
    const uint32_t byte = from->bytes[0];
    from->bytes += 1;
    from->count -= 1;
    return byte % limit;
}

static uint32_t value_of_name(void *context, const char *name, uint32_t name_bytes) {
    (void)context;
    TEST_CHECK(name_bytes > 0);
    return (uint32_t)(uint8_t)name[0];
}

// They are made once: it takes longer than all the rest.
static const blk_ts_language *language_get(uint32_t index) {
    static const struct {
        const char *name;
        const blk_ts_grammar *(*grammar)(void);
    } all[LANGUAGES] = {{"c", blk_ts_grammar_c}, {"cpp", blk_ts_grammar_cpp},
        {"go", blk_ts_grammar_go}, {"javascript", blk_ts_grammar_javascript},
        {"json", blk_ts_grammar_json}, {"python", blk_ts_grammar_python},
        {"rust", blk_ts_grammar_rust}, {"tsx", blk_ts_grammar_tsx},
        {"typescript", blk_ts_grammar_typescript}, {"zig", blk_ts_grammar_zig}};
    static blk_ts_language *made[LANGUAGES];
    static app_memory memory;
    static char query[QUERY_BYTES_MAX];
    if (made[index] != NULL) return made[index];
    char path[512];
    const int32_t length = snprintf(
        path, sizeof(path), "%s/%s.scm", TEST_QUERIES_FOLDER, all[index].name);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(query, 1, sizeof(query), file);
    TEST_CHECK(fclose(file) == 0);
    const blk_allocator allocator = app_allocator(&memory);
    const blk_ts_language_options options = {.size = sizeof(options),
        .query_bytes = (uint32_t)bytes,
        .grammar = all[index].grammar(),
        .query = query,
        .value_of = value_of_name};
    uint32_t error_byte = 0;
    TEST_CHECK(blk_ts_language_create(&allocator, &options, &made[index], &error_byte) == BLK_OK);
    return made[index];
}

// Words that open and close things in some language, and else the bytes as they come.
static blk_piece word_take(source *from) {
    static const char *const words[] = {"\n", " ", "(", ")", "{", "}", "[", "]", "\"", "'", "`",
        "/*", "*/", "//", "#", "#if 1\n", "#define a \\\n", "<", ">", "</a>", "${", "'''", "R\"(",
        "\\", ";", ",", ":", "=", "a", "1", "if ", "else ", "fn ", "func ", "def f():\n  ",
        "class A ", "return ", "\xC3\xA9", "\xE6\xBC\xA2", "\xF0\x9F\x98\x80", "@\"", "\t"};
    const uint32_t count = sizeof(words) / sizeof(words[0]);
    const char *word = words[take(from, count)];
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

static uint32_t text_bytes_of(const session *self) {
    return (uint32_t)blk_text_end(blk_document_text(self->document)).byte;
}

static uint32_t place_take(const session *self, source *from) {
    const uint32_t wide = (take(from, 256) << 16U) | (take(from, 256) << 8U) | take(from, 256);
    uint32_t place = wide % (text_bytes_of(self) + 1U);
    blk_place found;
    while (blk_text_place(blk_document_text(self->document), place, &found) != BLK_OK) place -= 1;
    return place;
}

static void session_edit(session *self, source *from) {
    static uint8_t text[8192];
    const blk_piece word = word_take(from);
    // One word many times makes trees that are deep or wide.
    const uint32_t times = take(from, 8) == 0 ? 1U + (take(from, 256) * 8U) : 1U;
    uint32_t bytes = 0;
    for (uint32_t time = 0; time < times && bytes + word.text_bytes <= sizeof(text); time += 1) {
        (void)memcpy(&text[bytes], word.text, (size_t)word.text_bytes);
        bytes += (uint32_t)word.text_bytes;
    }
    uint32_t start = place_take(self, from);
    uint32_t end = take(from, 3) == 0 ? place_take(self, from) : start;
    if (end < start) {
        const uint32_t other = start;
        start = end;
        end = other;
    }
    const blk_edit edit = {.start = start, .end = end, .text = text, .text_bytes = bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    blk_snapshot *before = NULL;
    TEST_CHECK(blk_snapshot_take(self->document, &before) == BLK_OK);
    const blk_result result = blk_document_edit(self->document, &command, NULL);
    TEST_CHECK(
        result == BLK_OK || result == BLK_LIMIT_REACHED || result == BLK_SNAPSHOT_HOLDS_MEMORY);
    // Sometimes the app forgets to tell, or it gives a text that is too old.
    const uint32_t told = take(from, 16);
    const bool is_old = told == 2 && self->older != NULL;
    if (told != 1) {
        blk_ts_parse_edited(
            self->parse, self->document, blk_snapshot_text(is_old ? self->older : before));
    }
    if (self->older != NULL) blk_snapshot_release(self->older);
    self->older = before;
}

static void session_run(session *self, uint32_t steps, uint32_t turns) {
    for (uint32_t turn = 0; turn < turns; turn += 1) {
        const uint32_t before = blk_ts_parse_run(self->parse, 0); // It says what is left.
        const uint32_t state = blk_ts_parse_run(self->parse, steps);
        TEST_CHECK(state <= BLK_TS_FULL);
        TEST_CHECK(before == BLK_TS_MORE || before == state);
        blk_ts_parse_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_ts_parse_info_get(self->parse, &info) == BLK_OK);
        TEST_CHECK(info.block_bytes_used <= info.block_bytes_peak);
        if (state == BLK_TS_FULL) TEST_CHECK(info.has_tree == 0 && info.block_bytes_used == 0);
        if (state == BLK_TS_END || state == BLK_TS_FULL) return;
        if (state != BLK_TS_ANSWER) continue;
        uint32_t left_out = 0;
        const blk_result result = blk_ts_parse_publish(self->parse, self->given, &left_out);
        TEST_CHECK(result == BLK_OK || result == BLK_INVALID);
    }
    TEST_CHECK(turns < TURNS_MAX); // It has to end.
}

static void session_step(session *self, source *from) {
    const uint32_t action = take(from, 8);
    if (action < 4) {
        session_edit(self, from);
    } else if (action < 6) {
        const blk_result result = blk_ts_parse_begin(
            self->parse, self->document, take(from, 4) == 0 ? BLK_TS_ASKED : 0);
        TEST_CHECK(result == BLK_OK || result == BLK_BUSY || result == BLK_NOTHING_TO_DO ||
                   result == BLK_LIMIT_REACHED);
    } else if (action == 6) {
        session_run(self, 1U + take(from, 256), 1U + take(from, 16));
    } else {
        session_run(self, 1U + (take(from, 256) * 16U), TURNS_MAX);
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static const uint32_t blocks[] = {128U << 10U, 256U << 10U, 1U << 20U, 16U << 20U};
    source from = {.bytes = data, .count = size_bytes};
    session self = {.memory = {.allocations = 0}};
    const blk_ts_language *language = language_get(take(&from, LANGUAGES));
    const blk_ts_parse_options options = {.size = sizeof(options),
        .block_bytes = blocks[take(&from, 4)],
        .stack_bytes = 256U << 10U,
        .tokens_max = take(&from, 2) == 0 ? 20U : 4096U,
        .steps_max = take(&from, 4) == 0 ? 1U + take(&from, 256) : 20000U};
    const blk_allocator allocator = app_allocator(&self.memory);
    self.document = (blk_document *)app_document(&self.memory, "", TEXT_BYTES_MAX);
    TEST_CHECK(blk_ts_parse_create(&allocator, language, &options, &self.parse) == BLK_OK);
    TEST_CHECK(blk_given_create(
                   &allocator, self.document, 5000, BLK_GIVEN_KEEPS_LINES, &self.given) == BLK_OK);
    while (from.count > 0) session_step(&self, &from);
    session_run(&self, 1000, TURNS_MAX);
    const blk_result begun = blk_ts_parse_begin(self.parse, self.document, BLK_TS_ASKED);
    TEST_CHECK(begun == BLK_OK);
    session_run(&self, 1000, TURNS_MAX);
    if (self.older != NULL) blk_snapshot_release(self.older);
    blk_given_destroy(self.given);
    blk_ts_parse_destroy(self.parse);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    TEST_CHECK(self.memory.alive == 0);
    return 0;
}
