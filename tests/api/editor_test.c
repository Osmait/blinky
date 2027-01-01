// Only with `blinky.h`, as an app. What each command does inside has its own tests in
// `tests/edit`, and the replay of the tests of Monaco.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "blinky_grammars.h"
#include "edit/closing.h"
#include "edit/editor.h"
#include "rules/language.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CURSORS_MAX 16U

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} world;

static blk_editor_options options_of(world *self) {
    return (blk_editor_options){
        .size = sizeof(blk_editor_options),
        .cursors_max = CURSORS_MAX,
        .allocator = app_allocator(&self->memory),
        .document = self->document,
    };
}

static void world_open_with(world *self, const char *text, const blk_editor_settings *settings) {
    self->memory = (app_memory){.allocations = 0};
    const blk_document_options document = {
        .size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = letters(text),
        .text_bytes = strlen(text),
        .text_bytes_max = 65536,
    };
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    blk_editor_options options = options_of(self);
    options.settings = settings;
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    TEST_CHECK(self->memory.alive == 2);
}

static void world_open(world *self, const char *text) {
    world_open_with(self, text, NULL);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void text_is(const world *self, const char *expected) {
    uint8_t buffer[256];
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, buffer, sizeof(buffer), &size) ==
               BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(buffer, expected, (size_t)size) == 0);
}

static void selects(world *self, uint64_t anchor, uint64_t cursor) {
    blk_selection selection = {.anchor = 99, .cursor = 99};
    TEST_CHECK(blk_editor_selections(self->editor, &selection, 1) == 1);
    TEST_CHECK(selection.anchor == anchor);
    TEST_CHECK(selection.cursor == cursor);
}

static blk_result run_with(world *self, uint32_t kind, uint32_t flags, const char *text) {
    const blk_editor_command command = {
        .size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .text = text == NULL ? NULL : letters(text),
        .text_bytes = text == NULL ? 0 : strlen(text),
    };
    return blk_editor_do(self->editor, &command, NULL);
}

static blk_result run(world *self, uint32_t kind) {
    return run_with(self, kind, 0, NULL);
}

static void what_an_app_does_all_day(void) {
    world self;
    world_open(&self, "one\ntwo");
    selects(&self, 0, 0);
    blk_editor_focus_set(self.editor, 1);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_editor_command typing = {
        .size = sizeof(typing), .kind = BLK_DO_TYPE, .text = letters("x"), .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self.editor, &typing, &answer) == BLK_OK);
    TEST_CHECK(answer.cursors_left_out == 0);
    TEST_CHECK(answer.missing_bytes == 0);
    text_is(&self, "xone\ntwo");
    selects(&self, 1, 1);
    TEST_CHECK(run(&self, BLK_DO_DOWN) == BLK_OK);
    selects(&self, 6, 6);
    TEST_CHECK(run_with(&self, BLK_DO_HOME, BLK_HOW_SELECTING, NULL) == BLK_OK);
    selects(&self, 6, 5);
    TEST_CHECK(run(&self, BLK_DO_DELETE_LEFT) == BLK_OK);
    text_is(&self, "xone\nwo");
    selects(&self, 5, 5);
    TEST_CHECK(run(&self, BLK_DO_UNDO) == BLK_OK);
    text_is(&self, "xone\ntwo");
    selects(&self, 6, 5);
    TEST_CHECK(run(&self, BLK_DO_REDO) == BLK_OK);
    text_is(&self, "xone\nwo");
    TEST_CHECK(run(&self, BLK_DO_REDO) == BLK_NOTHING_TO_DO);
    world_close(&self);
}

// Two cursors take a line each of a paste, and the app sees both.
static void cursors_and_paste(void) {
    world self;
    world_open(&self, "ab\ncd");
    const blk_selection two[2] = {{.anchor = 2, .cursor = 2}, {.anchor = 5, .cursor = 5}};
    TEST_CHECK(blk_editor_select(self.editor, two, 2, NULL) == BLK_OK);
    const blk_piece pieces[2] = {{letters("1"), 1}, {letters("2"), 1}};
    const blk_editor_command paste = {.size = sizeof(paste),
        .kind = BLK_DO_PASTE,
        .text = letters("1\n2"),
        .text_bytes = 3,
        .texts = pieces,
        .texts_count = 2};
    TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_OK);
    text_is(&self, "ab1\ncd2");
    blk_selection selections[4];
    TEST_CHECK(blk_editor_selections(self.editor, selections, 4) == 2);
    TEST_CHECK(selections[0].cursor == 3);
    TEST_CHECK(selections[1].cursor == 7);
    TEST_CHECK(blk_editor_selections(self.editor, selections, 1) == 2);
    world_close(&self);
}

// What the app sets: tabs, separators of words, and its own order of lines.
static char compare_context[] = "context";

static int32_t backwards(
    void *context, const uint8_t *a, uint64_t a_bytes, const uint8_t *b, uint64_t b_bytes) {
    TEST_CHECK(context == compare_context);
    const int32_t order = memcmp(a, b, (size_t)(a_bytes < b_bytes ? a_bytes : b_bytes));
    if (order != 0) return -order;
    return a_bytes == b_bytes ? 0 : (a_bytes < b_bytes ? 1 : -1);
}

static void settings_of_the_app(void) {
    world self;
    const blk_editor_settings settings = {.size = sizeof(settings),
        .flags = BLK_SETTING_TABS,
        .word_separators = letters("-"),
        .word_separators_bytes = 1,
        .compare = backwards,
        .compare_context = compare_context};
    world_open_with(&self, "a-b\nc\nb", &settings);
    TEST_CHECK(run(&self, BLK_DO_TAB) == BLK_OK);
    text_is(&self, "\ta-b\nc\nb");
    TEST_CHECK(run(&self, BLK_DO_UNDO) == BLK_OK);
    const blk_editor_command word = {
        .size = sizeof(word), .kind = BLK_DO_WORD_RIGHT, .way = BLK_WORD_END};
    TEST_CHECK(blk_editor_do(self.editor, &word, NULL) == BLK_OK);
    selects(&self, 1, 1);
    TEST_CHECK(run(&self, BLK_DO_SELECT_ALL) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_SORT_LINES) == BLK_OK);
    text_is(&self, "c\nb\na-b");
    blk_editor_settings spaces = settings;
    spaces.flags = 0;
    spaces.compare = NULL;
    TEST_CHECK(blk_editor_settings_set(self.editor, &spaces) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_SORT_LINES) == BLK_OK);
    text_is(&self, "a-b\nb\nc");
    world_close(&self);
}

static void wrong_options_are_invalid(void) {
    world self;
    world_open(&self, "é");
    blk_editor *editor = NULL;
    blk_editor_options options = options_of(&self);
    options.size = 4;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_INVALID);
    options = options_of(&self);
    options.document = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_INVALID);
    options = options_of(&self);
    options.settings = &(blk_editor_settings){.size = 0};
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_INVALID);
    options = options_of(&self);
    options.allocator.allocate = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_INVALID);
    options = options_of(&self);
    options.allocator.release = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_INVALID);
    options = options_of(&self);
    self.memory.fails_at = self.memory.allocations + 1U;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OUT_OF_MEMORY);
    TEST_CHECK(editor == NULL);

    blk_editor_settings settings = {
        .size = sizeof(settings), .flags = 2U * BLK_SETTING_TRIMS_ON_DELETE};
    TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == BLK_UNSUPPORTED);
    const uint32_t settings_wrong[] = {
        offsetof(blk_editor_settings, auto_indent),
        offsetof(blk_editor_settings, close_brackets),
        offsetof(blk_editor_settings, close_quotes),
        offsetof(blk_editor_settings, close_comments),
        offsetof(blk_editor_settings, overtype_closed),
        offsetof(blk_editor_settings, delete_closed),
        offsetof(blk_editor_settings, surround),
        offsetof(blk_editor_settings, multi_paste),
        offsetof(blk_editor_settings, match_mode),
        offsetof(blk_editor_settings, reserved),
        offsetof(blk_editor_settings, tab_size),
    };
    for (uint32_t index = 0; index < sizeof(settings_wrong) / sizeof(settings_wrong[0]);
        index += 1) {
        settings = (blk_editor_settings){.size = sizeof(settings)};
        const uint32_t wrong = 101;
        memcpy((uint8_t *)&settings + settings_wrong[index], &wrong, sizeof(wrong));
        const bool is_size = settings_wrong[index] == offsetof(blk_editor_settings, tab_size);
        const blk_result expected = is_size ? BLK_INVALID : BLK_UNSUPPORTED;
        TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == expected);
    }
    settings = (blk_editor_settings){.size = sizeof(settings), .word_separators_bytes = 1};
    TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == BLK_INVALID);
    TEST_CHECK(blk_editor_language_set(self.editor, NULL, 0) == BLK_OK); // Of nobody (#301).
    TEST_CHECK(blk_editor_language_set(self.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    world_close(&self);
}

static void wrong_commands_are_invalid(void) {
    world self;
    world_open(&self, "é");
    TEST_CHECK(run(&self, BLK_DO_LINE_BREAK + 1U) == BLK_UNSUPPORTED);
    TEST_CHECK(run_with(&self, BLK_DO_LEFT, 2U * BLK_HOW_KEEPING_STRINGS, NULL) == BLK_UNSUPPORTED);
    const blk_editor_command way = {.size = sizeof(way), .kind = BLK_DO_CASE, .way = 7};
    TEST_CHECK(blk_editor_do(self.editor, &way, NULL) == BLK_UNSUPPORTED);
    const blk_editor_command middle = {.size = sizeof(middle), .kind = BLK_DO_MOVE_TO, .place = 1};
    TEST_CHECK(blk_editor_do(self.editor, &middle, NULL) == BLK_INVALID);
    const blk_editor_command past = {.size = sizeof(past), .kind = BLK_DO_MOVE_TO, .place = 3};
    TEST_CHECK(blk_editor_do(self.editor, &past, NULL) == BLK_INVALID);
    const blk_editor_command no_text = {
        .size = sizeof(no_text), .kind = BLK_DO_TYPE, .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self.editor, &no_text, NULL) == BLK_INVALID);
    const blk_piece piece = {.text = NULL, .text_bytes = 1};
    const blk_editor_command no_piece = {
        .size = sizeof(no_piece), .kind = BLK_DO_PASTE, .texts = &piece, .texts_count = 1};
    TEST_CHECK(blk_editor_do(self.editor, &no_piece, NULL) == BLK_INVALID);
    const blk_editor_command small = {.size = 8, .kind = BLK_DO_LEFT};
    TEST_CHECK(blk_editor_do(self.editor, &small, NULL) == BLK_INVALID);
    blk_editor_answer answer = {.size = 4};
    TEST_CHECK(blk_editor_do(self.editor, &way, &answer) == BLK_UNSUPPORTED);

    const blk_selection inside = {.anchor = 0, .cursor = 1};
    TEST_CHECK(blk_editor_select(self.editor, &inside, 1, NULL) == BLK_INVALID);
    const blk_selection end = {.anchor = 0, .cursor = 2};
    TEST_CHECK(blk_editor_select(self.editor, &end, 0, NULL) == BLK_INVALID);
    TEST_CHECK(blk_editor_select(self.editor, &end, CURSORS_MAX + 1U, NULL) == BLK_INVALID);
    TEST_CHECK(blk_editor_select(self.editor, &end, 1, NULL) == BLK_OK);
    selects(&self, 0, 2);
    world_close(&self);
}

