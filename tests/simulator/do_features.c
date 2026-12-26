// The box of find, the echoes, the proposals and the rest of what helps to write.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WORK 100U
#define PREVIEW_BYTES 512U
#define USUAL (SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY))

// Find --------------------------------------------------------------------------------------------

static bool find_is_open(const sim *self) {
    return self->finding_at != NULL;
}

/// What the box did in the text counts as anything else of its document.
static void find_state_look(sim *self) {
    blk_finding_state state = {.size = sizeof(state)};
    if (!find_is_open(self)) return;
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    if (state.undo_forgotten > 0) self->finding_at->of->may_forget = true;
    const uint32_t results = SIM_COMMAND | SIM_BIT(BLK_INVALID);
    TEST_CHECK(
        state.result <= 0 && (state.result == BLK_OK || (results & SIM_BIT(state.result)) != 0));
}

/// Opens, closes, or searches something else.
void sim_do_find(sim *self) {
    static const char *const texts[] = {"o", "foo", "a", "\\w+", "^", "$", "(o)|a", "\n", "x*", "(",
        "one", "\\s+$", "", "\xC3\xA9"};
    static const char *const others[] = {"", "x", "foo foo", "$1$1", "a\nb", "\\n", "$&$&"};
    const uint32_t kind = sim_choose(self, 6);
    if (!find_is_open(self) || kind == 5) {
        if (find_is_open(self)) blk_finding_close(self->finding);
        self->finding_at = NULL;
        sim_editor *editor = sim_any_editor(self);
        if (editor == NULL) return;
        const blk_result done = blk_finding_open(self->finding, editor->editor);
        if (done == BLK_OK) self->finding_at = editor;
        sim_did(self, "blk_finding_open", done, SIM_BIT(BLK_LIMIT_REACHED));
        if (done != BLK_OK || self->has_ended) return;
    }
    if (kind == 4) {
        const uint32_t which = sim_choose(self, 3);
        const uint32_t flags = sim_choose(self, 2) * BLK_FINDING_MOVING;
        blk_range scope = sim_range(self, self->finding_at->of);
        const blk_result done = which == 0 ? blk_finding_scopes_take(self->finding, flags)
                                           : blk_finding_scopes_set(
                                                 self->finding, &scope, which - 1U, flags);
        sim_did(self, "the scopes of find", done, USUAL);
        return;
    }
    const blk_finding_asked asked = {.size = sizeof(asked),
        .text = sim_piece(texts[sim_choose(self, 14)]),
        .replacement = sim_piece(others[sim_choose(self, 7)]),
        .flags = sim_choose(self, 64)};
    sim_say_piece(self, "find", asked.text);
    sim_say_piece(self, "replace", asked.replacement);
    sim_did(self, "blk_finding_change", blk_finding_change(self->finding, &asked),
        SIM_BIT(BLK_LIMIT_REACHED) | SIM_BIT(BLK_BUSY));
}

/// Some steps of what goes on now, and the others later.
static void find_event(sim *self, const sim_event *event) {
    if (!find_is_open(self)) return;
    const uint32_t is_done = blk_finding_step(self->finding, 1U + sim_choose(self, 2000));
    sim_done(self, "blk_finding_step");
    if (self->has_ended) return;
    find_state_look(self);
    if (is_done == 0) sim_later(self, find_event, event->who, 0);
}

void sim_do_find_go(sim *self) {
    if (!find_is_open(self)) {
        sim_do_find(self);
        return;
    }
    static const uint32_t kinds[] = {BLK_FINDING_NEXT, BLK_FINDING_REPLACE, BLK_FINDING_REPLACE_ALL,
        BLK_FINDING_PREVIOUS, BLK_FINDING_GO, BLK_FINDING_SELECT_ALL, BLK_FINDING_SEARCH};
    if (sim_choose(self, 3) == 0) { // As an app that searches again after it is told of an edit.
        (void)blk_finding_do(self->finding, BLK_FINDING_SEARCH, 0);
        for (uint32_t turn = 0; turn < 1000 && blk_finding_step(self->finding, WORK) == 0;) {
            turn += 1;
        }
        sim_done(self, "searched");
        if (self->has_ended) return;
    }
    if (sim_choose(self, 6) == 5) {
        sim_did(self, "blk_finding_moved", blk_finding_moved(self->finding), USUAL);
        return;
    }
    const uint32_t kind = kinds[sim_choose(self, 7)];
    const blk_result done = blk_finding_do(self->finding, kind, sim_choose(self, 8));
    sim_say(self, "  find command %u", kind);
    sim_did(self, "blk_finding_do", done, USUAL | SIM_BIT(BLK_INVALID) | SIM_BIT(BLK_UNSUPPORTED));
    sim_later(self, find_event, 0, 0);
}

