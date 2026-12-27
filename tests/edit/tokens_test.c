// The tokens that commands read (D15), and what a command does when they are not ready: it changes
// nothing, says what it needs, and once it has it writes what it writes with every token ready.
#include "edit/tokens.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/closing.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 8192U

// A token starts at its byte and holds the ones up to the next. A byte before the line is in the
// first one, as `findTokenIndexAtOffset(-1)`.
static void a_token_holds_the_bytes_up_to_the_next(void) {
    const bk_token line[3] = {
        {.start = 0, .kind = BK_CODE_PLAIN},
        {.start = 4, .kind = BK_CODE_STRING},
        {.start = 9, .kind = BK_CODE_PLAIN},
    };
    TEST_CHECK(bk_tokens_at(line, 3, -1) == 0);
    TEST_CHECK(bk_tokens_at(line, 3, 0) == 0);
    TEST_CHECK(bk_tokens_at(line, 3, 3) == 0);
    TEST_CHECK(bk_tokens_at(line, 3, 4) == 1);
    TEST_CHECK(bk_tokens_at(line, 3, 8) == 1);
    TEST_CHECK(bk_tokens_at(line, 3, 9) == 2);
    TEST_CHECK(bk_tokens_at(line, 3, 100) == 2);
    TEST_CHECK(bk_tokens_at(line, 1, 100) == 0);
}

// Given tokens are of one version, and of the lines that they have: a line with none is not
// coloured yet.
static void given_tokens_are_of_one_version(void) {
    const bk_token all[2] = {{.start = 0}, {.start = 2, .kind = BK_CODE_COMMENT}};
    const uint32_t first[3] = {0, 2, 2};
    const bk_tokens_inserted inserted = {
        .need = {.line = 1, .column = 0, .letter = '0'}, .kind = BK_CODE_STRING};
    const bk_tokens tokens = {.source = BK_TOKENS_GIVEN,
        .version = 7,
        .tokens = all,
        .line_first = first,
        .lines_count = 2,
        .inserted = &inserted,
        .inserted_count = 1};
    const bk_token *line = NULL;
    uint32_t count = 0;
    TEST_CHECK(bk_tokens_line(&tokens, 7, 0, &line, &count) && count == 2 && line == all);
    TEST_CHECK(!bk_tokens_line(&tokens, 7, 1, &line, &count));
    TEST_CHECK(!bk_tokens_line(&tokens, 7, 2, &line, &count));
    TEST_CHECK(!bk_tokens_line(&tokens, 8, 0, &line, &count));
    uint32_t kind = BK_CODE_PLAIN;
    bk_tokens_need need = {.line = 1, .column = 0, .letter = '0'};
    TEST_CHECK(bk_tokens_inserting(&tokens, 7, &need, &kind) && kind == BK_CODE_STRING);
    TEST_CHECK(!bk_tokens_inserting(&tokens, 8, &need, &kind));
    need.letter = 'a';
    TEST_CHECK(!bk_tokens_inserting(&tokens, 7, &need, &kind));
    const bk_tokens none = {.source = BK_TOKENS_NONE};
    TEST_CHECK(bk_tokens_line(&none, 9, 40, &line, &count) && count == 0);
    TEST_CHECK(bk_tokens_inserting(&none, 9, &need, &kind) && kind == BK_CODE_PLAIN);
}

typedef struct world {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
    bk_token line_tokens[4];
    uint32_t line_first[3];
    bk_tokens_inserted inserted;
} world;

// An editor of TypeScript, whose `'` does not close in strings and comments.
static void world_open(world *self, const char *chars) {
    self->memory = (app_memory){.allocations = 0};
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    self->document = app_document(&self->memory, chars, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 4,
        .edits_max = 16,
        .text_bytes_max = 64,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 64,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 8,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 4,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .auto_indent = BK_LEVEL_FULL}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    const bk_name name = {.text = (const uint8_t *)"typescript", .size = 10};
    const uint32_t language = bk_languages_find(self->languages, name);
    TEST_CHECK(language != BK_INDEX_NONE);
    bk_editor_language(&self->editor, self->languages, language);
    // The pair that these tests type.
    const bk_language *rules = &self->languages->languages[language];
    bool is_kept_out = false;
    for (uint32_t index = 0; index < rules->pairs_count; index += 1) {
        const bk_pair *pair = &rules->pairs[index];
        const bk_name open = bk_names_at(&self->languages->names, pair->open);
        const bool is_quote = open.size == 1 && open.text[0] == '\'';
        if (pair->kind == BK_PAIR_CLOSING && is_quote) {
            is_kept_out = (pair->not_in & BK_PAIR_NOT_IN_STRING) != 0;
        }
    }
    TEST_CHECK(is_kept_out);
    self->editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN};
}

