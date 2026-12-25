// The tokens that an app gives to the commands and to the brackets, only with `blinky.h`. Two
// editors get the same commands, made by chance: one has the colours of Monarch, and the other one
// an app that finds the same tokens and gives them. Both write the same.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/lexer_app.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SESSIONS 300U
#define COMMANDS 40U
#define CURSORS_MAX 4U

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages;
    blk_document_colours *colours; // Or NULL: then `app` gives the tokens.
    blk_document_brackets *brackets;
    lexer_app app;
} world;

static const char *const lines[] = {"function f() {\n", "}\n", "  if (a) {\n", "/* ( a\n", " */\n",
    "x = '(';\n", "`t }\n", "\n", "    y;\n", "g([\n", "]);\n", "\"{\"\n", "a = /[(]/;\n"};
// An opening bracket goes alone: it looks at the lines after it only if all of them have colours.
static const char *const typed[] = {
    "a", " ", "\n", "\n", "{", "}", "(", ")", "'", "\"", "`", "/", "*", "[", "]", ";", "})", "'a'"};
static const char *const pasted[] = {
    "{\n x\n}", "  a\n    b\n", "}\n}\n", "if (a)\nb;\n", "\n\n", "/*\n{\n*/\n", "(\n"};

#define PICK(random, list) ((list)[test_random_next(random) % (sizeof(list) / sizeof((list)[0]))])

static void world_make(world *self, const char *text) {
    self->memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = LEXER_APP_TEXT_MAX};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS};
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = CURSORS_MAX,
        .allocator = allocator,
        .document = self->document,
        .edits_max = 256,
        .text_bytes_max = 4096,
        .undo_groups_max = 64,
        .undo_selections_max = 512,
        .line_bytes_max = 512,
        .sort_lines_max = 64,
        .find_bytes_max = 64,
        .settings = &settings};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    const blk_grammar *const grammars[] = {blk_grammar_typescript(), blk_grammar_html()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 2, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
}

typedef struct world_options {
    bool has_colours;
    bool has_brackets;
    bool is_lazy;
} world_options;

static void world_open(world *self, const char *text, const world_options *options) {
    world_make(self, text);
    const blk_allocator allocator = app_allocator(&self->memory);
    self->colours = NULL;
    self->brackets = NULL;
    if (options->has_colours) {
        const blk_document_colours_options colours = {.size = sizeof(colours),
            .command_lines = 100000,
            .allocator = allocator,
            .languages = self->languages,
            .document = self->document};
        TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
        TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    }
    if (options->has_brackets) {
        const blk_document_brackets_options brackets = {.size = sizeof(brackets),
            .allocator = allocator,
            .colours = self->colours,
            .languages = self->languages,
            .document = self->document};
        TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
        TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
    }
    if (self->colours != NULL) return;
    self->app.document = self->document;
    self->app.editor = self->editor;
    self->app.brackets = self->brackets;
    self->app.is_lazy = options->is_lazy;
    lexer_app_open(&self->app, &allocator, self->languages, 0);
}

static void world_close(world *self) {
    if (self->colours == NULL) lexer_app_close(&self->app);
    TEST_CHECK(blk_editor_brackets_set(self->editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, NULL) == BLK_OK);
    if (self->brackets != NULL) blk_document_brackets_destroy(self->brackets);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_editor_language_set(self->editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self->languages);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// What a person sees of an editor.
typedef struct seen {
    uint8_t text[LEXER_APP_TEXT_MAX + 1U];
    uint64_t text_bytes;
    blk_selection selections[CURSORS_MAX];
    uint32_t selections_count;
} seen;

static void see(const world *self, seen *what) {
    memset(what->selections, 0, sizeof(what->selections));
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, what->text, sizeof(what->text),
                   &what->text_bytes) == BLK_OK);
    what->selections_count = blk_editor_selections(self->editor, what->selections, CURSORS_MAX);
}

static void check_same(const world *a, const world *b) {
    static seen of_a;
    static seen of_b;
    see(a, &of_a);
    see(b, &of_b);
    TEST_CHECK(of_a.text_bytes == of_b.text_bytes);
    TEST_CHECK(memcmp(of_a.text, of_b.text, (size_t)of_a.text_bytes) == 0);
    TEST_CHECK(of_a.selections_count == of_b.selections_count);
    for (uint32_t index = 0; index < of_a.selections_count; index += 1) {
        TEST_CHECK(of_a.selections[index].anchor == of_b.selections[index].anchor);
        TEST_CHECK(of_a.selections[index].cursor == of_b.selections[index].cursor);
    }
}