// The cursors follow what others write in the document, and an editor that goes leaves no
// anchors behind.
static void edits_of_others(void) {
    world self;
    world_open(&self, "abc");
    const blk_selection one = {.anchor = 1, .cursor = 2};
    TEST_CHECK(blk_editor_select(self.editor, &one, 1, NULL) == BLK_OK);
    const blk_edit edit = {.start = 0, .end = 0, .text = letters("XY"), .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    selects(&self, 3, 4);
    world_close(&self);
}

// Inside, as the core has them: each setting of the app reaches its own one.
static const bk_editor_settings *inside(const world *self) {
    return &((const bk_editor *)(const void *)self->editor)->settings;
}

static void every_setting_reaches_the_core(void) {
    world self;
    world_open(&self, "");
    const bk_editor_settings *settings = inside(&self);
    TEST_CHECK(settings->tab_size == 4 && settings->indent_size == 4);
    TEST_CHECK(settings->cursors_limit == 10000 && settings->page_size == 1);
    TEST_CHECK(settings->is_inserting_spaces && !settings->is_sticky_tab_stops);
    TEST_CHECK(settings->is_merging_overlaps && settings->is_using_tab_stops);
    TEST_CHECK(!settings->is_overtyping && settings->is_trimming);
    TEST_CHECK(settings->is_overtyping_paste && settings->is_cutting_lines);
    TEST_CHECK(settings->is_comment_spaced && settings->is_comment_skipping_blank);
    TEST_CHECK(!settings->is_read_only);
    TEST_CHECK(settings->auto_indent == BK_LEVEL_FULL);
    TEST_CHECK(settings->word_separators.text == NULL && settings->compare == NULL);
    const blk_editor_settings all = {.size = sizeof(all),
        .flags = 8191,
        .tab_size = 2,
        .indent_size = 3,
        .cursors_limit = 5,
        .page_size = 6,
        .auto_indent = BLK_INDENT_KEEP,
        .close_brackets = BLK_CLOSE_ALWAYS,
        .close_quotes = BLK_CLOSE_BEFORE_WHITESPACE,
        .close_comments = BLK_CLOSE_NEVER,
        .overtype_closed = BLK_CLOSED_ALWAYS,
        .delete_closed = BLK_CLOSED_NEVER,
        .surround = BLK_SURROUND_QUOTES,
        .multi_paste = BLK_PASTE_FULL,
        .match_mode = BLK_MATCH_ANY_CASE};
    TEST_CHECK(settings->match_mode == BK_MATCH_FIND);
    TEST_CHECK(blk_editor_settings_set(self.editor, &all) == BLK_OK);
    TEST_CHECK(settings->match_mode == BK_MATCH_ANY_CASE);
    TEST_CHECK(settings->tab_size == 2 && settings->indent_size == 3);
    TEST_CHECK(settings->cursors_limit == 5 && settings->page_size == 6);
    TEST_CHECK(!settings->is_inserting_spaces && settings->is_sticky_tab_stops);
    TEST_CHECK(!settings->is_merging_overlaps && !settings->is_using_tab_stops);
    TEST_CHECK(settings->is_overtyping && !settings->is_trimming);
    TEST_CHECK(!settings->is_overtyping_paste && !settings->is_cutting_lines);
    TEST_CHECK(!settings->is_comment_spaced && !settings->is_comment_skipping_blank);
    TEST_CHECK(settings->is_read_only);
    TEST_CHECK(settings->auto_indent == BK_LEVEL_KEEP);
    TEST_CHECK(settings->close_brackets == BK_CLOSE_ALWAYS);
    TEST_CHECK(settings->close_quotes == BK_CLOSE_BEFORE_WHITESPACE);
    TEST_CHECK(settings->close_comments == BK_CLOSE_NEVER);
    TEST_CHECK(settings->overtype_closed == BK_CLOSED_ALWAYS);
    TEST_CHECK(settings->delete_closed == BK_CLOSED_NEVER);
    TEST_CHECK(settings->surround == BK_SURROUND_QUOTES);
    TEST_CHECK(settings->multi_paste == BK_PASTE_FULL);
    const blk_editor_settings levels[] = {
        {.size = sizeof(blk_editor_settings), .auto_indent = BLK_INDENT_ADVANCED},
        {.size = sizeof(blk_editor_settings), .auto_indent = BLK_INDENT_BRACKETS},
        {.size = sizeof(blk_editor_settings), .auto_indent = BLK_INDENT_NONE},
    };
    const bk_indent_level expected[] = {BK_LEVEL_ADVANCED, BK_LEVEL_BRACKETS, BK_LEVEL_NONE};
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(blk_editor_settings_set(self.editor, &levels[index]) == BLK_OK);
        TEST_CHECK(settings->auto_indent == expected[index]);
    }
    world_close(&self);
}

// Each way a command goes reaches the core.
static void every_way_reaches_the_core(void) {
    world self;
    world_open(&self, "a");
    // A move with every flag, which the core reads only as it needs.
    const blk_editor_command all = {.size = sizeof(all), .kind = BLK_DO_LEFT, .flags = 8191};
    TEST_CHECK(blk_editor_do(self.editor, &all, NULL) == BLK_OK);
    const blk_editor_command case_way = {
        .size = sizeof(case_way), .kind = BLK_DO_CASE, .way = BLK_CASE_UPPER};
    TEST_CHECK(run(&self, BLK_DO_SELECT_ALL) == BLK_OK);
    TEST_CHECK(blk_editor_do(self.editor, &case_way, NULL) == BLK_OK);
    text_is(&self, "A");
    const blk_editor_command lower = {
        .size = sizeof(lower), .kind = BLK_DO_CASE, .way = BLK_CASE_LOWER};
    TEST_CHECK(blk_editor_do(self.editor, &lower, NULL) == BLK_OK);
    text_is(&self, "a");
    TEST_CHECK(run_with(&self, BLK_DO_COPY_LINES, BLK_HOW_DOWN, NULL) == BLK_OK);
    text_is(&self, "a\na");
    selects(&self, 2, 3);
    world_close(&self);
}

// A world with 300 lines of TypeScript and then `b = `, whose colours let a command colour 100
// lines.
typedef struct coloured {
    world world;
    blk_languages *languages;
    blk_document_colours *colours;
    blk_document_colours_options options;
    uint64_t end; // Of the text.
} coloured;

static void coloured_open(coloured *self) {
    static char text[4096];
    static const char line[] = "a = 1;\n";
    uint32_t at = 0;
    for (uint32_t index = 0; index < 300U; index += 1) {
        for (uint32_t letter = 0; letter < 7U; letter += 1) text[at + letter] = line[letter];
        at += 7;
    }
    static const char last[] = "b = ";
    for (uint32_t letter = 0; letter < sizeof(last); letter += 1) text[at + letter] = last[letter];
    world_open(&self->world, text);
    self->end = (uint64_t)at + 4U;
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->world.memory);
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->world.editor, self->languages, 0) == BLK_OK);
    self->options = (blk_document_colours_options){
        .size = sizeof(blk_document_colours_options),
        .command_lines = 100,
        .language = 7,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->world.document,
    };
    TEST_CHECK(blk_document_colours_create(&self->options, &self->colours) == BLK_INVALID);
    self->options.language = 0;
    TEST_CHECK(blk_document_colours_create(&self->options, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->world.editor, self->colours) == BLK_OK);
    const blk_selection place = {.anchor = self->end, .cursor = self->end};
    TEST_CHECK(blk_editor_select(self->world.editor, &place, 1, NULL) == BLK_OK);
}

static void coloured_close(coloured *self) {
    TEST_CHECK(blk_editor_colours_set(self->world.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_editor_language_set(self->world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self->languages);
    world_close(&self->world);
}

static const blk_editor_command quote = {.size = sizeof(blk_editor_command),
    .kind = BLK_DO_TYPE,
    .flags = BLK_HOW_KEYBOARD,
    .text = (const uint8_t *)"'",
    .text_bytes = 1};

// A key that reads tokens waits for the colours of its line: the app colours more lines and calls
// it again.
static void a_key_waits_for_the_colours(void) {
    coloured self;
    coloured_open(&self);
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(self.world.editor, &quote, &answer) == BLK_NEEDS_TOKENS);
    TEST_CHECK(answer.line_needed == 300);
    TEST_CHECK(blk_document_colours_run(self.colours, 100) == 0);
    TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
    TEST_CHECK(blk_editor_do(self.world.editor, &quote, &answer) == BLK_OK);
    TEST_CHECK(answer.line_needed == 0);
    TEST_CHECK(run_with(&self.world, BLK_DO_RIGHT, 0, NULL) == BLK_OK);
    selects(&self.world, self.end + 2U, self.end + 2U); // The quote closed.
    TEST_CHECK(blk_document_colours_language_set(self.colours, 1) == BLK_INVALID);
    TEST_CHECK(blk_document_colours_language_set(self.colours, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self.colours, 0) == 1);
    coloured_close(&self);
}

// Or it goes on without tokens, as Monaco with a line too far to colour: the quote does not close.
static void a_key_goes_on_without_tokens(void) {
    coloured self;
    coloured_open(&self);
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(self.world.editor, &quote, &answer) == BLK_NEEDS_TOKENS);
    blk_editor_command without = quote;
    without.flags |= BLK_HOW_WITHOUT_TOKENS;
    TEST_CHECK(blk_editor_do(self.world.editor, &without, &answer) == BLK_OK);
    TEST_CHECK(run_with(&self.world, BLK_DO_RIGHT, 0, NULL) == BLK_OK);
    selects(&self.world, self.end + 1U, self.end + 1U); // At the end: nothing closed.
    coloured_close(&self);
}

// The text from byte `from` on.
static void tail_is(const world *self, uint64_t from, const char *expected) {
    uint8_t buffer[64];
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->document), from, buffer, sizeof(buffer),
                   &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(buffer, expected, (size_t)size) == 0);
}

// Two keys with no colours between them, or a key and its undo, leave the other lines right: only
// theirs are coloured again.
static void two_keys_keep_the_colours_of_the_rest(void) {
    static coloured self;
    coloured_open(&self);
    TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
    const blk_selection start = {.anchor = 0, .cursor = 0};
    TEST_CHECK(blk_editor_select(self.world.editor, &start, 1, NULL) == BLK_OK);
    const blk_editor_command letter = {
        .size = sizeof(letter), .kind = BLK_DO_TYPE, .text = (const uint8_t *)"a", .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self.world.editor, &letter, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_do(self.world.editor, &letter, NULL) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self.colours, 2) == 1);
    TEST_CHECK(blk_editor_do(self.world.editor, &letter, NULL) == BLK_OK);
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(self.world.editor, &undo, NULL) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self.colours, 2) == 1);
    coloured_close(&self);
}

// Ruby, with colours that do not reach its end in one command, and the cursor after `def a`.
static uint64_t pasting_ready(coloured *self) {
    static char text[4096];
    static const char line[] = "a = 1\n";
    uint32_t at = 0;
    for (uint32_t index = 0; index < 300U; index += 1) {
        for (uint32_t letter = 0; letter < 6U; letter += 1) text[at + letter] = line[letter];
        at += 6;
    }
    static const char last[] = "def a\n";
    for (uint32_t letter = 0; letter < sizeof(last); letter += 1) text[at + letter] = last[letter];
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS};
    world_open_with(&self->world, text, &settings);
    const blk_grammar *grammars[] = {blk_grammar_ruby()};
    const blk_allocator allocator = app_allocator(&self->world.memory);
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->world.editor, self->languages, 0) == BLK_OK);
    self->options = (blk_document_colours_options){.size = sizeof(blk_document_colours_options),
        .command_lines = 100,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->world.document};
    TEST_CHECK(blk_document_colours_create(&self->options, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->world.editor, self->colours) == BLK_OK);
    self->end = (uint64_t)at + 6U;
    const blk_selection place = {.anchor = self->end, .cursor = self->end};
    TEST_CHECK(blk_editor_select(self->world.editor, &place, 1, NULL) == BLK_OK);
    return at;
}

static uint64_t pasting_open(coloured *self) {
    const uint64_t at = pasting_ready(self);
    TEST_CHECK(
        run_with(&self->world, BLK_DO_PASTE, BLK_HOW_KEYBOARD, "b\n  end") == BLK_NEEDS_TOKENS);
    return at;
}

