// The module as an app uses it, with real grammars.
#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#include "api/convert.h"
#include "api/objects.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/marks.h"

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define QUERY_BYTES_MAX 65536U
#define TEXT_BYTES_MAX (1U << 18U)
#define TOKENS_MAX 8192U
#define NAMES_MAX 64U
#define STEPS_MANY 1000000U
#define SESSIONS_OF_GROUPS 40U

// Each name gets the number of when it came. `string.special` and the like come as their first
// part.
typedef struct names {
    char list[NAMES_MAX][64];
    uint32_t count;
} names;

static uint32_t value_of_name(void *context, const char *name, uint32_t name_bytes) {
    names *self = context;
    if (memchr(name, '.', name_bytes) != NULL) return BLK_PIECE_NO_TYPE;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const char *own = self->list[index];
        if (strlen(own) == name_bytes && memcmp(own, name, name_bytes) == 0) return index;
    }
    TEST_CHECK(self->count < NAMES_MAX);
    TEST_CHECK(name_bytes < sizeof(self->list[0]));
    memcpy(self->list[self->count], name, name_bytes);
    self->count += 1;
    return self->count - 1U;
}

/// `name` is from the folder of the queries on. A zero goes after its text.
static uint32_t file_read(const char *name, char *text, uint32_t text_bytes_max) {
    char path[512];
    const int length = snprintf(path, sizeof(path), "%s/%s", TEST_QUERIES_FOLDER, name);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(text, 1, text_bytes_max, file);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(bytes > 0 && bytes < text_bytes_max);
    text[bytes] = 0;
    return (uint32_t)bytes;
}

static uint32_t query_read(const char *name, char *query) {
    char file[64];
    const int length = snprintf(file, sizeof(file), "%s.scm", name);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(file));
    return file_read(file, query, QUERY_BYTES_MAX);
}

typedef struct world {
    app_memory memory;
    names names;
    blk_document *document;
    blk_ts_language *language;
    blk_ts_parse *parse;
    blk_given *given;
} world;

static blk_ts_parse *parse_open(world *self, uint32_t block_bytes, uint32_t tokens_max) {
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_ts_parse_options options = {.size = sizeof(options),
        .block_bytes = block_bytes,
        .stack_bytes = 256U << 10U,
        .tokens_max = tokens_max,
        .steps_max = 100000};
    blk_ts_parse *parse = NULL;
    TEST_CHECK(blk_ts_parse_create(&allocator, self->language, &options, &parse) == BLK_OK);
    return parse;
}

static blk_given *given_open(world *self) {
    const blk_allocator allocator = app_allocator(&self->memory);
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, self->document, TOKENS_MAX, BLK_GIVEN_KEEPS_LINES,
                   &given) == BLK_OK);
    return given;
}

static void world_open_query(world *self, const blk_ts_grammar *grammar, const char *query,
    uint32_t query_bytes, const char *text, uint32_t block_bytes) {
    memset(self, 0, sizeof(*self));
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = TEXT_BYTES_MAX,
        .undo_steps_max = 100,
        .edits_max = 64,
        .anchors_max = 256};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_ts_language_options options = {.size = sizeof(options),
        .query_bytes = query_bytes,
        .grammar = grammar,
        .query = query,
        .value_of = value_of_name,
        .context = &self->names};
    uint32_t error_byte = 0;
    TEST_CHECK(
        blk_ts_language_create(&allocator, &options, &self->language, &error_byte) == BLK_OK);
    self->parse = parse_open(self, block_bytes, TOKENS_MAX);
    self->given = given_open(self);
}

static void world_open(world *self, const char *name, const char *text, uint32_t block_bytes) {
    static char query[QUERY_BYTES_MAX];
    const uint32_t query_bytes = query_read(name, query);
    const bool is_c = strcmp(name, "c") == 0;
    world_open_query(self, is_c ? blk_ts_grammar_c() : blk_ts_grammar_json(), query, query_bytes,
        text, block_bytes);
}

static void world_close(world *self) {
    blk_given_destroy(self->given);
    blk_ts_parse_destroy(self->parse);
    blk_ts_language_destroy(self->language);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// Zero steps do nothing, however often, and say what there is.
static void no_steps_check(blk_ts_parse *parse, uint32_t expected) {
    blk_ts_parse_info before = {.size = sizeof(before)};
    TEST_CHECK(blk_ts_parse_info_get(parse, &before) == BLK_OK);
    TEST_CHECK(blk_ts_parse_run(parse, 0) == expected);
    TEST_CHECK(blk_ts_parse_run(parse, 0) == expected);
    blk_ts_parse_info after = {.size = sizeof(after)};
    TEST_CHECK(blk_ts_parse_info_get(parse, &after) == BLK_OK);
    TEST_CHECK(memcmp(&before, &after, sizeof(before)) == 0);
}

// Until the end, with every answer published.
static uint32_t parse_finish(blk_ts_parse *parse, blk_given *given, uint32_t steps) {
    for (uint32_t turn = 0; turn < STEPS_MANY; turn += 1) {
        const uint32_t state = blk_ts_parse_run(parse, steps);
        const bool is_over = state == BLK_TS_END || state == BLK_TS_FULL;
        no_steps_check(parse, is_over ? BLK_TS_END : state);
        if (is_over) return state;
        if (state != BLK_TS_ANSWER) continue;
        uint32_t left_out = 9;
        TEST_CHECK(blk_ts_parse_publish(parse, given, &left_out) == BLK_OK);
        TEST_CHECK(left_out == 0);
    }
    TEST_CHECK(false);
    return BLK_TS_FULL;
}

static uint32_t text_bytes_of(const world *self) {
    return (uint32_t)blk_text_end(blk_document_text(self->document)).byte;
}

// The value of each letter, one more than the name, or zero.
static void values_read(const world *self, const blk_given *given, uint8_t *values) {
    const bk_given *inside = bk_api_given(given, bk_api_document(self->document));
    TEST_CHECK(inside != NULL);
    memset(values, 0, TEXT_BYTES_MAX);
    bk_given_walk walk = bk_given_search(
        inside, (bk_mark_range){.start = 0, .end = text_bytes_of(self)});
    bk_given_token token;
    while (bk_given_next(inside, &walk, &token)) {
        TEST_CHECK(token.value < NAMES_MAX);
        memset(&values[token.start], (int)token.value + 1, token.end - token.start);
    }
}

static void word_is(const world *self, const char *text, const char *word, const char *name) {
    static uint8_t values[TEXT_BYTES_MAX];
    values_read(self, self->given, values);
    const char *place = strstr(text, word);
    TEST_CHECK(place != NULL);
    const uint32_t value = values[place - text];
    TEST_CHECK(value > 0);
    if (strcmp(self->names.list[value - 1U], name) == 0) return;
    (void)fprintf(stderr, "'%s' is %s and not %s\n", word, self->names.list[value - 1U], name);
    TEST_CHECK(false);
}

static void colours_of_c(void) {
    static const char text[] =
        "// \xC3\xA9 one\nstatic int go(int a) {\n    return MAX_A + \"two\";\n}\n";
    static world self;
    world_open(&self, "c", text, 4U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_BUSY);
    TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
    word_is(&self, text, "// ", "comment");
    word_is(&self, text, "static", "keyword");
    word_is(&self, text, "int", "type");
    word_is(&self, text, "go(", "function");
    word_is(&self, text, "a)", "variable");
    word_is(&self, text, "MAX_A", "constant");
    word_is(&self, text, "\"two", "string");
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_NOTHING_TO_DO);
    world_close(&self);
}

static void world_edit(world *self, const blk_edit *edits, uint32_t count) {
    blk_snapshot *before = NULL;
    TEST_CHECK(blk_snapshot_take(self->document, &before) == BLK_OK);
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
    blk_ts_parse_edited(self->parse, self->document, blk_snapshot_text(before));
    blk_snapshot_release(before);
}

static void text_write(world *self, uint32_t start, uint32_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    world_edit(self, &edit, 1);
}