static blk_editor_command command_of(uint32_t kind, uint32_t flags, const char *text) {
    return (blk_editor_command){.size = sizeof(blk_editor_command),
        .kind = kind,
        .flags = flags,
        .text = (const uint8_t *)text,
        .text_bytes = text == NULL ? 0 : strlen(text)};
}

static blk_editor_command command_next(test_random *random) {
    static const uint32_t others[] = {BLK_DO_DELETE_LEFT, BLK_DO_DELETE_RIGHT, BLK_DO_UNDO,
        BLK_DO_REDO, BLK_DO_TAB, BLK_DO_OUTDENT, BLK_DO_UP, BLK_DO_END, BLK_DO_LINE_COMMENT,
        BLK_DO_BLOCK_COMMENT, BLK_DO_MOVE_LINES, BLK_DO_REINDENT, BLK_DO_CUT, BLK_DO_BRACKET_JUMP};
    const uint32_t kind = test_random_next(random) % 10U;
    if (kind < 6U) return command_of(BLK_DO_TYPE, BLK_HOW_KEYBOARD, PICK(random, typed));
    if (kind < 7U) return command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, PICK(random, pasted));
    return command_of(PICK(random, others), 0, NULL);
}

// The app gives each thing that a command asks for, until it ends. How many it asked for.
static uint32_t app_do(world *self, blk_editor_command command, blk_result *result) {
    uint32_t waits = 0;
    while (true) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        *result = blk_editor_do(self->editor, &command, &answer);
        if (*result != BLK_NEEDS_TOKENS) break;
        TEST_CHECK(waits < 10000U);
        waits += 1;
        if (command.kind == BLK_DO_TYPE) {
            command.text += answer.text_done;
            command.text_bytes -= answer.text_done;
        }
        lexer_app_answer(&self->app);
        if (answer.is_open == 1) command = command_of(BLK_DO_SEQUENCE_CONTINUE, 0, NULL);
    }
    lexer_app_follow(&self->app);
    return waits;
}

static void colour_all(world *self) {
    TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
    if (self->brackets == NULL) return;
    TEST_CHECK(blk_document_brackets_run(self->brackets, UINT32_MAX) == 1);
}

// Every question about a place has the same answer with the brackets of both.
static void check_brackets(const world *a, const world *b, uint64_t place) {
    for (uint32_t how = BLK_BRACKET_BESIDE; how <= BLK_BRACKET_AROUND; how += 1) {
        blk_bracket_pair of_a = {.level = 99};
        blk_bracket_pair of_b = {.level = 99};
        const blk_result result = blk_document_brackets_pair(a->brackets, how, place, &of_a);
        TEST_CHECK(blk_document_brackets_pair(b->brackets, how, place, &of_b) == result);
        TEST_CHECK(of_a.open.start == of_b.open.start && of_a.end == of_b.end);
        TEST_CHECK(of_a.close.start == of_b.close.start && of_a.level == of_b.level);
        TEST_CHECK(of_a.is_closed == of_b.is_closed && of_a.level_same == of_b.level_same);
    }
}