// Echoes ------------------------------------------------------------------------------------------

static void echoes_open(sim *self, uint32_t which) {
    if (self->echoes_at[which] != NULL) blk_echoes_close(self->echoes[which]);
    self->echoes_at[which] = NULL;
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const blk_result done = blk_echoes_open(self->echoes[which], editor->editor);
    if (done == BLK_OK) self->echoes_at[which] = editor;
    sim_did(self, "blk_echoes_open", done, SIM_BIT(BLK_LIMIT_REACHED));
}

void sim_do_echoes(sim *self) {
    const uint32_t which = sim_choose(self, 2);
    const uint32_t kind = sim_choose(self, 6);
    blk_echoes *echoes = self->echoes[which];
    if (self->echoes_at[which] == NULL || kind == 5) {
        echoes_open(self, which);
        return;
    }
    const sim_document *of = self->echoes_at[which]->of;
    if (kind == 0) {
        sim_did(self, "blk_echoes_of_selection",
            blk_echoes_of_selection(echoes, sim_choose(self, 2), 0), USUAL);
    } else if (kind == 1) {
        sim_did(self, "blk_echoes_of_word", blk_echoes_of_word(echoes), USUAL);
    } else if (kind == 2) {
        (void)blk_echoes_step(echoes, 1U + sim_choose(self, 1000));
        sim_done(self, "blk_echoes_step");
    } else if (kind == 3) {
        const blk_range range = sim_range(self, of);
        const blk_echo given = {.range = range, .kind = sim_choose(self, BLK_ECHO_KINDS)};
        sim_did(
            self, "blk_echoes_give", blk_echoes_give(echoes, &given, sim_choose(self, 2)), USUAL);
    } else {
        sim_did(self, "blk_echoes_go", blk_echoes_go(echoes, sim_choose(self, 2)),
            USUAL | SIM_BIT(BLK_NEEDS_WIDTHS));
    }
}

// Proposals ---------------------------------------------------------------------------------------

/// An editor that has one of these, or NULL. Each thing is made in most of the editors.
static sim_editor *feature_any(sim *self, bool (*has)(const sim_editor *editor)) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[(first + index) % SIM_EDITORS_MAX];
        if (editor->editor != NULL && has(editor)) return editor;
    }
    return NULL;
}

static bool complete_has(const sim_editor *editor) {
    return editor->completion != NULL;
}

static blk_completion_state complete_state(const sim_editor *editor) {
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(editor->completion, &state) == BLK_OK);
    return state;
}

static void complete_settings(sim *self, const sim_editor *editor) {
    blk_completion_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_completion_settings_usual(&settings) == BLK_OK);
    settings.flags = sim_choose(self, 512);
    settings.quick_plain = sim_choose(self, 4);
    settings.snippets = sim_choose(self, 4);
    settings.focus = sim_choose(self, 4);
    settings.enter = sim_choose(self, 3);
    sim_did(self, "blk_completion_settings_set",
        blk_completion_settings_set(editor->completion, &settings), 0);
}

void sim_do_complete(sim *self) {
    sim_editor *editor = feature_any(self, complete_has);
    if (editor == NULL) return;
    uint32_t number = 0;
    switch (sim_choose(self, 7)) {
    case 0:
    case 1:
        sim_did(self, "blk_completion_ask",
            blk_completion_ask(editor->completion, sim_choose(self, 4) / 3U),
            USUAL | SIM_BIT(BLK_NEEDS_TOKENS));
        break;
    case 2:
        sim_did(self, "blk_completion_tick", blk_completion_tick(editor->completion, &number),
            USUAL | SIM_BIT(BLK_NEEDS_TOKENS));
        break;
    case 3:
        blk_completion_cancel(editor->completion);
        sim_done(self, "blk_completion_cancel");
        break;
    case 4:
        sim_did(self, "blk_completion_select",
            blk_completion_select(editor->completion, sim_choose(self, 4)), USUAL);
        break;
    case 5:
        blk_completion_follow(editor->completion);
        sim_done(self, "blk_completion_follow");
        break;
    default:
        complete_settings(self, editor);
        break;
    }
}

