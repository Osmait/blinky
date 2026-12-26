// An app that gives any command to an editor, with small limits. Whatever it asks for, the editor
// may refuse it, but then nothing changes; the selections are always places of the text; and undo
// of everything gives the first text back.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/lexer_app.h"
#include "api/objects.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX 4096U
#define CURSORS_MAX 8U
#define PIECES_MAX 3U
#define LANGUAGES 3U
#define STEPS_MAX 200U
#define HISTORY_MAX 4096U
#define RANGES_MAX 5U
#define TOKENS_MAX 8U

// A new command may need something of the app first, as the brackets and `blk_growing`. Without it
// there is nothing to do, and nothing is tested.
_Static_assert(BK_API_DO_LAST == BLK_DO_LINE_BREAK, "a command that this fuzzer does not know");

typedef struct copy {
    uint8_t text[TEXT_BYTES_MAX];
    uint64_t size;
} copy;

typedef struct world {
    const uint8_t *data;
    size_t left;
    blk_document *document;
    blk_editor *editor;
    blk_document_colours *colours;
    blk_document_brackets *brackets; // Or NULL.
    blk_growing *growing;
    lexer_app *app;    // Or NULL. It gives its own tokens.
    bool is_open;      // A sequence waits.
    bool is_forgotten; // Undo does not reach the first text.
    copy now;
    uint32_t content; // Of `now`.
} world;

static uint32_t take(world *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

// What the editor, the languages and the snippets look for.
static const char *const words[] = {"\n", "\r\n", "\t", "    ", "{", "}", "(", ")", "[", "]", "\"",
    "'", "`", "/*", "*/", "//", "#", "def a", "end", "if (a) {", "return", "<p>", "</p>", "é",
    "\xF0\x9F\x98\x80", "a", "ab", "foo Bar", "$1", "$0", "$2", "${1:foo}", "${2:a$1b}",
    "${1|a,b|}", "$CLIPBOARD", "$TM_SELECTED_TEXT", "${TM_FILENAME/(.*)\\..+$/$1/}",
    "${1/(a)/${1:/upcase}/g}", "\\", "(a)", "{ [b] }", "f(x, {\n})", "\xE2\x80\xA8"};

// One of the words, a few of them, or any bytes.
static blk_piece take_piece(world *self) {
    const uint32_t first = take(self);
    if (first >= 64U) {
        const char *word = words[first % (sizeof(words) / sizeof(words[0]))];
        return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
    }
    const size_t wanted = first % 40U;
    const size_t size = wanted < self->left ? wanted : self->left;
    const blk_piece piece = {.text = self->data, .text_bytes = size};
    self->data += size;
    self->left -= size;
    return piece;
}

// Mostly a place of the text, and sometimes anywhere.
static uint64_t take_place(world *self) {
    const uint64_t any = ((uint64_t)take(self) << 8U) | take(self);
    if (any >= 0xFFF0) return UINT64_MAX - (any & 15U);
    uint64_t place = any % (self->now.size + 1U);
    while (place > 0 && place < self->now.size && (self->now.text[place] & 0xC0U) == 0x80U) {
        place -= 1;
    }
    return place;
}

static void copy_take(const world *self, copy *into) {
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, into->text, sizeof(into->text),
                   &into->size) == BLK_OK);
    TEST_CHECK(into->size == blk_text_end(blk_document_text(self->document)).byte);
}

static bool copy_is_same(const copy *a, const copy *b) {
    return a->size == b->size && memcmp(a->text, b->text, (size_t)a->size) == 0;
}

static uint32_t content_of(const world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.content;
}

