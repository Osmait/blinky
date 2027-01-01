// What a command that waits for tokens writes (G2.5), only with `blinky.h`. Two editors get the
// same commands, made by chance: one has the colours of every line before each command, and the
// other may colour one line in each. The second waits, colours a little more and goes on, or gives
// the command up. Both must have the same text and the same selections after each command.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SESSIONS 400U
#define COMMANDS 40U
#define TEXT_MAX 16384U
#define CURSORS_MAX 8U

typedef struct world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages;
    blk_document_colours *colours;
    uint32_t document_flags; // Said before it is opened, as the next one.
    uint32_t text_bytes_max; // Zero is TEXT_MAX.
} world;

typedef struct counts {
    uint32_t waits;
    uint32_t continued; // Sequences.
    uint32_t cancelled;
    uint32_t given_up; // Commands that had changed nothing.
} counts;

static const char *const lines[] = {"function f() {\n", "}\n", "  if (a) {\n", "/* a\n", " */\n",
    "x = 'a';\n", "`t\n", "\n", "    y;\n", "g(\n", ");\n", "\tdef a\n", "end\n", "# {\n",
    "while x do\n", "\"q\"\n"};
static const char *const typed[] = {
    "a", " ", "\n", "\n", "{", "}", "(", ")", "'", "\"", "`", "/", "*", "end", "[", "]", ";", "#"};
static const char *const pasted[] = {"b\n  end", "{\n x\n}", "  a\n    b\n", "x", "}\n}\n",
    "if (a)\nb;\n", "\n\n", "def b\nc\nend\n", "/*\n{\n*/\n"};

#define PICK(random, list) ((list)[test_random_next(random) % (sizeof(list) / sizeof((list)[0]))])

static void world_open(world *self, const char *text, const blk_editor_settings *settings,
    const blk_grammar *grammar, uint32_t command_lines) {
    self->memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .flags = self->document_flags,
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = self->text_bytes_max == 0 ? TEXT_MAX : self->text_bytes_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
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
        .settings = settings};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    blk_editor_focus_set(self->editor, 1); // Undo brings its selections back only with the focus.
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .command_lines = command_lines,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
}

static void world_close(world *self) {
    TEST_CHECK(blk_editor_colours_set(self->editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_editor_language_set(self->editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_languages_destroy(self->languages);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// What a person sees of an editor.
typedef struct seen {
    uint8_t text[TEXT_MAX + 1U];
    uint64_t text_bytes;
    blk_selection selections[CURSORS_MAX];
    uint64_t selections_count;
} seen;

static void see(const world *self, seen *what) {
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, what->text, sizeof(what->text),
                   &what->text_bytes) == BLK_OK);
    what->selections_count = blk_editor_selections(self->editor, what->selections, CURSORS_MAX);
    TEST_CHECK(what->selections_count <= CURSORS_MAX);
}

static bool is_same(const seen *a, const seen *b) {
    if (a->text_bytes != b->text_bytes || a->selections_count != b->selections_count) return false;
    if (memcmp(a->text, b->text, (size_t)a->text_bytes) != 0) return false;
    for (uint64_t index = 0; index < a->selections_count; index += 1) {
        if (a->selections[index].anchor != b->selections[index].anchor) return false;
        if (a->selections[index].cursor != b->selections[index].cursor) return false;
    }
    return true;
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
        BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_TAB, BLK_DO_OUTDENT, BLK_DO_UP, BLK_DO_DOWN, BLK_DO_END,
        BLK_DO_LINE_COMMENT, BLK_DO_BLOCK_COMMENT, BLK_DO_MOVE_LINES, BLK_DO_REINDENT,
        BLK_DO_REINDENT_SELECTED, BLK_DO_CUT, BLK_DO_TRIM_WHITESPACE};
    const uint32_t kind = test_random_next(random) % 10U;
    if (kind < 4U) return command_of(BLK_DO_TYPE, BLK_HOW_KEYBOARD, PICK(random, typed));
    if (kind < 7U) return command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, PICK(random, pasted));
    const uint32_t other = PICK(random, others);
    const uint32_t flags = other == BLK_DO_TRIM_WHITESPACE
                               ? BLK_HOW_KEEPING_STRINGS
                               : test_random_next(random) % 2U * BLK_HOW_DOWN;
    return command_of(
        other, other == BLK_DO_MOVE_LINES || other == BLK_DO_TRIM_WHITESPACE ? flags : 0, NULL);
}