static void random_edit(world *self, test_random *random) {
    static const char *const words[] = {"a", " ", "\n", "(", ")", "{", "}", "\"", "/*", "*/", "//",
        "int ", "return ", ";", "\xC3\xA9", "\xF0\x9F\x98\x80", "MAX", "f(x)", "#if 1\n", "'",
        "0x1", ",", "\n\n", ""};
    blk_edit edits[3];
    const uint32_t size = text_bytes_of(self);
    const blk_text *text = blk_document_text(self->document);
    const uint32_t count = 1U + (test_random_next(random) % 3U);
    uint32_t place = 0;
    uint32_t made = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t start = place + (test_random_next(random) % (size - place + 1U));
        uint32_t end = start + (test_random_next(random) % 6U);
        if (end > size) end = size;
        blk_place found;
        while (blk_text_place(text, start, &found) != BLK_OK) start += 1;
        while (blk_text_place(text, end, &found) != BLK_OK) end += 1;
        if (end < start) end = start;
        const char *word = words[test_random_next(random) % (sizeof(words) / sizeof(words[0]))];
        edits[made] = (blk_edit){
            .start = start, .end = end, .text = (const uint8_t *)word, .text_bytes = strlen(word)};
        made += 1;
        if (end >= size) break;
        place = end + 1U;
        while (blk_text_place(text, place, &found) != BLK_OK) place += 1;
    }
    world_edit(self, edits, made);
}

// The colours of a tree that was changed again and again are the ones of a new tree. Meanwhile the
// text goes on changing, and answers come late.
static void a_session_is_as_a_new_one(void) {
    static const char text[] =
        "#include <a.h>\n/* one\n two */\nstatic const int MAX = 3;\n\nint go(char *a, int b) {\n"
        "    if (a[b] == 'x') return go(a, b + 1);\n    for (int i = 0; i < MAX; i++) f(\"é\");\n"
        "    return 0; // three\n}\n\nstruct two { int x; };\n";
    static uint8_t values[TEXT_BYTES_MAX];
    static uint8_t expected[TEXT_BYTES_MAX];
    static world self;
    test_random random = {.state = 77};
    uint32_t different = 0;
    uint32_t busy = 0;
    for (uint32_t round = 0; round < 40U; round += 1) {
        world_open(&self, "c", text, 8U << 20U);
        blk_given *fresh = given_open(&self);
        for (uint32_t step = 0; step < 25U; step += 1) {
            const uint32_t edits = test_random_next(&random) % 4U;
            for (uint32_t edit = 0; edit < edits; edit += 1) random_edit(&self, &random);
            const blk_result begun = blk_ts_parse_begin(self.parse, self.document, 0);
            // The one of before may be on its way, and an edit may write nothing.
            TEST_CHECK(begun == BLK_OK || begun == BLK_BUSY || begun == BLK_NOTHING_TO_DO);
            if (begun == BLK_BUSY) busy += 1;
            for (uint32_t turn = 0; turn < test_random_next(&random) % 4U; turn += 1) {
                (void)blk_ts_parse_run(self.parse, 1);
                if (turn == 1U) random_edit(&self, &random);
            }
        }
        // One that is on its way ends first, and then the last text.
        TEST_CHECK(parse_finish(self.parse, self.given, 3) == BLK_TS_END);
        random_edit(&self, &random);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
        blk_ts_parse *new_parse = parse_open(&self, 8U << 20U, 50);
        TEST_CHECK(blk_ts_parse_begin(new_parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(new_parse, fresh, 1000) == BLK_TS_END);
        values_read(&self, self.given, values);
        values_read(&self, fresh, expected);
        if (memcmp(values, expected, TEXT_BYTES_MAX) != 0) different += 1;
        blk_ts_parse_destroy(new_parse);
        blk_given_destroy(fresh);
        world_close(&self);
    }
    TEST_CHECK(different == 0);
    TEST_CHECK(busy > 0);
}

static void a_text_that_does_not_fit(void) {
    static char text[20000];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 2U == 0 ? '1' : ',';
    text[0] = '[';
    static world self;
    world_open(&self, "json", text, 256U << 10U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 100) == BLK_TS_FULL);
    blk_ts_parse_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_ts_parse_info_get(self.parse, &info) == BLK_OK);
    TEST_CHECK(info.has_tree == 0 && info.block_bytes_used == 0);
    // A key does not try again. The app may, and a text of half the size does.
    const blk_edit key = {.start = 5, .end = 5, .text = (const uint8_t *)"2", .text_bytes = 1};
    world_edit(&self, &key, 1);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, BLK_TS_ASKED) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 100) == BLK_TS_FULL);
    const blk_edit most = {.start = 1000, .end = text_bytes_of(&self)};
    world_edit(&self, &most, 1);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 100) == BLK_TS_END);
    world_close(&self);
}

// The original of tree-sitter goes on for ever with some short texts that are wrong: it asks for
// more with each step. That is not their size, so the next text is tried (#456).
static void a_short_text_that_never_ends(void) {
    static const char wrong[] = "return(<a /b} c={d}>e ";
    static const char good[] = "return(<a b c={d}>e ";
    static char query[QUERY_BYTES_MAX];
    const uint32_t query_bytes = query_read("tsx", query);
    // The steps end, or the block, of a new text or of one with a tree.
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        static world self;
        const uint32_t block_bytes = turn % 2U == 0 ? 64U << 20U : 512U << 10U;
        const bool has_tree = turn >= 2;
        world_open_query(
            &self, blk_ts_grammar_tsx(), query, query_bytes, has_tree ? good : wrong, block_bytes);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        if (has_tree) {
            TEST_CHECK(parse_finish(self.parse, self.given, 100) == BLK_TS_END);
            text_write(&self, 9, 11, " /b}");
            TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        }
        uint32_t calls = 1;
        uint32_t state = blk_ts_parse_run(self.parse, 1);
        for (; state == BLK_TS_MORE; calls += 1) state = blk_ts_parse_run(self.parse, 1);
        TEST_CHECK(state == BLK_TS_FULL);
        // 100 milliseconds in the slowest of our computers.
        TEST_CHECK(calls < 1200);
        blk_ts_parse_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_ts_parse_info_get(self.parse, &info) == BLK_OK);
        TEST_CHECK(info.has_tree == 0 && info.block_bytes_used == 0);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_NOTHING_TO_DO);
        // It is corrected by hand.
        text_write(&self, 9, 13, " b");
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 100) == BLK_TS_END);
        word_is(&self, good, "return", "keyword");
        world_close(&self);
    }
}

static uint32_t text_put(char *text, uint32_t at, const char *what) {
    for (; *what != '\0'; what += 1) {
        text[at] = *what;
        at += 1;
    }
    return at;
}

// The colours of a long text come in several answers, and a token may be in two of them.
static void where_one_answer_ends(void) {
    static char text[200000];
    static uint8_t values[TEXT_BYTES_MAX];
    static world self;
    // One comment longer than an answer, and strings of every length after it.
    (void)memset(text, '\n', sizeof(text) - 1U);
    (void)text_put(text, 0, "/*");
    const uint32_t first = text_put(text, 80000, "*/char *a[]={");
    uint32_t at = first;
    for (uint32_t length = 1; at + 1200U < sizeof(text); length = (length * 7U + 5U) % 1000U) {
        at = text_put(text, at, "\"");
        (void)memset(&text[at], 'x', length);
        at = text_put(text, at + length, "\",");
    }
    world_open(&self, "c", text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        values_read(&self, self.given, values);
        uint32_t painted = 0;
        for (uint32_t byte = 0; byte < 80002U; byte += 1) painted += values[byte] != 0 ? 1U : 0U;
        TEST_CHECK(painted == 80002U);
        for (uint32_t byte = first; byte < at; byte += 1) {
            const char letter = text[byte];
            if (letter == 'x' || letter == '"') TEST_CHECK(values[byte + turn] != 0);
        }
        if (turn == 1) break;
        // A letter in the comment changes the colours of nothing.
        const blk_edit key = {
            .start = 40000, .end = 40000, .text = (const uint8_t *)"a", .text_bytes = 1};
        world_edit(&self, &key, 1);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    }
    world_close(&self);
}