static uint64_t version_of(const world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

// What is true after any call.
static void look(world *self) {
    copy_take(self, &self->now);
    self->content = content_of(self);
    blk_selection selections[CURSORS_MAX];
    const uint32_t count = blk_editor_selections(self->editor, selections, CURSORS_MAX);
    TEST_CHECK(count > 0);
    TEST_CHECK(count <= CURSORS_MAX);
    const blk_text *text = blk_document_text(self->document);
    blk_place place;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(blk_text_place(text, selections[index].anchor, &place) == BLK_OK);
        TEST_CHECK(blk_text_place(text, selections[index].cursor, &place) == BLK_OK);
    }
    blk_copied copied[CURSORS_MAX];
    const uint32_t parts = blk_editor_copied(self->editor, copied, CURSORS_MAX);
    TEST_CHECK(parts <= count);
    for (uint32_t index = 0; index < parts; index += 1) {
        TEST_CHECK(copied[index].start <= copied[index].end);
        TEST_CHECK(copied[index].end <= self->now.size);
    }
    blk_range ranges[RANGES_MAX] = {{0}};
    const uint32_t linked = blk_editor_linked(self->editor, ranges, RANGES_MAX);
    TEST_CHECK(linked <= RANGES_MAX);
    for (uint32_t index = 0; index < linked; index += 1) {
        TEST_CHECK(ranges[index].start <= ranges[index].end);
        TEST_CHECK(ranges[index].end <= self->now.size);
    }
    blk_snippet_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_editor_snippet_state(self->editor, &state) == BLK_OK);
    TEST_CHECK(state.is_open == 1 || state.options_count == 0);
    TEST_CHECK(state.choice_start <= state.choice_end);
    TEST_CHECK(state.choice_end <= self->now.size);
    blk_piece option = {.text = NULL};
    for (uint32_t index = 0; index < state.options_count; index += 1) {
        TEST_CHECK(blk_editor_snippet_option(self->editor, index, &option) == BLK_OK);
    }
    TEST_CHECK(
        blk_editor_snippet_option(self->editor, state.options_count, &option) == BLK_INVALID);
}

// The app gives what a command asked for, or does it later.
static void tokens_answer(world *self, blk_result result) {
    if (self->app == NULL || (take(self) & 3U) == 0) return;
    if (result == BLK_NEEDS_TOKENS) {
        lexer_app_answer(self->app);
    } else {
        lexer_app_follow(self->app);
    }
}

// Arrays with any numbers, or almost right. They are refused, or nothing goes out of them.
static void tokens_any(world *self) {
    static blk_code_token tokens[TOKENS_MAX];
    static uint32_t line_first[TOKENS_MAX + 1U];
    static blk_code_inserted inserted[1];
    const uint32_t shape = take(self);
    uint32_t first = 0;
    for (uint32_t index = 0; index < TOKENS_MAX; index += 1) {
        line_first[index] = first;
        first += take(self) % ((shape & 1U) != 0 ? 5U : 2U);
        const uint32_t number = take(self);
        tokens[index] = (blk_code_token){.start = (shape & 2U) != 0 ? number % 16U : 0,
            .language = (shape & 4U) != 0 ? number % (LANGUAGES + 1U) : BLK_LANGUAGE_OF_TEXT,
            .kind = number % ((shape & 8U) != 0 ? 5U : 4U),
            .has_brackets = number & 1U};
    }
    line_first[TOKENS_MAX] = first;
    inserted[0] = (blk_code_inserted){.line = take(self) % 4U,
        .column = take(self) % 8U,
        .letter = take(self) % 128U,
        .kind = take(self) % 5U};
    const blk_code_tokens all = {.size = sizeof(all),
        .lines_count = take(self) % (TOKENS_MAX + 1U),
        .version = version_of(self) + ((shape & 16U) != 0 ? 1U : 0U),
        .tokens = tokens,
        .line_first = line_first,
        .inserted = inserted,
        .tokens_count = TOKENS_MAX,
        .inserted_count = shape >> 7U};
    blk_result result = blk_editor_tokens_set(self->editor, &all);
    TEST_CHECK(result == BLK_OK || result == BLK_INVALID);
    const uint32_t start = take(self) % (TOKENS_MAX + 1U);
    result = blk_document_brackets_tokens_set(
        self->brackets, &all, start, start + (take(self) % 4U));
    TEST_CHECK(result == BLK_OK || result == BLK_INVALID);
    // The app has to say later that every line has others.
    self->app->has_version = false;
    self->app->before.lines_count = 0;
}

static void act_tokens(world *self) {
    if (self->app == NULL) return;
    const uint32_t kind = take(self) % 4U;
    if (kind == 0) tokens_any(self);
    if (kind == 1) lexer_app_show_all(self->app);
    if (kind == 2) (void)blk_document_brackets_run(self->brackets, take(self));
    if (kind == 3) {
        const uint64_t place = take_place(self);
        blk_bracket_pair pair;
        const blk_result result = blk_document_brackets_pair(
            self->brackets, take(self) % 3U, place, &pair);
        TEST_CHECK(result != BLK_OK || pair.open.end <= self->now.size);
    }
}