// A paste with its indentation waits open for the colours of the text with the paste in it: the
// editor and the document take nothing else until it continues.
static void a_paste_waits_open(void) {
    coloured self;
    const uint64_t at = pasting_open(&self);
    tail_is(&self.world, at, "def a\nb\n  end");
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(self.world.editor, &quote, &answer) == BLK_BUSY);
    TEST_CHECK(answer.is_open == 1);
    const blk_piece letter = {.text = (const uint8_t *)"b", .text_bytes = 1};
    TEST_CHECK(blk_editor_typing_start(self.world.editor, letter) == BLK_BUSY);
    blk_answer document_answer = {.size = sizeof(document_answer)};
    TEST_CHECK(blk_document_undo(self.world.document, &document_answer) == BLK_BUSY);
    TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
    const blk_editor_command go = {.size = sizeof(go), .kind = BLK_DO_SEQUENCE_CONTINUE};
    TEST_CHECK(blk_editor_do(self.world.editor, &go, &answer) == BLK_OK);
    TEST_CHECK(answer.is_open == 0);
    tail_is(&self.world, at, "def a\n    b\nend");
    coloured_close(&self);
}

// What a paste that waits wrote in a linked range is not in the other ones until it ends. Two lines
// are no word, so they end then, and nobody writes them in the other one.
static void a_paste_waits_in_a_linked_range(void) {
    coloured self;
    const uint64_t at = pasting_ready(&self);
    const blk_range ranges[] = {{.start = self.end, .end = self.end}, {.start = 0, .end = 0}};
    TEST_CHECK(blk_editor_link(self.world.editor, ranges, 2, NULL, NULL) == BLK_OK);
    TEST_CHECK(
        run_with(&self.world, BLK_DO_PASTE, BLK_HOW_KEYBOARD, "b\n  end") == BLK_NEEDS_TOKENS);
    blk_range linked[2] = {{.start = 99}, {.start = 99}};
    TEST_CHECK(blk_editor_linked(self.world.editor, linked, 2) == 2);
    TEST_CHECK(linked[0].start == self.end && linked[0].end == self.end + 7U);
    TEST_CHECK(linked[1].start == 0 && linked[1].end == 0);
    TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
    const blk_editor_command go = {.size = sizeof(go), .kind = BLK_DO_SEQUENCE_CONTINUE};
    TEST_CHECK(blk_editor_do(self.world.editor, &go, NULL) == BLK_OK);
    tail_is(&self.world, at, "def a\n    b\nend");
    TEST_CHECK(blk_editor_linked(self.world.editor, linked, 2) == 0);
    coloured_close(&self);
}

// What was pasted is formatted when it has its indentation, and not at all if it is taken out.
static void a_paste_that_waits_is_formatted(void) {
    static const uint32_t ends[] = {BLK_DO_SEQUENCE_CONTINUE, BLK_DO_SEQUENCE_CANCEL};
    for (uint32_t index = 0; index < 2; index += 1) {
        coloured self;
        const uint64_t at = pasting_ready(&self);
        const blk_formatting_options options = {.size = sizeof(options),
            .flags = BLK_FORMATTING_ON_PASTE,
            .allocator = app_allocator(&self.world.memory),
            .editor = self.world.editor};
        blk_formatting *formatting = NULL;
        TEST_CHECK(blk_formatting_create(&options, &formatting) == BLK_OK);
        TEST_CHECK(
            run_with(&self.world, BLK_DO_PASTE, BLK_HOW_KEYBOARD, "b\n  end") == BLK_NEEDS_TOKENS);
        blk_formatting_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_formatting_state_get(formatting, &state) == BLK_OK);
        TEST_CHECK(state.request == 0);
        TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
        const blk_editor_command end = {.size = sizeof(end), .kind = ends[index]};
        TEST_CHECK(blk_editor_do(self.world.editor, &end, NULL) == BLK_OK);
        tail_is(&self.world, at, index == 0 ? "def a\n    b\nend" : "def a\n");
        TEST_CHECK(blk_formatting_state_get(formatting, &state) == BLK_OK);
        TEST_CHECK((state.request > 0) == (index == 0));
        blk_formatting_destroy(formatting);
        coloured_close(&self);
    }
}

// What asks a server something when the editor tells it what was typed or pasted.
#define HEARS_PROPOSALS 1U
#define HEARS_ARGUMENTS 2U
#define HEARS_FORMAT 4U
#define HEARS_ALL 7U

typedef struct hearing {
    blk_picks *picks;
    blk_completion *completion;
    blk_signatures *signatures;
    blk_formatting *formatting;
} hearing;

static void proposals_put(hearing *self, world *of, bool is_there) {
    if (is_there == (self->completion != NULL)) return;
    if (!is_there) {
        blk_completion_destroy(self->completion);
        blk_picks_destroy(self->picks);
        self->completion = NULL;
        return;
    }
    const blk_allocator allocator = app_allocator(&of->memory);
    const blk_picks_options picks = {.size = sizeof(picks), .picks_max = 4, .allocator = allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    const blk_completion_options options = {.size = sizeof(options),
        .items_max = 10,
        .insert_bytes_max = 64,
        .edits_max = 1,
        .typed_bytes_max = 64,
        .letters_max = 4,
        .allocator = allocator,
        .editor = of->editor,
        .picks = self->picks};
    TEST_CHECK(blk_completion_create(&options, &self->completion) == BLK_OK);
}

static void arguments_put(hearing *self, world *of, bool is_there) {
    if (is_there == (self->signatures != NULL)) return;
    if (!is_there) {
        blk_signatures_destroy(self->signatures);
        self->signatures = NULL;
        return;
    }
    const blk_signatures_options options = {.size = sizeof(options),
        .flags = BLK_SIGNATURES_AUTOMATIC,
        .allocator = app_allocator(&of->memory),
        .editor = of->editor};
    const blk_piece semi = {.text = letters(";"), .text_bytes = 1};
    TEST_CHECK(blk_signatures_create(&options, &self->signatures) == BLK_OK);
    TEST_CHECK(blk_signatures_letters_set(self->signatures, semi, semi) == BLK_OK);
}

static void format_put(hearing *self, world *of, bool is_there) {
    if (is_there == (self->formatting != NULL)) return;
    if (!is_there) {
        blk_formatting_destroy(self->formatting);
        self->formatting = NULL;
        return;
    }
    const blk_formatting_options options = {.size = sizeof(options),
        .flags = BLK_FORMATTING_ON_TYPE | BLK_FORMATTING_ON_PASTE,
        .allocator = app_allocator(&of->memory),
        .editor = of->editor};
    const blk_piece semi = {.text = letters(";"), .text_bytes = 1};
    TEST_CHECK(blk_formatting_create(&options, &self->formatting) == BLK_OK);
    TEST_CHECK(blk_formatting_letters_set(self->formatting, semi) == BLK_OK);
}

// From here on these are the ones that there are, and the others go away.
static void hearing_put(hearing *self, world *of, uint32_t who) {
    proposals_put(self, of, (who & HEARS_PROPOSALS) != 0);
    arguments_put(self, of, (who & HEARS_ARGUMENTS) != 0);
    format_put(self, of, (who & HEARS_FORMAT) != 0);
}

// The one of the format if it asks, or zero.
static uint32_t format_asked(const hearing *self) {
    blk_formatting_state state = {.size = sizeof(state)};
    if (self->formatting == NULL) return 0;
    TEST_CHECK(blk_formatting_state_get(self->formatting, &state) == BLK_OK);
    return state.request;
}

// They change between each two calls of an app that types by itself. Who is there at the end hears
// what was typed, and nobody hears it later (#618).
static void who_hears_changes_while_typing(void) {
    const blk_piece semi = {.text = letters(";"), .text_bytes = 1};
    const blk_edit edit = {.start = 3, .end = 3, .text = semi.text, .text_bytes = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const blk_selection place = {.anchor = 4, .cursor = 4};
    for (uint32_t way = 0; way < 3U * (HEARS_ALL + 1U) * (HEARS_ALL + 1U); way += 1) {
        const uint32_t moment = way % 3U;
        const uint32_t before = way / 3U % (HEARS_ALL + 1U);
        const uint32_t after = way / 3U / (HEARS_ALL + 1U);
        world self;
        hearing all = {.completion = NULL};
        world_open(&self, "foo");
        TEST_CHECK(run(&self, BLK_DO_END) == BLK_OK);
        hearing_put(&all, &self, before);
        TEST_CHECK(blk_editor_typing_start(self.editor, semi) == BLK_OK);
        if (moment == 0) hearing_put(&all, &self, after);
        TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
        if (moment == 1) hearing_put(&all, &self, after);
        TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
        if (moment == 2) hearing_put(&all, &self, after);
        TEST_CHECK(format_asked(&all) == 0);
        blk_editor_typing_end(self.editor);
        TEST_CHECK((format_asked(&all) == 1) == ((after & HEARS_FORMAT) != 0));
        blk_signatures_state state = {.size = sizeof(state)};
        if (all.signatures != NULL) {
            TEST_CHECK(blk_signatures_state_get(all.signatures, &state) == BLK_OK);
            TEST_CHECK(state.is_waiting == 1);
        }
        hearing_put(&all, &self, 0);
        hearing_put(&all, &self, HEARS_ALL);
        TEST_CHECK(run(&self, BLK_DO_LEFT) == BLK_OK);
        TEST_CHECK(format_asked(&all) == 0);
        TEST_CHECK(blk_signatures_state_get(all.signatures, &state) == BLK_OK);
        TEST_CHECK(state.is_waiting == 0 && state.request == 0);
        hearing_put(&all, &self, 0);
        world_close(&self);
    }
}

// What was asked before a paste that waits is of another place now. Nobody sees it there, and its
// answer does not come in until the paste ends.
static void what_was_asked_before_a_paste_waits(void) {
    static const uint32_t ends[] = {BLK_DO_SEQUENCE_CONTINUE, BLK_DO_SEQUENCE_CANCEL};
    for (uint32_t index = 0; index < 2; index += 1) {
        coloured self;
        hearing all = {.picks = NULL};
        (void)pasting_ready(&self);
        proposals_put(&all, &self.world, true);
        arguments_put(&all, &self.world, true);
        const blk_piece point = {.text = letters("."), .text_bytes = 1};
        TEST_CHECK(blk_completion_sources_set(all.completion, &point, 1) == BLK_OK);
        TEST_CHECK(blk_completion_ask(all.completion, 0) == BLK_OK);
        blk_signatures_ask(all.signatures);
        blk_completion_state list = {.size = sizeof(list)};
        blk_signatures_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_completion_state_get(all.completion, &list) == BLK_OK);
        TEST_CHECK(blk_signatures_state_get(all.signatures, &state) == BLK_OK);
        TEST_CHECK(list.request == 1 && list.line == 301 && list.unit == 0);
        TEST_CHECK(state.request == 1 && state.line == 301 && state.unit == 0);
        TEST_CHECK(
            run_with(&self.world, BLK_DO_PASTE, BLK_HOW_KEYBOARD, "b\n  end") == BLK_NEEDS_TOKENS);
        TEST_CHECK(blk_signatures_state_get(all.signatures, &state) == BLK_BUSY);
        TEST_CHECK(blk_signatures_answer(all.signatures, 1, 2, 0) == BLK_BUSY);
        TEST_CHECK(blk_completion_state_get(all.completion, &list) == BLK_OK);
        TEST_CHECK(list.request == 0 && list.seen == BLK_COMPLETION_HIDDEN);
        const blk_completion_answer late = {.size = sizeof(late), .request = 1};
        TEST_CHECK(blk_completion_answer_give(all.completion, &late) == BLK_BUSY);
        TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
        const blk_editor_command end = {.size = sizeof(end), .kind = ends[index]};
        TEST_CHECK(blk_editor_do(self.world.editor, &end, NULL) == BLK_OK);
        TEST_CHECK(blk_signatures_answer(all.signatures, 1, 2, 0) == BLK_NOTHING_TO_DO);
        // When the paste is taken out, the cursor is where the proposals were asked.
        TEST_CHECK(blk_completion_state_get(all.completion, &list) == BLK_OK);
        TEST_CHECK(list.request == index && list.line == index * 301U && list.unit == 0);
        TEST_CHECK(blk_completion_answer_give(all.completion, &late) ==
                   (index == 0 ? BLK_NOTHING_TO_DO : BLK_OK));
        TEST_CHECK(blk_signatures_state_get(all.signatures, &state) == BLK_OK);
        TEST_CHECK(state.request == 0 && state.seen == 0 && state.is_waiting == 1);
        blk_signatures_tick(all.signatures);
        TEST_CHECK(blk_signatures_state_get(all.signatures, &state) == BLK_OK);
        TEST_CHECK(state.request == 2 && state.line == (index == 0 ? 302U : 301U));
        TEST_CHECK(state.unit == (index == 0 ? 3U : 0U));
        proposals_put(&all, &self.world, false);
        arguments_put(&all, &self.world, false);
        coloured_close(&self);
    }
}

// The same while a paste waits for its colours.
static void who_hears_changes_while_a_paste_waits(void) {
    for (uint32_t way = 0; way < (HEARS_ALL + 1U) * (HEARS_ALL + 1U); way += 1) {
        const uint32_t before = way % (HEARS_ALL + 1U);
        const uint32_t after = way / (HEARS_ALL + 1U);
        if ((before & after) != after) continue; // Nobody else comes in while it waits.
        coloured self;
        hearing all = {.completion = NULL};
        const uint64_t at = pasting_ready(&self);
        hearing_put(&all, &self.world, before);
        TEST_CHECK(
            run_with(&self.world, BLK_DO_PASTE, BLK_HOW_KEYBOARD, "b\n  end") == BLK_NEEDS_TOKENS);
        hearing_put(&all, &self.world, after);
        TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
        TEST_CHECK(run(&self.world, BLK_DO_SEQUENCE_CONTINUE) == BLK_OK);
        tail_is(&self.world, at, "def a\n    b\nend");
        TEST_CHECK((format_asked(&all) == 1) == ((after & HEARS_FORMAT) != 0));
        // It was told once, if anybody was there to hear it or not.
        hearing_put(&all, &self.world, 0);
        hearing_put(&all, &self.world, HEARS_ALL);
        TEST_CHECK(run(&self.world, BLK_DO_LEFT) == BLK_OK);
        TEST_CHECK(format_asked(&all) == 0);
        hearing_put(&all, &self.world, 0);
        coloured_close(&self);
    }
}

// An editor that goes in the middle of a sequence leaves the paste, and its document free.
static void a_sequence_ends_with_its_editor(void) {
    coloured self;
    const uint64_t at = pasting_open(&self);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
    blk_editor_destroy(self.world.editor);
    blk_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_document_undo(self.world.document, &answer) == BLK_OK);
    tail_is(&self.world, at, "def a\n");
    blk_document_colours_destroy(self.colours);
    blk_languages_destroy(self.languages);
    TEST_CHECK(blk_document_destroy(self.world.document) == BLK_OK);
    TEST_CHECK(self.world.memory.alive == 0);
}