static void world_close(world *self) {
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

// The one line has these tokens, as the text is now.
static void world_tokens(world *self, const bk_token *tokens, uint32_t count) {
    TEST_CHECK(count <= 4U);
    for (uint32_t index = 0; index < count; index += 1) self->line_tokens[index] = tokens[index];
    self->line_first[0] = 0;
    self->line_first[1] = count;
    self->editor.tokens.version = self->document->version;
    self->editor.tokens.tokens = self->line_tokens;
    self->editor.tokens.line_first = self->line_first;
    self->editor.tokens.lines_count = 1;
}

static void world_inserted(world *self, uint32_t column, uint32_t kind) {
    self->inserted = (bk_tokens_inserted){
        .need = {.line = 0, .column = column, .letter = '0'}, .kind = kind};
    self->editor.tokens.inserted = &self->inserted;
    self->editor.tokens.inserted_count = 1;
}

static bk_done world_type(world *self, const char *chars, bool is_without_tokens) {
    const bk_do command = {.kind = BK_DO_TYPE,
        .text = (const uint8_t *)chars,
        .text_bytes = (uint32_t)strlen(chars),
        .is_keyboard = true,
        .is_without_tokens = is_without_tokens};
    return bk_editor_do(&self->editor, &command);
}

static void world_check(world *self, const char *expected, uint32_t column) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
    const bk_selection selection = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(selection.place.column == column);
}

static void world_end(world *self, uint32_t column) {
    const bk_selection selection = {
        .anchor = {.line = {0}, .column = column}, .place = {.line = {0}, .column = column}};
    (void)bk_editor_select(&self->editor, &selection, 1);
}

// A quote asks for the tokens of its line, and then for the kind of a neutral letter there; each
// time nothing changes. Then it closes, as it does with every token ready.
static void a_quote_asks_and_then_closes(void) {
    world self;
    world_open(&self, "a = ");
    world_end(&self, 4);
    const uint64_t version = self.document->version;
    bk_done done = world_type(&self, "'", false);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS);
    TEST_CHECK(done.need.line == 0 && done.need.letter == 0);
    TEST_CHECK(self.document->version == version);
    world_check(&self, "a = ", 4);
    const bk_token plain = {.start = 0, .kind = BK_CODE_PLAIN};
    world_tokens(&self, &plain, 1);
    done = world_type(&self, "'", false);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS);
    TEST_CHECK(done.need.line == 0 && done.need.column == 4 && done.need.letter == '0');
    TEST_CHECK(self.document->version == version);
    world_inserted(&self, 4, BK_CODE_PLAIN);
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    world_check(&self, "a = ''", 5);
    world_close(&self);
}

// Inside a string, and where a neutral letter would be in one, the quote does not close.
static void a_quote_in_a_string_does_not_close(void) {
    world self;
    world_open(&self, "a = '");
    world_end(&self, 5);
    const bk_token string[2] = {{.start = 0}, {.start = 4, .kind = BK_CODE_STRING}};
    world_tokens(&self, string, 2);
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    world_check(&self, "a = ''", 6);
    world_close(&self);
    world_open(&self, "a = ");
    world_end(&self, 4);
    const bk_token plain = {.start = 0, .kind = BK_CODE_PLAIN};
    world_tokens(&self, &plain, 1);
    world_inserted(&self, 4, BK_CODE_STRING);
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    world_check(&self, "a = '", 5);
    world_close(&self);
}