// One command that writes nothing, and one that the app forgot to tell.
// The app did not tell of one command, and then it told of the next one.
static void a_command_that_nobody_told(void) {
    static uint8_t values[TEXT_BYTES_MAX];
    static uint8_t others[TEXT_BYTES_MAX];
    static world self;
    const char *text = "int a;\nint b;\nint c;\nint d;\nint e;\n";
    world_open(&self, "c", text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    // It is as long as what was there, so the old tree seems to be good.
    const blk_edit untold = {
        .start = 21, .end = 27, .text = (const uint8_t *)"/*xy*/", .text_bytes = 6};
    const blk_command command = {.size = sizeof(command), .edits = &untold, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    const blk_edit key = {.start = 0, .end = 0, .text = (const uint8_t *)" ", .text_bytes = 1};
    world_edit(&self, &key, 1);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    values_read(&self, self.given, values);
    blk_ts_parse *parse = parse_open(&self, 16U << 20U, TOKENS_MAX);
    blk_given *given = given_open(&self);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, given, 1000) == BLK_TS_END);
    values_read(&self, given, others);
    TEST_CHECK(memcmp(values, others, sizeof(values)) == 0);
    blk_given_destroy(given);
    blk_ts_parse_destroy(parse);
    world_close(&self);
}

// Whether the text of now is parsed with the old tree. The first step of a text only forgets it if
// it starts from zero, and these texts need more than one.
static bool begin_keeps_tree(world *self) {
    blk_ts_parse_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_ts_parse_begin(self->parse, self->document, 0) == BLK_OK);
    TEST_CHECK(blk_ts_parse_info_get(self->parse, &info) == BLK_OK);
    TEST_CHECK(info.has_tree == 1);
    (void)blk_ts_parse_run(self->parse, 1);
    TEST_CHECK(blk_ts_parse_info_get(self->parse, &info) == BLK_OK);
    return info.has_tree == 1;
}

// Whether the colours of now are the ones of a tree that never saw another text.
static bool is_as_opened(world *self) {
    static uint8_t values[TEXT_BYTES_MAX];
    static uint8_t expected[TEXT_BYTES_MAX];
    // It takes long to open a large block with the sanitizers.
    const uint32_t block_bytes = text_bytes_of(self) < 12000U ? 4U << 20U : 16U << 20U;
    blk_ts_parse *parse = parse_open(self, block_bytes, TOKENS_MAX);
    blk_given *given = given_open(self);
    TEST_CHECK(blk_ts_parse_begin(parse, self->document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, given, 1000) == BLK_TS_END);
    values_read(self, self->given, values);
    values_read(self, given, expected);
    blk_given_destroy(given);
    blk_ts_parse_destroy(parse);
    return memcmp(values, expected, sizeof(values)) == 0;
}

static void colours_check(world *self) {
    TEST_CHECK(is_as_opened(self));
}

static void colours_are_new(world *self) {
    TEST_CHECK(parse_finish(self->parse, self->given, 1000) == BLK_TS_END);
    colours_check(self);
}

// Many lines after some letters, and its first tree.
static void world_open_long(world *self, const char *start) {
    static char text[3000];
    uint32_t at = text_put(text, 0, start);
    while (at + 100U < sizeof(text)) at = text_put(text, at, "int a = f(\"b\", 'c'); // d\n");
    text[at] = '\0';
    world_open(self, "c", text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self->parse, self->document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self->parse, self->given, 1000) == BLK_TS_END);
}

static void document_write(world *self, uint32_t start, uint32_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
}

// The place of the second command is in the middle of a letter of the text before the first one,
// which has as many bytes. The app tells of the last one, or of both, and gives the oldest text.
static void a_text_from_two_commands_before(void) {
    static world self;
    for (uint32_t told = 1; told <= 2U; told += 1) {
        world_open_long(&self, "// \xC3\xA9\n");
        blk_snapshot *before = NULL;
        TEST_CHECK(blk_snapshot_take(self.document, &before) == BLK_OK);
        document_write(&self, 3, 5, "ab");
        if (told == 2U) blk_ts_parse_edited(self.parse, self.document, blk_snapshot_text(before));
        document_write(&self, 4, 4, "X");
        blk_ts_parse_edited(self.parse, self.document, blk_snapshot_text(before));
        blk_snapshot_release(before);
        TEST_CHECK(!begin_keeps_tree(&self));
        colours_are_new(&self);
        world_close(&self);
    }
}

static blk_editor *editor_open(world *self) {
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = 1,
        .allocator = app_allocator(&self->memory),
        .document = self->document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
    return editor;
}

static void editor_type(blk_editor *editor, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(editor, &command, NULL) == BLK_OK);
}

// An input method gives several letters at once. The editor makes one edit of each letter, and the
// document says all of them, so nothing is missing.
static void several_letters_at_once(void) {
    static const char *const typed[] = {"a", "abc", "\xE4\xBD\xA0\xE5\xA5\xBD"};
    static world self;
    for (uint32_t index = 0; index < sizeof(typed) / sizeof(typed[0]); index += 1) {
        world_open_long(&self, "// one\n");
        blk_editor *editor = editor_open(&self);
        blk_snapshot *before = NULL;
        TEST_CHECK(blk_snapshot_take(self.document, &before) == BLK_OK);
        editor_type(editor, typed[index]);
        blk_ts_parse_edited(self.parse, self.document, blk_snapshot_text(before));
        blk_snapshot_release(before);
        TEST_CHECK(begin_keeps_tree(&self));
        colours_are_new(&self);
        // One that nobody told about, and then one that somebody did.
        editor_type(editor, typed[index]);
        TEST_CHECK(blk_snapshot_take(self.document, &before) == BLK_OK);
        editor_type(editor, typed[index]);
        blk_ts_parse_edited(self.parse, self.document, blk_snapshot_text(before));
        blk_snapshot_release(before);
        TEST_CHECK(!begin_keeps_tree(&self));
        colours_are_new(&self);
        blk_editor_destroy(editor);
        world_close(&self);
    }
}

// More than the module reads at a time, and each one moves the ones that come after it.
static void a_command_of_many_changes(void) {
    static world self;
    blk_edit edits[50];
    world_open_long(&self, "// one\n");
    for (uint32_t index = 0; index < 50U; index += 1) {
        const uint64_t start = 100U + (index * 7U);
        blk_place found;
        TEST_CHECK(blk_text_place(blk_document_text(self.document), start, &found) == BLK_OK);
        edits[index] = (blk_edit){.start = start, .end = start + (index % 3U)};
        if (index % 2U == 1U) continue;
        edits[index].text = (const uint8_t *)" (\xC3\xA9";
        edits[index].text_bytes = 4;
    }
    world_edit(&self, edits, 50);
    TEST_CHECK(blk_document_changes(self.document, NULL, 0) > 16U);
    TEST_CHECK(begin_keeps_tree(&self));
    colours_are_new(&self);
    world_close(&self);
}

// How the lines end when saving is not in the text that tree-sitter sees.
// How many calls of one step the colours take after a blank at the end of some lines, which are as
// far from each other as they can.
static uint32_t turns_of_cursors(world *self, uint32_t cursors) {
    blk_edit edits[10];
    const blk_text *text = blk_document_text(self->document);
    const uint64_t lines = blk_text_end(text).line;
    TEST_CHECK(cursors > 0 && cursors <= 10U);
    for (uint32_t index = 0; index < cursors; index += 1) {
        uint64_t start = 0;
        uint64_t end = 0;
        TEST_CHECK(blk_text_line(text, 1U + (index * (lines / 10U)), &start, &end) == BLK_OK);
        edits[index] = (blk_edit){
            .start = end, .end = end, .text = (const uint8_t *)" ", .text_bytes = 1};
    }
    world_edit(self, edits, cursors);
    TEST_CHECK(blk_ts_parse_begin(self->parse, self->document, 0) == BLK_OK);
    uint32_t turns = 0;
    for (;; turns += 1) {
        const uint32_t state = blk_ts_parse_run(self->parse, 1);
        if (state == BLK_TS_END) break;
        TEST_CHECK(state != BLK_TS_FULL);
        uint32_t left_out = 0;
        if (state != BLK_TS_ANSWER) continue;
        TEST_CHECK(blk_ts_parse_publish(self->parse, self->given, &left_out) == BLK_OK);
    }
    return turns;
}

