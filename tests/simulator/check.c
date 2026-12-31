// What is always so after each call, whatever it was. It knows what the header says, and nothing
// of how the core does it.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FOLDS_OPEN_MAX 512U
#define SAID_BYTES_MAX 60U
#define FOUND_MAX 32U

void sim_say(const sim *self, const char *format, ...) {
    if (!self->is_said) return;
    va_list arguments;
    va_start(arguments, format);
    (void)vprintf(format, arguments);
    va_end(arguments);
    (void)putchar('\n');
    (void)fflush(stdout);
}

void sim_say_piece(const sim *self, const char *name, blk_piece piece) {
    if (!self->is_said) return;
    char said[(SAID_BYTES_MAX * 4U) + 8U] = {0};
    size_t size = 0;
    for (uint64_t at = 0; at < piece.text_bytes && at < SAID_BYTES_MAX; at += 1) {
        const uint8_t byte = piece.text[at];
        const bool is_plain = byte >= 0x20U && byte < 0x7FU && byte != '"' && byte != '\\';
        const int32_t wrote = snprintf(
            &said[size], sizeof(said) - size, is_plain ? "%c" : "\\x%02X", byte);
        TEST_CHECK(wrote > 0);
        size += (size_t)wrote;
    }
    sim_say(self, "  %s: %u bytes, \"%s\"%s", name, (uint32_t)piece.text_bytes, said,
        piece.text_bytes > SAID_BYTES_MAX ? "..." : "");
}

void sim_place_check(const sim_document *of, uint64_t place) {
    const sim_model *model = &of->model;
    TEST_CHECK(place <= model->text_bytes);
    TEST_CHECK(place == model->text_bytes || (model->text[place] & 0xC0U) != 0x80U);
}

void sim_range_check(const sim_document *of, uint64_t start, uint64_t end) {
    TEST_CHECK(start <= end);
    sim_place_check(of, start);
    sim_place_check(of, end);
}

bool sim_is_busy(const sim *self, const sim_document *of) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *editor = &self->editors[index];
        if (editor->editor != NULL && editor->of == of && editor->is_open) return true;
    }
    if (self->finding_at == NULL || self->finding_at->of != of) return false;
    blk_finding_state state = {.size = sizeof(state)};
    return blk_finding_get(self->finding, &state) == BLK_OK &&
           (state.flags & BLK_FINDING_IS_BUSY) != 0;
}

// Each part ---------------------------------------------------------------------------------------

/// The ones of before, but those that others brought together with their changes may be one now.
static void check_selections_kept(
    const sim_editor *editor, const blk_selection *now, uint32_t count) {
    TEST_CHECK(count <= editor->selections_count);
    for (uint32_t index = 0; index < editor->selections_count; index += 1) {
        const blk_selection *before = &editor->selections[index];
        const uint64_t place = before->cursor;
        uint32_t at = 0;
        for (; at < count; at += 1) {
            const uint64_t start = now[at].anchor < now[at].cursor ? now[at].anchor
                                                                   : now[at].cursor;
            const uint64_t end = now[at].anchor < now[at].cursor ? now[at].cursor : now[at].anchor;
            if (place >= start && place <= end) break;
        }
        TEST_CHECK(at < count);
    }
}

static void check_selections(sim *self, sim_editor *editor, bool is_refused) {
    blk_selection now[SIM_CURSORS_MAX];
    const uint32_t count = blk_editor_selections(editor->editor, now, SIM_CURSORS_MAX);
    TEST_CHECK(count > 0 && count <= SIM_CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        sim_place_check(editor->of, now[index].anchor);
        sim_place_check(editor->of, now[index].cursor);
    }
    if (is_refused && self->is_looked_at) {
        const bool is_same = count == editor->selections_count &&
                             memcmp(now, editor->selections, sizeof(now[0]) * count) == 0;
        if (!is_same) check_selections_kept(editor, now, count);
    }
    editor->selections_count = count;
    (void)memcpy(editor->selections, now, sizeof(now[0]) * count);
}