// A call that was refused leaves the text as it was, if it is not a sequence that waits.
static void judge(
    world *self, blk_result result, const blk_editor_answer *answer, uint64_t version) {
    const bool was_open = self->is_open;
    const bool is_refused = result == BLK_INVALID || result == BLK_UNSUPPORTED;
    if (!is_refused) self->is_open = answer->is_open == 1;
    if (answer->undo_forgotten > 0) self->is_forgotten = true;
    TEST_CHECK(result != BLK_BUSY || was_open);
    // A command that is not valid says so also in the middle of a sequence, which goes on.
    TEST_CHECK(!self->is_open || result == BLK_NEEDS_TOKENS || result == BLK_BUSY ||
               (is_refused && was_open));
    if (result == BLK_OK || is_refused) TEST_CHECK(answer->text_done == 0);
    // `now` has the text of before.
    static copy after;
    copy_take(self, &after);
    TEST_CHECK(answer->is_edited == 1 || copy_is_same(&self->now, &after));
    TEST_CHECK((answer->is_edited == 1) == (self->content != content_of(self)));
    if (result != BLK_OK && answer->text_done == 0 && !self->is_open && !was_open) {
        TEST_CHECK(version_of(self) == version);
    }
    tokens_answer(self, result);
    look(self);
}

// Any command. The ones that look at the brackets, and the growing, have something to do only in
// some places, so they come more often.
static uint32_t take_kind(world *self) {
    const uint32_t which = take(self);
    const uint32_t rare = BLK_DO_SHRINK - BLK_DO_BRACKET_JUMP + 1U;
    return which < 32U ? BLK_DO_BRACKET_JUMP + (which % rare) : which % (BK_API_DO_LAST + 1U);
}

// What a cut has to take out. Selections that are one over another copy some text twice.
static uint64_t copied_bytes(world *self) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(self->editor, &settings) == BLK_OK);
    if ((settings.flags & BLK_SETTING_KEEPS_OVERLAPS) != 0) return 0;
    blk_copied copied[CURSORS_MAX];
    const uint32_t parts = blk_editor_copied(self->editor, copied, CURSORS_MAX);
    TEST_CHECK(parts <= CURSORS_MAX);
    uint64_t bytes = 0;
    for (uint32_t index = 0; index < parts; index += 1) {
        bytes += copied[index].end - copied[index].start;
    }
    return bytes;
}

static void act_command(world *self) {
    blk_piece pieces[PIECES_MAX];
    blk_editor_command command = {
        .size = sizeof(command), .kind = take_kind(self), .place = take_place(self)};
    if (command.kind == BLK_DO_DROP) command.from = take_place(self);
    const uint32_t shape = take(self);
    if ((shape & 1U) != 0) command.flags = (take(self) << 7U) ^ take(self);
    if ((shape & 2U) != 0) command.count = take(self);
    if ((shape & 4U) != 0) command.way = take(self) % 8U;
    if ((shape & 8U) != 0) command.visible = take(self);
    if ((shape & 16U) != 0) {
        command.units_before = take(self) % 8U;
        command.units_after = take(self) % 8U;
        command.units_moved = (int32_t)(take(self) % 16U) - 8;
    }
    if ((shape & 32U) != 0) {
        command.texts_count = 1U + (take(self) % PIECES_MAX);
        for (uint32_t index = 0; index < command.texts_count; index += 1) {
            pieces[index] = take_piece(self);
        }
        command.texts = pieces;
    }
    const blk_piece text = take_piece(self);
    command.text = text.text;
    command.text_bytes = text.text_bytes;
    blk_editor_answer answer = {.size = sizeof(answer)};
    const uint64_t version = version_of(self);
    const uint64_t copied = copied_bytes(self);
    const uint64_t bytes = self->now.size;
    const blk_result result = blk_editor_do(self->editor, &command, &answer);
    judge(self, result, &answer, version);
    // Nothing that was copied stays. A line break may go with each part, and what is linked to it.
    if (command.kind == BLK_DO_CUT && result == BLK_OK)
        TEST_CHECK(self->now.size + copied <= bytes);
}

static void act_type(world *self) {
    const blk_piece text = take_piece(self);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = text.text,
        .text_bytes = text.text_bytes};
    blk_editor_answer answer = {.size = sizeof(answer)};
    const uint64_t version = version_of(self);
    const blk_result result = blk_editor_do(self->editor, &command, &answer);
    judge(self, result, &answer, version);
}

