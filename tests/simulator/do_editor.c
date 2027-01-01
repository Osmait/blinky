// What a person does in an editor without Vim, and what a menu does for them.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TURNS_MAX 4096U
#define DO_LAST BLK_DO_LINE_BREAK
#define COLOUR_LINES 50U
#define PLACES_MAX 4U
#define KEYS_BYTES_MAX 1024U
#define WRONG_EACH 32U

// Running a command -------------------------------------------------------------------------------

/// An input method that wrote nothing changes nothing when it ends, whatever happened meanwhile,
/// and neither does one that ended before, also if nobody could write then. Vim types in its editor
/// by itself.
static void editor_composed(
    sim_editor *editor, uint32_t kind, blk_result done, const blk_editor_answer *answer) {
    if (kind == BLK_DO_COMPOSE_START && done != BLK_BUSY) {
        editor->is_composing = true;
        editor->has_composed = editor->window != 0;
    }
    if (kind == BLK_DO_TYPE || kind == BLK_DO_COMPOSE) editor->has_composed = true;
    if (kind != BLK_DO_COMPOSE_END) return;
    const bool may_edit = editor->is_composing && editor->has_composed;
    TEST_CHECK(may_edit || answer->is_edited == 0);
    if (done == BLK_OK || done == BLK_NOTHING_TO_DO) editor->is_composing = false;
}

/// A sequence that is cancelled leaves selected what was before it, with the focus or without it.
static void editor_opened_check(const sim_editor *editor) {
    blk_selection now[SIM_CURSORS_MAX];
    const uint32_t count = blk_editor_selections(editor->editor, now, SIM_CURSORS_MAX);
    TEST_CHECK(count == editor->opened_count);
    TEST_CHECK(memcmp(now, editor->opened, sizeof(now[0]) * count) == 0);
}

/// Runs it once, and looks at what it says.
static blk_result editor_once(
    sim *self, sim_editor *editor, const blk_editor_command *command, blk_editor_answer *answer) {
    sim_document *of = editor->of;
    const bool is_busy = sim_is_busy(self, of);
    const bool was_open = editor->is_open;
    const uint32_t content = of->model.content;
    const uint32_t content_last = of->model.content_last;
    if (!was_open) {
        editor->opened_hash = sim_hash(of->model.text, of->model.text_bytes);
        editor->opened_count = blk_editor_selections(
            editor->editor, editor->opened, SIM_CURSORS_MAX);
    }
    *answer = (blk_editor_answer){.size = sizeof(*answer)};
    const blk_result done = blk_editor_do(editor->editor, command, answer);
    if (answer->undo_forgotten > 0) of->may_forget = true;
    const bool is_refused = done == BLK_INVALID || done == BLK_UNSUPPORTED || done == BLK_BUSY;
    if (!is_refused) editor->is_open = answer->is_open == 1;
    TEST_CHECK(!editor->is_open || is_refused || done == BLK_NEEDS_TOKENS ||
               done == BLK_NEEDS_WIDTHS || done == BLK_LIMIT_REACHED ||
               done == BLK_SNAPSHOT_HOLDS_MEMORY);
    TEST_CHECK(done != BLK_NEEDS_WIDTHS || editor->view != NULL);
    TEST_CHECK(done != BLK_NEEDS_TOKENS || of->colours != NULL);
    if (done == BLK_NEEDS_TOKENS) {
        blk_code_need need = {.size = sizeof(need)};
        TEST_CHECK(blk_editor_tokens_need(editor->editor, &need) == BLK_OK);
    }
    if (is_refused) TEST_CHECK(answer->text_done == 0 && answer->is_edited == 0);
    TEST_CHECK(answer->text_done == 0 || command->kind == BLK_DO_TYPE);
    editor_composed(editor, command->kind, done, answer);
    const uint32_t changes = was_open || answer->is_open == 1 || answer->text_done > 0 ? SIM_CHANGES
                                                                                       : 0U;
    sim_did(self, "blk_editor_do", done,
        (SIM_COMMAND & ~SIM_BIT(BLK_BUSY)) | (is_busy ? SIM_BIT(BLK_BUSY) : 0U) |
            SIM_BIT(BLK_INVALID) | SIM_BIT(BLK_UNSUPPORTED) | changes);
    if (!self->has_ended) TEST_CHECK((answer->is_edited == 1) == (content != of->model.content));
    // Undo and redo write nothing: the text is one of before, with its number, so there is
    // something to redo, or to undo again (#803).
    const bool is_history = command->kind == BLK_DO_UNDO || command->kind == BLK_DO_REDO ||
                            command->kind == BLK_DO_SEQUENCE_CANCEL;
    if (is_history && !self->has_ended) {
        TEST_CHECK(!sim_content_is_after(of->model.content, content_last));
        of->model.content_last = content_last;
    }
    // What waited goes away whole.
    const bool is_cancelled = was_open && !editor->is_open &&
                              command->kind == BLK_DO_SEQUENCE_CANCEL;
    if (is_cancelled && !self->has_ended) {
        TEST_CHECK(sim_hash(of->model.text, of->model.text_bytes) == editor->opened_hash);
        editor_opened_check(editor);
    }
    return done;
}