static uint32_t session(uint32_t seed, const world_options *options) {
    static world colours;
    static world given;
    test_random random = {.state = seed};
    char text[512] = "";
    size_t bytes = 0;
    const uint32_t count = 3U + test_random_next(&random) % 20U;
    for (uint32_t line = 0; line < count; line += 1) {
        const char *next = PICK(&random, lines);
        memcpy(&text[bytes], next, strlen(next) + 1U);
        bytes += strlen(next);
    }
    const world_options first = {.has_colours = true, .has_brackets = options->has_brackets};
    world_open(&colours, text, &first);
    world_open(&given, text, options);
    uint32_t waits = 0;
    for (uint32_t index = 0; index < COMMANDS; index += 1) {
        const uint64_t end = blk_text_end(blk_document_text(colours.document)).byte;
        if (test_random_next(&random) % 3U == 0) {
            blk_selection places[2];
            for (uint32_t at = 0; at < 2U; at += 1) { // Every letter here is a byte.
                const uint64_t place = test_random_next(&random) % (end + 1U);
                places[at] = (blk_selection){.anchor = place, .cursor = place};
            }
            const uint32_t many = 1U + test_random_next(&random) % 2U;
            TEST_CHECK(blk_editor_select(colours.editor, places, many, NULL) == BLK_OK);
            TEST_CHECK(blk_editor_select(given.editor, places, many, NULL) == BLK_OK);
        }
        const blk_editor_command command = command_next(&random);
        colour_all(&colours);
        // `hasUnmatchedClosingBracketAfter` does not wait for the lines that have no tokens, and
        // for the brackets of the document they are plain.
        const bool needs_all = command.kind == BLK_DO_TYPE || command.kind == BLK_DO_BRACKET_JUMP;
        if (options->is_lazy && needs_all) lexer_app_show_all(&given.app);
        if (options->has_brackets && (needs_all || !options->is_lazy)) {
            TEST_CHECK(blk_document_brackets_run(given.brackets, UINT32_MAX) == 1);
            check_brackets(&colours, &given, test_random_next(&random) % (end + 1U));
        }
        blk_result result = BLK_OK;
        waits += app_do(&given, command, &result);
        TEST_CHECK(blk_editor_do(colours.editor, &command, NULL) == result);
        check_same(&colours, &given);
        if (end > LEXER_APP_TEXT_MAX / 4U) break;
    }
    world_close(&given);
    world_close(&colours);
    return waits;
}

// With BLINKY_TEST_PART, as `1/4`, only a part of the sessions, so that several run at the same
// time.
static void sessions(const world_options *options) {
    const char *asked = getenv("BLINKY_TEST_PART");
    uint32_t part = 0;
    uint32_t parts = 1;
    if (asked != NULL) {
        TEST_CHECK(asked[0] >= '0' && asked[1] == '/' && asked[0] < asked[2] && asked[2] <= '9');
        part = (uint32_t)(asked[0] - '0');
        parts = (uint32_t)(asked[2] - '0');
    }
    uint32_t waits = 0;
    uint32_t played = 0;
    for (uint32_t seed = 1; seed <= SESSIONS; seed += 1) {
        if (seed % parts != part) continue;
        waits += session(seed, options);
        played += 1;
    }
    TEST_CHECK(played >= SESSIONS / parts);
    TEST_CHECK(waits > played); // They got to the code that waits.
}

static void the_same_keys_write_the_same(void) {
    sessions(&(world_options){.is_lazy = false});
}

static void also_line_by_line(void) {
    sessions(&(world_options){.is_lazy = true});
}

static void also_with_the_brackets(void) {
    sessions(&(world_options){.has_brackets = true});
}

static void also_with_the_brackets_line_by_line(void) {
    sessions(&(world_options){.has_brackets = true, .is_lazy = true});
}

// One line and one token, by hand.
typedef struct small {
    blk_code_token tokens[3];
    uint32_t line_first[4];
    blk_code_inserted inserted[1];
    blk_code_tokens all;
} small;