static void colours_finish(world *self) {
    TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
}

static bool is_opening(const blk_editor_command *command) {
    if (command->kind != BLK_DO_TYPE) return false;
    TEST_CHECK(command->text_bytes == 1 || command->text_bytes == 3);
    return strchr("([{", command->text[0]) != NULL;
}

// How a command ended in the editor that waits.
typedef enum ending {
    ENDING_DONE,
    ENDING_CANCELLED, // A sequence, which had changed the text.
    ENDING_GIVEN_UP,  // It had changed nothing.
} ending;

// A command in the editor that waits, until it ends.
static ending waiting_do(
    world *self, blk_editor_command command, test_random *random, blk_result *result, counts *all) {
    static seen before;
    static seen now;
    see(self, &before);
    bool is_whole = true; // None of its letters went in yet.
    while (true) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        *result = blk_editor_do(self->editor, &command, &answer);
        if (*result != BLK_NEEDS_TOKENS) return ENDING_DONE;
        all->waits += 1;
        const bool is_open = answer.is_open == 1;
        if (answer.text_done > 0) is_whole = false;
        if (command.kind == BLK_DO_TYPE) {
            command.text += answer.text_done;
            command.text_bytes -= answer.text_done;
        }
        see(self, &now);
        TEST_CHECK(is_open || !is_whole || is_same(&before, &now));
        const bool is_giving_up = test_random_next(random) % 8U == 0;
        if (is_giving_up && is_open) {
            const blk_editor_command cancel = command_of(BLK_DO_SEQUENCE_CANCEL, 0, NULL);
            TEST_CHECK(blk_editor_do(self->editor, &cancel, &answer) == BLK_OK);
            TEST_CHECK(answer.is_open == 0);
            see(self, &now);
            TEST_CHECK(is_same(&before, &now));
            all->cancelled += 1;
            return ENDING_CANCELLED;
        }
        if (is_giving_up && is_whole) {
            all->given_up += 1;
            return ENDING_GIVEN_UP;
        }
        (void)blk_document_colours_run(self->colours, 1U + test_random_next(random) % 3U);
        if (is_open) {
            command = command_of(BLK_DO_SEQUENCE_CONTINUE, 0, NULL);
            all->continued += 1;
        }
    }
}