/// What a command that waits needs. False if the app does not give it now.
static bool editor_give(sim *self, sim_editor *editor, uint32_t next, blk_editor_command *command,
    const blk_editor_answer *answer) {
    if (next == BLK_NEXT_WIDTHS) {
        sim_widths_give(self, editor);
        return true;
    }
    if (next == BLK_NEXT_ROOM) {
        return sim_gives_room(self) && sim_reserve(self, editor->of, answer->missing_bytes);
    }
    const uint32_t kind = sim_choose(self, 4);
    if (kind == 0 && editor->of->colours != NULL) {
        // Until the line has them, as far as there are any.
        for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
            if (blk_document_colours_run(editor->of->colours, COLOUR_LINES) != 0) break;
        }
        return true;
    }
    if (kind == 1) command->flags |= BLK_HOW_WITHOUT_TOKENS;
    return kind == 1; // Or else it waits until somebody goes on.
}

// After these ones the only cursor is on the screen. A word shows it only if there was one before,
// and not when several meet, as Monaco.
static bool editor_is_shown_by(uint32_t kind, uint32_t cursors) {
    if (cursors > 1 && (kind == BLK_DO_WORD_LEFT || kind == BLK_DO_WORD_RIGHT)) return false;
    static const uint8_t kinds[] = {BLK_DO_LEFT, BLK_DO_RIGHT, BLK_DO_UP, BLK_DO_DOWN,
        BLK_DO_WORD_LEFT, BLK_DO_WORD_RIGHT, BLK_DO_TYPE, BLK_DO_DELETE_LEFT, BLK_DO_DELETE_RIGHT,
        BLK_DO_HOME, BLK_DO_END, BLK_DO_LINE_START, BLK_DO_LINE_END, BLK_DO_TOP, BLK_DO_BOTTOM};
    for (uint32_t index = 0; index < sizeof(kinds); index += 1) {
        if (kinds[index] == kind) return true;
    }
    return false;
}

/// The frame was just made, so asking for it again changes nothing for what comes next.
static void editor_cursor_check(
    const sim *self, sim_editor *editor, uint32_t kind, uint32_t cursors) {
    if (editor->view == NULL || !self->is_looked_at || !editor_is_shown_by(kind, cursors)) return;
    blk_selection now[2];
    if (blk_editor_selections(editor->editor, now, 2) != 1) return;
    if (now[0].anchor != now[0].cursor) return;
    blk_frame frame = {.size = sizeof(frame)};
    if (blk_view_frame(editor->view, &frame) != BLK_OK) return;
    // A letter without room for its width takes nothing away from the frame.
    if (frame.left_out > frame.widths_left_out) return;
    if (frame.cursors_count == 1) return;
    // In a line that is hidden it is not painted, and what is seen is the row where it would be.
    blk_view_box box = {.size = sizeof(box)};
    if (blk_view_box_get(editor->view, now[0].cursor, 0, &box) != BLK_OK) return;
    bool is_seen = false;
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        is_seen = is_seen || frame.rows[index].row == box.row;
    }
    TEST_CHECK(is_seen);
}

blk_result sim_command(sim *self, sim_editor *editor, const blk_editor_command *asked) {
    blk_editor_command command = *asked;
    blk_editor_answer answer;
    blk_result done = BLK_OK;
    for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const uint32_t cursors = blk_editor_selections(editor->editor, NULL, 0);
        done = editor_once(self, editor, &command, &answer);
        if (self->has_ended) return done;
        const uint32_t next = blk_editor_command_next(&command, done, &answer);
        if (next == BLK_NEXT_END) {
            if (done == BLK_OK) editor_cursor_check(self, editor, command.kind, cursors);
            return done;
        }
        // What waits for a colour after they are all there does not wait for ever.
        if (next == BLK_NEXT_COLOURS && turn > 2) command.flags |= BLK_HOW_WITHOUT_TOKENS;
        if (!editor_give(self, editor, next, &command, &answer)) return done;
    }
    TEST_CHECK(false);
    return done;
}

void sim_sequence_cancel(sim *self, sim_editor *editor) {
    const blk_editor_command command = {.size = sizeof(command), .kind = BLK_DO_SEQUENCE_CANCEL};
    (void)sim_command(self, editor, &command);
    TEST_CHECK(self->has_ended || !editor->is_open);
}