static uint64_t version_of(const world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

// Each one of three lines has one token of plain code.
static void small_make(small *self, uint64_t version) {
    const blk_code_token plain = {.language = BLK_LANGUAGE_OF_TEXT, .has_brackets = 1};
    *self = (small){.tokens = {plain, plain, plain}, .line_first = {0, 1, 2, 3}};
    self->all = (blk_code_tokens){.size = sizeof(blk_code_tokens),
        .lines_count = 3,
        .version = version,
        .tokens = self->tokens,
        .line_first = self->line_first,
        .inserted = self->inserted,
        .tokens_count = 3};
}

static void type_at(world *self, uint64_t place, const char *text, blk_result expected) {
    const blk_selection one = {.anchor = place, .cursor = place};
    TEST_CHECK(blk_editor_select(self->editor, &one, 1, NULL) == BLK_OK);
    const blk_editor_command type = command_of(BLK_DO_TYPE, BLK_HOW_KEYBOARD, text);
    TEST_CHECK(blk_editor_do(self->editor, &type, NULL) == expected);
}

static uint64_t size_of(const world *self) {
    return blk_text_end(blk_document_text(self->document)).byte;
}

static void a_line_that_is_not_ready(void) {
    static world self;
    static small said;
    world_make(&self, "a\n\nb");
    self.colours = NULL;
    self.brackets = NULL;
    blk_code_need need = {.size = sizeof(need)};
    TEST_CHECK(blk_editor_tokens_need(self.editor, &need) == BLK_NOTHING_TO_DO);
    small_make(&said, version_of(&self));
    said.line_first[2] = 1; // The line in the middle has none.
    said.line_first[3] = 2;
    said.tokens[1].kind = BLK_CODE_COMMENT;
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_OK);
    type_at(&self, 2, "'", BLK_NEEDS_TOKENS);
    TEST_CHECK(size_of(&self) == 4);
    need.size = 1;
    TEST_CHECK(blk_editor_tokens_need(self.editor, &need) == BLK_INVALID);
    need.size = sizeof(need);
    TEST_CHECK(blk_editor_tokens_need(self.editor, &need) == BLK_OK);
    TEST_CHECK(need.line == 1 && need.letter == 0 && need.column == 0);
    // In a comment a quote does not close.
    type_at(&self, 3, "'", BLK_OK);
    TEST_CHECK(size_of(&self) == 5);
    // The text changed: no line is ready, and nobody asked for anything of it.
    TEST_CHECK(blk_editor_tokens_need(self.editor, &need) == BLK_NOTHING_TO_DO);
    type_at(&self, 2, "'", BLK_NEEDS_TOKENS);
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_INVALID);
    // Without tokens of anybody all of it is plain code.
    TEST_CHECK(blk_editor_tokens_set(self.editor, NULL) == BLK_OK);
    type_at(&self, 2, "'", BLK_OK);
    TEST_CHECK(size_of(&self) == 7);
    TEST_CHECK(blk_editor_language_set(self.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self.languages);
    blk_editor_destroy(self.editor);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
}

// The editor and the brackets refuse the same, and go on with what they had.
static void refused(world *self, const blk_code_tokens *tokens) {
    TEST_CHECK(blk_editor_tokens_set(self->editor, tokens) == BLK_INVALID);
    TEST_CHECK(blk_document_brackets_tokens_set(self->brackets, tokens, 0, 3) == BLK_INVALID);
}

// Each token starts at a letter of its line, or at its end, and the first one at zero (#158). A
// lexer that counts in units of UTF-16, or that says nothing of the blanks, gets it wrong.
static void where_a_token_starts_is_checked(void) {
    static const struct {
        uint32_t line;
        uint32_t starts[2];
        bool is_good;
    } tries[] = {{0, {0, 4}, true}, {0, {0, 6}, true}, {0, {0, 10}, true}, {0, {0, 5}, false},
        {0, {0, 11}, false}, {0, {0, 500000000}, false}, {1, {0, 4}, true}, {1, {4, 5}, false},
        {1, {0, 9}, false}, {2, {0, 0}, true}, {2, {0, 1}, false}};
    static world self;
    world_open(&self, "/<b>\xC3\xA9</b>\n    a();\n", &(world_options){.has_brackets = true});
    for (uint32_t index = 0; index < sizeof(tries) / sizeof(tries[0]); index += 1) {
        blk_code_token tokens[4] = {{.language = BLK_LANGUAGE_OF_TEXT, .has_brackets = 1}};
        uint32_t line_first[4] = {0};
        uint32_t count = 0;
        for (uint32_t line = 0; line < 3U; line += 1) {
            const bool is_it = line == tries[index].line;
            for (uint32_t at = 0; at < (is_it ? 2U : 1U); at += 1) {
                tokens[count] = tokens[0];
                tokens[count].start = is_it ? tries[index].starts[at] : 0;
                count += 1;
            }
            line_first[line + 1U] = count;
        }
        const blk_code_tokens said = {.size = sizeof(said),
            .lines_count = 3,
            .version = version_of(&self),
            .tokens = tokens,
            .line_first = line_first,
            .tokens_count = count};
        const blk_result wanted = tries[index].is_good ? BLK_OK : BLK_INVALID;
        TEST_CHECK(blk_editor_tokens_set(self.editor, &said) == wanted);
        TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, &said, 0, 3) == wanted);
    }
    // The arrays of the test go away before the objects do.
    TEST_CHECK(blk_editor_tokens_set(self.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, NULL, 0, 3) == BLK_OK);
    world_close(&self);
}