// How many letters have a colour in a string of small words that ends in NOTE.
static uint32_t letters_with_colour(const char *query, uint32_t bytes) {
    static char text[8000];
    static uint8_t values[TEXT_BYTES_MAX];
    static world self;
    TEST_CHECK(bytes + 16U < sizeof(text));
    uint32_t at = text_put(text, 0, "\"");
    while (at < bytes) at = text_put(text, at, "ab ");
    text[text_put(text, at, "NOTE\"\n")] = '\0';
    world_open_query(&self, blk_ts_grammar_json(), query, (uint32_t)strlen(query), text, 4U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    values_read(&self, self.given, values);
    uint32_t count = 0;
    for (uint32_t place = 0; place < at; place += 1) count += values[place] == 0 ? 0U : 1U;
    world_close(&self);
    return count;
}

// Nobody knows whether it matches, so it is neither for the ones that do nor for the others.
static void a_pattern_that_takes_too_long(void) {
    static const char match[] = "((string) @a (#match? @a \"([a-z]+ ?)+NOTE\"))";
    static const char not_match[] = "((string) @a (#not-match? @a \"([a-z]+ ?)+NOTE\"))";
    static const char other[] = "((string) @a (#not-match? @a \"^NOTE\"))";
    TEST_CHECK(letters_with_colour(match, 100) >= 100U);
    TEST_CHECK(letters_with_colour(not_match, 100) == 0);
    TEST_CHECK(letters_with_colour(match, 6000) == 0);
    TEST_CHECK(letters_with_colour(not_match, 6000) == 0);
    TEST_CHECK(letters_with_colour(other, 6000) >= 6000U);
}

// Of two nodes that start in the same place the shorter one wins, also when both go on after what
// is painted at a time: a line that changed, or a part of a long text.
static void a_longer_node_that_comes_later(void) {
    static const char query[] = "(array) @array (document (array)) @document";
    static char text[200000];
    static world self;
    uint32_t at = text_put(text, 0, "[\n  1,\n");
    while (at + 20U < sizeof(text)) at = text_put(text, at, "  2,\n");
    text[text_put(text, at, "  3\n]\n")] = '\0';
    world_open_query(&self, blk_ts_grammar_json(), query, sizeof(query) - 1U, text, 32U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    word_is(&self, text, "[", "array");
    word_is(&self, text, "1", "array");
    word_is(&self, text, "3", "array");
    text_write(&self, 4, 4, "1");
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    word_is(&self, text, "1", "array");
    TEST_CHECK(is_as_opened(&self));
    world_close(&self);
}

// What is between two cursors is not read again, so each one more costs little.
static void cursors_that_are_far(void) {
    static char text[40000];
    static world self;
    uint32_t at = 0;
    while (at + 100U < sizeof(text))
        at = text_put(text, at, "int a = 1; // A line with some more words after it.\n");
    text[at] = '\0';
    world_open(&self, "c", text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    const uint32_t one = turns_of_cursors(&self, 1);
    const uint32_t two = turns_of_cursors(&self, 2);
    const uint32_t ten = turns_of_cursors(&self, 10);
    (void)fprintf(stderr, "turns: %u with one cursor, %u with two, %u with ten\n", one, two, ten);
    // With one edit for all of them it was 32 with two and 145 with ten, and 17 with one.
    TEST_CHECK(2U * two < 3U * one);
    TEST_CHECK(ten < 3U * one);
    TEST_CHECK(is_as_opened(&self));
    world_close(&self);
}

static void other_line_ends_change_nothing(void) {
    static world self;
    world_open_long(&self, "// one\n");
    TEST_CHECK(blk_document_newline_set(self.document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
    blk_ts_parse_edited(self.parse, self.document, blk_document_text(self.document));
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_NOTHING_TO_DO);
    const blk_edit key = {.start = 0, .end = 0, .text = (const uint8_t *)" ", .text_bytes = 1};
    world_edit(&self, &key, 1);
    TEST_CHECK(begin_keeps_tree(&self));
    colours_are_new(&self);
    world_close(&self);
}

// Painting goes in steps too, and so the colours are the same with any number of them.
static void painting_stops(void) {
    static char text[12000];
    static uint8_t values[TEXT_BYTES_MAX];
    static uint8_t others[TEXT_BYTES_MAX];
    static world self;
    static const char line[] = "static int a[] = {1, 'b', f(\"c\")}; // d\n";
    uint32_t at = 0;
    while (at + 5000U < sizeof(text)) at = text_put(text, at, line);
    // For each node here tree-sitter looks at all the ones that it is inside of.
    (void)memset(&text[at], '(', 3000);
    text[at + 3000U] = '\0';
    world_open(&self, "c", text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    uint32_t painting = 0;
    while (blk_ts_parse_run(self.parse, 1) != BLK_TS_ANSWER) {
        blk_ts_parse_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_ts_parse_info_get(self.parse, &info) == BLK_OK);
        painting += info.has_tree;
    }
    TEST_CHECK(painting > 50U);
    TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
    values_read(&self, self.given, values);
    blk_ts_parse *parse = parse_open(&self, 16U << 20U, TOKENS_MAX);
    blk_given *given = given_open(&self);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, given, 100000) == BLK_TS_END);
    values_read(&self, given, others);
    TEST_CHECK(memcmp(values, others, sizeof(values)) == 0);
    blk_given_destroy(given);
    blk_ts_parse_destroy(parse);
    world_close(&self);
}

// The steps of a text may end while it is parsed or while it is painted.
static void the_steps_end(void) {
    static char text[3000];
    static world self;
    uint32_t at = 0;
    while (at + 100U < sizeof(text)) at = text_put(text, at, "int a = f(\"b\", 'c'); // d\n");
    world_open(&self, "c", text, 16U << 20U);
    no_steps_check(self.parse, BLK_TS_END); // Nothing began.
    const blk_allocator allocator = app_allocator(&self.memory);
    uint32_t in_the_parse = 0;
    uint32_t in_the_painting = 0;
    uint32_t good = 0;
    for (uint32_t steps_max = 1; steps_max < 200U; steps_max += 1) {
        const blk_ts_parse_options options = {.size = sizeof(options),
            .block_bytes = 16U << 20U,
            .stack_bytes = 256U << 10U,
            .tokens_max = TOKENS_MAX,
            .steps_max = steps_max};
        blk_ts_parse *parse = NULL;
        TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &options, &parse) == BLK_OK);
        TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
        blk_ts_parse_info info = {.size = sizeof(info)};
        uint32_t had_tree = 0;
        uint32_t state = BLK_TS_MORE;
        while (state == BLK_TS_MORE) {
            TEST_CHECK(blk_ts_parse_info_get(parse, &info) == BLK_OK);
            had_tree = info.has_tree;
            state = blk_ts_parse_run(parse, 3);
        }
        TEST_CHECK(blk_ts_parse_info_get(parse, &info) == BLK_OK);
        if (state == BLK_TS_FULL) {
            TEST_CHECK(info.has_tree == 0 && info.block_bytes_used == 0);
            TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_NOTHING_TO_DO);
            TEST_CHECK(blk_ts_parse_begin(parse, self.document, BLK_TS_ASKED) == BLK_OK);
            in_the_painting += had_tree;
            in_the_parse += 1U - had_tree;
        } else {
            TEST_CHECK(state == BLK_TS_ANSWER);
            good += 1;
        }
        blk_ts_parse_destroy(parse);
    }
    TEST_CHECK(in_the_parse > 0);
    TEST_CHECK(in_the_painting > 0);
    TEST_CHECK(good > 0);
    world_close(&self);
}

/// How many steps the header says for each KiB of the largest text.
static uint32_t steps_of_the_header(void) {
    static char header[TEXT_BYTES_MAX];
    (void)file_read("../../../include/blinky_treesitter.h", header, sizeof(header));
    static const char before[] = "// For the largest text: ";
    const char *place = strstr(header, before);
    TEST_CHECK(place != NULL);
    uint32_t steps = 0;
    for (place += sizeof(before) - 1U; *place >= '0' && *place <= '9'; place += 1) {
        steps = steps * 10U + (uint32_t)(*place - '0');
    }
    TEST_CHECK(steps > 0);
    TEST_CHECK(strncmp(place, " for each KiB", 13) == 0);
    return steps;
}