// Typing ------------------------------------------------------------------------------------------

/// A letter that was typed is before each cursor.
static void editor_letter_check(const sim_editor *editor, const char *letter) {
    const size_t bytes = strlen(letter);
    const sim_model *model = &editor->of->model;
    blk_selection now[SIM_CURSORS_MAX];
    const uint32_t count = blk_editor_selections(editor->editor, now, SIM_CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(now[index].cursor >= bytes);
        TEST_CHECK(memcmp(&model->text[now[index].cursor - bytes], letter, bytes) == 0);
    }
}

void sim_do_type(sim *self) {
    static const char *const letters[] = {"a", "x", "f", "\xC3\xA9", "\xF0\x9F\x98\x80"};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    const bool is_letter = kind < 2;
    const uint32_t which = sim_choose(self, 5);
    blk_piece text = is_letter ? sim_piece(letters[which])
                               : (kind == 2 ? sim_word(self) : sim_words(self));
    // Each letter is a key, and one in a line of thousands takes a millisecond: more of them at
    // once would look as an action that does not end. A paste has them all.
    if (text.text_bytes > KEYS_BYTES_MAX) {
        text.text_bytes = KEYS_BYTES_MAX;
        while ((text.text[text.text_bytes] & 0xC0U) == 0x80U) text.text_bytes -= 1;
    }
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = text.text,
        .text_bytes = text.text_bytes};
    sim_say_piece(self, "type", text);
    const blk_result done = sim_command(self, editor, &command);
    if (done == BLK_OK && is_letter && !self->has_ended) {
        editor_letter_check(editor, letters[which]);
    }
}

/// Letters that have a pair, one key after another, also the ones of a pair of several letters.
void sim_do_type_pair(sim *self) {
    static const char *const texts[] = {"/**", "\"\"\"", "<!--", "(", "{\n", "[)", "''", "${"};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const blk_piece text = sim_piece(texts[sim_choose(self, 8)]);
    for (uint64_t at = 0; at < text.text_bytes && !self->has_ended; at += 1) {
        const blk_editor_command command = {.size = sizeof(command),
            .kind = BLK_DO_TYPE,
            .flags = BLK_HOW_KEYBOARD,
            .text = &text.text[at],
            .text_bytes = 1};
        if (sim_command(self, editor, &command) != BLK_OK) return;
    }
}

/// An input method that writes only one letter: over what is selected, or before the same letter.
void sim_do_compose_letter(sim *self) {
    static const char *const letters[] = {"(", "\"", "{", "["};
    static const char *const closing[] = {")", "\"", "}", "]"};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t which = sim_choose(self, 4);
    const bool goes_over = sim_choose(self, 2) == 0;
    const blk_piece open = sim_piece(letters[which]);
    const blk_piece letter = goes_over ? sim_piece(closing[which]) : open;
    const blk_editor_command commands[] = {
        {.size = sizeof(blk_editor_command),
            .kind = goes_over ? BLK_DO_TYPE : BLK_DO_WORD_LEFT,
            .flags = goes_over ? BLK_HOW_KEYBOARD : BLK_HOW_SELECTING,
            .text = goes_over ? open.text : NULL,
            .text_bytes = goes_over ? open.text_bytes : 0U},
        {.size = sizeof(blk_editor_command),
            .kind = BLK_DO_COMPOSE_START,
            .flags = BLK_HOW_KEYBOARD},
        {.size = sizeof(blk_editor_command),
            .kind = goes_over ? BLK_DO_COMPOSE : BLK_DO_TYPE, // What selects is typed over.
            .flags = goes_over ? 0U : BLK_HOW_KEYBOARD,
            .text = letter.text,
            .text_bytes = letter.text_bytes},
        {.size = sizeof(blk_editor_command),
            .kind = BLK_DO_COMPOSE_END,
            .flags = BLK_HOW_KEYBOARD}};
    for (uint32_t index = 0; index < 4 && !self->has_ended; index += 1) {
        (void)sim_command(self, editor, &commands[index]);
    }
}

/// What was typed asks for the format, whoever came or went in the middle.
static void editor_format_check(const sim_editor *editor) {
    blk_formatting_state state = {.size = sizeof(state)};
    if (editor->formatting == NULL) return;
    TEST_CHECK(blk_formatting_state_get(editor->formatting, &state) == BLK_OK);
    const uint32_t flags = blk_formatting_flags_get(editor->formatting);
    if ((flags & BLK_FORMATTING_ON_TYPE) == 0) return;
    TEST_CHECK(state.request != 0);
    TEST_CHECK(state.cause == BLK_FORMATTING_TYPED && state.letter == ';');
}