/// The text of a proposal and what it would write are the same.
static void complete_preview(const sim_editor *editor, uint32_t at) {
    uint8_t text[PREVIEW_BYTES];
    blk_edit edit = {.start = 0};
    const blk_result done = blk_completion_preview(
        editor->completion, at, 0, text, sizeof(text), &edit);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED || done == BLK_NOTHING_TO_DO ||
               done == BLK_UNSUPPORTED || done == BLK_BUSY);
    if (done == BLK_OK) sim_range_check(editor->of, edit.start, edit.end);
}

/// The other edits of one that was accepted, that come later.
static void complete_late_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL || editor->completion == NULL) return;
    const blk_unit_edit edit = {.text = sim_piece("import foo;\n")};
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    const blk_result done = blk_completion_late_edits(editor->completion, &edit, 1, &accepted);
    if (accepted.undo_forgotten > 0) editor->of->may_forget = true;
    sim_did(self, "blk_completion_late_edits", done, USUAL | SIM_BIT(BLK_INVALID));
}

/// What the others wrote stays when one takes the place of another.
void sim_do_accept(sim *self) {
    sim_editor *editor = feature_any(self, complete_has);
    if (editor == NULL) return;
    const blk_completion_state state = complete_state(editor);
    const uint32_t kind = sim_choose(self, 4);
    blk_completion_accept accept = {.size = sizeof(accept)};
    if (kind == 3) {
        const uint32_t content = editor->of->model.content;
        const blk_result found = blk_completion_other(
            editor->completion, sim_choose(self, 3), &accept.at);
        sim_did(self, "blk_completion_other", found, USUAL);
        // After somebody else's edit there is none.
        TEST_CHECK(found != BLK_OK || content == editor->accepted_content);
        if (found != BLK_OK || self->has_ended) return;
        accept.flags = BLK_ACCEPT_INSTEAD | BLK_ACCEPT_WITH_OTHERS;
    } else if (state.seen < BLK_COMPLETION_OPEN || state.count == 0) {
        return;
    } else {
        accept.at = sim_choose(self, state.count);
        accept.flags = sim_choose(self, 2) * BLK_ACCEPT_OTHER_MODE;
        accept.flags |= sim_choose(self, 2) * BLK_ACCEPT_WITH_OTHERS;
        accept.flags |= sim_choose(self, 2) * BLK_ACCEPT_LATE;
        complete_preview(editor, accept.at);
    }
    const bool is_instead = (accept.flags & BLK_ACCEPT_INSTEAD) != 0;
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    const blk_result done = blk_completion_accept_one(editor->completion, &accept, &accepted);
    if (accepted.undo_forgotten > 0) editor->of->may_forget = true;
    sim_did(self, "blk_completion_accept_one", done,
        USUAL | SIM_BIT(BLK_INVALID) | SIM_BIT(BLK_UNSUPPORTED) | SIM_BIT(BLK_NEEDS_TOKENS) |
            (is_instead ? SIM_CHANGES : 0U));
    if (self->has_ended) return;
    // One whose text is there already writes nothing, and still another one may take its place.
    const bool is_accepted = done == BLK_OK || done == BLK_NOTHING_TO_DO;
    if (is_accepted) editor->accepted_content = editor->of->model.content;
    if (done != BLK_OK) return;
    if ((accept.flags & BLK_ACCEPT_LATE) != 0) {
        sim_later(self, complete_late_event, editor->number, 0);
    }
}

// Arguments and format ----------------------------------------------------------------------------

void sim_do_signatures(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 5);
    if (kind == 0) blk_signatures_ask(editor->signatures);
    if (kind == 1) blk_signatures_tick(editor->signatures);
    if (kind == 2) blk_signatures_select(editor->signatures, sim_choose(self, 2));
    if (kind == 3) blk_signatures_follow(editor->signatures);
    if (kind == 4) blk_signatures_cancel(editor->signatures);
    sim_done(self, "signatures");
}

static bool format_has(const sim_editor *editor) {
    return editor->formatting != NULL;
}

void sim_do_format(sim *self) {
    sim_editor *editor = feature_any(self, format_has);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    if (kind == 3) {
        blk_formatting_cancel(editor->formatting);
        sim_done(self, "blk_formatting_cancel");
        return;
    }
    const blk_range range = sim_range(self, editor->of);
    sim_did(self, "blk_formatting_ask",
        blk_formatting_ask(editor->formatting, kind == 2 ? &range : NULL), USUAL);
}

// Suggestions -------------------------------------------------------------------------------------

static bool suggest_has(const sim_editor *editor) {
    return editor->suggestions != NULL;
}