/// The line that a command waits for is one of the text, until it changes.
static void check_need(sim_editor *editor) {
    const sim_model *model = &editor->of->model;
    blk_code_need need = {.size = sizeof(need)};
    if (blk_editor_tokens_need(editor->editor, &need) != BLK_OK) return;
    uint32_t line = 0;
    for (uint32_t at = 0; at < model->text_bytes && line < need.line; at += 1) {
        if (model->text[at] == '\n') line += 1;
    }
    TEST_CHECK(line == need.line);
}

static void check_editor(sim_editor *editor) {
    check_need(editor);
    blk_range ranges[8];
    const uint32_t linked = blk_editor_linked(editor->editor, ranges, 8);
    for (uint32_t index = 0; index < linked && index < 8U; index += 1) {
        sim_range_check(editor->of, ranges[index].start, ranges[index].end);
        // What a sequence wrote in the first one goes to the others when it ends.
        if (editor->is_open) continue;
        // Or what is typed next would write the name of the first one where the other one was.
        const uint64_t bytes = ranges[0].end - ranges[0].start;
        TEST_CHECK(ranges[index].end - ranges[index].start == bytes);
        const uint8_t *text = editor->of->model.text;
        TEST_CHECK(memcmp(&text[ranges[index].start], &text[ranges[0].start], (size_t)bytes) == 0);
    }
    blk_copied copied[SIM_CURSORS_MAX];
    const uint32_t parts = blk_editor_copied(editor->editor, copied, SIM_CURSORS_MAX);
    for (uint32_t index = 0; index < parts && index < SIM_CURSORS_MAX; index += 1) {
        sim_range_check(editor->of, copied[index].start, copied[index].end);
    }
    blk_snippet_state snippet = {.size = sizeof(snippet)};
    TEST_CHECK(blk_editor_snippet_state(editor->editor, &snippet) == BLK_OK);
    if (snippet.options_count > 0) {
        TEST_CHECK(snippet.is_open == 1);
        sim_range_check(editor->of, snippet.choice_start, snippet.choice_end);
    }
    // Backspace takes out both letters of a pair only while the editor remembers one.
    blk_selection main = {0};
    blk_range pair = {.start = 0};
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(editor->editor, &settings) == BLK_OK);
    TEST_CHECK(blk_editor_selections(editor->editor, &main, 1) > 0);
    if (blk_editor_pair_deleted(editor->editor, main.cursor, &pair) == BLK_OK) {
        const uint32_t pairs = blk_editor_pairs_count(editor->editor);
        TEST_CHECK(pairs > 0 || settings.delete_closed == BLK_CLOSED_ALWAYS);
    }
}

static void check_proposals(sim_editor *editor) {
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(editor->completion, &state) == BLK_OK);
    TEST_CHECK(state.seen >= BLK_COMPLETION_OPEN || state.count == 0);
    TEST_CHECK(state.selected == BLK_COMPLETION_NONE || state.selected < state.count);
    if (state.request != 0) TEST_CHECK(state.sources != 0);
    for (uint32_t at = 0; at < state.count; at += 1) {
        blk_completion_item item;
        TEST_CHECK(blk_completion_get(editor->completion, at, &item) == BLK_OK);
        uint32_t places[8];
        const uint32_t count = blk_completion_letters(editor->completion, at, places, 8);
        for (uint32_t index = 0; index < count && index < 8U; index += 1) {
            TEST_CHECK(places[index] < item.label.text_bytes);
        }
    }
}