// What a cancelled sequence does in the editor that did it whole: the paste is one group of undo
// and its indentation is another, if there was any. Then a letter in both, so that neither has
// something to redo.
static void cancel_ready(world *ready, world *late) {
    static seen of_ready;
    static seen of_late;
    see(late, &of_late);
    const blk_editor_command undo = command_of(BLK_DO_UNDO, 0, NULL);
    TEST_CHECK(blk_editor_do(ready->editor, &undo, NULL) == BLK_OK);
    see(ready, &of_ready);
    if (!is_same(&of_ready, &of_late)) {
        TEST_CHECK(blk_editor_do(ready->editor, &undo, NULL) == BLK_OK);
    }
    const blk_editor_command letter = command_of(BLK_DO_TYPE, 0, "x");
    TEST_CHECK(blk_editor_do(ready->editor, &letter, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_do(late->editor, &letter, NULL) == BLK_OK);
}

static void session(uint32_t seed, counts *all) {
    static world ready;
    static world late;
    static seen of_ready;
    static seen of_late;
    test_random random = {.state = seed};
    char text[1024] = "";
    size_t bytes = 0;
    const uint32_t count = 3U + test_random_next(&random) % 20U;
    for (uint32_t line = 0; line < count; line += 1) {
        const char *next = PICK(&random, lines);
        memcpy(&text[bytes], next, strlen(next) + 1U);
        bytes += strlen(next);
    }
    const blk_editor_settings settings = {.size = sizeof(settings),
        .flags = BLK_SETTING_PASTE_INDENTS |
                 (test_random_next(&random) % 3U == 0 ? BLK_SETTING_TABS : 0U)};
    const blk_grammar *grammar = test_random_next(&random) % 2U == 0 ? blk_grammar_ruby()
                                                                     : blk_grammar_typescript();
    world_open(&ready, text, &settings, grammar, 100000);
    world_open(&late, text, &settings, grammar, 1);
    for (uint32_t index = 0; index < COMMANDS; index += 1) {
        if (test_random_next(&random) % 3U == 0) {
            see(&ready, &of_ready);
            // Every letter here is a byte.
            const uint64_t anchor = test_random_next(&random) % (of_ready.text_bytes + 1U);
            const uint64_t cursor = test_random_next(&random) % (of_ready.text_bytes + 1U);
            const blk_selection place = {
                .anchor = test_random_next(&random) % 3U == 0 ? anchor : cursor, .cursor = cursor};
            TEST_CHECK(blk_editor_select(ready.editor, &place, 1, NULL) == BLK_OK);
            TEST_CHECK(blk_editor_select(late.editor, &place, 1, NULL) == BLK_OK);
        }
        const blk_editor_command command = command_next(&random);
        colours_finish(&ready);
        // An opening bracket closes itself unless the text after it has one too many, and Monaco
        // only looks for that when every line has its colours: it does not wait for them
        // (`hasUnmatchedClosingBracketAfter`). It is the one thing that depends on it.
        if (is_opening(&command)) colours_finish(&late);
        blk_result result = BLK_OK;
        const ending how = waiting_do(&late, command, &random, &result, all);
        if (how != ENDING_GIVEN_UP) {
            const blk_result wanted = blk_editor_do(ready.editor, &command, NULL);
            TEST_CHECK(wanted != BLK_NEEDS_TOKENS);
            TEST_CHECK(how == ENDING_CANCELLED || result == wanted);
        }
        if (how == ENDING_CANCELLED) cancel_ready(&ready, &late);
        see(&ready, &of_ready);
        see(&late, &of_late);
        TEST_CHECK(is_same(&of_ready, &of_late));
        if (of_ready.text_bytes > TEXT_MAX / 4U) break;
    }
    world_close(&late);
    world_close(&ready);
}

static void a_command_that_waits_writes_the_same(void) {
    counts all = {.waits = 0};
    const test_part part = test_part_asked();
    for (uint32_t seed = 1U + part.at; seed <= SESSIONS; seed += part.count) session(seed, &all);
    // The sessions got to each way of waiting.
    TEST_CHECK(all.waits > SESSIONS / part.count);
    TEST_CHECK(all.continued > 100U / part.count);
    TEST_CHECK(all.cancelled > 20U / part.count);
    TEST_CHECK(all.given_up > 100U / part.count);
}

// While a paste waits for the colours of its lines, nobody changes how they end (#8), nor what is
// selected (#59).
static void nothing_changes_while_it_waits(void) {
    static world self;
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS};
    world_open(&self, "x = 1\ny = 2\nif a\nb\nend\n", &settings, blk_grammar_ruby(), 1);
    const blk_picks_options picks_options = {
        .size = sizeof(picks_options), .allocator = app_allocator(&self.memory)};
    blk_picks *picks = NULL;
    TEST_CHECK(blk_picks_create(&picks_options, &picks) == BLK_OK);
    blk_completion_options options = {.size = sizeof(options),
        .items_max = 10,
        .allocator = app_allocator(&self.memory),
        .editor = self.editor,
        .picks = picks};
    blk_completion *completion = NULL;
    TEST_CHECK(blk_completion_create(&options, &completion) == BLK_OK);
    const blk_selection place = {.anchor = 17, .cursor = 17};
    TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
    const blk_editor_command paste = command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, "c\nd\n");
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(self.editor, &paste, &answer) == BLK_NEEDS_TOKENS);
    TEST_CHECK(answer.is_open == 1);
    TEST_CHECK(blk_document_newline_set(self.document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_BUSY);
    TEST_CHECK(blk_document_newline_set(self.document, BLK_NEWLINE_LF, 0, NULL) == BLK_BUSY);
    blk_selection before = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self.editor, &before, 1) == 1);
    const blk_selection start = {.anchor = 0, .cursor = 1};
    TEST_CHECK(blk_editor_select(self.editor, &start, 1, &answer) == BLK_BUSY);
    TEST_CHECK(answer.is_open == 1);
    blk_selection after = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self.editor, &after, 1) == 1);
    TEST_CHECK(after.anchor == before.anchor && after.cursor == before.cursor);
    // Nor what looks at the editor (#302).
    const blk_range linked = {.start = 0, .end = 1};
    TEST_CHECK(blk_editor_link(self.editor, &linked, 1, NULL, NULL) == BLK_BUSY);
    uint32_t line_needed = 0;
    TEST_CHECK(blk_completion_tick(completion, &line_needed) == BLK_BUSY);
    TEST_CHECK(blk_completion_ask(completion, 0) == BLK_BUSY);
    const blk_editor_command cancel = command_of(BLK_DO_SEQUENCE_CANCEL, 0, NULL);
    TEST_CHECK(blk_editor_do(self.editor, &cancel, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_select(self.editor, &start, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_document_newline_set(self.document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
    blk_completion_destroy(completion);
    blk_picks_destroy(picks);
    world_close(&self);
}

// A paste that waits, in an editor that may become read-only then, and what ends it.
static void paste_end(const blk_editor_command *end, bool is_read_only, seen *now) {
    static world self;
    blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS, .indent_size = 2};
    world_open(&self, "x = 1\ny = 2\nif a\nb\nend\n", &settings, blk_grammar_ruby(), 1);
    const blk_selection place = {.anchor = 17, .cursor = 17};
    TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
    const blk_editor_command paste = command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, "c\nd\n");
    TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_NEEDS_TOKENS);
    if (is_read_only) settings.flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == BLK_OK);
    if ((end->flags & BLK_HOW_WITHOUT_TOKENS) == 0) colours_finish(&self);
    TEST_CHECK(blk_editor_do(self.editor, end, NULL) == BLK_OK);
    see(&self, now);
    if (is_read_only) {
        // It is so for all the rest.
        const blk_editor_command letter = command_of(BLK_DO_TYPE, 0, "x");
        TEST_CHECK(blk_editor_do(self.editor, &letter, NULL) == BLK_NOTHING_TO_DO);
        const blk_editor_command undo = command_of(BLK_DO_UNDO, 0, NULL);
        TEST_CHECK(blk_editor_do(self.editor, &undo, NULL) == BLK_NOTHING_TO_DO);
    }
    world_close(&self);
}