static void act_select(world *self) {
    blk_selection selections[CURSORS_MAX];
    const uint32_t count = 1U + (take(self) % CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        selections[index].anchor = take_place(self);
        selections[index].cursor = (take(self) & 1U) == 0 ? selections[index].anchor
                                                          : take_place(self);
    }
    blk_editor_answer answer = {.size = sizeof(answer)};
    const uint64_t version = version_of(self);
    const blk_result result = blk_editor_select(self->editor, selections, count, &answer);
    TEST_CHECK(version_of(self) == version);
    TEST_CHECK(result == BLK_OK || result == BLK_INVALID || result == BLK_BUSY);
    look(self);
}

static void act_snippet(world *self) {
    const uint32_t flags = take(self) % 128U;
    blk_snippet snippet = {.size = sizeof(snippet),
        .flags = flags,
        .time_ms = 1766330000000 + take(self),
        .random_first = take(self),
        .random_second = take(self)};
    blk_snippet_edit edits[PIECES_MAX];
    const uint32_t shape = take(self);
    if ((shape & 1U) != 0) {
        snippet.edits = edits;
        snippet.edits_count = 1U + (take(self) % PIECES_MAX);
        for (uint32_t index = 0; index < snippet.edits_count; index += 1) {
            const uint64_t start = take_place(self);
            const uint64_t end = (take(self) & 1U) == 0 ? start : take_place(self);
            edits[index] = (blk_snippet_edit){
                .start = start, .end = end, .text = take_piece(self), .blanks = take(self) % 3U};
        }
    } else {
        snippet.text = take_piece(self);
    }
    if ((shape & 2U) != 0) snippet.units_before = take(self) % 8U;
    if ((shape & 4U) != 0) snippet.units_after = take(self) % 8U;
    if ((shape & 8U) != 0) snippet.clipboard = take_piece(self);
    if ((shape & 16U) != 0) snippet.path = take_piece(self);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const uint64_t version = version_of(self);
    const blk_result result = blk_editor_snippet(self->editor, &snippet, &answer);
    judge(self, result, &answer, version);
}

// The app changes the document without the editor.
static void act_beside(world *self) {
    const uint64_t start = take_place(self);
    const uint64_t end = (take(self) & 1U) == 0 ? start : take_place(self);
    const blk_piece text = take_piece(self);
    const blk_edit edit = {.start = start < end ? start : end,
        .end = start < end ? end : start,
        .text = text.text,
        .text_bytes = text.text_bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    blk_answer answer = {.size = sizeof(answer)};
    const uint32_t kind = take(self) % 4U;
    blk_result result = BLK_OK;
    if (kind == 0) result = blk_document_undo(self->document, &answer);
    if (kind == 1) result = blk_document_redo(self->document, &answer);
    if (kind >= 2) result = blk_document_edit(self->document, &command, &answer);
    TEST_CHECK(result != BLK_BUSY || self->is_open);
    if (answer.undo_forgotten > 0) self->is_forgotten = true;
    look(self);
}

static blk_editor_settings take_settings(world *self) {
    const uint32_t flags = (take(self) << 8U) | take(self);
    return (blk_editor_settings){.size = sizeof(blk_editor_settings),
        .flags = flags % (2U * BLK_SETTING_TRIMS_ON_DELETE),
        .tab_size = take(self) % 9U,
        .indent_size = take(self) % 9U,
        .cursors_limit = take(self) % (CURSORS_MAX + 1U),
        .page_size = take(self) % 4U,
        .auto_indent = take(self) % 5U,
        .close_brackets = take(self) % 4U,
        .close_quotes = take(self) % 4U,
        .close_comments = take(self) % 4U,
        .overtype_closed = take(self) % 3U,
        .delete_closed = take(self) % 3U,
        .surround = take(self) % 4U,
        .multi_paste = take(self) % 2U,
        .match_mode = take(self) % 3U};
}

static void act_link(world *self) {
    blk_range ranges[RANGES_MAX];
    const uint32_t count = take(self) % (RANGES_MAX + 1U);
    // Mostly where there is the same text: from a place on, all the ones like it.
    const uint64_t first = take_place(self);
    const uint64_t size = take(self) % 4U;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t start = index == 0 ? first : take_place(self);
        ranges[index] = (blk_range){.start = start, .end = start + size};
    }
    const blk_result result = blk_editor_link(self->editor, ranges, count, NULL, NULL);
    const uint32_t linked = blk_editor_linked(self->editor, NULL, 0);
    TEST_CHECK(
        linked == (result == BLK_OK ? count : 0) || result == BLK_INVALID || result == BLK_BUSY);
    look(self);
}