/// An app that gives the steps of the comment has the colours of real files of its largest size.
static void the_steps_of_the_header_are_enough(void) {
    static const struct {
        const char *query;
        const blk_ts_grammar *(*grammar)(void);
        const char *file;
    } files[] = {{"c", blk_ts_grammar_c, "../../../src/edit/lines.c"},
        {"c", blk_ts_grammar_c, "../../../include/blinky.h"},
        {"javascript", blk_ts_grammar_javascript, "../../../web/blinky.js"}};
    static char query[QUERY_BYTES_MAX];
    static char text[TEXT_BYTES_MAX];
    static world self;
    const uint64_t for_each_kib = steps_of_the_header();
    for (uint32_t index = 0; index < sizeof(files) / sizeof(files[0]); index += 1) {
        const uint32_t query_bytes = query_read(files[index].query, query);
        const uint32_t bytes = file_read(files[index].file, text, sizeof(text));
        world_open_query(&self, files[index].grammar(), query, query_bytes, text, 64U << 20U);
        const blk_allocator allocator = app_allocator(&self.memory);
        const blk_ts_parse_options options = {.size = sizeof(options),
            .block_bytes = 64U << 20U,
            .stack_bytes = 256U << 10U,
            .tokens_max = TOKENS_MAX,
            .steps_max = for_each_kib * bytes / 1024U};
        blk_ts_parse *parse = NULL;
        TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &options, &parse) == BLK_OK);
        TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
        uint32_t state = BLK_TS_MORE;
        uint32_t answers = 0;
        while (state == BLK_TS_MORE || state == BLK_TS_ANSWER) {
            state = blk_ts_parse_run(parse, 100);
            if (state != BLK_TS_ANSWER) continue;
            // The document has room for the tokens of a part of it.
            uint32_t left_out = 0;
            TEST_CHECK(blk_ts_parse_publish(parse, self.given, &left_out) == BLK_OK);
            answers += 1;
        }
        TEST_CHECK(state == BLK_TS_END);
        TEST_CHECK(answers > 0);
        blk_ts_parse_destroy(parse);
        world_close(&self);
    }
}

/// A wrong text of the largest size that never ends has its colours when it is corrected.
static void a_long_text_that_never_ends_is_tried_again(void) {
    static const char wrong[] = "return(<a /b} c={d}>e ";
    static char query[QUERY_BYTES_MAX];
    static char text[8192];
    static world self;
    const uint32_t query_bytes = query_read("tsx", query);
    uint32_t start = 0;
    while (start + 64U < sizeof(text)) start = text_put(text, start, "// one more line\n");
    const uint32_t end = text_put(text, start, wrong);
    world_open_query(&self, blk_ts_grammar_tsx(), query, query_bytes, text, 1U << 20U);
    const blk_allocator allocator = app_allocator(&self.memory);
    const blk_ts_parse_options options = {.size = sizeof(options),
        .block_bytes = 64U << 20U,
        .stack_bytes = 256U << 10U,
        .tokens_max = TOKENS_MAX,
        .steps_max = (uint64_t)steps_of_the_header() * end / 1024U};
    blk_ts_parse *parse = NULL;
    TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &options, &parse) == BLK_OK);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, self.given, 100) == BLK_TS_FULL);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_NOTHING_TO_DO);
    text_write(&self, start + 9U, start + 13U, " b");
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, self.given, 100) == BLK_TS_END);
    blk_ts_parse_destroy(parse);
    world_close(&self);
}

static void commands_of_every_kind(void) {
    static world self;
    static uint8_t values[TEXT_BYTES_MAX];
    static uint8_t expected[TEXT_BYTES_MAX];
    world_open(&self, "c", "int a;\nint b;\n", 1U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    const blk_edit write = {.text = (const uint8_t *)"int c;\n", .text_bytes = 7};
    world_edit(&self, &write, 1);
    const blk_edit nothing = {.start = 3, .end = 3};
    world_edit(&self, &nothing, 1);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    world_edit(&self, &nothing, 1);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_NOTHING_TO_DO);
    const blk_edit untold = {.start = 0, .end = 4, .text = (const uint8_t *)"/*", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &untold, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    blk_given *fresh = given_open(&self);
    blk_ts_parse *parse = parse_open(&self, 1U << 20U, 50);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, fresh, 1000) == BLK_TS_END);
    values_read(&self, self.given, values);
    values_read(&self, fresh, expected);
    TEST_CHECK(memcmp(values, expected, TEXT_BYTES_MAX) == 0);
    blk_ts_parse_destroy(parse);
    blk_given_destroy(fresh);
    world_close(&self);
}

// The writer starts, and publishes until the text of now is the one that is being parsed. Answers
// how many times it had to wait.
static uint32_t begin_at_last(world *self) {
    uint32_t busy = 0;
    while (true) {
        const blk_result begun = blk_ts_parse_begin(self->parse, self->document, 0);
        if (begun == BLK_OK || begun == BLK_NOTHING_TO_DO) return busy;
        TEST_CHECK(begun == BLK_BUSY);
        busy += 1;
        uint32_t left_out = 9;
        const blk_result given = blk_ts_parse_publish(self->parse, self->given, &left_out);
        TEST_CHECK(given == BLK_OK || given == BLK_NOTHING_TO_DO);
        if (given == BLK_NOTHING_TO_DO) (void)sched_yield();
    }
}

typedef struct runner {
    blk_ts_parse *parse;
    _Atomic uint32_t is_over;
} runner;

static void *run_always(void *context) {
    runner *self = context;
    while (atomic_load(&self->is_over) == 0) (void)blk_ts_parse_run(self->parse, 1);
    return NULL;
}

// The writer types, asks to start and publishes, and only knows what the answers tell it of the
// other thread. The preset `tsan` looks at what both of them touch.
static void another_thread_runs_meanwhile(void) {
    static uint8_t values[TEXT_BYTES_MAX];
    static uint8_t expected[TEXT_BYTES_MAX];
    static world self;
    test_random random = {.state = 9};
    world_open(&self, "c", "int go(int a) {\n    return a + 1; // one\n}\n", 8U << 20U);
    runner other = {.parse = self.parse};
    // `names.h` comes first in this file, and libc gives it the type before `pthread.h` does.
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_t thread;
    TEST_CHECK(pthread_create(&thread, NULL, run_always, &other) == 0);
    uint32_t busy = 0;
    for (uint32_t round = 0; round < 200U; round += 1) {
        // The first one starts, and the others come while the other thread has that text.
        for (uint32_t key = 0; key < 3U; key += 1) {
            random_edit(&self, &random);
            const blk_result begun = blk_ts_parse_begin(self.parse, self.document, 0);
            TEST_CHECK(begun == BLK_OK || begun == BLK_BUSY || begun == BLK_NOTHING_TO_DO);
            if (begun == BLK_BUSY) busy += 1;
        }
        busy += begin_at_last(&self);
    }
    TEST_CHECK(busy > 200U);
    atomic_store(&other.is_over, 1);
    TEST_CHECK(pthread_join(thread, NULL) == 0);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    blk_given *fresh = given_open(&self);
    blk_ts_parse *parse = parse_open(&self, 8U << 20U, TOKENS_MAX);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, fresh, 1000) == BLK_TS_END);
    values_read(&self, self.given, values);
    values_read(&self, fresh, expected);
    TEST_CHECK(memcmp(values, expected, TEXT_BYTES_MAX) == 0);
    blk_ts_parse_destroy(parse);
    blk_given_destroy(fresh);
    world_close(&self);
}