// What ends a paste is not refused in an editor that is read-only by then (#366): nobody could take
// the paste out of the text any more, nor give it its indentation.
static void it_ends_in_a_read_only_editor(void) {
    static const char pasted_text[] = "x = 1\ny = 2\nif a\nc\nd\nb\nend\n";
    static const char first_text[] = "x = 1\ny = 2\nif a\nb\nend\n";
    static const uint32_t kinds[] = {BLK_DO_SEQUENCE_CANCEL, BLK_DO_SEQUENCE_CONTINUE};
    for (uint32_t index = 0; index < 4U; index += 1) {
        static seen usual;
        static seen now;
        const uint32_t flags = index < 2U ? 0U : BLK_HOW_WITHOUT_TOKENS;
        const blk_editor_command end = command_of(kinds[index % 2U], flags, NULL);
        paste_end(&end, false, &usual);
        paste_end(&end, true, &now);
        TEST_CHECK(is_same(&usual, &now));
        const uint64_t bytes = now.text_bytes;
        if (end.kind == BLK_DO_SEQUENCE_CANCEL) {
            TEST_CHECK(
                bytes == strlen(first_text) && memcmp(now.text, first_text, (size_t)bytes) == 0);
        } else {
            // With the tokens, its lines have the indentation of the block.
            TEST_CHECK((bytes > strlen(pasted_text)) == (flags == 0));
        }
    }
}