/// An app that writes by itself what is typed, as in the Insert mode of Vim, and in the middle some
/// of its helpers go away or come back.
void sim_do_type_apart(sim *self) {
    static const char *const letters[] = {";", "(", ".", "a", ""};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const char *letter = letters[sim_choose(self, 5)];
    const uint32_t changes = sim_choose(self, 8);
    const blk_piece text = sim_piece(letter);
    const blk_result started = blk_editor_typing_start(editor->editor, text);
    sim_did(self, "blk_editor_typing_start", started, editor->is_open ? SIM_BIT(BLK_BUSY) : 0U);
    if (started != BLK_OK) return;
    if (!self->has_ended && (changes & 1U) != 0) sim_helper_change(self, editor);
    // One that accepts a proposal may have moved it.
    blk_selection now;
    (void)blk_editor_selections(editor->editor, &now, 1);
    const blk_edit edit = {
        .start = now.cursor, .end = now.cursor, .text = text.text, .text_bytes = text.text_bytes};
    const blk_result done = self->has_ended ? BLK_BUSY : sim_edit(self, editor->of, &edit, 1, 0);
    if (!self->has_ended && (changes & 2U) != 0) sim_helper_change(self, editor);
    if (done == BLK_OK && !self->has_ended) {
        const uint64_t end = now.cursor + text.text_bytes;
        const blk_selection place = {.anchor = end, .cursor = end};
        sim_did(self, "blk_editor_select", blk_editor_select(editor->editor, &place, 1, NULL), 0);
    }
    if (!self->has_ended && (changes & 4U) != 0) sim_helper_change(self, editor);
    blk_editor_typing_end(editor->editor);
    if (done == BLK_OK && !self->has_ended && letter[0] == ';') editor_format_check(editor);
    sim_done(self, "blk_editor_typing_end");
}

/// Also while a sequence is open.
void sim_do_helpers(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor != NULL) sim_helper_change(self, editor);
}

// Commands ----------------------------------------------------------------------------------------

// The ones that write or that do more than move, which are what breaks something.
const uint8_t sim_often[] = {BLK_DO_DELETE_LEFT, BLK_DO_DELETE_RIGHT, BLK_DO_TAB, BLK_DO_OUTDENT,
    BLK_DO_INDENT, BLK_DO_ADD_DOWN, BLK_DO_ADD_UP, BLK_DO_COPY_LINES, BLK_DO_MOVE_LINES,
    BLK_DO_DELETE_LINES, BLK_DO_JOIN_LINES, BLK_DO_LINE_AFTER, BLK_DO_LINE_COMMENT,
    BLK_DO_BLOCK_COMMENT, BLK_DO_DOWN, BLK_DO_WORD_RIGHT, BLK_DO_CUT, BLK_DO_REINDENT,
    BLK_DO_BOTTOM, BLK_DO_TOP, BLK_DO_END, BLK_DO_SELECT_ALL, BLK_DO_DROP, BLK_DO_MARK_SET,
    BLK_DO_MARK_SELECT, BLK_DO_LINE_BREAK, BLK_DO_REINDENT_SELECTED, BLK_DO_ADD_LINE_ENDS,
    BLK_DO_GROW, BLK_DO_SHRINK, BLK_DO_TRIM_WHITESPACE};
const uint32_t sim_often_count = sizeof(sim_often) / sizeof(sim_often[0]);

uint32_t sim_way(uint32_t kind, uint32_t number) {
    TEST_CHECK(kind <= DO_LAST);
    const bool is_words = kind == BLK_DO_WORD_LEFT || kind == BLK_DO_WORD_RIGHT ||
                          kind == BLK_DO_WORD_DELETE_LEFT || kind == BLK_DO_WORD_DELETE_RIGHT;
    if (is_words) return number % (BLK_WORD_PART + 1U);
    if (kind == BLK_DO_CASE) return number % (BLK_CASE_KEBAB + 1U);
    return kind == BLK_DO_LINE_COMMENT ? number % (BLK_COMMENT_REMOVE + 1U) : 0;
}

// Now and then an app is wrong: one thing that no command has. True if it is.
static bool editor_wrong(sim *self, blk_editor_command *command) {
    if (sim_choose(self, WRONG_EACH) != WRONG_EACH - 1U) return false;
    switch (sim_choose(self, 4)) {
    case 0:
        command->kind = DO_LAST + 1U;
        break;
    case 1:
        command->flags = 2U * BLK_HOW_KEEPING_STRINGS;
        break;
    case 2:
        command->reserved = 1;
        break;
    default:
        command->way = BLK_CASE_KEBAB + 1U; // The command with the most of them is of cases.
        break;
    }
    return true;
}