// The pair does not close at the first cursor, which is in a string, so nobody waits for what the
// other one needs, though it is before it in the text.
static void only_the_first_cursor_is_asked_if_it_does_not_close(void) {
    world self;
    world_open(&self, "a   '");
    const bk_selection selections[2] = {{.anchor = {.column = 5}, .place = {.column = 5}},
        {.anchor = {.column = 2}, .place = {.column = 2}}};
    TEST_CHECK(bk_editor_select(&self.editor, selections, 2).result == BK_OK);
    const bk_token string[2] = {{.start = 0}, {.start = 4, .kind = BK_CODE_STRING}};
    world_tokens(&self, string, 2);
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    world_check(&self, "a '  ''", 7);
    world_close(&self);
    // Here it would close at the first one, and the letter before the other one says that it does
    // not: nobody waits for any token.
    world_open(&self, "a   ");
    const bk_selection others[2] = {{.anchor = {.column = 3}, .place = {.column = 3}},
        {.anchor = {.column = 1}, .place = {.column = 1}}};
    TEST_CHECK(bk_editor_select(&self.editor, others, 2).result == BK_OK);
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    world_check(&self, "a'  ' ", 5);
    world_close(&self);
}

// Without tokens, nothing is asked, and what wanted them is left out, as Monaco leaves it out on a
// line that it would not colour: the quote does not close.
static void without_tokens_what_wanted_them_is_left_out(void) {
    world self;
    world_open(&self, "a = ");
    world_end(&self, 4);
    TEST_CHECK(world_type(&self, "'", true).result == BK_OK);
    world_check(&self, "a = '", 5);
    world_close(&self);
}

// Typed on the keyboard, each letter is a command: the ones before the letter that needs tokens
// went in, and the answer says how many bytes.
static void the_letters_before_went_in(void) {
    world self;
    world_open(&self, "");
    const bk_done done = world_type(&self, "a = '", false);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS);
    TEST_CHECK(done.text_done == 4);
    world_check(&self, "a = ", 4);
    world_close(&self);
}

// A comment reads the language of the token at the start of each line it starts on: until it has
// those tokens, it changes nothing, not even the group of undo.
static void a_comment_waits_for_its_tokens(void) {
    world self;
    world_open(&self, "a = 1");
    TEST_CHECK(world_type(&self, "x", true).result == BK_OK);
    const uint32_t content = self.document->content;
    const bool was_open = bk_document_group_is_open(self.document);
    const bk_do comment = {.kind = BK_DO_LINE_COMMENT, .comment_way = BK_COMMENT_TOGGLE};
    bk_done done = bk_editor_do(&self.editor, &comment);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS && done.need.line == 0);
    TEST_CHECK(self.document->content == content);
    TEST_CHECK(bk_document_group_is_open(self.document) == was_open);
    const bk_token plain = {.start = 0, .language = BK_INDEX_NONE, .kind = BK_CODE_PLAIN};
    world_tokens(&self, &plain, 1);
    done = bk_editor_do(&self.editor, &comment);
    TEST_CHECK(done.result == BK_OK);
    world_check(&self, "//xa = 1", 3);
    world_close(&self);
}

// The text of two lines, each with its tokens.
static void world_lines(world *self, const bk_token *first, const bk_token *second) {
    self->line_tokens[0] = *first;
    self->line_tokens[1] = *second;
    self->line_first[0] = 0;
    self->line_first[1] = 1;
    self->line_first[2] = 2;
    self->editor.tokens.version = self->document->version;
    self->editor.tokens.tokens = self->line_tokens;
    self->editor.tokens.line_first = self->line_first;
    self->editor.tokens.lines_count = 2;
}

// A closing bracket typed goes to the indentation of the line of its open one, which only counts
// in plain tokens: one in a string opens nothing.
static void an_electric_bracket_reads_tokens(void) {
    const bk_token plain = {
        .start = 0, .language = BK_INDEX_NONE, .kind = BK_CODE_PLAIN, .has_brackets = true};
    const bk_token string = {
        .start = 0, .language = BK_INDEX_NONE, .kind = BK_CODE_STRING, .has_brackets = true};
    world self;
    world_open(&self, "{\n    ");
    const bk_selection end = {
        .anchor = {.line = {1}, .column = 4}, .place = {.line = {1}, .column = 4}};
    (void)bk_editor_select(&self.editor, &end, 1);
    const uint32_t content = self.document->content;
    bk_done done = world_type(&self, "}", false);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS && done.need.line == 0 && done.need.letter == 0);
    TEST_CHECK(self.document->content == content);
    world_lines(&self, &string, &plain);
    TEST_CHECK(world_type(&self, "}", false).result == BK_OK);
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, "{\n    }");
    world_close(&self);
    world_open(&self, "{\n    ");
    (void)bk_editor_select(&self.editor, &end, 1);
    world_lines(&self, &plain, &plain);
    TEST_CHECK(world_type(&self, "}", false).result == BK_OK);
    const bk_reader moved = bk_document_reader(self.document);
    app_text_check(&moved, "{\n}");
    world_close(&self);
    // Inside of a string it is not electric.
    world_open(&self, "{\n    ");
    (void)bk_editor_select(&self.editor, &end, 1);
    world_lines(&self, &plain, &string);
    TEST_CHECK(world_type(&self, "}", false).result == BK_OK);
    const bk_reader kept = bk_document_reader(self.document);
    app_text_check(&kept, "{\n    }");
    world_close(&self);
}