static void check_offers(sim_editor *editor) {
    if (editor->suggestions != NULL) {
        for (uint32_t cursor = 0; cursor < 2; cursor += 1) {
            blk_suggestions_state state = {.size = sizeof(state)};
            if (blk_suggestions_state_get(editor->suggestions, cursor, &state) != BLK_OK) continue;
            TEST_CHECK(state.count == 0 || state.index < state.count);
            for (uint32_t at = 0; at < state.parts_count; at += 1) {
                sim_place_check(editor->of, state.parts[at].place);
            }
        }
    }
    if (editor->next_edit != NULL) {
        blk_next_edit_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_next_edit_state_get(editor->next_edit, &state) == BLK_OK);
        uint64_t end = 0;
        for (uint32_t at = 0; at < state.pieces_count; at += 1) {
            TEST_CHECK(state.pieces[at].start >= end);
            sim_range_check(editor->of, state.pieces[at].start, state.pieces[at].end);
            end = state.pieces[at].end;
        }
    }
    if (editor->formatting != NULL) {
        blk_formatting_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_formatting_state_get(editor->formatting, &state) == BLK_OK);
        if (state.request != 0) sim_range_check(editor->of, state.start, state.end);
    }
    if (editor->signatures == NULL) return;
    blk_signatures_state sign = {.size = sizeof(sign)};
    const blk_result known = blk_signatures_state_get(editor->signatures, &sign);
    TEST_CHECK(known == (editor->is_open ? BLK_BUSY : BLK_OK));
    if (known != BLK_OK) return;
    TEST_CHECK(sign.seen == 0 ? sign.count == 0 : sign.active < sign.count);
}

static void check_folds(const sim_editor *editor) {
    blk_folds_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_folds_info_get(editor->folds, &info) == BLK_OK);
    const uint64_t lines = blk_text_end(blk_document_text(editor->of->document)).line + 1U;
    blk_fold before = {.start_line = 0};
    uint32_t ends[FOLDS_OPEN_MAX]; // The last lines of the ones that are open.
    uint32_t open = 0;
    for (uint32_t at = 0; at < info.count; at += 1) {
        blk_fold fold;
        TEST_CHECK(blk_folds_get(editor->folds, at, &fold) == BLK_OK);
        TEST_CHECK(fold.start_line <= fold.end_line && fold.end_line < lines);
        if (info.is_stale == 0) {
            TEST_CHECK(fold.start_line < fold.end_line);
            TEST_CHECK(at == 0 || fold.start_line > before.start_line);
            // One is inside of another, or they are apart.
            while (open > 0 && ends[open - 1U] <= fold.start_line) open -= 1;
            TEST_CHECK(open == 0 || fold.end_line <= ends[open - 1U]);
            TEST_CHECK(open < FOLDS_OPEN_MAX);
            ends[open] = fold.end_line;
            open += 1;
        }
        before = fold;
    }
    blk_fold none;
    TEST_CHECK(blk_folds_get(editor->folds, info.count, &none) != BLK_OK);
}

static void check_document(const sim_document *of) {
    uint64_t place = 0;
    for (uint32_t index = 0; index < of->anchors_count; index += 1) {
        TEST_CHECK(blk_anchor_place(of->document, of->anchors[index], &place) == BLK_OK);
        sim_place_check(of, place);
    }
    blk_decoration_found found[FOUND_MAX];
    const uint32_t count = blk_decorations_find(
        of->decorations, 0, of->model.text_bytes, found, FOUND_MAX);
    for (uint32_t index = 0; index < count && index < FOUND_MAX; index += 1) {
        sim_range_check(of, found[index].start, found[index].end);
        TEST_CHECK(index == 0 || found[index - 1U].start <= found[index].start);
    }
    if (of->colours != NULL) {
        blk_document_colours_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_document_colours_info_get(of->colours, &info) == BLK_OK);
    }
    if (of->brackets == NULL) return;
    uint64_t at = 0;
    for (uint32_t step = 0; step < FOUND_MAX; step += 1) {
        blk_range bracket;
        if (blk_document_brackets_next(of->brackets, at, 0, &bracket) != BLK_OK) break;
        TEST_CHECK(bracket.start >= at && bracket.end > bracket.start);
        sim_range_check(of, bracket.start, bracket.end);
        at = bracket.end;
    }
}