static void editor_arguments(sim *self, const sim_editor *editor, blk_editor_command *command) {
    static const uint32_t hows[] = {0, BLK_HOW_SELECTING, BLK_HOW_KEYBOARD, BLK_HOW_DOWN,
        BLK_HOW_STICKY, BLK_HOW_PAGED, BLK_HOW_CONTINUING, BLK_HOW_COPYING, BLK_HOW_WHOLE_LINE,
        BLK_HOW_BLOCK, BLK_HOW_SPACING, BLK_HOW_KEEPING_STRINGS, BLK_HOW_WITHOUT_TOKENS};
    command->flags = hows[sim_choose(self, 13)];
    command->way = sim_way(command->kind, sim_choose(self, BLK_CASE_KEBAB + 1U));
    command->count = sim_choose(self, 4);
    command->place = sim_place(self, editor->of);
    if (command->kind == BLK_DO_DROP) command->from = sim_place(self, editor->of);
    if (command->kind == BLK_DO_COLUMN_SELECT) command->visible = sim_choose(self, 30);
}

// The occurrences of a find with a pattern are not looked for as if it was a text.
static bool editor_may_refuse(const sim_editor *editor, uint32_t kind) {
    if (kind < BLK_DO_ADD_NEXT_MATCH || kind > BLK_DO_SELECT_MATCHES) return false;
    blk_find find = {.size = sizeof(find)};
    TEST_CHECK(blk_editor_find_get(editor->editor, &find) == BLK_OK);
    return find.is_revealed != 0 && find.is_regex != 0;
}

void sim_do_command(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t which = sim_choose(self, 2);
    blk_editor_command command = {.size = sizeof(command),
        .kind = which == 0 ? sim_often[sim_choose(self, sim_often_count)]
                           : sim_choose(self, DO_LAST + 1U)};
    const bool is_waiting = command.kind == BLK_DO_SEQUENCE_CONTINUE ||
                            command.kind == BLK_DO_SEQUENCE_CANCEL;
    if (!is_waiting) editor_arguments(self, editor, &command);
    const bool has_text = command.kind == BLK_DO_TYPE || command.kind == BLK_DO_PASTE ||
                          command.kind == BLK_DO_COMPOSE;
    if (has_text) {
        const blk_piece text = sim_words(self);
        command.text = text.text;
        command.text_bytes = text.text_bytes;
    }
    const bool is_wrong = editor_wrong(self, &command);
    sim_say(self, "  editor %u: command %u, flags %u, way %u, place %u", editor->number,
        command.kind, command.flags, command.way, (uint32_t)command.place);
    const bool may_refuse = editor_may_refuse(editor, command.kind);
    const blk_result done = sim_command(self, editor, &command);
    if (is_wrong || !may_refuse) TEST_CHECK((done == BLK_UNSUPPORTED) == is_wrong);
}

void sim_do_history(sim *self) {
    static const uint32_t kinds[] = {
        BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_CURSOR_UNDO, BLK_DO_CURSOR_REDO};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const blk_editor_command command = {
        .size = sizeof(command), .kind = kinds[sim_choose(self, 4)]};
    const uint32_t count = 1U + sim_choose(self, 5);
    for (uint32_t index = 0; index < count && !self->has_ended; index += 1) {
        if (sim_command(self, editor, &command) != BLK_OK) return;
    }
}

void sim_do_select(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor != NULL) sim_select(self, editor);
}

void sim_select(sim *self, sim_editor *editor) {
    blk_selection selections[PLACES_MAX];
    const uint32_t count = 1U + sim_choose(self, PLACES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_range range = sim_range(self, editor->of);
        const bool is_back = sim_choose(self, 2) == 1;
        selections[index] = (blk_selection){.anchor = is_back ? range.end : range.start,
            .cursor = is_back ? range.start : range.end};
        sim_say(self, "  editor %u: from %u to %u", editor->number,
            (uint32_t)selections[index].anchor, (uint32_t)selections[index].cursor);
    }
    const blk_result done = blk_editor_select(editor->editor, selections, count, NULL);
    // Two may be over the same text, or the editor may have less cursors.
    sim_did(self, "blk_editor_select", done, editor->is_open ? SIM_BIT(BLK_BUSY) : 0U);
}

/// Edits of a server, which are undone together with the cursors.
void sim_do_edits(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    blk_edit edits[PLACES_MAX];
    const uint32_t count = 1U + sim_choose(self, PLACES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_range range = sim_range(self, editor->of);
        const blk_piece text = sim_words(self);
        edits[index] = (blk_edit){.start = range.start,
            .end = range.end,
            .text = text.text,
            .text_bytes = text.text_bytes};
        sim_say(self, "  editor %u: from %u to %u", editor->number, (uint32_t)range.start,
            (uint32_t)range.end);
        sim_say_piece(self, "text", text);
    }
    const bool is_busy = sim_is_busy(self, editor->of);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_result done = blk_editor_edit(editor->editor, edits, count, &answer);
    if (answer.undo_forgotten > 0) editor->of->may_forget = true;
    sim_did(self, "blk_editor_edit", done,
        SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_INVALID) |
            (is_busy ? SIM_BIT(BLK_BUSY) : 0U));
}