static bk_done world_enter(world *self, bool is_without_tokens) {
    return world_type(self, "\n", is_without_tokens);
}

// Enter asks for the tokens of its line before it changes anything, the group of undo too. Without
// them it keeps the indentation of the line, as Monaco on a line that it would not colour.
static void enter_waits_for_its_line(void) {
    world self;
    world_open(&self, "  a = {");
    world_end(&self, 7);
    TEST_CHECK(world_type(&self, " ", true).result == BK_OK);
    const uint32_t content = self.document->content;
    const bool was_open = bk_document_group_is_open(self.document);
    const bk_done done = world_enter(&self, false);
    TEST_CHECK(done.result == BK_NEEDS_TOKENS && done.need.line == 0 && done.need.letter == 0);
    TEST_CHECK(self.document->content == content);
    TEST_CHECK(bk_document_group_is_open(self.document) == was_open);
    TEST_CHECK(world_enter(&self, true).result == BK_OK);
    world_check(&self, "  a = { \n  ", 2);
    world_close(&self);
}

// `IndentationLineProcessor`: the rules of the language read a line without the brackets of its
// strings, comments and regular expressions. A bracket that a string has indents nothing.
static void a_bracket_in_a_string_indents_nothing(void) {
    const bk_token plain = {.start = 0, .language = BK_INDEX_NONE, .kind = BK_CODE_PLAIN};
    const bk_token string[2] = {plain, {.start = 4, .kind = BK_CODE_STRING}};
    world self;
    world_open(&self, "a = {");
    world_end(&self, 5);
    world_tokens(&self, string, 2);
    TEST_CHECK(world_enter(&self, false).result == BK_OK);
    world_check(&self, "a = {\n", 0);
    world_close(&self);
    world_open(&self, "a = {");
    world_end(&self, 5);
    world_tokens(&self, &plain, 1);
    TEST_CHECK(world_enter(&self, false).result == BK_OK);
    world_check(&self, "a = {\n    ", 4);
    world_close(&self);
}