// So much was written since a text was taken that its answer is of no use. Then the ones of its
// other parts are not either, and nobody paints them.
static void an_answer_that_comes_too_late(void) {
    static char text[200000];
    static world self;
    uint32_t at = 0;
    while (at + 200U < sizeof(text)) {
        at = text_put(text, at, "int a; // ");
        (void)memset(&text[at], 'b', 100);
        at = text_put(text, at + 100U, "\n");
    }
    world_open(&self, "c", text, 32U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    while (blk_ts_parse_run(self.parse, 1000) != BLK_TS_ANSWER) {
    }
    // The tokens remember 256 changes.
    for (uint32_t index = 0; index < 300U; index += 1) {
        const blk_edit key = {.text = (const uint8_t *)" ", .text_bytes = 1};
        world_edit(&self, &key, 1);
    }
    uint32_t left_out = 0;
    TEST_CHECK(blk_ts_parse_publish(self.parse, self.given, &left_out) == BLK_INVALID);
    TEST_CHECK(blk_ts_parse_run(self.parse, 1) == BLK_TS_END);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    colours_check(&self);
    world_close(&self);
}

static blk_result language_result(const char *query, uint32_t *error_byte) {
    app_memory memory = {.allocations = 0};
    static names all;
    const blk_allocator allocator = app_allocator(&memory);
    const blk_ts_language_options options = {.size = sizeof(options),
        .query_bytes = (uint32_t)strlen(query),
        .grammar = blk_ts_grammar_json(),
        .query = query,
        .value_of = value_of_name,
        .context = &all};
    blk_ts_language *language = NULL;
    const blk_result result = blk_ts_language_create(&allocator, &options, &language, error_byte);
    if (result == BLK_OK) blk_ts_language_destroy(language);
    TEST_CHECK(memory.alive == 0);
    return result;
}

// The query of each language is one that the module knows how to read.
static void every_query(void) {
    static const struct {
        const char *name;
        const blk_ts_grammar *(*grammar)(void);
    } all[] = {{"c", blk_ts_grammar_c}, {"cpp", blk_ts_grammar_cpp}, {"go", blk_ts_grammar_go},
        {"javascript", blk_ts_grammar_javascript}, {"json", blk_ts_grammar_json},
        {"python", blk_ts_grammar_python}, {"rust", blk_ts_grammar_rust},
        {"tsx", blk_ts_grammar_tsx}, {"typescript", blk_ts_grammar_typescript},
        {"zig", blk_ts_grammar_zig}};
    static char query[QUERY_BYTES_MAX];
    static names found;
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        found.count = 0;
        const blk_ts_language_options options = {.size = sizeof(options),
            .query_bytes = query_read(all[index].name, query),
            .grammar = all[index].grammar(),
            .query = query,
            .value_of = value_of_name,
            .context = &found};
        blk_ts_language *language = NULL;
        uint32_t error_byte = 0;
        const blk_result result = blk_ts_language_create(
            &allocator, &options, &language, &error_byte);
        if (result != BLK_OK) (void)fprintf(stderr, "%s at %u\n", all[index].name, error_byte);
        TEST_CHECK(result == BLK_OK);
        TEST_CHECK(found.count > 2);
        for (uint32_t at = 0; at < found.count; at += 1) {
            // Neovim has names that are not of colours, and one of them would hide another one.
            TEST_CHECK(strcmp(found.list[at], "spell") != 0);
            TEST_CHECK(strcmp(found.list[at], "none") != 0);
        }
        blk_ts_language_destroy(language);
    }
    TEST_CHECK(memory.alive == 0);
}

// A condition over a capture that repeats holds if it does for each one of its nodes.
static void conditions_of_many_nodes(void) {
    static const char match[] = "((comment)+ @a (#match? @a \"NOTE\"))";
    static const char not_match[] = "((comment)+ @a (#not-match? @a \"NOTE\"))";
    static const char is[] = "((comment)+ @a (#eq? @a \"// a\"))";
    static const char is_not[] = "((comment)+ @a (#not-eq? @a \"// a\"))";
    static const char any_of[] = "((comment)+ @a (#any-of? @a \"// a\" \"// b\"))";
    static const char same[] = "((declaration ((init_declarator (identifier) @a (identifier) @b)"
                               " \",\"?)+) (#eq? @a @b))";
    static const char not_same[] = "((declaration ((init_declarator (identifier) @a"
                                   " (identifier) @b) \",\"?)+) (#not-eq? @a @b))";
    // One of its sides has more nodes than the other.
    static const char fewer[] = "((argument_list . (identifier) @a . (identifier)+ @b .)"
                                " (#eq? @a @b))";
    // After any of its nodes there is always an end of the list.
    static const char list[] = "((argument_list . ((identifier) @a \",\"?)+ \")\")"
                               " (#match? @a \"NOTE\"))";
    static const struct {
        const char *query;
        const char *text;
        bool is_painted;
    } rows[] = {
        {list, "int a = f(NOTE, NOTE, DONE);", false},
        {list, "int a = f(NOTE, NOTE, NOTE);", true},
        {match, "// NOTE one\n// two\n", false},
        {match, "// one\n// NOTE two\n", false},
        {match, "// NOTE one\n// NOTE two\n", true},
        {not_match, "// one\n// NOTE two\n", false},
        {not_match, "// one\n// two\n", true},
        {is, "// a\n// b\n", false},
        {is, "// a\n// a\n", true},
        {is_not, "// b\n// a\n", false},
        {is_not, "// b\n// c\n", true},
        {any_of, "// a\n// b\n// c\n", false},
        {any_of, "// a\n// b\n// a\n", true},
        {same, "int a = a, b = c;", false},
        {same, "int a = a, b = b;", true},
        {not_same, "int a = b, b = b;", false},
        {not_same, "int a = b, b = a;", true},
        {fewer, "int a = f(b, b, b);", false},
        {fewer, "int a = f(b, b);", true},
    };
    static world self;
    static uint8_t values[TEXT_BYTES_MAX];
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        world_open_query(&self, blk_ts_grammar_c(), rows[index].query,
            (uint32_t)strlen(rows[index].query), rows[index].text, 4U << 20U);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
        values_read(&self, self.given, values);
        bool is_painted = false;
        for (uint32_t at = 0; at < text_bytes_of(&self); at += 1) {
            if (values[at] != 0) is_painted = true;
        }
        if (is_painted != rows[index].is_painted) (void)fprintf(stderr, "the row %u\n", index);
        TEST_CHECK(is_painted == rows[index].is_painted);
        world_close(&self);
    }
}

// The last node of a long group decides for all of them, wherever the call pauses.
static void a_group_that_pauses(void) {
    static char text[10000];
    static uint8_t values[TEXT_BYTES_MAX];
    static world self;
    static const char query[] = "((comment)+ @a (#match? @a \"NOTE\"))";
    uint32_t bytes = 0;
    while (bytes + 32U < sizeof(text)) bytes = text_put(text, bytes, "// NOTE a\n");
    (void)text_put(text, bytes, "// DONE\n");
    for (uint32_t steps = 1; steps <= 64U; steps *= 2U) {
        world_open_query(
            &self, blk_ts_grammar_c(), query, (uint32_t)strlen(query), text, 8U << 20U);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, steps) == BLK_TS_END);
        values_read(&self, self.given, values);
        for (uint32_t at = 0; at < text_bytes_of(&self); at += 1) TEST_CHECK(values[at] == 0);
        world_close(&self);
    }
}

// The root has no parent, so what asks for one is not there, and a node inside of it has one.
static void a_pattern_with_a_parent(void) {
    static const struct {
        const char *query;
        bool is_painted;
    } rows[] = {
        {"(_ (translation_unit) @a)", false},
        {"(_ (comment) @a)", true},
        {"(translation_unit) @a", true},
    };
    static world self;
    static uint8_t values[TEXT_BYTES_MAX];
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        world_open_query(&self, blk_ts_grammar_c(), rows[index].query,
            (uint32_t)strlen(rows[index].query), "// a\n", 4U << 20U);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
        values_read(&self, self.given, values);
        TEST_CHECK((values[0] != 0) == rows[index].is_painted);
        world_close(&self);
    }
}