// Cancelling leaves selected what was before the paste, also in an editor that has not the focus:
// an app may have its keyboard in another place, as a box that asks.
static void its_cancel_gives_back_what_was_selected(void) {
    static world self;
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS, .indent_size = 2};
    for (uint32_t has_focus = 0; has_focus < 2; has_focus += 1) {
        world_open(&self, "x = 1\ny = 2\nif a\nbcd\nend\n", &settings, blk_grammar_ruby(), 1);
        blk_editor_focus_set(self.editor, has_focus);
        const blk_selection place = {.anchor = 20, .cursor = 17};
        TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
        const blk_editor_command paste = command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, "c\nd\n");
        TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_NEEDS_TOKENS);
        const blk_editor_command cancel = command_of(BLK_DO_SEQUENCE_CANCEL, 0, NULL);
        TEST_CHECK(blk_editor_do(self.editor, &cancel, NULL) == BLK_OK);
        blk_selection now = {.anchor = 0};
        TEST_CHECK(blk_editor_selections(self.editor, &now, 1) == 1);
        TEST_CHECK(now.anchor == place.anchor && now.cursor == place.cursor);
        world_close(&self);
    }
}

// The paste fits, and its indentation does not: it ends without it, and says that all went well. It
// said so with the bytes that were missing, and the app ended.
static void its_end_may_have_no_room(void) {
    static const char text[] = "x = 1\ny = 2\nif a\nb\nend\n";
    static const char paste_text[] = "c\nd\n";
    static world self;
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS, .indent_size = 2};
    const uint32_t least = (uint32_t)(strlen(text) + strlen(paste_text));
    uint32_t ends[2] = {0, 0}; // Without its indentation, and with it.
    for (uint32_t more = 0; more < 64; more += 1) {
        self.text_bytes_max = least + more;
        world_open(&self, text, &settings, blk_grammar_ruby(), 1);
        const blk_selection place = {.anchor = 17, .cursor = 17};
        TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
        const blk_editor_command paste = command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, paste_text);
        const blk_result waits = blk_editor_do(self.editor, &paste, NULL);
        TEST_CHECK(waits == BLK_NEEDS_TOKENS || waits == BLK_LIMIT_REACHED);
        if (waits == BLK_NEEDS_TOKENS) {
            colours_finish(&self);
            const blk_editor_command end = command_of(BLK_DO_SEQUENCE_CONTINUE, 0, NULL);
            blk_editor_answer answer = {.size = sizeof(answer)};
            TEST_CHECK(blk_editor_do(self.editor, &end, &answer) == BLK_OK);
            TEST_CHECK(answer.is_open == 0);
            TEST_CHECK(answer.missing_bytes == 0 && answer.limit_full == 0);
            const uint64_t bytes = blk_text_end(blk_document_text(self.document)).byte;
            TEST_CHECK(bytes >= least);
            ends[bytes > least ? 1 : 0] += 1;
        }
        world_close(&self);
    }
    TEST_CHECK(ends[0] > 0 && ends[1] > 0);
    self.text_bytes_max = 0;
}

// Every other command is refused, also one of something that the editor does not have, as brackets.
// Or else the app would believe that the paste ended, and nobody would end it.
static void every_command_is_refused_while_it_waits(void) {
    static world self;
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS, .indent_size = 2};
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        self.document_flags = turn == 0 ? 0U : BLK_DOCUMENT_REFUSES_UNDO;
        world_open(&self, "x = 1\ny = 2\nif a\nb\nend\n", &settings, blk_grammar_ruby(), 1);
        const blk_selection place = {.anchor = 17, .cursor = 17};
        TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
        const blk_editor_command paste = command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, "c\nd\n");
        TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_NEEDS_TOKENS);
        uint32_t refused = 0;
        for (uint32_t kind = 0; kind <= BLK_DO_LINE_BREAK; kind += 1) {
            if (kind == BLK_DO_SEQUENCE_CONTINUE || kind == BLK_DO_SEQUENCE_CANCEL) continue;
            const blk_editor_command command = command_of(kind, 0, NULL);
            blk_editor_answer answer = {.size = sizeof(answer)};
            const blk_result result = blk_editor_do(self.editor, &command, &answer);
            if (result == BLK_INVALID) continue; // It needs something more.
            TEST_CHECK(result == BLK_BUSY && answer.is_open == 1);
            refused += 1;
        }
        TEST_CHECK(refused > 90);
        const blk_editor_command cancel = command_of(BLK_DO_SEQUENCE_CANCEL, 0, NULL);
        TEST_CHECK(blk_editor_do(self.editor, &cancel, NULL) == BLK_OK);
        world_close(&self);
    }
    self.document_flags = 0;
}