static void what_is_out_of_its_place_is_refused(void) {
    static world self;
    static small said;
    world_open(&self, "(\n'('\n)", &(world_options){.has_brackets = true});
    const uint64_t version = version_of(&self);
    small_make(&said, version);
    said.all.size -= 1U;
    refused(&self, &said.all);
    small_make(&said, version + 1U);
    refused(&self, &said.all);
    small_make(&said, version);
    said.all.lines_count = 4;
    refused(&self, &said.all);
    small_make(&said, version);
    said.all.tokens_count = 2;
    refused(&self, &said.all);
    small_make(&said, version);
    said.line_first[1] = 3;
    refused(&self, &said.all);
    small_make(&said, version);
    said.all.tokens = NULL;
    refused(&self, &said.all);
    small_make(&said, version);
    said.all.line_first = NULL;
    refused(&self, &said.all);
    small_make(&said, version);
    said.tokens[2].kind = BLK_CODE_REGEX + 1U;
    refused(&self, &said.all);
    small_make(&said, version);
    said.tokens[2].language = 2; // There are two.
    refused(&self, &said.all);
    small_make(&said, version);
    said.tokens[2].reserved = 1;
    refused(&self, &said.all);
    small_make(&said, version);
    said.line_first[1] = 2; // Two in the first line, and the second one starts before.
    said.line_first[2] = 2;
    said.tokens[0].start = 1;
    refused(&self, &said.all);
    small_make(&said, version);
    said.all.inserted_count = 1; // Without a letter.
    refused(&self, &said.all);
    said.inserted[0].letter = 'a';
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_OK);
    said.all.inserted = NULL;
    refused(&self, &said.all);
    small_make(&said, version);
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, &said.all, 2, 1) == BLK_INVALID);
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, &said.all, 0, 4) == BLK_INVALID);
    said.tokens[1].language = 1;
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, &said.all, 3, 3) == BLK_OK);
    world_close(&self);
}

// The numbers of the languages are of the ones that the editor had.
static void another_language_leaves_them_not_ready(void) {
    static world self;
    static small said;
    world_open(&self, "a\n\nb", &(world_options){.is_lazy = false});
    small_make(&said, version_of(&self));
    said.tokens[1].language = 1;
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self.editor, self.languages, 1) == BLK_OK);
    type_at(&self, 2, "'", BLK_NEEDS_TOKENS);
    TEST_CHECK(blk_editor_language_set(self.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_INVALID);
    said.tokens[1].language = BLK_LANGUAGE_OF_TEXT;
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self.editor, self.languages, 0) == BLK_OK);
    world_close(&self);
}

static blk_document_brackets_info info_of(const world *self) {
    blk_document_brackets_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_brackets_info_get(self->brackets, &info) == BLK_OK);
    return info;
}

static void the_brackets_of_a_text(void) {
    static world self;
    static small said;
    world_open(&self, "(\n'('\n)", &(world_options){.has_brackets = true});
    TEST_CHECK(blk_document_brackets_run(self.brackets, 10) == 1);
    blk_bracket_pair pair;
    TEST_CHECK(blk_document_brackets_pair(self.brackets, BLK_BRACKET_BESIDE, 6, &pair) == BLK_OK);
    TEST_CHECK(pair.open.start == 0 && pair.level == 0);
    // Only the line that it says has others.
    small_make(&said, version_of(&self));
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, &said.all, 1, 2) == BLK_OK);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, BLK_BRACKET_BESIDE, 6, &pair) == BLK_OK);
    TEST_CHECK(pair.open.start == 3);
    // Nothing is painted again while an edit waits for its tokens.
    const blk_edit edit = {.start = 0, .end = 0, .text = (const uint8_t *)"[", .text_bytes = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_document_brackets_run(self.brackets, 10) == 0);
    const uint64_t version = info_of(&self).version;
    TEST_CHECK(blk_document_brackets_run(self.brackets, 10) == 0);
    TEST_CHECK(info_of(&self).version == version);
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, NULL, 0, 0) == BLK_OK);
    TEST_CHECK(blk_document_brackets_run(self.brackets, 10) == 1);
    TEST_CHECK(info_of(&self).lines_known == 3);
    world_close(&self);
}