// Ctrl+D from a caret: the word, then the next one, and find shows the options of the session.
// Changing the case of find ends it, and find looks as it is again.
static void occurrences_and_find(void) {
    world self;
    world_open(&self, "foo bar foo");
    blk_editor_focus_set(self.editor, 1);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_editor_command next = {.size = sizeof(next), .kind = BLK_DO_ADD_NEXT_MATCH};
    TEST_CHECK(blk_editor_do(self.editor, &next, &answer) == BLK_OK);
    selects(&self, 0, 3);
    TEST_CHECK(answer.is_showing_find_options == 0);
    TEST_CHECK(blk_editor_do(self.editor, &next, &answer) == BLK_OK);
    TEST_CHECK(answer.is_showing_find_options == 1);
    blk_selection both[2];
    TEST_CHECK(blk_editor_selections(self.editor, both, 2) == 2);
    TEST_CHECK(both[1].anchor == 8 && both[1].cursor == 11);
    blk_find find = {.size = sizeof(find)};
    TEST_CHECK(blk_editor_find_get(self.editor, &find) == BLK_OK);
    TEST_CHECK(find.text_bytes == 3 && memcmp(find.text, "foo", 3) == 0);
    TEST_CHECK(find.is_whole_word == 1 && find.is_matching_case == 1 && find.is_regex == 0);
    const blk_find change = {.size = sizeof(change), .fields = BLK_FIND_MATCHING_CASE};
    TEST_CHECK(blk_editor_find_set(self.editor, &change) == BLK_OK);
    TEST_CHECK(blk_editor_find_get(self.editor, &find) == BLK_OK);
    TEST_CHECK(find.is_whole_word == 0 && find.is_matching_case == 0);
    const blk_find wrong = {.size = sizeof(wrong), .fields = 32};
    TEST_CHECK(blk_editor_find_set(self.editor, &wrong) == BLK_INVALID);
    const blk_find regex = {.size = sizeof(regex),
        .fields = BLK_FIND_TEXT | BLK_FIND_REVEALED | BLK_FIND_REGEX,
        .text = letters("b.r"),
        .text_bytes = 3,
        .is_revealed = 1,
        .is_regex = 1};
    TEST_CHECK(blk_editor_find_set(self.editor, &regex) == BLK_OK);
    blk_editor_focus_set(self.editor, 0);
    TEST_CHECK(run(&self, BLK_DO_SELECT_MATCHES) == BLK_UNSUPPORTED);
    world_close(&self);
}

// The colours of another document are not for this editor.
static void colours_of_another_document_are_invalid(void) {
    coloured self;
    coloured_open(&self);
    const blk_document_options options = {
        .size = sizeof(options), .allocator = self.options.allocator, .text_bytes_max = 1U << 22U};
    blk_document *other = NULL;
    TEST_CHECK(blk_document_create(&options, &other) == BLK_OK);
    blk_document_colours_options others_options = self.options;
    others_options.document = other;
    others_options.command_lines = 0; // The usual limits, of a document with room for many lines.
    blk_document_colours *others = NULL;
    TEST_CHECK(blk_document_colours_create(&others_options, &others) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, others) == BLK_INVALID);
    blk_document_colours_destroy(others);
    TEST_CHECK(blk_document_destroy(other) == BLK_OK);
    others_options.size = 1;
    TEST_CHECK(blk_document_colours_create(&others_options, &others) == BLK_INVALID);
    coloured_close(&self);
}

static blk_snippet snippet_of(const char *text) {
    return (blk_snippet){
        .size = sizeof(blk_snippet),
        .text = {.text = letters(text), .text_bytes = strlen(text)},
    };
}

static blk_snippet_state state_of(const world *self) {
    blk_snippet_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_editor_snippet_state(self->editor, &state) == BLK_OK);
    return state;
}

// As the header says of `blk_document_edit`: where a line ends in a document of Windows, a `\r` at
// the end of what goes in is half of the break that is there. Monaco does it with every edit, also
// of who types, and with the keyboard each letter goes in alone. A snippet writes the break of the
// document, and is not one of them.
static void a_return_where_a_line_ends(void) {
    static const struct {
        const char *text;
        uint64_t at;
        const char *given;
        const char *with_lf;
        const char *with_crlf;
        const char *with_keys; // Also with `\r\n`.
        const char *with_snippet;
    } rows[] = {
        {"a", 1, "one\r", "aone\n", "aone", "aone", "aone\n"},
        {"a\nb", 1, "one\r", "aone\n\nb", "aone\nb", "aone\nb", "aone\n\nb"},
        {"a\nb", 1, "one\rtwo\r", "aone\ntwo\n\nb", "aone\ntwo\nb", "aonetwo\nb", "aone\ntwo\n\nb"},
        {"a\nb", 1, "\r", "a\n\nb", "a\nb", "a\nb", "a\n\nb"},
        {"a\nb", 0, "one\r", "one\na\nb", "one\na\nb", "one\na\nb", "one\na\nb"},
        {"a\nb", 1, "one\n", "aone\n\nb", "aone\n\nb", "aone\n\nb", "aone\n\nb"},
        {"a\nb", 1, "one\r\n", "aone\n\nb", "aone\n\nb", "aone\n\nb", "aone\n\nb"},
    };
    enum { TYPES, PRESSES, PASTES, EDITS, EDITS_TEXT, SNIPPET, WAYS };
    const uint32_t rows_count = sizeof(rows) / sizeof(rows[0]);
    for (uint32_t index = 0; index < rows_count * 2U * WAYS; index += 1) {
        const uint32_t row = index / (WAYS * 2U);
        const uint32_t way = index % WAYS;
        const bool is_windows = index / WAYS % 2U == 1;
        const char *given = rows[row].given;
        world self;
        world_open(&self, rows[row].text);
        if (is_windows) {
            const uint32_t newline = BLK_NEWLINE_CRLF;
            TEST_CHECK(blk_document_newline_set(self.document, newline, 0, NULL) == BLK_OK);
        }
        const blk_selection place = {.anchor = rows[row].at, .cursor = rows[row].at};
        TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
        const blk_edit edit = {.start = rows[row].at,
            .end = rows[row].at,
            .text = letters(given),
            .text_bytes = strlen(given)};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        const blk_snippet snippet = snippet_of(given);
        if (way == TYPES) (void)run_with(&self, BLK_DO_TYPE, 0, given);
        if (way == PRESSES) (void)run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, given);
        if (way == PASTES) (void)run_with(&self, BLK_DO_PASTE, 0, given);
        if (way == EDITS) (void)blk_editor_edit(self.editor, &edit, 1, NULL);
        if (way == EDITS_TEXT) (void)blk_document_edit(self.document, &command, NULL);
        if (way == SNIPPET) (void)blk_editor_snippet(self.editor, &snippet, NULL);
        const char *expected = is_windows ? rows[row].with_crlf : rows[row].with_lf;
        if (is_windows && way == PRESSES) expected = rows[row].with_keys;
        text_is(&self, way == SNIPPET ? rows[row].with_snippet : expected);
        world_close(&self);
    }
}

static void a_snippet_goes_in(void) {
    world self;
    world_open(&self, "()");
    TEST_CHECK(run(&self, BLK_DO_SNIPPET_NEXT) == BLK_NOTHING_TO_DO);
    blk_snippet snippet = snippet_of("${1|one,two|} $TM_FILENAME $CLIPBOARD$0;");
    // An empty list has a pointer in some languages, and it is still the text (#823).
    const blk_snippet_edit none = {.start = 0};
    snippet.edits = &none;
    snippet.path = (blk_piece){.text = letters("/a/b.c"), .text_bytes = 6};
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
    text_is(&self, "one b.c ;()");
    selects(&self, 0, 3);
    blk_snippet_state state = state_of(&self);
    TEST_CHECK(state.is_open == 1 && state.has_previous == 0 && state.has_next == 1);
    TEST_CHECK(state.options_count == 2 && state.choice_start == 0 && state.choice_end == 3);
    blk_piece option = {.text = NULL};
    TEST_CHECK(blk_editor_snippet_option(self.editor, 1, &option) == BLK_OK);
    TEST_CHECK(option.text_bytes == 3 && memcmp(option.text, "two", 3) == 0);
    TEST_CHECK(blk_editor_snippet_option(self.editor, 2, &option) == BLK_INVALID);
    TEST_CHECK(run(&self, BLK_DO_SNIPPET_NEXT) == BLK_OK);
    selects(&self, 8, 8);
    state = state_of(&self);
    TEST_CHECK(state.is_open == 0 && state.options_count == 0);
    TEST_CHECK(blk_editor_snippet_option(self.editor, 0, &option) == BLK_INVALID);
    world_close(&self);
}