// With the line colours of the document, a command colours the lines up to its own, as many as it
// may. When that is not enough it changes nothing; the app colours more, and it goes on as it would
// have with every line ready. A quote inside a comment that the colours find does not close.
static void the_line_colours_colour_inside_a_command(void) {
    static char text[4096];
    static const char line_text[] = "a = 1;\n";
    uint32_t at = 0;
    for (uint32_t line = 0; line < 300; line += 1) {
        for (uint32_t index = 0; index < 7U; index += 1) text[at + index] = line_text[index];
        at += 7;
    }
    static const char last[] = "b = ";
    for (uint32_t index = 0; index < sizeof(last); index += 1) text[at + index] = last[index];
    world self;
    world_open(&self, text);
    const bk_colours_limits limits = {.lines_max = 400, .tokens_max = 64, .command_lines = 100};
    bk_arena arena = bk_arena_measure();
    (void)bk_colours_create(&arena, self.languages, &limits);
    const uint64_t bytes = arena.used_bytes;
    void *place = aligned_alloc(64, (size_t)((bytes + 63U) / 64U * 64U));
    TEST_CHECK(place != NULL);
    arena = bk_arena_open(place, bytes);
    bk_colours colours = bk_colours_create(&arena, self.languages, &limits);
    bk_arena_seal(&arena);
    bk_colours_open(&colours, self.document, self.editor.language);
    self.editor.tokens = (bk_tokens){.source = BK_TOKENS_COLOURS, .colours = &colours};
    const bk_selection end = {
        .anchor = {.line = {300}, .column = 4}, .place = {.line = {300}, .column = 4}};
    (void)bk_editor_select(&self.editor, &end, 1);
    const uint32_t content = self.document->content;
    // Each call colours 100 more lines.
    for (uint32_t round = 0; round < 2; round += 1) {
        const bk_done done = world_type(&self, "'", false);
        TEST_CHECK(done.result == BK_NEEDS_TOKENS && done.need.line == 300);
        TEST_CHECK(self.document->content == content);
    }
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    const bk_selection after = bk_cursor_selection(&self.editor.cursors.cursors[0]);
    TEST_CHECK(after.place.column == 5);
    const bk_reader reader = bk_document_reader(self.document);
    TEST_CHECK(bk_line_end(&reader, (bk_line){300}).of[BK_SUM_BYTES] -
                   bk_line_start(&reader, (bk_line){300}).of[BK_SUM_BYTES] ==
               6);
    const blk_edit comment = {.start = 0, .end = 0, .text = (const uint8_t *)"/*", .text_bytes = 2};
    const bk_edit_batch batch = {.edits = &comment, .count = 1, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self.document, &batch, &answer) == BK_OK);
    uint32_t lines = 1000;
    TEST_CHECK(bk_colours_run(&colours, &lines));
    const bk_selection above = {
        .anchor = {.line = {299}, .column = 6}, .place = {.line = {299}, .column = 6}};
    (void)bk_editor_select(&self.editor, &above, 1);
    TEST_CHECK(world_type(&self, "'", false).result == BK_OK);
    const bk_reader commented = bk_document_reader(self.document);
    TEST_CHECK(bk_line_end(&commented, (bk_line){299}).of[BK_SUM_BYTES] -
                   bk_line_start(&commented, (bk_line){299}).of[BK_SUM_BYTES] ==
               7);
    self.editor.tokens = (bk_tokens){.source = BK_TOKENS_NONE};
    bk_memory_allow(place, bytes);
    free(place);
    world_close(&self);
}

static bk_pair *world_pair(world *self, char letter) {
    bk_language *rules = &self->languages->languages[self->editor.language];
    for (uint32_t index = 0; index < rules->pairs_count; index += 1) {
        bk_pair *pair = &rules->pairs[index];
        const bk_name open = bk_names_at(&self->languages->names, pair->open);
        const bool is_it = open.size == 1 && open.text[0] == (uint8_t)letter;
        if (pair->kind == BK_PAIR_CLOSING && is_it) return pair;
    }
    TEST_CHECK(false);
    return NULL;
}

// The tests of `notIn` of `StandardAutoClosingPairConditional`: each set of kinds, in each kind.
static void a_pair_closes_out_of_its_kinds(void) {
    static const struct {
        uint32_t kind;
        uint32_t flag;
    } kinds[] = {{BK_CODE_PLAIN, 0}, {BK_CODE_COMMENT, BK_PAIR_NOT_IN_COMMENT},
        {BK_CODE_STRING, BK_PAIR_NOT_IN_STRING}, {BK_CODE_REGEX, BK_PAIR_NOT_IN_REGEX}};
    for (uint32_t not_in = 0; not_in < 8U; not_in += 1) {
        for (uint32_t row = 0; row < 4U; row += 1) {
            world self;
            world_open(&self, "do ");
            world_pair(&self, '{')->not_in = not_in;
            const bk_token token = {.start = 0, .kind = kinds[row].kind};
            world_tokens(&self, &token, 1);
            world_inserted(&self, 3, BK_CODE_PLAIN);
            world_end(&self, 3);
            TEST_CHECK(world_type(&self, "{", false).result == BK_OK);
            world_check(&self, (not_in & kinds[row].flag) == 0 ? "do {}" : "do {", 4);
            world_close(&self);
        }
    }
}