// Colours say it already.
static void brackets_with_colours_take_none(void) {
    static world self;
    static small said;
    world_open(&self, "(\n\n)", &(world_options){.has_colours = true, .has_brackets = true});
    small_make(&said, version_of(&self));
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, &said.all, 0, 3) == BLK_INVALID);
    TEST_CHECK(blk_document_brackets_tokens_set(self.brackets, NULL, 0, 0) == BLK_INVALID);
    // The editor changes one for the other.
    TEST_CHECK(blk_editor_tokens_set(self.editor, &said.all) == BLK_OK);
    type_at(&self, 2, "'", BLK_NEEDS_TOKENS);
    TEST_CHECK(blk_editor_colours_set(self.editor, self.colours) == BLK_OK);
    type_at(&self, 2, "'", BLK_OK);
    TEST_CHECK(size_of(&self) == 6);
    world_close(&self);
}

// Many lines that get tokens at once are read in steps.
static void many_lines_at_once(void) {
    enum { LINES = 3000 };
    static world self;
    static char text[(2U * LINES) + 1U];
    for (uint32_t at = 0; at < 2U * LINES; at += 1) text[at] = "(\n"[at % 2U];
    world_open(&self, text, &(world_options){.has_brackets = true, .is_lazy = true});
    TEST_CHECK(blk_document_brackets_run(self.brackets, UINT32_MAX) == 1);
    lexer_app_show_all(&self.app);
    blk_bracket_pair pair;
    (void)blk_document_brackets_pair(self.brackets, BLK_BRACKET_BESIDE, 0, &pair);
    TEST_CHECK(info_of(&self).lines_known < 1100U);
    TEST_CHECK(blk_document_brackets_run(self.brackets, UINT32_MAX) == 1);
    TEST_CHECK(info_of(&self).lines_known == LINES + 1U);
    world_close(&self);
}

// The letters before the one that waits go to the other name at once, which is before the cursor.
// What it asks for is about the text as it is then.
static void linked_ranges_move_what_is_needed(void) {
    static world self;
    world_open(&self, "a = a;\n", &(world_options){.is_lazy = true});
    const blk_range ranges[] = {{.start = 0, .end = 1}, {.start = 4, .end = 5}};
    const blk_selection end = {.anchor = 5, .cursor = 5};
    TEST_CHECK(blk_editor_select(self.editor, &end, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_link(self.editor, ranges, 2, NULL, NULL) == BLK_OK);
    lexer_app_follow(&self.app);
    blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"b(",
        .text_bytes = 2};
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(self.editor, &command, &answer) == BLK_NEEDS_TOKENS);
    TEST_CHECK(answer.text_done == 1);
    blk_code_need need = {.size = sizeof(need)};
    TEST_CHECK(blk_editor_tokens_need(self.editor, &need) == BLK_OK);
    TEST_CHECK(need.line == 0 && need.column == 0 && need.letter == 0);
    static seen now;
    see(&self, &now);
    TEST_CHECK(now.text_bytes == 9);
    TEST_CHECK(memcmp(now.text, "ab = ab;\n", 9) == 0);
    command.text = (const uint8_t *)"c";
    command.text_bytes = 1;
    TEST_CHECK(blk_editor_do(self.editor, &command, &answer) == BLK_OK);
    see(&self, &now);
    TEST_CHECK(now.text_bytes == 11);
    TEST_CHECK(memcmp(now.text, "abc = abc;\n", 11) == 0);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_same_keys_write_the_same),
        TEST_CASE(also_line_by_line), TEST_CASE(also_with_the_brackets),
        TEST_CASE(also_with_the_brackets_line_by_line), TEST_CASE(a_line_that_is_not_ready),
        TEST_CASE(where_a_token_starts_is_checked), TEST_CASE(what_is_out_of_its_place_is_refused),
        TEST_CASE(another_language_leaves_them_not_ready), TEST_CASE(the_brackets_of_a_text),
        TEST_CASE(brackets_with_colours_take_none), TEST_CASE(many_lines_at_once),
        TEST_CASE(linked_ranges_move_what_is_needed)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