// What is far from the edit is read in another way inside of a node that is the same outside: `P`
// is a value once there is a `<` before it (#589).
static void a_word_that_was_a_type(void) {
    static const char text[] = "d o(I,c){\n\n\nt<P,C>);}";
    static char query[QUERY_BYTES_MAX];
    static world self;
    const uint32_t query_bytes = query_read("cpp", query);
    world_open_query(&self, blk_ts_grammar_cpp(), query, query_bytes, text, 4U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    word_is(&self, text, "P,", "type");
    text_write(&self, 3, 3, "<");
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    colours_check(&self);
    word_is(&self, "d o<(I,c){\n\n\nt<P,C>);}", "P,", "constant"); // By its capital.
    world_close(&self);
}

static const char far_match[] = "((comment)+ @comment (#match? @comment \"NOTE\"))";

// A condition looks at nodes of other lines, so a key changes the colour of those lines too.
static void a_condition_over_several_lines(void) {
    static const char call[] = "((call_expression function: (identifier) @x arguments: "
                               "(argument_list (string_literal) @string)) (#eq? @x \"sql\"))";
    // What is after the last capture of the condition is always there.
    static const char sides[] = "((assignment_expression left: (identifier) @x right: (_) @string)"
                                " (#eq? @x \"sql\"))";
    static const struct {
        const char *query;
        const char *text;
        const char *word; // Its first letters are the ones that change.
        const char *other;
    } rows[] = {
        {far_match, "// NOTE a\n// NOTE b\n// NOTE c\n", "NOTE c", "DONE"},
        {far_match, "// NOTE a\n// NOTE b\n// DONE c\n", "DONE c", "NOTE"},
        {far_match, "// DONE a\n// NOTE b\n// NOTE c\n", "DONE a", "NOTE"},
        {far_match, "// NOTE a\n\n\n// DONE b\n\n\n// NOTE c\n", "DONE b", "NOTE"},
        // One group is two now, and two are one.
        {far_match, "// NOTE a\n// NOTE b\n// DONE\n// NOTE c\n// NOTE d\n", "// DONE", "int x;"},
        {far_match, "// NOTE a\n// NOTE b\nint x;\n// NOTE c\n// DONE d\n", "int x;", "// NOTE"},
        // Nothing is left to paint where the edit was.
        {far_match, "// NOTE a\n// NOTE b\n// DONE", "// DONE", ""},
        {call, "int a = sqx(\n    \"one\");\n", "sqx", "sql"},
        {call, "int a = sql(\n    \"one\");\n", "sql", "sqx"},
        {sides, "int f() {\n  sqx =\n    1;\n}\n", "sqx", "sql"},
        {sides, "int f() {\n  sql =\n    1;\n}\n", "sql", "sqx"},
    };
    static world self;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const char *text = rows[index].text;
        world_open_query(&self, blk_ts_grammar_c(), rows[index].query,
            (uint32_t)strlen(rows[index].query), text, 4U << 20U);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
        const uint32_t start = (uint32_t)(strstr(text, rows[index].word) - text);
        const uint32_t bytes = (uint32_t)strcspn(rows[index].word, index < 4U ? " " : "");
        text_write(&self, start, start + bytes, rows[index].other);
        TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
        TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
        const bool is_good = is_as_opened(&self);
        if (!is_good) (void)fprintf(stderr, "the row %u\n", index);
        TEST_CHECK(is_good);
        world_close(&self);
    }
}