static void act_settings(world *self) {
    const uint32_t kind = take(self) % 6U;
    if (kind == 4) act_link(self);
    if (kind == 5) act_tokens(self);
    if (kind == 0) blk_editor_focus_set(self->editor, take(self) % 2U);
    if (kind == 1) {
        const blk_editor_settings settings = take_settings(self);
        const blk_result result = blk_editor_settings_set(self->editor, &settings);
        TEST_CHECK(result == BLK_OK || result == BLK_INVALID || result == BLK_BUSY);
        blk_editor_settings now = {.size = sizeof(now)};
        TEST_CHECK(blk_editor_settings_get(self->editor, &now) == BLK_OK);
        TEST_CHECK(result != BLK_OK || memcmp(&now, &settings, sizeof(now)) == 0);
        TEST_CHECK(blk_editor_settings_set(self->editor, &now) == BLK_OK);
    }
    if (kind == 2) {
        const blk_piece text = take_piece(self);
        const blk_find find = {.size = sizeof(find),
            .fields = take(self) % 32U,
            .text = text.text,
            .text_bytes = text.text_bytes,
            .is_revealed = take(self) % 2U,
            .is_regex = take(self) % 2U,
            .is_whole_word = take(self) % 2U,
            .is_matching_case = take(self) % 2U};
        const blk_result result = blk_editor_find_set(self->editor, &find);
        TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED || result == BLK_INVALID);
    }
    if (kind == 3 && self->colours != NULL) {
        (void)blk_document_colours_run(self->colours, take(self));
        if (self->brackets != NULL) (void)blk_document_brackets_run(self->brackets, take(self));
    }
    look(self);
}

static blk_result history(world *self, uint32_t kind) {
    const blk_editor_command command = {.size = sizeof(command), .kind = kind};
    blk_editor_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_editor_do(self->editor, &command, &answer);
    if (result == BLK_LIMIT_REACHED) {
        // The answer says how much to reserve, and that is enough.
        TEST_CHECK(answer.missing_bytes > 0);
        if (answer.undo_forgotten > 0) self->is_forgotten = true;
        TEST_CHECK(blk_document_reserve(self->document, answer.missing_bytes) == BLK_OK);
        result = blk_editor_do(self->editor, &command, &answer);
        TEST_CHECK(result == BLK_OK);
    }
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    if (answer.undo_forgotten > 0) self->is_forgotten = true;
    look(self);
    return result;
}

// Undo of everything, and then redo of everything.
static void history_walk(world *self, const copy *first) {
    static copy last;
    if (self->is_open) (void)history(self, BLK_DO_SEQUENCE_CANCEL);
    self->is_open = false;
    // Undo of what was written in a linked range would write in the others.
    TEST_CHECK(blk_editor_link(self->editor, NULL, 0, NULL, NULL) == BLK_OK);
    blk_editor_settings writable = {.size = sizeof(writable)};
    TEST_CHECK(blk_editor_settings_set(self->editor, &writable) == BLK_OK);
    for (uint32_t step = 0; step < HISTORY_MAX && history(self, BLK_DO_REDO) == BLK_OK;) step += 1;
    last = self->now;
    uint32_t steps = 0;
    while (steps < HISTORY_MAX && history(self, BLK_DO_UNDO) == BLK_OK) steps += 1;
    if (!self->is_forgotten) TEST_CHECK(copy_is_same(&self->now, first));
    uint32_t again = 0;
    while (again < HISTORY_MAX && history(self, BLK_DO_REDO) == BLK_OK) again += 1;
    if (self->is_forgotten) return;
    TEST_CHECK(steps == again);
    TEST_CHECK(copy_is_same(&self->now, &last));
}

// They never change, so every run has the same ones.
static const blk_languages *languages_get(void) {
    static app_memory memory;
    static blk_languages *languages;
    if (languages == NULL) {
        const blk_allocator allocator = app_allocator(&memory);
        const blk_grammar *const grammars[LANGUAGES] = {
            blk_grammar_typescript(), blk_grammar_ruby(), blk_grammar_html()};
        TEST_CHECK(blk_languages_create(&allocator, grammars, LANGUAGES, &languages) == BLK_OK);
    }
    return languages;
}

// The last number is a text without a language, and then it does not matter which one is said.
static const blk_languages *languages_of(uint32_t number) {
    return number == LANGUAGES ? NULL : languages_get();
}

// The brackets of the document, with its colours if it has them.
static void brackets_open(world *self, app_memory *memory, uint32_t language) {
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .brackets_max = 1U + take(self),
        .language = language,
        .allocator = app_allocator(memory),
        .colours = self->colours,
        .languages = self->colours == NULL ? languages_of(language) : NULL,
        .document = self->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
}