// The app writes with a tag while a snippet is open, and then a place that changes what it has is
// left. What it writes is of no step of the app, so an undo by the tag takes back only the rename
// (#813).
static void a_transform_is_in_no_step_of_the_app(void) {
    static const uint32_t kinds[] = {BLK_DO_SNIPPET_NEXT, BLK_DO_SNIPPET_FINISH};
    for (uint32_t index = 0; index < 4; index += 1) {
        world self;
        world_open(&self, "end\n");
        const blk_selection end = {.anchor = 3, .cursor = 3};
        TEST_CHECK(blk_editor_select(self.editor, &end, 1, NULL) == BLK_OK);
        const blk_snippet snippet = snippet_of(" [${1:state}, set${1/(.*)/${1:/capitalize}/}]$0");
        TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
        TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "foo") == BLK_OK);
        text_is(&self, "end [foo, setfoo]\n");
        const bool is_after = index >= 2; // Or before the letters of the snippet.
        const uint64_t start = is_after ? 17 : 0;
        const blk_edit edit = {
            .start = start, .end = start, .text = letters("RENAMED"), .text_bytes = 7};
        const blk_command rename = {.size = sizeof(rename), .edits = &edit, .count = 1, .tag = 7};
        TEST_CHECK(blk_document_edit(self.document, &rename, NULL) == BLK_OK);
        TEST_CHECK(run(&self, kinds[index % 2U]) == BLK_OK);
        text_is(&self, is_after ? "end [foo, setFoo]RENAMED\n" : "RENAMEDend [foo, setFoo]\n");
        uint32_t tag = 1;
        TEST_CHECK(blk_document_undo_tag(self.document, 0, &tag) == BLK_OK && tag == 0);
        TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
        text_is(&self, is_after ? "end [foo, setfoo]RENAMED\n" : "RENAMEDend [foo, setfoo]\n");
        TEST_CHECK(blk_document_undo_tag(self.document, 0, &tag) == BLK_OK && tag == 7);
        TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
        text_is(&self, "end [foo, setfoo]\n");
        world_close(&self);
    }
}

// Without anybody in the middle it is of the step of what was typed, as in Monaco.
static void a_transform_goes_with_what_was_typed(void) {
    world self;
    world_open(&self, "");
    const blk_snippet snippet = snippet_of("[${1:state}, set${1/(.*)/${1:/capitalize}/}]$0");
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "foo") == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_SNIPPET_NEXT) == BLK_OK);
    text_is(&self, "[foo, setFoo]");
    TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
    text_is(&self, "[state, setstate]");
    world_close(&self);
}

// Another window types, and a snippet that goes inside of another one here goes on with its step,
// as one that somebody accepts. What its places change at once is of the same step, and not of one
// more, which would keep cursors of the text of before the snippet.
static void a_transform_is_of_the_step_of_its_snippet(void) {
    world self;
    world_open(&self, "");
    blk_editor *other = NULL;
    const blk_editor_options options = options_of(&self);
    TEST_CHECK(blk_editor_create(&options, &other) == BLK_OK);
    const blk_snippet around = snippet_of("one two $1$0");
    TEST_CHECK(blk_editor_snippet(self.editor, &around, NULL) == BLK_OK);
    const blk_editor_command typed = {
        .size = sizeof(typed), .kind = BLK_DO_TYPE, .text = letters("x"), .text_bytes = 1};
    TEST_CHECK(blk_editor_do(other, &typed, NULL) == BLK_OK);
    selects(&self, 9, 9);
    blk_snippet snippet = snippet_of("${1:o\nxo} ${1/(o)/${1:/upcase}/g}$0");
    snippet.flags = BLK_SNIPPET_JOINED_TO_LAST;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
    text_is(&self, "one two xo\nxo O\nxO");
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(other, &undo, NULL) == BLK_OK);
    text_is(&self, "one two ");
    selects(&self, 8, 8);
    blk_editor_destroy(other);
    world_close(&self);
}

// The options of the active choice are these, asked in any order, and no more.
static void options_are(world *self, const char *const *options, uint32_t count) {
    TEST_CHECK(state_of(self).options_count == count);
    blk_piece option = {.text = NULL};
    for (uint32_t step = 0; step < 3U * count; step += 1) {
        const uint32_t index = step < count ? step : (step * 7U + 3U) % count;
        TEST_CHECK(blk_editor_snippet_option(self->editor, index, &option) == BLK_OK);
        TEST_CHECK(option.text_bytes == strlen(options[index]));
        TEST_CHECK(memcmp(option.text, options[index], (size_t)option.text_bytes) == 0);
    }
    TEST_CHECK(blk_editor_snippet_option(self->editor, count, &option) == BLK_INVALID);
    TEST_CHECK(blk_editor_snippet_option(self->editor, UINT32_MAX, &option) == BLK_INVALID);
}

// Each choice has its own ones: with another before and after, a copy of it, a snippet inside of
// another, several cursors, and one more snippet in the room of the one before.
static void the_options_of_each_choice(void) {
    static const char *const first[] = {"one", "t,wo", "three", "four"};
    static const char *const second[] = {"a", "b", "\xC3\xA9"};
    static const char *const inside[] = {"x", "y"};
    world self;
    world_open(&self, "\n");
    const blk_selection two[] = {{.anchor = 1, .cursor = 1}, {.anchor = 0, .cursor = 0}};
    TEST_CHECK(blk_editor_select(self.editor, two, 2, NULL) == BLK_OK);
    const blk_snippet both = snippet_of(
        "$2 ${1|one,t\\,wo,three,four|} ${3:c ${4:d}} ${2|a,b,\xC3\xA9|} $1$0");
    const blk_snippet nested = snippet_of("${1|x,y|}-${2:z}$0");
    for (uint32_t round = 0; round < 2; round += 1) {
        TEST_CHECK(blk_editor_snippet(self.editor, &both, NULL) == BLK_OK);
        options_are(&self, first, 4);
        TEST_CHECK(run(&self, BLK_DO_SNIPPET_NEXT) == BLK_OK);
        options_are(&self, second, 3);
        TEST_CHECK(run(&self, BLK_DO_SNIPPET_PREVIOUS) == BLK_OK);
        options_are(&self, first, 4);
        TEST_CHECK(blk_editor_snippet(self.editor, &nested, NULL) == BLK_OK);
        options_are(&self, inside, 2);
        TEST_CHECK(run(&self, BLK_DO_SNIPPET_LEAVE) == BLK_OK);
        TEST_CHECK(blk_editor_snippet(self.editor, &nested, NULL) == BLK_OK);
        options_are(&self, inside, 2);
        TEST_CHECK(run(&self, BLK_DO_SNIPPET_LEAVE) == BLK_OK);
    }
    world_close(&self);
}

// As many cursors as there may be, on every other line, and the first one is the last of the text.
static void every_cursor_to_the_edge(void) {
    world self;
    char text[(2U * CURSORS_MAX) + 1U];
    (void)memset(text, '\n', sizeof(text) - 1U);
    text[sizeof(text) - 1U] = '\0';
    world_open(&self, text);
    blk_selection selections[CURSORS_MAX];
    for (uint32_t index = 0; index < CURSORS_MAX; index += 1) {
        const uint64_t at = 2U * (uint64_t)(CURSORS_MAX - index);
        selections[index] = (blk_selection){.anchor = at, .cursor = at};
    }
    TEST_CHECK(blk_editor_select(self.editor, selections, CURSORS_MAX, NULL) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_DELETE_ALL_LEFT) == BLK_OK);
    TEST_CHECK(blk_text_end(blk_document_text(self.document)).byte == CURSORS_MAX);
    TEST_CHECK(blk_editor_selections(self.editor, selections, CURSORS_MAX) == CURSORS_MAX);
    TEST_CHECK(selections[0].cursor == CURSORS_MAX && selections[1].cursor < CURSORS_MAX);
    world_close(&self);
}

// Undo of everything. Whether it comes back to an empty text.
static bool undo_all(world *self) {
    while (run(self, BLK_DO_UNDO) == BLK_OK) continue;
    return blk_text_end(blk_document_text(self->document)).byte == 0;
}

// The transforms of a snippet are edits too, and the answer says if they forgot some undo.
static void what_a_snippet_forgets(void) {
    uint32_t times = 0;
    for (uint32_t letters_count = 0; letters_count < 48; letters_count += 1) {
        world self = {.memory = {.allocations = 0}};
        const blk_document_options document = {.size = sizeof(document),
            .allocator = app_allocator(&self.memory),
            .text_bytes_max = 64};
        TEST_CHECK(blk_document_create(&document, &self.document) == BLK_OK);
        const blk_editor_options options = options_of(&self);
        TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_OK);
        for (uint32_t index = 0; index < letters_count; index += 1) {
            TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "a") == BLK_OK);
        }
        TEST_CHECK(run(&self, BLK_DO_SELECT_ALL) == BLK_OK);
        (void)run(&self, BLK_DO_DELETE_LEFT);
        const blk_snippet snippet = snippet_of("${1:abcdefgh}${2/(.*)/ABCDEFGHIJKL/}$0");
        blk_editor_answer answer = {.size = sizeof(answer)};
        TEST_CHECK(blk_editor_snippet(self.editor, &snippet, &answer) == BLK_OK);
        bool is_told = answer.undo_forgotten > 0;
        const blk_editor_command next = {.size = sizeof(next), .kind = BLK_DO_SNIPPET_NEXT};
        for (uint32_t step = 0; step < 2; step += 1) {
            const bool was_told = is_told;
            TEST_CHECK(blk_editor_do(self.editor, &next, &answer) == BLK_OK);
            is_told = is_told || answer.undo_forgotten > 0;
            if (is_told && !was_told) times += 1;
        }
        TEST_CHECK(undo_all(&self) || is_told);
        world_close(&self);
    }
    TEST_CHECK(times > 0);
}

static void a_snippet_of_edits(void) {
    world self;
    world_open(&self, "foo(1)");
    const blk_snippet_edit edits[] = {
        {.start = 4, .end = 5, .text = {.text = letters("$1"), .text_bytes = 2}},
        {.start = 0, .end = 0, .text = {.text = letters("let ${1:x};"), .text_bytes = 11}},
    };
    blk_snippet snippet = {.size = sizeof(snippet), .edits = edits, .edits_count = 2};
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
    text_is(&self, "let x;foo(x)");
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "yz") == BLK_OK);
    text_is(&self, "let yz;foo(yz)");
    snippet.edits_count = 0;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_NOTHING_TO_DO);
    world_close(&self);
}

// There may be many more matches than cursors: the answer counts the ones that have none.
static void more_matches_than_cursors(void) {
    world self;
    char text[5U * CURSORS_MAX];
    for (uint32_t at = 0; at < sizeof(text); at += 1) text[at] = at % 2U == 0 ? 'a' : ' ';
    text[sizeof(text) - 1U] = '\0';
    world_open(&self, text);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_editor_command all = {.size = sizeof(all), .kind = BLK_DO_SELECT_MATCHES};
    TEST_CHECK(blk_editor_do(self.editor, &all, &answer) == BLK_OK);
    blk_selection selections[CURSORS_MAX];
    TEST_CHECK(blk_editor_selections(self.editor, selections, CURSORS_MAX) == CURSORS_MAX);
    TEST_CHECK(answer.cursors_left_out == (sizeof(text) / 2U) - CURSORS_MAX);
    world_close(&self);
}

// Each letter of the keyboard is a command: the ones that fit stay, and the answer counts them.
static void letters_that_do_not_fit(void) {
    world self = {.memory = {.allocations = 0}};
    const blk_document_options document = {
        .size = sizeof(document), .allocator = app_allocator(&self.memory), .text_bytes_max = 6};
    TEST_CHECK(blk_document_create(&document, &self.document) == BLK_OK);
    const blk_editor_options options = options_of(&self);
    TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_OK);
    blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = letters("ab\xC3\xA9"
                        "cdef"),
        .text_bytes = 8};
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(self.editor, &type, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.text_done == 6);
    text_is(&self, "ab\xC3\xA9"
                   "cd");
    type.flags = 0;
    TEST_CHECK(blk_editor_do(self.editor, &type, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.text_done == 0);
    text_is(&self, "ab\xC3\xA9"
                   "cd");
    world_close(&self);
}