void sim_do_snippet(sim *self) {
    static const char *const texts[] = {"foo($1, ${2:b})$0",
        "${1:one}\n\t$1 ${1/(o)/${1:/upcase}/}$0", "${1|a,bb,ccc|} $1$0", "a$0b",
        "${1:x${2:y}}\n$2", "$CLIPBOARD$1", "\\$ $TM_CURRENT_WORD$1", "\t${1:o\nxo}-$1 $1$0",
        "\t${1:o\nxo} ${1/(o)/${1:/upcase}/g}$0", "${1:a} ${2:b}$0"};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    if (kind > 1) {
        const blk_editor_command command = {
            .size = sizeof(command), .kind = BLK_DO_SNIPPET_NEXT + sim_choose(self, 4)};
        (void)sim_command(self, editor, &command);
        return;
    }
    const bool is_busy = sim_is_busy(self, editor->of);
    const blk_snippet snippet = {.size = sizeof(snippet),
        .flags = sim_choose(self, 8) | (sim_choose(self, 2) * BLK_SNIPPET_WITHOUT_TOKENS),
        .text = sim_piece(texts[sim_choose(self, 10)]),
        .units_before = sim_choose(self, 3),
        .units_after = sim_choose(self, 3),
        .clipboard = {.text = self->clipboard, .text_bytes = self->clipboard_bytes}};
    sim_say_piece(self, "snippet", snippet.text);
    blk_editor_answer answer = {.size = sizeof(answer)};
    // This one goes on with the last step on purpose, also with the one of an edit of the app.
    if ((snippet.flags & BLK_SNIPPET_JOINED_TO_LAST) != 0) editor->of->app_tag = 0;
    const blk_result done = blk_editor_snippet(editor->editor, &snippet, &answer);
    if (answer.undo_forgotten > 0) editor->of->may_forget = true;
    sim_did(self, "blk_editor_snippet", done,
        SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_INVALID) | SIM_BIT(BLK_NEEDS_TOKENS) |
            SIM_BIT(BLK_UNSUPPORTED) | (is_busy ? SIM_BIT(BLK_BUSY) : 0U));
    if (done != BLK_OK || self->has_ended || sim_choose(self, 2) == 0) return;
    // Who goes on writes what the others of its number take from it. Or goes to the next place with
    // the arrows and takes back what was deleted there: the cursor is where it was, and the place
    // of the snippet may not have that text any more.
    static const uint32_t keys[] = {
        BLK_DO_SNIPPET_NEXT, BLK_DO_RIGHT, BLK_DO_RIGHT, BLK_DO_DELETE_RIGHT, BLK_DO_UNDO};
    const bool is_next = sim_choose(self, 4) != 3;
    const uint32_t end = is_next ? 1U : (uint32_t)(sizeof(keys) / sizeof(keys[0]));
    for (uint32_t index = is_next ? 0U : 1U; index < end; index += 1) {
        const blk_editor_command key = {.size = sizeof(key), .kind = keys[index]};
        (void)sim_command(self, editor, &key);
        if (self->has_ended) return;
    }
}

/// The places of the word at the cursor that are after each other, as the names of a tag.
void sim_do_link(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const sim_model *model = &editor->of->model;
    blk_selection main;
    (void)blk_editor_selections(editor->editor, &main, 1);
    blk_range word;
    if (blk_editor_word(editor->editor, main.cursor, &word) != BLK_OK) return;
    sim_range_check(editor->of, word.start, word.end);
    blk_range ranges[PLACES_MAX] = {word};
    uint32_t count = 1;
    const uint64_t bytes = word.end - word.start;
    for (uint64_t at = 0; at + bytes <= model->text_bytes && count < PLACES_MAX; at += 1) {
        const bool is_other = at + bytes <= word.start || at >= word.end;
        if (!is_other || memcmp(&model->text[at], &model->text[word.start], (size_t)bytes) != 0)
            continue;
        ranges[count] = (blk_range){.start = at, .end = at + bytes};
        count += 1;
        at += bytes;
    }
    const blk_result done = blk_editor_link(editor->editor, ranges, count, NULL, NULL);
    sim_did(self, "blk_editor_link", done,
        SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_LIMIT_REACHED) | SIM_BIT(BLK_BUSY) |
            SIM_BIT(BLK_INVALID));
    if (done != BLK_OK || self->has_ended) return;
    // What is typed in one of them is in all of them.
    const blk_piece letter = sim_piece("n");
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = letter.text,
        .text_bytes = letter.text_bytes};
    (void)sim_command(self, editor, &type);
}