static void check_finding(sim *self) {
    if (self->finding_at != NULL) {
        blk_finding_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
        TEST_CHECK(state.at <= state.count);
        blk_range match;
        for (uint32_t at = 0; at < state.count && at < FOUND_MAX; at += 1) {
            TEST_CHECK(blk_finding_match(self->finding, at, &match) == BLK_OK);
            sim_range_check(self->finding_at->of, match.start, match.end);
        }
        TEST_CHECK(blk_finding_match(self->finding, state.count, &match) == BLK_NOTHING_TO_DO);
    }
    for (uint32_t index = 0; index < 2; index += 1) {
        if (self->echoes_at[index] == NULL) continue;
        const sim_document *of = self->echoes_at[index]->of;
        blk_echo found[FOUND_MAX];
        const uint32_t count = blk_echoes_find(
            self->echoes[index], 0, of->model.text_bytes, found, FOUND_MAX);
        for (uint32_t at = 0; at < count && at < FOUND_MAX; at += 1) {
            sim_range_check(of, found[at].range.start, found[at].range.end);
        }
    }
}

// All of it ---------------------------------------------------------------------------------------

/// The header says it of `blk_document_undo_tag`: while a document says the tag of the app, undo
/// takes back what the app wrote, and nothing that somebody wrote later (#797).
static void check_app_step(const sim_document *of) {
    uint32_t tag = 0;
    if (of->app_tag == 0) return;
    if (blk_document_undo_tag(of->document, 0, &tag) != BLK_OK || tag != of->app_tag) return;
    TEST_CHECK(of->model.content == of->app_content);
}

/// The text is read after each call, and everything else after some of them, as an app that paints
/// later than it edits.
static void check_all(sim *self, bool is_refused) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[index];
        if (of->document == NULL) continue;
        const uint32_t content = of->model.content;
        const uint64_t version = of->model.version;
        sim_model_follow(&of->model, of->document);
        if (of->model.is_too_long) self->has_ended = true;
        if (self->has_ended) return;
        check_app_step(of);
        TEST_CHECK(!is_refused || of->model.content == content);
        if (of->model.version != version) of->is_untold = true;
    }
    self->looks += 1;
    const bool is_whole = self->looks >= self->look_every;
    if (!is_whole) {
        self->is_looked_at = false;
        return;
    }
    self->looks = 0;
    const bool is_unpainted = self->is_unpainted;
    self->is_unpainted = false;
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL) continue;
        check_selections(self, editor, is_refused);
        check_editor(editor);
        if (editor->completion != NULL) check_proposals(editor);
        check_offers(editor);
        if (editor->folds != NULL) check_folds(editor);
        if (editor->view != NULL && !is_unpainted) sim_frame_look(self, editor);
    }
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        if (self->documents[index].document != NULL) check_document(&self->documents[index]);
    }
    check_finding(self);
    sim_vim_look(self);
    self->is_looked_at = true;
}

void sim_look(sim *self) {
    check_all(self, false);
}

void sim_did(sim *self, const char *name, blk_result result, uint32_t allowed) {
    sim_say(self, "  %s -> %s", name, blk_result_name(result));
    sim_words_check(self);
    if (self->has_ended) return;
    const bool is_allowed = result == BLK_OK ||
                            (result < 0 && result > -31 && (allowed & SIM_BIT(result)) != 0);
    if (!is_allowed) {
        (void)fprintf(stderr, "%s answered %s\n", name, blk_result_name(result));
        TEST_CHECK(is_allowed);
    }
    check_all(self, result != BLK_OK && (allowed & SIM_CHANGES) == 0);
}

void sim_done(sim *self, const char *name) {
    sim_say(self, "  %s", name);
    if (!self->has_ended) check_all(self, false);
}