static void suggest_give(sim *self, sim_editor *editor) {
    static const char *const texts[] = {
        "foo(bar)", "x", "a\nb\n", "one two three", "", "  if (a) {"};
    blk_selection main;
    (void)blk_editor_selections(editor->editor, &main, 1);
    blk_suggestion list[3];
    const uint32_t count = sim_choose(self, 4);
    for (uint32_t index = 0; index < count; index += 1) {
        const bool is_here = sim_choose(self, 4) != 3;
        const blk_range range = is_here ? (blk_range){.start = main.cursor, .end = main.cursor}
                                        : sim_range(self, editor->of);
        list[index] = (blk_suggestion){.start = range.start,
            .end = range.end,
            .text = sim_piece(texts[sim_choose(self, 6)]),
            .id = sim_number(self)};
    }
    sim_did(self, "blk_suggestions_set",
        blk_suggestions_set(editor->suggestions, list, count, sim_choose(self, 2)),
        USUAL | SIM_CHANGES);
}

void sim_do_suggest(sim *self) {
    sim_editor *editor = feature_any(self, suggest_has);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 5);
    if (kind < 2) {
        suggest_give(self, editor);
    } else if (kind == 2) {
        blk_suggestions_select(editor->suggestions, sim_choose(self, 2));
        sim_done(self, "blk_suggestions_select");
    } else if (kind == 3) {
        const uint32_t part = sim_choose(self, 3);
        const bool is_busy = sim_is_busy(self, editor->of);
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result done = blk_suggestions_accept(editor->suggestions, part, NULL, 0, &answer);
        if (answer.undo_forgotten > 0) editor->of->may_forget = true;
        TEST_CHECK(done != BLK_BUSY || is_busy);
        sim_did(self, "blk_suggestions_accept", done, USUAL | SIM_BIT(BLK_INVALID));
    } else {
        const blk_range range = sim_range(self, editor->of);
        const blk_piece text = sim_word(self);
        const blk_edit proposal = {.start = range.start,
            .end = range.end,
            .text = text.text,
            .text_bytes = text.text_bytes};
        const bool is_none = sim_choose(self, 2) == 1;
        sim_did(self, "blk_suggestions_behind",
            blk_suggestions_behind(editor->suggestions, is_none ? NULL : &proposal,
                sim_choose(self, 3), sim_choose(self, 2)),
            USUAL);
    }
}

static bool next_edit_has(const sim_editor *editor) {
    return editor->next_edit != NULL;
}

static void next_edit_show(sim *self, sim_editor *editor) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    const blk_result done = blk_next_edit_show(editor->next_edit, sim_choose(self, 32), &shown);
    if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    for (uint32_t index = 0; done == BLK_OK && index < shown.boxes_count; index += 1) {
        TEST_CHECK(shown.boxes[index].kind <= BLK_BOX_ARROW_FROM_RIGHT);
    }
    sim_did(self, "blk_next_edit_show", done,
        SIM_BIT(BLK_NEEDS_WIDTHS) | SIM_BIT(BLK_UNSUPPORTED) | SIM_BIT(BLK_NOTHING_TO_DO) |
            SIM_BIT(BLK_BUSY));
}

void sim_do_next_edit(sim *self) {
    sim_editor *editor = feature_any(self, next_edit_has);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 6);
    if (kind < 2) {
        const blk_range range = sim_range(self, editor->of);
        const blk_suggestion edit = {.start = range.start,
            .end = range.end,
            .text = sim_words(self),
            .id = sim_number(self)};
        sim_did(self, "blk_next_edit_set", blk_next_edit_set(editor->next_edit, &edit),
            USUAL | SIM_BIT(BLK_INVALID) | SIM_CHANGES);
    } else if (kind == 2) {
        next_edit_show(self, editor);
    } else if (kind == 3) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result done = blk_next_edit_accept(editor->next_edit, &answer);
        if (answer.undo_forgotten > 0) editor->of->may_forget = true;
        sim_did(self, "blk_next_edit_accept", done, USUAL);
    } else if (kind == 4) {
        sim_did(self, "blk_next_edit_jump", blk_next_edit_jump(editor->next_edit),
            USUAL | SIM_BIT(BLK_NEEDS_WIDTHS));
    } else {
        sim_did(self, "blk_next_edit_reject", blk_next_edit_reject(editor->next_edit), USUAL);
        blk_next_edit_end end = {.size = sizeof(end)};
        while (blk_next_edit_end_get(editor->next_edit, &end) == BLK_OK) {
            TEST_CHECK(end.ending <= BLK_END_REJECTED);
        }
    }
}