// The tests of `shouldAutoClosePair`: the kind is the one of the token before the place.
static void a_pair_closes_at_each_place(void) {
    static const struct {
        const char *text;
        bk_token tokens[3];
        uint32_t count;
        const char *closes; // At each place, `y` or `n`.
    } rows[] = {
        {"", {{.start = 0}}, 1, "y"},
        {"do", {{.start = 0}}, 1, "yyy"},
        {"\"a\"", {{.start = 0, .kind = BK_CODE_STRING}}, 1, "nnnn"},
        {"x=\"a\";", {{.start = 0}, {.start = 2, .kind = BK_CODE_STRING}, {.start = 5}}, 3,
            "yyynnny"},
        {" //a", {{.start = 0}, {.start = 1, .kind = BK_CODE_COMMENT}}, 2, "yynnn"},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        const uint32_t size = (uint32_t)strlen(rows[row].text);
        for (uint32_t at = 0; at <= size; at += 1) {
            world self;
            world_open(&self, rows[row].text);
            self.editor.settings.close_brackets = BK_CLOSE_ALWAYS;
            world_pair(&self, '{')->not_in = BK_PAIR_NOT_IN_STRING | BK_PAIR_NOT_IN_COMMENT;
            world_tokens(&self, rows[row].tokens, rows[row].count);
            world_inserted(&self, at, BK_CODE_PLAIN);
            world_end(&self, at);
            TEST_CHECK(world_type(&self, "{", false).result == BK_OK);
            const bk_reader reader = bk_document_reader(self.document);
            const uint64_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
            TEST_CHECK(bytes == size + (rows[row].closes[at] == 'y' ? 2U : 1U));
            world_close(&self);
        }
    }
}

// The tests of `BracketElectricCharacterSupport`: the letters that close a pair of `brackets`, and
// no other, look for the line that opens it.
static void only_closing_brackets_are_electric(void) {
    static const struct {
        const char *text;
        const char *typed;
        const char *after;
    } rows[] = {
        {"{\n\t\t", "}", "{\n}"},
        {"(\n\t\t", ")", "(\n)"},
        {"{\n\t\t", "{", "{\n\t\t{"},
        {"{\n\t\t", "\t", "{\n\t\t\t"},
        {"{\n\t\t", ")", "{\n\t\t)"},
    };
    const bk_token plain = {
        .start = 0, .language = BK_INDEX_NONE, .kind = BK_CODE_PLAIN, .has_brackets = true};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        world self;
        world_open(&self, rows[row].text);
        self.editor.settings.close_brackets = BK_CLOSE_NEVER;
        self.editor.settings.is_inserting_spaces = false;
        const bk_selection end = {
            .anchor = {.line = {1}, .column = 2}, .place = {.line = {1}, .column = 2}};
        (void)bk_editor_select(&self.editor, &end, 1);
        world_lines(&self, &plain, &plain);
        TEST_CHECK(world_type(&self, rows[row].typed, false).result == BK_OK);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, rows[row].after);
        world_close(&self);
    }
}

// `deleteWordLeft` takes the pair that the editor has just closed, and `deleteWordRight` does not.
static void a_word_to_the_right_leaves_its_bracket(void) {
    for (uint32_t is_left = 0; is_left < 2; is_left += 1) {
        world self;
        world_open(&self, " ab");
        self.editor.settings.close_brackets = BK_CLOSE_ALWAYS;
        self.editor.settings.delete_closed = BK_CLOSED_AUTO;
        const bk_token plain = {.start = 0};
        world_tokens(&self, &plain, 1);
        world_inserted(&self, 0, BK_CODE_PLAIN);
        TEST_CHECK(world_type(&self, "{", false).result == BK_OK);
        world_check(&self, "{} ab", 1);
        const bk_do command = {
            .kind = is_left == 1 ? BK_DO_WORD_DELETE_LEFT : BK_DO_WORD_DELETE_RIGHT,
            .word = BK_WORD_START};
        TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_OK);
        world_check(&self, is_left == 1 ? " ab" : "{ab", is_left == 1 ? 0 : 1);
        world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_token_holds_the_bytes_up_to_the_next),
        TEST_CASE(given_tokens_are_of_one_version),
        TEST_CASE(a_quote_asks_and_then_closes),
        TEST_CASE(a_quote_in_a_string_does_not_close),
        TEST_CASE(only_the_first_cursor_is_asked_if_it_does_not_close),
        TEST_CASE(without_tokens_what_wanted_them_is_left_out),
        TEST_CASE(the_letters_before_went_in),
        TEST_CASE(a_comment_waits_for_its_tokens),
        TEST_CASE(an_electric_bracket_reads_tokens),
        TEST_CASE(enter_waits_for_its_line),
        TEST_CASE(a_bracket_in_a_string_indents_nothing),
        TEST_CASE(the_line_colours_colour_inside_a_command),
        TEST_CASE(a_pair_closes_out_of_its_kinds),
        TEST_CASE(a_pair_closes_at_each_place),
        TEST_CASE(only_closing_brackets_are_electric),
        TEST_CASE(a_word_to_the_right_leaves_its_bracket),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