// Cursors that copy nothing need no edit, and when one that is needed does not fit nothing is done.
static void edits_that_do_not_fit(void) {
    world self = {.memory = {.allocations = 0}};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self.memory),
        .text = letters("abc"),
        .text_bytes = 3,
        .text_bytes_max = 64};
    TEST_CHECK(blk_document_create(&document, &self.document) == BLK_OK);
    blk_editor_options options = options_of(&self);
    options.edits_max = 1;
    TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_OK);
    const blk_selection three[] = {{0, 0}, {1, 1}, {3, 3}};
    TEST_CHECK(blk_editor_select(self.editor, three, 3, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self, BLK_DO_COPY_LINES, BLK_HOW_DOWN, NULL) == BLK_OK);
    text_is(&self, "abc\nabc");
    TEST_CHECK(blk_editor_selections(self.editor, NULL, 0) == 3);
    // With one of them in the other line there are two copies.
    const blk_selection two[] = {{0, 0}, {5, 5}};
    TEST_CHECK(blk_editor_select(self.editor, two, 2, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self, BLK_DO_COPY_LINES, BLK_HOW_DOWN, NULL) == BLK_LIMIT_REACHED);
    text_is(&self, "abc\nabc");
    world_close(&self);
}

// What a command would write is counted in 64 bits: past 4 GiB, 32 of them say that it is small.
static void more_than_four_gigabytes_do_not_fit(void) {
    world self;
    world_open(&self, "");
    // Each line gets as wide as the widest one: 65,537 lines of 65,535 letters.
    static uint8_t block[131071];
    memset(block, 'x', 65535);
    memset(&block[65535], '\n', 65536);
    const blk_editor_command paste = {.size = sizeof(paste),
        .kind = BLK_DO_PASTE,
        .flags = BLK_HOW_BLOCK,
        .text = block,
        .text_bytes = sizeof(block)};
    TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_LIMIT_REACHED);
    text_is(&self, "");
    // A place and 10,737 more with its text: 2^32 bytes and 17,944 more.
    static uint8_t places[5U + 399980U + (2U * 10737U)] = "${1:";
    memset(&places[4], 'x', 399980);
    places[399984] = '}';
    for (uint32_t at = 399985; at < sizeof(places); at += 2) {
        places[at] = '$';
        places[at + 1U] = '1';
    }
    const uint32_t flags[] = {BLK_SNIPPET_KEEPING_BLANKS, 0};
    for (uint32_t index = 0; index < 2; index += 1) {
        const blk_snippet snippet = {.size = sizeof(snippet),
            .flags = flags[index],
            .text = {.text = places, .text_bytes = sizeof(places)}};
        TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_LIMIT_REACHED);
        text_is(&self, "");
    }
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "a") == BLK_OK);
    text_is(&self, "a");
    world_close(&self);
}

// A text that is not UTF-8 is refused by every call that takes one.
static void what_is_not_utf8_is_invalid(void) {
    world self;
    world_open(&self, "a");
    const blk_piece wrong = {.text = letters("\x80"), .text_bytes = 1};
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "\x80") == BLK_INVALID);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "b\xC3") == BLK_INVALID);
    const blk_editor_command paste = {.size = sizeof(paste),
        .kind = BLK_DO_PASTE,
        .text = letters("b"),
        .text_bytes = 1,
        .texts = &wrong,
        .texts_count = 1};
    TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_INVALID);
    const blk_find find = {.size = sizeof(find),
        .fields = BLK_FIND_TEXT,
        .text = wrong.text,
        .text_bytes = wrong.text_bytes};
    TEST_CHECK(blk_editor_find_set(self.editor, &find) == BLK_INVALID);
    const blk_editor_settings settings = {.size = sizeof(settings),
        .word_separators = wrong.text,
        .word_separators_bytes = wrong.text_bytes};
    TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == BLK_INVALID);
    blk_snippet snippet = snippet_of("\x80");
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_INVALID);
    snippet = snippet_of("$CLIPBOARD");
    snippet.clipboard = wrong;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_INVALID);
    text_is(&self, "a");
    world_close(&self);
}

static void a_wrong_snippet_changes_nothing(void) {
    world self;
    world_open(&self, "é");
    blk_snippet snippet = snippet_of("x");
    snippet.size -= 1U;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_INVALID);
    snippet = snippet_of("x");
    snippet.flags = 2U * BLK_SNIPPET_WITHOUT_TOKENS;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_UNSUPPORTED);
    snippet = snippet_of("x");
    snippet.offset_minutes = 1441;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_INVALID);
    snippet = snippet_of("x");
    snippet.time_ms = INT64_MIN;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_INVALID);
    snippet = snippet_of("x");
    snippet.clipboard.text_bytes = 1;
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_INVALID);
    const blk_piece text = {.text = letters("x"), .text_bytes = 1};
    const blk_snippet_edit wrong[] = {
        {.start = 0, .end = 1, .text = text}, // Half of a letter.
        {.start = 2, .end = 0, .text = text},
        {.start = 0, .end = 2, .text = text, .blanks = 3},
        {.start = 0, .end = 2, .text = text, .reserved = 1},
    };
    for (uint32_t index = 0; index < 4; index += 1) {
        snippet = (blk_snippet){.size = sizeof(snippet), .edits = &wrong[index], .edits_count = 1};
        const blk_result expected = index < 2 ? BLK_INVALID : BLK_UNSUPPORTED;
        TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == expected);
    }
    text_is(&self, "é");
    TEST_CHECK(state_of(&self).is_open == 0);
    world_close(&self);
}

// Text that the mouse drags, what goes to the clipboard, the mark, and the values.
static void small_commands(void) {
    world self;
    world_open(&self, "one 1\ntwo");
    const blk_selection word = {.anchor = 0, .cursor = 3};
    TEST_CHECK(blk_editor_select(self.editor, &word, 1, NULL) == BLK_OK);
    blk_editor_command drop = {
        .size = sizeof(drop), .kind = BLK_DO_DROP, .flags = BLK_HOW_COPYING, .place = 9, .from = 1};
    TEST_CHECK(blk_editor_do(self.editor, &drop, NULL) == BLK_OK);
    text_is(&self, "one 1\ntwoone");
    selects(&self, 9, 12);
    drop.from = 99;
    TEST_CHECK(blk_editor_do(self.editor, &drop, NULL) == BLK_INVALID);
    blk_copied copied[2] = {{.start = 99}, {.start = 99}};
    TEST_CHECK(blk_editor_copied(self.editor, copied, 2) == 1);
    TEST_CHECK(copied[0].start == 9 && copied[0].end == 12 && copied[0].is_line == 0);
    const blk_selection places[] = {{.anchor = 5, .cursor = 5}, {.anchor = 7, .cursor = 6}};
    TEST_CHECK(blk_editor_select(self.editor, places, 2, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_copied(self.editor, copied, 2) == 2);
    TEST_CHECK(copied[0].start == 0 && copied[0].end == 5 && copied[0].is_line == 1);
    TEST_CHECK(copied[1].start == 6 && copied[1].end == 7 && copied[1].is_line == 0);
    // As many as fit.
    copied[1].start = 99;
    TEST_CHECK(blk_editor_copied(self.editor, copied, 1) == 2);
    TEST_CHECK(copied[1].start == 99);
    TEST_CHECK(run(&self, BLK_DO_VALUE_NEXT) == BLK_OK);
    text_is(&self, "one 2\ntwoone");
    selects(&self, 5, 5);
    TEST_CHECK(run(&self, BLK_DO_MARK_SELECT) == BLK_NOTHING_TO_DO);
    TEST_CHECK(run(&self, BLK_DO_MARK_SET) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_TOP) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_MARK_SELECT) == BLK_OK);
    selects(&self, 5, 0);
    TEST_CHECK(run(&self, BLK_DO_FINAL_BREAK) == BLK_OK);
    text_is(&self, "one 2\ntwoone\n");
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, "a\xE2\x80\xA8") == BLK_OK);
    TEST_CHECK(blk_text_has_unusual_breaks(blk_document_text(self.document)) == 1);
    TEST_CHECK(run(&self, BLK_DO_UNUSUAL_BREAKS) == BLK_OK);
    TEST_CHECK(blk_text_has_unusual_breaks(blk_document_text(self.document)) == 0);
    text_is(&self, "a\ntwoone\n");
    world_close(&self);
}

static void the_word_at_a_place(void) {
    world self;
    world_open(&self, "one\ntwo - three");
    blk_range word = {.start = 0};
    TEST_CHECK(blk_editor_word(self.editor, 7, &word) == BLK_OK);
    TEST_CHECK(word.start == 4 && word.end == 7);
    TEST_CHECK(blk_editor_word(self.editor, 8, &word) == BLK_NOTHING_TO_DO);
    TEST_CHECK(word.start == 4 && word.end == 7);
    TEST_CHECK(blk_editor_word(self.editor, 99, &word) == BLK_INVALID);
    world_close(&self);
}

typedef struct ruled {
    world world;
    blk_languages *languages;
} ruled;

static void ruled_open(ruled *self, const blk_grammar *grammar, const char *text) {
    world_open(&self->world, text);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->world.editor, self->languages, 0) == BLK_OK);
}