// The clipboard -----------------------------------------------------------------------------------

/// What the selections have goes to the clipboard.
static void editor_copy(sim *self, sim_editor *editor) {
    blk_copied copied[SIM_CURSORS_MAX];
    const uint32_t count = blk_editor_copied(editor->editor, copied, SIM_CURSORS_MAX);
    if (count == 0 || count > SIM_CURSORS_MAX) return;
    const uint64_t bytes = copied[0].end - copied[0].start;
    if (bytes > sizeof(self->clipboard)) return;
    (void)memcpy(self->clipboard, &editor->of->model.text[copied[0].start], (size_t)bytes);
    self->clipboard_bytes = (uint32_t)bytes;
}

/// The text of the clipboard came, and the editor may be another one now.
static void editor_paste_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL) return;
    const blk_piece parts[] = {{.text = self->clipboard, .text_bytes = self->clipboard_bytes},
        sim_piece("b"), sim_piece("c\nd")};
    const uint32_t texts = sim_choose(self, 2) == 0 ? 0U : 1U + sim_choose(self, 3);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_PASTE,
        .flags = BLK_HOW_KEYBOARD | (sim_choose(self, 4) == 3 ? BLK_HOW_WHOLE_LINE_TEXT : 0U),
        .text = self->clipboard,
        .text_bytes = self->clipboard_bytes,
        .texts = texts == 0 ? NULL : parts,
        .texts_count = texts};
    sim_say(self, "paste in editor %u", editor->number);
    (void)sim_command(self, editor, &command);
}

void sim_do_paste(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 3);
    if (kind == 0) {
        sim_later(self, editor_paste_event, editor->number, 0);
        return;
    }
    editor_copy(self, editor);
    if (kind == 1) return;
    const blk_editor_command cut = {.size = sizeof(cut), .kind = BLK_DO_CUT};
    (void)sim_command(self, editor, &cut);
}

bool sim_is_read_only(const sim_editor *editor) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(editor->editor, &settings) == BLK_OK);
    return (settings.flags & BLK_SETTING_READ_ONLY) != 0;
}

/// Somebody else has the file now, or not any more.
void sim_read_only_change(sim *self, sim_editor *editor) {
    blk_editor_settings now = {.size = sizeof(now)};
    TEST_CHECK(blk_editor_settings_get(editor->editor, &now) == BLK_OK);
    now.flags ^= BLK_SETTING_READ_ONLY;
    sim_did(self, "read only, or not any more", blk_editor_settings_set(editor->editor, &now), 0);
}

static void editor_read_only_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor != NULL) sim_read_only_change(self, editor);
}

/// What an input method says: a word, a letter that may have a pair, or that only the cursor moved.
static blk_editor_command editor_compose_next(sim *self) {
    static const char *const letters[] = {"(", ")", "\"", "{", "}", "'"};
    blk_editor_command command = {.size = sizeof(command), .kind = BLK_DO_COMPOSE};
    const uint32_t kind = sim_choose(self, 5);
    if (kind == 4) {
        command.units_moved = sim_choose(self, 2) == 0 ? -1 : 1;
        return command;
    }
    const blk_piece text = kind > 1 ? sim_piece(letters[sim_choose(self, 6)]) : sim_word(self);
    command.text = text.text;
    command.text_bytes = text.text_bytes;
    if (kind == 3) return command; // Without anything around, as the first letter of all.
    command.units_before = sim_choose(self, 3);
    command.units_after = sim_choose(self, 2);
    return command;
}

/// An input method writes letter by letter, and something may happen between two of them.
static void editor_compose_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL) return;
    const bool is_end = event->request == 0;
    const blk_editor_command end = {
        .size = sizeof(end), .kind = BLK_DO_COMPOSE_END, .flags = BLK_HOW_KEYBOARD};
    const blk_editor_command command = is_end ? end : editor_compose_next(self);
    (void)sim_command(self, editor, &command);
    if (!is_end) sim_later(self, editor_compose_event, event->who, event->request - 1U);
    // Some systems say it twice.
    if (is_end && sim_choose(self, 3) == 2) sim_later(self, editor_compose_event, event->who, 0);
}

void sim_do_compose(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_COMPOSE_START, .flags = BLK_HOW_KEYBOARD};
    (void)sim_command(self, editor, &command);
    // Sometimes it ends without a letter, as when somebody opens it and closes it.
    const uint32_t letters = 1U + sim_choose(self, 3);
    const uint32_t kind = sim_choose(self, 4);
    sim_later(self, editor_compose_event, editor->number, kind == 3 ? 0U : letters);
    if (kind != 2) return;
    sim_later(self, editor_read_only_event, editor->number, 0);
    sim_later(self, editor_read_only_event, editor->number, 0);
}