// An app whose lexer gives the tokens, also to the brackets.
static void app_open(world *self, app_memory *memory, uint32_t language) {
    static lexer_app app;
    const blk_allocator allocator = app_allocator(memory);
    brackets_open(self, memory, language);
    app.document = self->document;
    app.editor = self->editor;
    app.brackets = self->brackets;
    app.is_lazy = (take(self) & 1U) != 0;
    self->app = &app;
    lexer_app_open(&app, &allocator, languages_get(), language);
}

// What some commands need of the app. The brackets may be there or not.
static void parts_open(world *self, app_memory *memory) {
    const blk_allocator allocator = app_allocator(memory);
    TEST_CHECK(blk_growing_create(&allocator, CURSORS_MAX, &self->growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(self->editor, self->growing, take(self) % 4U) == BLK_OK);
    const uint32_t language = take(self) % (3U * (LANGUAGES + 1U));
    const uint32_t number = language % (LANGUAGES + 1U);
    const blk_languages *languages = languages_of(number);
    TEST_CHECK(blk_editor_language_set(self->editor, languages, number) == BLK_OK);
    if (number < LANGUAGES && language >= 2U * (LANGUAGES + 1U)) {
        app_open(self, memory, number);
        return;
    }
    if (language > LANGUAGES) {
        const blk_document_colours_options colours = {.size = sizeof(colours),
            .command_lines = 1U + (take(self) % 4U),
            .language = number,
            .allocator = allocator,
            .languages = languages,
            .document = self->document};
        TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
        TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    }
    if ((take(self) & 1U) != 0) brackets_open(self, memory, number);
}

static void parts_close(world *self) {
    if (self->app != NULL) lexer_app_close(self->app);
    if (self->brackets != NULL) {
        TEST_CHECK(blk_editor_brackets_set(self->editor, NULL) == BLK_OK);
        blk_document_brackets_destroy(self->brackets);
    }
    TEST_CHECK(blk_editor_growing_set(self->editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(self->growing);
}

static bool world_open(world *self, app_memory *memory) {
    const blk_piece text = take_piece(self);
    const blk_document_options options = {.size = sizeof(options),
        .flags = BLK_DOCUMENT_REPLACES_INVALID,
        .allocator = app_allocator(memory),
        .text = text.text,
        .text_bytes = text.text_bytes,
        .text_bytes_max = 128U + (take(self) * 15U),
        .anchors_max = 2U * (CURSORS_MAX + (take(self) % 128U))};
    if (blk_document_create(&options, &self->document) != BLK_OK) return false;
    blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS_MAX,
        .allocator = app_allocator(memory),
        .document = self->document,
        .edits_max = 1U + (take(self) % 64U),
        .text_bytes_max = 1U + (take(self) * 4U),
        .undo_groups_max = 1U + (take(self) % 16U),
        .undo_selections_max = 1U + (take(self) % 64U),
        .line_bytes_max = 256,
        .closed_max = 1U + (take(self) % 8U),
        .compose_bytes_max = 256,
        .sort_lines_max = 16,
        .cursor_undo_selections_max = 16,
        .find_bytes_max = 32,
        .snippet_markers_max = 2U + (take(self) % 128U),
        .snippet_bytes_max = 1U + (take(self) * 4U),
        .snippet_edits_max = PIECES_MAX,
        .linked_ranges_max = RANGES_MAX};
    const blk_editor_settings settings = take_settings(self);
    editor.settings = &settings;
    if (blk_editor_create(&editor, &self->editor) != BLK_OK) {
        TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
        return false;
    }
    parts_open(self, memory);
    return true;
}

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static world self;
    static copy first;
    self = (world){.data = data, .left = size_bytes};
    app_memory memory = {.allocations = 0};
    if (!world_open(&self, &memory)) {
        TEST_CHECK(memory.alive == 0);
        return 0;
    }
    look(&self);
    first = self.now;
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) {
        const uint32_t what = take(&self) % 16U;
        if (what < 6) act_command(&self);
        if (what >= 6 && what < 9) act_type(&self);
        if (what == 9 || what == 10) act_select(&self);
        if (what >= 11 && what < 14) act_snippet(&self);
        if (what == 14) act_beside(&self);
        if (what == 15) act_settings(&self);
    }
    history_walk(&self, &first);
    parts_close(&self);
    blk_editor_destroy(self.editor);
    if (self.colours != NULL) blk_document_colours_destroy(self.colours);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
    return 0;
}