static void ruled_close(ruled *self) {
    TEST_CHECK(blk_editor_language_set(self->world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self->languages);
    world_close(&self->world);
}

static uint32_t new_line_at(const world *self, uint64_t place) {
    uint32_t columns = 1000;
    const blk_result result = blk_editor_new_line_indent(self->editor, place, 0, 0, 0, &columns);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    TEST_CHECK((result == BLK_OK) == (columns != 1000));
    return columns;
}

static void the_indentation_of_a_block(void) {
    ruled self;
    ruled_open(&self, blk_grammar_cpp(), "    f({})\n");
    blk_block_indent indent = {.inside = 99};
    blk_editor *editor = self.world.editor;
    TEST_CHECK(blk_editor_new_block_indent(editor, 7, 4, 4, 0, &indent) == BLK_OK);
    TEST_CHECK(indent.inside == 8 && indent.after == 4);
    TEST_CHECK(new_line_at(&self.world, 7) == 4);
    TEST_CHECK(blk_editor_new_block_indent(editor, 9, 4, 4, 0, &indent) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_editor_new_block_indent(editor, 99, 4, 4, 0, &indent) == BLK_INVALID);
    ruled_close(&self);
}

static void the_indentation_of_a_new_line(void) {
    ruled self;
    ruled_open(&self, blk_grammar_python(), "def f(x):\n    y = [x]\n    if y:\n");
    TEST_CHECK(new_line_at(&self.world, 9) == 4);
    TEST_CHECK(new_line_at(&self.world, 21) == 1000); // Python says nothing of it.
    TEST_CHECK(new_line_at(&self.world, 31) == 8);
    text_is(&self.world, "def f(x):\n    y = [x]\n    if y:\n");
    uint32_t columns = 1000;
    blk_editor *editor = self.world.editor;
    TEST_CHECK(blk_editor_new_line_indent(editor, 99, 0, 0, 0, &columns) == BLK_INVALID);
    TEST_CHECK(blk_editor_new_line_indent(editor, 9, 0, 0, 1, &columns) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_editor_new_line_indent(editor, 9, 101, 0, 0, &columns) == BLK_INVALID);
    TEST_CHECK(blk_editor_new_line_indent(editor, 9, 0, 101, 0, &columns) == BLK_INVALID);
    TEST_CHECK(columns == 1000);
    // Who writes the line has its own sizes. A size of zero is one tab.
    TEST_CHECK(blk_editor_new_line_indent(editor, 9, 8, 2, 0, &columns) == BLK_OK);
    TEST_CHECK(columns == 2);
    TEST_CHECK(blk_editor_new_line_indent(editor, 9, 8, 0, 0, &columns) == BLK_OK);
    TEST_CHECK(columns == 8);
    columns = 1000;
    // An app that wants no rules has none.
    const blk_editor_settings keeps = {
        .size = sizeof(keeps), .tab_size = 4, .auto_indent = BLK_INDENT_KEEP};
    TEST_CHECK(blk_editor_settings_set(editor, &keeps) == BLK_OK);
    TEST_CHECK(new_line_at(&self.world, 9) == 1000 && columns == 1000);
    ruled_close(&self);
    world plain;
    world_open(&plain, "def f(x):");
    TEST_CHECK(new_line_at(&plain, 9) == 1000);
    world_close(&plain);
}

// What Enter writes at a place is what the function said. False if it said nothing.
static bool new_line_is_as_enter(const blk_grammar *grammar, const char *text, uint64_t place) {
    ruled self;
    ruled_open(&self, grammar, text);
    const blk_text *after = blk_document_text(self.world.document);
    const uint64_t lines_before = blk_text_end(after).line;
    const uint32_t columns = new_line_at(&self.world, place);
    const blk_selection at = {.anchor = place, .cursor = place};
    TEST_CHECK(blk_editor_select(self.world.editor, &at, 1, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self.world, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n") == BLK_OK);
    after = blk_document_text(self.world.document);
    uint8_t bytes[256];
    uint64_t got = 0;
    TEST_CHECK(blk_text_read(after, 0, bytes, sizeof(bytes), &got) == BLK_OK);
    // With two line breaks, it is the last line.
    const uint64_t lines = blk_text_end(after).line - lines_before;
    TEST_CHECK(lines == 1 || lines == 2);
    uint64_t start = place + 1U;
    while (lines == 2 && bytes[start] != '\n') start += 1;
    if (lines == 2) start += 1;
    uint32_t written = 0;
    while (start + written < got && bytes[start + written] == ' ') written += 1;
    // The blanks that were after the place may stay after the indentation.
    uint32_t blanks = 0;
    while (text[place + blanks] == ' ') blanks += 1;
    const bool is_ruled = columns != 1000;
    TEST_CHECK(!is_ruled || columns == written || columns + blanks == written);
    ruled_close(&self);
    return is_ruled;
}

static void a_new_line_is_as_enter(void) {
    static const char script[] = "function f(a) {\n    if (a) {\n        g({});\n    }\n"
                                 "    /** x */\n    for (;;)\n        h([a, 1]);\n\n}\n";
    static const char ruby[] = "class A\n    def f(x)\n        if x\n            y\n"
                               "        else\n        end\n    end\nend\n";
    uint32_t ruled_places = 0;
    for (uint64_t place = 0; place < sizeof(script); place += 1) {
        ruled_places += new_line_is_as_enter(blk_grammar_typescript(), script, place) ? 1U : 0U;
    }
    TEST_CHECK(ruled_places == 14);
    ruled_places = 0;
    for (uint64_t place = 0; place < sizeof(ruby); place += 1) {
        ruled_places += new_line_is_as_enter(blk_grammar_ruby(), ruby, place) ? 1U : 0U;
    }
    TEST_CHECK(ruled_places > 60);
}

// The columns of the indentation that Enter writes at the end of the first line of a text.
static uint32_t enter_columns(world *self, uint32_t tab_size) {
    const uint64_t place = blk_text_end(blk_document_text(self->document)).byte;
    const blk_selection at = {.anchor = place, .cursor = place};
    TEST_CHECK(blk_editor_select(self->editor, &at, 1, NULL) == BLK_OK);
    TEST_CHECK(run_with(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n") == BLK_OK);
    uint8_t bytes[256];
    uint64_t got = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->document), place + 1U, bytes, sizeof(bytes),
                   &got) == BLK_OK);
    uint32_t columns = 0;
    for (uint64_t at_byte = 0; at_byte < got; at_byte += 1) {
        const bool is_tab = bytes[at_byte] == '\t';
        TEST_CHECK(is_tab || bytes[at_byte] == ' ');
        columns += is_tab ? tab_size - (columns % tab_size) : 1U;
    }
    return columns;
}

// The call says one level more than what is seen, with any sizes (#365). Enter does the same with
// spaces. With tabs it writes one more of them, as Monaco does, however wide a level is.
static void a_new_line_with_every_size(void) {
    static const uint32_t sizes[] = {2, 4, 8};
    for (uint32_t index = 0; index < 18U; index += 1) {
        const uint32_t tab_size = sizes[index % 3U];
        const uint32_t indent_size = sizes[index / 3U % 3U];
        const bool has_tabs = index >= 9U;
        const uint32_t seen = has_tabs ? tab_size : 8U;
        ruled self;
        ruled_open(&self, blk_grammar_typescript(), has_tabs ? "\tif (b) {" : "        if (b) {");
        const blk_editor_settings settings = {.size = sizeof(settings),
            .tab_size = tab_size,
            .indent_size = indent_size,
            .flags = has_tabs ? BLK_SETTING_TABS : 0U};
        TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
        const uint64_t place = blk_text_end(blk_document_text(self.world.document)).byte;
        const uint32_t columns = new_line_at(&self.world, place);
        TEST_CHECK(columns == seen + indent_size - (seen % indent_size));
        const uint32_t written = enter_columns(&self.world, tab_size);
        TEST_CHECK(written == (has_tabs ? 2U * tab_size : columns));
        ruled_close(&self);
    }
}

// Up to the first `z`.
static uint64_t word_without_z(void *context, const uint8_t *text, uint64_t text_bytes) {
    *(uint32_t *)context += 1U;
    uint64_t size = 0;
    while (size < text_bytes && text[size] != 'z') size += 1;
    return size;
}

static void linked_ranges(void) {
    world self;
    world_open(&self, "<a></a>é");
    const blk_range ranges[] = {{.start = 5, .end = 6}, {.start = 1, .end = 2}};
    TEST_CHECK(blk_editor_link(self.editor, ranges, 2, NULL, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(run(&self, BLK_DO_RIGHT) == BLK_OK);
    uint32_t calls = 0;
    TEST_CHECK(blk_editor_link(self.editor, ranges, 2, word_without_z, &calls) == BLK_OK);
    blk_range linked[2] = {{.start = 99}, {.start = 99}};
    TEST_CHECK(blk_editor_linked(self.editor, linked, 1) == 2);
    TEST_CHECK(linked[0].start == 1 && linked[0].end == 2);
    TEST_CHECK(linked[1].start == 99);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "b") == BLK_OK);
    text_is(&self, "<ba></ba>é");
    TEST_CHECK(blk_editor_linked(self.editor, linked, 2) == 2);
    TEST_CHECK(linked[1].start == 6 && linked[1].end == 8);
    TEST_CHECK(calls == 1);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "z") == BLK_OK);
    text_is(&self, "<bza></ba>é");
    TEST_CHECK(blk_editor_linked(self.editor, linked, 2) == 0);
    TEST_CHECK(run(&self, BLK_DO_UNDO) == BLK_OK);
    text_is(&self, "<a></a>é");
    TEST_CHECK(blk_editor_link(self.editor, ranges, 2, NULL, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_link(self.editor, NULL, 0, NULL, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_linked(self.editor, NULL, 0) == 0);
    const blk_range wrong[] = {
        {.start = 2, .end = 1}, {.start = 8, .end = 9}, {.start = 7, .end = 99}};
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(blk_editor_link(self.editor, &wrong[index], 1, NULL, NULL) == BLK_INVALID);
    }
    world_close(&self);
}

// A selection from one range to the other: the letter that is typed is of both, and stays.
static void a_letter_over_two_linked_ranges(void) {
    static const blk_selection over[] = {{.anchor = 0, .cursor = 6}, {.anchor = 6, .cursor = 0}};
    static const blk_range ranges[] = {{.start = 0, .end = 3}, {.start = 4, .end = 7}};
    for (uint32_t index = 0; index < 2; index += 1) {
        world self;
        world_open(&self, "foo foo");
        TEST_CHECK(blk_editor_select(self.editor, &over[index], 1, NULL) == BLK_OK);
        TEST_CHECK(blk_editor_link(self.editor, ranges, 2, NULL, NULL) == BLK_OK);
        TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "x") == BLK_OK);
        text_is(&self, "xo");
        TEST_CHECK(blk_editor_linked(self.editor, NULL, 0) == 0);
        world_close(&self);
    }
    // One that is all in the first range changes both, also beside the other one.
    static const blk_selection inside = {.anchor = 1, .cursor = 3};
    world self;
    world_open(&self, "foo.foo");
    TEST_CHECK(blk_editor_select(self.editor, &inside, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_link(self.editor, ranges, 2, NULL, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "x") == BLK_OK);
    text_is(&self, "fx.fx");
    world_close(&self);
}

// `issue #168836`: an indentation that is the size of a tab changes with it.
static void the_indentation_follows_the_tab(void) {
    blk_editor_settings settings = {.size = sizeof(settings), .tab_size = 2};
    world self;
    world_open_with(&self, "a", &settings);
    TEST_CHECK(run(&self, BLK_DO_INDENT) == BLK_OK);
    text_is(&self, "  a");
    settings.tab_size = 4;
    TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_INDENT) == BLK_OK);
    text_is(&self, "    a");
    world_close(&self);
}

// The app makes the text shorter, and what comes next reads where the cursor is now (#7).
static void a_command_after_the_app_edits(void) {
    static world self;
    const blk_editor_settings indents = {
        .size = sizeof(indents), .flags = BLK_SETTING_PASTE_INDENTS};
    world_open_with(&self, "one\ntwo\nthree", &indents);
    const blk_edit edit = {.start = 3, .end = 13};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const blk_selection last = {.anchor = 13, .cursor = 13};
    TEST_CHECK(blk_editor_select(self.editor, &last, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self, BLK_DO_PASTE, BLK_HOW_KEYBOARD, "x") == BLK_OK);
    text_is(&self, "onex");
    world_close(&self);
    // One that may not write, with ranges that change together.
    const blk_editor_settings read_only = {
        .size = sizeof(read_only), .flags = BLK_SETTING_READ_ONLY};
    world_open_with(&self, "one\ntwo\none", &read_only);
    const blk_range ranges[] = {{.start = 0, .end = 3}, {.start = 8, .end = 11}};
    const blk_selection end = {.anchor = 11, .cursor = 11};
    TEST_CHECK(blk_editor_select(self.editor, &end, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_link(self.editor, ranges, 2, NULL, NULL) == BLK_OK);
    const blk_edit shorter = {.start = 2, .end = 11};
    const blk_command take = {.size = sizeof(take), .edits = &shorter, .count = 1};
    TEST_CHECK(blk_document_edit(self.document, &take, NULL) == BLK_OK);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "x") == BLK_NOTHING_TO_DO);
    selects(&self, 2, 2);
    world_close(&self);
}

// Any number in a limit is taken or refused, and it never ends the program (#37 and #70).
static void any_limit_is_good_or_not(void) {
    static world self;
    world_open(&self, "a");
    blk_editor_options options = options_of(&self);
    uint32_t *const limits[] = {&options.cursors_max, &options.edits_max, &options.text_bytes_max,
        &options.undo_groups_max, &options.undo_selections_max, &options.line_bytes_max,
        &options.closed_max, &options.compose_bytes_max, &options.sort_lines_max,
        &options.cursor_undo_selections_max, &options.find_bytes_max, &options.snippet_markers_max,
        &options.snippet_bytes_max, &options.snippet_edits_max, &options.linked_ranges_max};
    for (uint32_t index = 0; index < sizeof(limits) / sizeof(limits[0]); index += 1) {
        const uint32_t usual = *limits[index];
        blk_editor *editor = NULL;
        *limits[index] = 1;
        const bool is_refused = limits[index] == &options.snippet_markers_max;
        const blk_result made = blk_editor_create(&options, &editor);
        TEST_CHECK(made == (is_refused ? BLK_INVALID : BLK_OK));
        if (made == BLK_OK) blk_editor_destroy(editor);
        *limits[index] = UINT32_MAX;
        TEST_CHECK(blk_editor_create(&options, &editor) == BLK_INVALID);
        *limits[index] = (UINT32_MAX / 4U) - 1U;
        self.memory.fails_at = self.memory.allocations + 1U;
        TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OUT_OF_MEMORY);
        self.memory.fails_at = 0;
        *limits[index] = usual;
    }
    world_close(&self);
}