/// A paste that needs the colours of lines that changed just now, more than what a command colours
/// by itself, so it may stay open.
static void editor_sequence_start(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL || editor->of->colours == NULL || sim_is_busy(self, editor->of)) return;
    sim_language_set(self, editor->of, SIM_LANGUAGE_RUBY);
    if (self->has_ended) return;
    blk_editor_settings now = {.size = sizeof(now)};
    TEST_CHECK(blk_editor_settings_get(editor->editor, &now) == BLK_OK);
    now.flags = (now.flags | BLK_SETTING_PASTE_INDENTS) & ~BLK_SETTING_READ_ONLY;
    now.auto_indent = 0;
    sim_did(self, "blk_editor_settings_set", blk_editor_settings_set(editor->editor, &now), 0);
    const blk_piece first = sim_piece("a\nb\nc\nd\ne\nf\ng\nh\nif a\n");
    const blk_edit edit = {.text = first.text, .text_bytes = first.text_bytes};
    if (sim_edit(self, editor->of, &edit, 1, 0) != BLK_OK || self->has_ended) return;
    const blk_selection below = {.anchor = first.text_bytes, .cursor = first.text_bytes};
    sim_did(self, "blk_editor_select", blk_editor_select(editor->editor, &below, 1, NULL), 0);
    const blk_piece text = sim_piece(sim_choose(self, 2) == 0 ? "c\nd\n" : "if b\nx\nend\n");
    const blk_editor_command paste = {.size = sizeof(paste),
        .kind = BLK_DO_PASTE,
        .flags = BLK_HOW_KEYBOARD,
        .text = text.text,
        .text_bytes = text.text_bytes};
    (void)sim_command(self, editor, &paste);
    if (self->has_ended || !editor->is_open) return;
    if (sim_choose(self, 2) == 0) sim_later(self, editor_read_only_event, editor->number, 0);
}

/// The colours that a sequence waits for came, or somebody stopped it. Without one, it starts one.
void sim_do_sequence(sim *self) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL || !editor->is_open) continue;
        const uint32_t kind = sim_choose(self, 3);
        const blk_editor_command command = {.size = sizeof(command),
            .kind = kind == 2 ? BLK_DO_SEQUENCE_CANCEL : BLK_DO_SEQUENCE_CONTINUE,
            .flags = kind == 1 ? BLK_HOW_WITHOUT_TOKENS : 0U};
        (void)sim_command(self, editor, &command);
        return;
    }
    editor_sequence_start(self);
}

// Settings ----------------------------------------------------------------------------------------

void sim_do_setting(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    if (kind == 0) { // Only this one: somebody else has the file now.
        sim_read_only_change(self, editor);
    } else if (kind == 1) {
        const blk_editor_settings settings = sim_editor_settings(self);
        sim_did(self, "blk_editor_settings_set", blk_editor_settings_set(editor->editor, &settings),
            SIM_BIT(BLK_BUSY));
    } else {
        blk_editor_focus_set(editor->editor, sim_choose(self, 3));
        sim_done(self, "blk_editor_focus_set");
    }
}

/// The occurrences of what is selected, with what the box of find has.
void sim_do_occurrences(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    if (sim_choose(self, 3) == 2) {
        const blk_piece text = sim_word(self);
        // Any number but zero is yes, as everywhere.
        const blk_find find = {.size = sizeof(find),
            .fields = 1U + sim_choose(self, 31),
            .text = text.text,
            .text_bytes = text.text_bytes,
            .is_revealed = sim_choose(self, 3),
            .is_regex = sim_choose(self, 3) / 2U,
            .is_whole_word = sim_choose(self, 3),
            .is_matching_case = sim_choose(self, 3)};
        const blk_result done = blk_editor_find_set(editor->editor, &find);
        blk_find now = {.size = sizeof(now)};
        TEST_CHECK(blk_editor_find_get(editor->editor, &now) == BLK_OK);
        if (done == BLK_OK && (find.fields & BLK_FIND_TEXT) != 0) {
            TEST_CHECK(now.text_bytes == text.text_bytes);
            TEST_CHECK(
                now.text_bytes == 0 || memcmp(now.text, text.text, (size_t)now.text_bytes) == 0);
        }
        sim_did(self, "blk_editor_find_set", done, SIM_BIT(BLK_LIMIT_REACHED));
        return;
    }
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_ADD_NEXT_MATCH + sim_choose(self, 5)};
    (void)sim_command(self, editor, &command);
}