// The other node is many nodes later, so to look for it pauses many times.
static void a_condition_over_a_long_call(void) {
    static const char query[] = "((call_expression function: (identifier) @x arguments: "
                                "(argument_list (string_literal) @string .)) (#eq? @x \"sql\"))";
    static char text[9000];
    static world self;
    uint32_t at = text_put(text, 0, "int a = sqx(\n");
    while (at + 40U < sizeof(text)) at = text_put(text, at, "    b + 1,\n");
    at = text_put(text, at, "    \"one\");\n");
    text[at] = '\0';
    world_open_query(&self, blk_ts_grammar_c(), query, (uint32_t)strlen(query), text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
    text_write(&self, 10, 11, "l"); // `sql`
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
    word_is(&self, text, "\"one", "string");
    TEST_CHECK(is_as_opened(&self));
    world_close(&self);
}

// Each of its ends changes the colour of the comments beside it.
static void a_long_paste_between_two_groups(void) {
    static const char text[] = "// NOTE a\nint x;\n// NOTE b\n";
    static char pasted[9000];
    static world self;
    uint32_t at = text_put(pasted, 0, "// DONE\n");
    while (at + 40U < sizeof(pasted)) at = text_put(pasted, at, "int y;\n");
    at = text_put(pasted, at, "// DONE");
    pasted[at] = '\0';
    world_open_query(
        &self, blk_ts_grammar_c(), far_match, (uint32_t)strlen(far_match), text, 16U << 20U);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
    word_is(&self, text, "// NOTE b", "comment");
    text_write(&self, 10, 16, pasted);
    TEST_CHECK(blk_ts_parse_begin(self.parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(self.parse, self.given, 1) == BLK_TS_END);
    TEST_CHECK(is_as_opened(&self));
    world_close(&self);
}

// Lines that come and go in groups of comments, and the last colours are the ones of a new parse.
static void sessions_of_groups(void) {
    static const char *const lines[] = {
        "// NOTE a\n", "// NOTE b\n", "// NOTE c\n", "// DONE\n", "int x;\n", "\n"};
    static world self;
    test_random random = {.state = 269};
    uint32_t different = 0;
    for (uint32_t round = 0; round < SESSIONS_OF_GROUPS; round += 1) {
        world_open_query(&self, blk_ts_grammar_c(), far_match, (uint32_t)strlen(far_match),
            "// NOTE a\n// NOTE b\n// NOTE c\nint y;\n// NOTE d\n// NOTE e\n", 4U << 20U);
        for (uint32_t step = 0; step < 6U; step += 1) {
            for (uint32_t edit = test_random_next(&random) % 3U; edit > 0; edit -= 1) {
                const blk_text *text = blk_document_text(self.document);
                uint64_t start = 0;
                uint64_t end = 0;
                const uint64_t line = test_random_next(&random) % (blk_text_end(text).line + 1U);
                TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
                const bool is_new = test_random_next(&random) % 2U == 0;
                const char *with = lines[test_random_next(&random) % 6U];
                if (!is_new && end < text_bytes_of(&self)) end += 1;
                text_write(&self, (uint32_t)start, (uint32_t)(is_new ? start : end), with);
            }
            const blk_result begun = blk_ts_parse_begin(self.parse, self.document, 0);
            TEST_CHECK(begun == BLK_OK || begun == BLK_NOTHING_TO_DO);
            if (begun == BLK_OK) {
                TEST_CHECK(parse_finish(self.parse, self.given, 1U + step) == BLK_TS_END);
            }
        }
        if (!is_as_opened(&self)) different += 1;
        world_close(&self);
    }
    if (different > 0) (void)fprintf(stderr, "%u sessions are different\n", different);
    TEST_CHECK(different == 0);
}

static void what_is_wrong(void) {
    uint32_t error_byte = 0;
    TEST_CHECK(language_result("(string) @string", &error_byte) == BLK_OK);
    TEST_CHECK(language_result("(string) @string (nothing) @a", &error_byte) == BLK_INVALID);
    TEST_CHECK(error_byte == 18);
    static const char lua[] = "((string) @string (#lua-match? @string \"^a\"))";
    TEST_CHECK(language_result(lua, &error_byte) == BLK_UNSUPPORTED);
    static const char bad[] = "((string) @string (#match? @string \"(\"))";
    TEST_CHECK(language_result(bad, &error_byte) == BLK_UNSUPPORTED);
}

// How many answers there are until the end, one for each 64 KiB that is painted.
static uint32_t answers_count(world *self) {
    uint32_t answers = 0;
    TEST_CHECK(blk_ts_parse_begin(self->parse, self->document, 0) == BLK_OK);
    for (uint32_t turn = 0; turn < STEPS_MANY; turn += 1) {
        const uint32_t state = blk_ts_parse_run(self->parse, 1000);
        if (state == BLK_TS_END) return answers;
        if (state != BLK_TS_ANSWER) continue;
        answers += 1;
        uint32_t left_out = 9;
        TEST_CHECK(blk_ts_parse_publish(self->parse, self->given, &left_out) == BLK_OK);
        TEST_CHECK(left_out == 0);
    }
    TEST_CHECK(false);
    return answers;
}

// A key in a text of one long line does not paint all of it again.
static void a_long_line_is_not_painted_whole(void) {
    static char text[200000];
    static world self;
    uint32_t at = text_put(text, 0, "[");
    while (at + 400U < sizeof(text)) {
        at = text_put(text, at, "{\"a\": \"");
        for (uint32_t index = 0; index < 100; index += 1) at = text_put(text, at, "\xC3\xA9");
        at = text_put(text, at, "\"}, ");
    }
    (void)text_put(text, at, "1]");
    world_open(&self, "json", text, 32U << 20U);
    TEST_CHECK(answers_count(&self) > 2);
    const uint32_t place = (uint32_t)(strstr(&text[sizeof(text) / 2U], "a\"") - text);
    const blk_edit edit = {
        .start = place, .end = place, .text = (const uint8_t *)"b", .text_bytes = 1};
    world_edit(&self, &edit, 1);
    // One, or two if it is where a piece of 64 KiB ends.
    TEST_CHECK(answers_count(&self) <= 2);
    colours_check(&self);
    world_close(&self);
}

// A condition may look at a string or a comment that is longer than what is painted around a key,
// and then the key changes the colour of all of it.
static void a_long_node_changes_whole(void) {
    static const struct {
        const char *query;
        const char *start; // What is before and after many letters.
        const char *end;
    } rows[] = {
        {"((comment) @a (#match? @a \"^/[*][*]\"))", "int a; /*", " */ int b;"},
        {"((comment) @a (#match? @a \"[*][*]\"))", "int a; /*", " */ int b;"},
        {"((string_literal) @a (#match? @a \"[*]\"))", "int a = f(\"", "\");"},
        {"((string_literal) @a (#not-match? @a \"[*]\"))", "int a = f(\"", "\");"},
        {"((identifier) @a (#match? @a \"q\"))", "int ", ";"},
    };
    static const char *const words[] = {"*", "*", "*", "*", "q"};
    static char text[10000];
    static world self;
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        const uint32_t start = text_put(text, 0, rows[row].start);
        uint32_t end = start;
        while (end < 9000U) end = text_put(text, end, "x");
        (void)text_put(text, end, rows[row].end);
        const uint32_t places[] = {start, start + 4000U, end};
        for (uint32_t index = 0; index < 3; index += 1) {
            const uint32_t place = places[index];
            world_open_query(&self, blk_ts_grammar_c(), rows[row].query,
                (uint32_t)strlen(rows[row].query), text, 4U << 20U);
            (void)answers_count(&self);
            const blk_edit put = {
                .start = place, .end = place, .text = (const uint8_t *)words[row], .text_bytes = 1};
            world_edit(&self, &put, 1);
            (void)answers_count(&self);
            colours_check(&self);
            const blk_edit take = {.start = place, .end = place + 1U};
            world_edit(&self, &take, 1);
            (void)answers_count(&self);
            colours_check(&self);
            world_close(&self);
        }
    }
}

// Edits at random in a text of one long line, and each time the colours are the ones of a new
// parse.
static void sessions_in_a_long_line(void) {
    static const struct {
        const char *name;
        const blk_ts_grammar *(*grammar)(void);
        const char *code;
    } rows[] = {
        {"javascript", blk_ts_grammar_javascript,
            "var MAX=1,a=function(b,c){return "
            "b.d(\"e\",`f${c}`)},G=class{h(){return/i/g}};if(a)G.j=!0;"},
        {"json", blk_ts_grammar_json, "{\"a\":[1,true,\"\xC3\xA9\\n\"],\"b\":{\"c\":null}},"},
        {"c", blk_ts_grammar_c,
            "int a=MAX+f(\"b\",'c');struct d{int e;};/* g */void h(int*i){j(i[0]);}"},
        {"rust", blk_ts_grammar_rust,
            "fn a(b:&str)->Vec<u8>{let c=B::new(1);/*d*/c.e(\"f\")}struct G{h:u8}"},
    };
    static char query[QUERY_BYTES_MAX];
    static char text[6000];
    static world self;
    test_random random = {.state = 5};
    for (uint32_t round = 0; round < 8U; round += 1) {
        const uint32_t row = round % (sizeof(rows) / sizeof(rows[0]));
        uint32_t at = 0;
        while (at + 200U < sizeof(text)) at = text_put(text, at, rows[row].code);
        text[at] = '\0';
        const uint32_t query_bytes = query_read(rows[row].name, query);
        world_open_query(&self, rows[row].grammar(), query, query_bytes, text, 4U << 20U);
        (void)answers_count(&self);
        for (uint32_t step = 0; step < 4; step += 1) {
            random_edit(&self, &random);
            const blk_result begun = blk_ts_parse_begin(self.parse, self.document, 0);
            TEST_CHECK(begun == BLK_OK || begun == BLK_NOTHING_TO_DO);
            TEST_CHECK(parse_finish(self.parse, self.given, 1000) == BLK_TS_END);
            colours_check(&self);
        }
        world_close(&self);
    }
}

// The largest number in each option, as an app may write for "no limit". It is refused or it works.
static void the_largest_options(void) {
    static const char text[] = "int a;\n";
    static world self;
    world_open(&self, "c", text, 4U << 20U);
    const blk_allocator allocator = app_allocator(&self.memory);
    const blk_ts_parse_options usual = {.size = sizeof(usual),
        .block_bytes = 4U << 20U,
        .stack_bytes = 256U << 10U,
        .tokens_max = 16,
        .steps_max = 1000};
    blk_ts_parse *parse = NULL;
    for (uint32_t less = 0; less < 64; less += 1) {
        blk_ts_parse_options block = usual;
        block.block_bytes = UINT32_MAX - less;
        TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &block, &parse) == BLK_INVALID);
    }
    blk_ts_parse_options tokens = usual;
    tokens.tokens_max = UINT32_MAX;
    TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &tokens, &parse) == BLK_INVALID);
    // Zero is not "no limit" here (#302).
    blk_ts_parse_options steps = usual;
    steps.steps_max = 0;
    TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &steps, &parse) == BLK_INVALID);
    blk_ts_parse_options others = usual;
    others.stack_bytes = UINT32_MAX;
    others.steps_max = UINT64_MAX;
    TEST_CHECK(blk_ts_parse_create(&allocator, self.language, &others, &parse) == BLK_OK);
    TEST_CHECK(blk_ts_parse_begin(parse, self.document, 0) == BLK_OK);
    TEST_CHECK(parse_finish(parse, self.given, UINT32_MAX) == BLK_TS_END);
    word_is(&self, text, "int", "type");
    blk_ts_parse_destroy(parse);
    world_close(&self);
}

// It ends the process where it runs (#744).
static void a_language_before_its_parse(void) {
    static world self;
    world_open(&self, "json", "[1]", 4U << 20U);
    blk_ts_language_destroy(self.language);
}

static void a_wrong_order_stops_the_app(void) {
    TEST_CHECK_ASSERTS(a_language_before_its_parse, "bk_users_has_any");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(colours_of_c),
        TEST_CASE(a_session_is_as_a_new_one),
        TEST_CASE(where_one_answer_ends),
        TEST_CASE(a_command_that_nobody_told),
        TEST_CASE(a_text_from_two_commands_before),
        TEST_CASE(several_letters_at_once),
        TEST_CASE(a_command_of_many_changes),
        TEST_CASE(a_pattern_that_takes_too_long),
        TEST_CASE(a_longer_node_that_comes_later),
        TEST_CASE(cursors_that_are_far),
        TEST_CASE(other_line_ends_change_nothing),
        TEST_CASE(painting_stops),
        TEST_CASE(the_steps_end),
        TEST_CASE(the_steps_of_the_header_are_enough),
        TEST_CASE(a_long_text_that_never_ends_is_tried_again),
        TEST_CASE(commands_of_every_kind),
        TEST_CASE(another_thread_runs_meanwhile),
        TEST_CASE(a_text_that_does_not_fit),
        TEST_CASE(a_short_text_that_never_ends),
        TEST_CASE(an_answer_that_comes_too_late),
        TEST_CASE(every_query),
        TEST_CASE(conditions_of_many_nodes),
        TEST_CASE(a_group_that_pauses),
        TEST_CASE(a_pattern_with_a_parent),
        TEST_CASE(a_word_that_was_a_type),
        TEST_CASE(a_condition_over_several_lines),
        TEST_CASE(a_condition_over_a_long_call),
        TEST_CASE(a_long_paste_between_two_groups),
        TEST_CASE(sessions_of_groups),
        TEST_CASE(what_is_wrong),
        TEST_CASE(the_largest_options),
        TEST_CASE(a_long_line_is_not_painted_whole),
        TEST_CASE(a_long_node_changes_whole),
        TEST_CASE(sessions_in_a_long_line),
        TEST_CASE(a_wrong_order_stops_the_app),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