// As in C, any number but zero is true (#146).
static void any_number_is_true(void) {
    static world self;
    world_open(&self, "a");
    blk_editor_focus_set(self.editor, 4);
    TEST_CHECK(bk_api_editor(self.editor)->has_focus);
    blk_editor_focus_set(self.editor, 0);
    TEST_CHECK(!bk_api_editor(self.editor)->has_focus);
    // The flags of an app, as they are (#299).
    const blk_find find = {.size = sizeof(find),
        .fields = BLK_FIND_REVEALED | BLK_FIND_REGEX | BLK_FIND_WHOLE_WORD | BLK_FIND_MATCHING_CASE,
        .is_revealed = 2,
        .is_regex = 4,
        .is_whole_word = 1U << 31U,
        .is_matching_case = UINT32_MAX};
    TEST_CHECK(blk_editor_find_set(self.editor, &find) == BLK_OK);
    blk_find now = {.size = sizeof(now)};
    TEST_CHECK(blk_editor_find_get(self.editor, &now) == BLK_OK);
    TEST_CHECK(now.is_revealed == 1 && now.is_regex == 1);
    TEST_CHECK(now.is_whole_word == 1 && now.is_matching_case == 1);
    world_close(&self);
}

// The snippet is in the text and the transform of the place that it leaves does not fit: trying
// again would write it twice (#48).
static void a_transform_left_out_is_not_a_refusal(void) {
    world self;
    world_open(&self, "");
    blk_snippet snippet = {
        .size = sizeof(snippet), .text = {.text = letters("<${1:a}>$2"), .text_bytes = 10}};
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
    static char large[60000];
    static const char first[] = "${1:foo}${1/.*/";
    static const char last[] = "/}$2";
    memset(large, 'L', sizeof(large));
    memcpy(large, first, sizeof(first) - 1U);
    memcpy(&large[sizeof(large) - sizeof(last)], last, sizeof(last));
    snippet.text = (blk_piece){.text = letters(large), .text_bytes = sizeof(large) - 1U};
    static char typed[8001];
    memset(typed, 't', sizeof(typed) - 1U);
    TEST_CHECK(run_with(&self, BLK_DO_TYPE, 0, typed) == BLK_OK);
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, &answer) == BLK_OK);
    TEST_CHECK(answer.transforms_left_out == 1);
    TEST_CHECK(blk_text_end(blk_document_text(self.document)).byte < 8100);
    world_close(&self);
}

// A command does not take the memory of its own document, which may move while it makes room
// (#302).
static void text_of_the_document_itself(void) {
    world self;
    world_open(&self, "one two");
    const uint8_t *own = NULL;
    uint64_t own_bytes = 0;
    TEST_CHECK(blk_text_chunk(blk_document_text(self.document), 4, &own, &own_bytes) == BLK_OK);
    TEST_CHECK(own_bytes == 3);
    static const uint32_t kinds[] = {BLK_DO_TYPE, BLK_DO_PASTE};
    for (uint32_t index = 0; index < 2U; index += 1) {
        const blk_editor_command command = {
            .size = sizeof(command), .kind = kinds[index], .text_bytes = own_bytes, .text = own};
        TEST_CHECK(blk_editor_do(self.editor, &command, NULL) == BLK_INVALID);
        text_is(&self, "one two");
    }
    char copy[4] = {0};
    memcpy(copy, own, 3);
    TEST_CHECK(run_with(&self, BLK_DO_PASTE, 0, copy) == BLK_OK);
    text_is(&self, "twoone two");
    world_close(&self);
}

#define MANY_CURSORS UINT32_C(10000)

// With the options that an app does not touch: typing, deleting and undo of a word (#11).
static void thousands_of_cursors(void) {
    static char text[(2U * MANY_CURSORS) + 1U];
    static blk_selection selections[MANY_CURSORS];
    for (uint32_t index = 0; index < MANY_CURSORS; index += 1) {
        const uint64_t at = UINT64_C(2) * index;
        text[at] = 'a';
        text[at + 1U] = '\n';
        selections[index] = (blk_selection){.anchor = at, .cursor = at};
    }
    world self = {.memory = {.allocations = 0}};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self.memory),
        .text = letters(text),
        .text_bytes = sizeof(text) - 1U,
        .text_bytes_max = 1U << 26U};
    TEST_CHECK(blk_document_create(&document, &self.document) == BLK_OK);
    blk_editor_options options = options_of(&self);
    options.cursors_max = MANY_CURSORS;
    TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_OK);
    TEST_CHECK(blk_editor_select(self.editor, selections, MANY_CURSORS, NULL) == BLK_OK);
    for (uint32_t key = 0; key < 5; key += 1) {
        TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "x") == BLK_OK);
    }
    TEST_CHECK(blk_text_end(blk_document_text(self.document)).byte == UINT64_C(7) * MANY_CURSORS);
    TEST_CHECK(run_with(&self, BLK_DO_UNDO, 0, NULL) == BLK_OK);
    TEST_CHECK(blk_text_end(blk_document_text(self.document)).byte == UINT64_C(2) * MANY_CURSORS);
    TEST_CHECK(blk_editor_selections(self.editor, NULL, 0) == MANY_CURSORS);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self.document, &info) == BLK_OK);
    TEST_CHECK(info.can_undo == 0);
    world_close(&self);
}

// A paste that does not fit changes nothing, also of the blanks that Enter left (#60).
static void enter_after_a_refused_paste(void) {
    static char large[70001];
    memset(large, 'p', sizeof(large) - 1U);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        world self;
        world_open(&self, "    a");
        TEST_CHECK(run(&self, BLK_DO_BOTTOM) == BLK_OK);
        TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n") == BLK_OK);
        if (turn == 1) {
            TEST_CHECK(run_with(&self, BLK_DO_PASTE, 0, large) == BLK_LIMIT_REACHED);
            TEST_CHECK(blk_document_reserve(self.document, 1U << 20U) == BLK_OK);
        }
        TEST_CHECK(run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n") == BLK_OK);
        text_is(&self, "    a\n\n    ");
        world_close(&self);
    }
}

// Writes a quote with an input method over 300 letters. Its end puts the letters between quotes.
// Before that, the document is filled with pastes until one of so many bytes does not fit, or not
// at all with zero. True if the end did not fit at first.
static bool composition_ends(uint32_t filled) {
    static char text[1001];
    static uint8_t got[512];
    TEST_CHECK(filled < 1000U);
    memset(text, 'a', 300);
    text[300] = 0;
    world self;
    world_open(&self, text);
    const blk_allocator allocator = app_allocator(&self.memory);
    memset(text, 'b', 1000);
    text[999] = '\n';
    text[1000] = 0;
    while (filled > 0 && run_with(&self, BLK_DO_PASTE, 0, text) == BLK_OK) continue;
    text[filled] = 0;
    while (filled > 0 && run_with(&self, BLK_DO_PASTE, 0, text) == BLK_OK) continue;
    const uint64_t before = blk_text_end(blk_document_text(self.document)).byte - 300U;
    const blk_grammar *grammar = blk_grammar_c();
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self.editor, languages, 0) == BLK_OK);
    const blk_selection all = {.anchor = before, .cursor = before + 300U};
    TEST_CHECK(blk_editor_select(self.editor, &all, 1, NULL) == BLK_OK);
    (void)run(&self, BLK_DO_COMPOSE_START);
    bool is_refused = false;
    if (run_with(&self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\"") == BLK_OK) {
        blk_result end = run_with(&self, BLK_DO_COMPOSE_END, BLK_HOW_KEYBOARD, NULL);
        is_refused = end != BLK_OK;
        if (is_refused) {
            TEST_CHECK(end == BLK_LIMIT_REACHED);
            TEST_CHECK(blk_document_reserve(self.document, 1U << 20U) == BLK_OK);
            end = run_with(&self, BLK_DO_COMPOSE_END, BLK_HOW_KEYBOARD, NULL);
        }
        TEST_CHECK(end == BLK_OK);
        uint64_t size = 0;
        const blk_text *now = blk_document_text(self.document);
        TEST_CHECK(blk_text_read(now, before, got, sizeof(got), &size) == BLK_OK);
        TEST_CHECK(size == 302);
        TEST_CHECK(got[0] == '"' && got[1] == 'a' && got[300] == 'a' && got[301] == '"');
        // It ended, and only once.
        TEST_CHECK(
            run_with(&self, BLK_DO_COMPOSE_END, BLK_HOW_KEYBOARD, NULL) == BLK_NOTHING_TO_DO);
    }
    TEST_CHECK(blk_editor_language_set(self.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(languages);
    world_close(&self);
    return is_refused;
}

// Trying again after more room gives the same as if there had been room (#60).
static void a_composition_ends_later(void) {
    uint32_t refused = 0;
    TEST_CHECK(!composition_ends(0));
    // The quote fits, as the 300 letters go, and then one byte is missing for its end.
    for (uint32_t filled = 225; filled < 245U; filled += 1) {
        if (composition_ends(filled)) refused += 1;
    }
    TEST_CHECK(refused > 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does_all_day),
        TEST_CASE(enter_after_a_refused_paste),
        TEST_CASE(a_composition_ends_later),
        TEST_CASE(small_commands),
        TEST_CASE(linked_ranges),
        TEST_CASE(a_letter_over_two_linked_ranges),
        TEST_CASE(the_word_at_a_place),
        TEST_CASE(the_indentation_of_a_new_line),
        TEST_CASE(the_indentation_of_a_block),
        TEST_CASE(a_new_line_is_as_enter),
        TEST_CASE(a_new_line_with_every_size),
        TEST_CASE(cursors_and_paste),
        TEST_CASE(settings_of_the_app),
        TEST_CASE(wrong_options_are_invalid),
        TEST_CASE(wrong_commands_are_invalid),
        TEST_CASE(edits_of_others),
        TEST_CASE(every_setting_reaches_the_core),
        TEST_CASE(every_way_reaches_the_core),
        TEST_CASE(a_key_waits_for_the_colours),
        TEST_CASE(two_keys_keep_the_colours_of_the_rest),
        TEST_CASE(a_key_goes_on_without_tokens),
        TEST_CASE(colours_of_another_document_are_invalid),
        TEST_CASE(a_paste_waits_open),
        TEST_CASE(a_paste_waits_in_a_linked_range),
        TEST_CASE(a_paste_that_waits_is_formatted),
        TEST_CASE(who_hears_changes_while_typing),
        TEST_CASE(who_hears_changes_while_a_paste_waits),
        TEST_CASE(what_was_asked_before_a_paste_waits),
        TEST_CASE(a_sequence_ends_with_its_editor),
        TEST_CASE(occurrences_and_find),
        TEST_CASE(a_return_where_a_line_ends),
        TEST_CASE(a_snippet_goes_in),
        TEST_CASE(a_transform_is_in_no_step_of_the_app),
        TEST_CASE(a_transform_goes_with_what_was_typed),
        TEST_CASE(a_transform_is_of_the_step_of_its_snippet),
        TEST_CASE(the_options_of_each_choice),
        TEST_CASE(every_cursor_to_the_edge),
        TEST_CASE(what_a_snippet_forgets),
        TEST_CASE(a_snippet_of_edits),
        TEST_CASE(a_wrong_snippet_changes_nothing),
        TEST_CASE(what_is_not_utf8_is_invalid),
        TEST_CASE(letters_that_do_not_fit),
        TEST_CASE(more_than_four_gigabytes_do_not_fit),
        TEST_CASE(edits_that_do_not_fit),
        TEST_CASE(more_matches_than_cursors),
        TEST_CASE(the_indentation_follows_the_tab),
        TEST_CASE(a_command_after_the_app_edits),
        TEST_CASE(any_limit_is_good_or_not),
        TEST_CASE(any_number_is_true),
        TEST_CASE(a_transform_left_out_is_not_a_refusal),
        TEST_CASE(text_of_the_document_itself),
        TEST_CASE(thousands_of_cursors),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