static blk_result find_do(blk_finding *finding, uint32_t command) {
    TEST_CHECK(blk_finding_do(finding, command, 0) == BLK_OK);
    while (blk_finding_step(finding, 1000) == 0) {
    }
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(finding, &state) == BLK_OK);
    return state.result;
}

// The box of find replaces nothing while a paste waits in its editor, and does it later.
static void find_waits_for_it(void) {
    static world self;
    static seen before;
    static seen now;
    const blk_editor_settings settings = {
        .size = sizeof(settings), .flags = BLK_SETTING_PASTE_INDENTS, .indent_size = 2};
    world_open(&self, "x = 1\ny = 2\nif a\nb\nend\n", &settings, blk_grammar_ruby(), 1);
    blk_finding *finding = NULL;
    const blk_finding_options options = {
        .size = sizeof(options), .allocator = app_allocator(&self.memory), .edits_max = 256};
    TEST_CHECK(blk_finding_create(&options, &finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(finding, self.editor) == BLK_OK);
    // It is found where the cursor is, and has nothing selected.
    const blk_finding_asked query = {.size = sizeof(query),
        .text = {.text = (const uint8_t *)"^", .text_bytes = 1},
        .replacement = {.text = (const uint8_t *)"z", .text_bytes = 1},
        .flags = BLK_FINDING_REGEX};
    TEST_CHECK(blk_finding_change(finding, &query) == BLK_OK);
    const blk_selection place = {.anchor = 17, .cursor = 17};
    TEST_CHECK(blk_editor_select(self.editor, &place, 1, NULL) == BLK_OK);
    const blk_editor_command paste = command_of(BLK_DO_PASTE, BLK_HOW_KEYBOARD, "c\nd\n");
    TEST_CHECK(blk_editor_do(self.editor, &paste, NULL) == BLK_NEEDS_TOKENS);
    see(&self, &before);
    TEST_CHECK(find_do(finding, BLK_FINDING_SEARCH) == BLK_OK);
    TEST_CHECK(find_do(finding, BLK_FINDING_REPLACE) == BLK_BUSY);
    see(&self, &now);
    TEST_CHECK(is_same(&before, &now));
    colours_finish(&self);
    const blk_editor_command end = command_of(BLK_DO_SEQUENCE_CONTINUE, 0, NULL);
    TEST_CHECK(blk_editor_do(self.editor, &end, NULL) == BLK_OK);
    see(&self, &before);
    TEST_CHECK(find_do(finding, BLK_FINDING_SEARCH) == BLK_OK);
    TEST_CHECK(find_do(finding, BLK_FINDING_NEXT) == BLK_OK);
    TEST_CHECK(find_do(finding, BLK_FINDING_REPLACE) == BLK_OK);
    see(&self, &now);
    TEST_CHECK(now.text_bytes == before.text_bytes + 1U);
    blk_finding_destroy(finding);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_command_that_waits_writes_the_same),
        TEST_CASE(nothing_changes_while_it_waits),
        TEST_CASE(it_ends_in_a_read_only_editor),
        TEST_CASE(its_cancel_gives_back_what_was_selected),
        TEST_CASE(its_end_may_have_no_room),
        TEST_CASE(every_command_is_refused_while_it_waits),
        TEST_CASE(find_waits_for_it),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
