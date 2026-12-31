// What an app does with its documents: it edits, saves, opens and closes them.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define EDITS_MAX 3U
#define TOKENS_MAX 8U
#define PART_BYTES 64U
#define MORE_MAX 8U
#define ROUNDS_FILLING 60U
#define FITS_BYTES_MAX 2048U

static void app_answer(sim_document *of, const blk_answer *answer) {
    if (answer->undo_forgotten > 0) of->may_forget = true;
}

/// After an edit of the app. Its step has the text that the app left, and nobody writes in it.
static void app_wrote(sim_document *of, uint32_t tag) {
    uint32_t last = 0;
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(of->document, &info) == BLK_OK);
    if (blk_document_undo_tag(of->document, 0, &last) != BLK_OK) return;
    if (tag != 0 && last == tag) of->app_tag = tag;
    // With BLK_COMMAND_CONTINUES it goes on with the step of before, which may be another one.
    if (of->app_tag != 0 && last == of->app_tag) of->app_content = info.content;
}

blk_result sim_edit(
    sim *self, sim_document *of, const blk_edit *edits, uint32_t count, uint32_t flags) {
    const bool is_busy = sim_is_busy(self, of);
    const uint32_t allowed = SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) |
                             (is_busy ? SIM_BIT(BLK_BUSY) : 0U);
    self->tag_last += 1;
    const blk_command command = {.size = sizeof(command),
        .flags = flags,
        .edits = edits,
        .count = count,
        .tag = self->tag_last};
    blk_answer answer = {.size = sizeof(answer)};
    blk_result done = blk_document_edit(of->document, &command, &answer);
    app_answer(of, &answer);
    if (done == BLK_OK) app_wrote(of, command.tag);
    sim_did(self, "blk_document_edit", done, allowed);
    const bool has_no_room = done == BLK_LIMIT_REACHED || done == BLK_SNAPSHOT_HOLDS_MEMORY;
    if (!has_no_room || answer.missing_bytes == 0 || !sim_gives_room(self)) return done;
    if (!sim_reserve(self, of, answer.missing_bytes)) return done;
    // With the room that it asked for, it fits.
    done = blk_document_edit(of->document, &command, &answer);
    app_answer(of, &answer);
    if (done == BLK_OK) app_wrote(of, command.tag);
    sim_did(self, "blk_document_edit again", done, SIM_BIT(BLK_NOTHING_TO_DO));
    return done;
}

void sim_do_edit(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t kind = sim_choose(self, 4);
    const uint32_t flags = sim_choose(self, 4);
    blk_edit edits[EDITS_MAX];
    uint32_t count = kind < 2 ? 1U : (kind == 2 ? 1U + sim_choose(self, EDITS_MAX) : 1U);
    uint64_t last = 0;
    uint32_t used = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        blk_range range = sim_range(self, of);
        // All of the text at once, as when the file is read again.
        if (kind == 3) range = (blk_range){.start = 0, .end = of->model.text_bytes};
        if (index > 0 && range.start < last + 1U) continue;
        last = range.end;
        const blk_piece text = sim_words(self);
        edits[used] = (blk_edit){.start = range.start,
            .end = range.end,
            .text = text.text,
            .text_bytes = text.text_bytes,
            .flags = sim_choose(self, 2)};
        sim_say(self, "  document %u, from %u to %u", of->number, (uint32_t)range.start,
            (uint32_t)range.end);
        sim_say_piece(self, "text", text);
        used += 1;
    }
    (void)sim_edit(self, of, edits, used, flags);
}

/// Some bytes of the text, and a short one in their place.
static blk_edit app_little_edit(sim *self, const sim_document *of) {
    const uint64_t end = sim_place(self, of);
    uint64_t start = sim_place(self, of);
    if (start > end || end - start > PART_BYTES) start = end;
    return (blk_edit){
        .start = start, .end = end, .text = (const uint8_t *)"abcd", .text_bytes = 3U};
}

/// The app asks whether a command and some more fit, and holds the document to what it says.
void sim_do_promise(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t flags = sim_choose(self, 2) * BLK_COMMAND_FORGETS;
    const uint32_t more = sim_choose(self, MORE_MAX + 1U);
    // Sometimes until it says that there is no room, which is where it may be wrong.
    const bool is_filling = self->text_bytes_max == 0 && sim_choose(self, 3) == 2;
    const uint32_t rounds = is_filling ? ROUNDS_FILLING : 1U + sim_choose(self, MORE_MAX);
    for (uint32_t round = 0; round < rounds; round += 1) {
        if (is_filling) sim_choices_refill(self);
        blk_edit edit = app_little_edit(self, of);
        // One that changes nothing opens no step: the one after it does.
        const bool is_nothing = sim_choose(self, 4) == 3;
        const uint64_t bytes = more * edit.text_bytes;
        if (is_nothing) edit = (blk_edit){.start = edit.start, .end = edit.start};
        blk_command command = {.size = sizeof(command), .flags = flags, .edits = &edit, .count = 1};
        blk_answer answer = {.size = sizeof(answer)};
        const blk_result fits = blk_document_edit_room(
            of->document, &command, more, bytes, &answer);
        app_answer(of, &answer);
        sim_did(self, "blk_document_edit_room", fits, SIM_LIMITS | SIM_BIT(BLK_BUSY));
        if (fits != BLK_OK || self->has_ended) return;
        for (uint32_t index = 0; index <= more; index += 1) {
            answer = (blk_answer){.size = sizeof(answer)};
            const blk_result done = blk_document_edit(of->document, &command, &answer);
            app_answer(of, &answer);
            if (done == BLK_OK) app_wrote(of, 0);
            sim_did(self, "an edit that was promised", done, SIM_BIT(BLK_NOTHING_TO_DO));
            if (self->has_ended) return;
            edit = app_little_edit(self, of);
            const bool opens = is_nothing && index == 0;
            command.flags = opens ? flags : flags | BLK_COMMAND_CONTINUES;
        }
    }
}

static bool has_snapshot(const sim *self, const sim_document *of) {
    for (uint32_t index = 0; index < SIM_SNAPSHOTS_MAX; index += 1) {
        const sim_snapshot *kept = &self->snapshots[index];
        if (kept->snapshot != NULL && kept->of == of) return true;
    }
    return false;
}

/// The app only asks whether something fits, as before a paste that the person may not do. No text
/// changes, but its letters may go to another place while something reads them in steps (#509).
void sim_do_fits(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint64_t version = of->model.version;
    const uint32_t flags = sim_choose(self, 2) * BLK_COMMAND_FORGETS;
    const blk_edit edit = app_little_edit(self, of);
    const blk_command command = {
        .size = sizeof(command), .flags = flags, .edits = &edit, .count = 1};
    const uint32_t bytes = sim_choose(self, FITS_BYTES_MAX);
    blk_answer answer = {.size = sizeof(answer)};
    const blk_result fits = blk_document_edit_room(of->document, &command, 1, bytes, &answer);
    app_answer(of, &answer);
    sim_did(self, "blk_document_edit_room alone", fits, SIM_LIMITS | SIM_BIT(BLK_BUSY));
    TEST_CHECK(of->model.version == version);
}

/// Several edits of one step, and undo takes all of them out.
void sim_do_step(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t flags = sim_choose(self, 4) == 0 ? 0U : BLK_COMMAND_FORGETS;
    const uint32_t count = 2U + sim_choose(self, 3);
    const uint32_t before = of->model.content;
    const uint64_t hash = sim_hash(of->model.text, of->model.text_bytes);
    bool has_changed = false;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_range range = sim_range(self, of);
        const bool is_all = sim_choose(self, 4) == 0;
        const blk_piece text = sim_choose(self, 2) == 0 ? sim_words(self) : sim_words_long(self);
        const blk_edit edit = {.start = is_all ? 0 : range.start,
            .end = is_all ? of->model.text_bytes : range.end,
            .text = text.text,
            .text_bytes = text.text_bytes};
        sim_say(self, "  from %u to %u", (uint32_t)edit.start, (uint32_t)edit.end);
        sim_say_piece(self, "text", text);
        const blk_result done = sim_edit(
            self, of, &edit, 1, flags | (has_changed ? BLK_COMMAND_CONTINUES : 0U));
        if (self->has_ended) return;
        // One that writes what was there is no step.
        has_changed = has_changed || (done == BLK_OK && of->model.content != before);
    }
    if (!has_changed) return;
    blk_answer answer = {.size = sizeof(answer)};
    const blk_result done = blk_document_undo(of->document, &answer);
    app_answer(of, &answer);
    const bool may_wait = has_snapshot(self, of);
    sim_did(self, "blk_document_undo of a step", done,
        may_wait ? SIM_BIT(BLK_SNAPSHOT_HOLDS_MEMORY) : 0U);
    if (done != BLK_OK) return;
    TEST_CHECK(of->model.content == before);
    TEST_CHECK(sim_hash(of->model.text, of->model.text_bytes) == hash);
}

/// What `blk_document_undo_room` says is what undo does.
static void app_undo_room(sim *self, sim_document *of, uint32_t is_redo) {
    blk_answer answer = {.size = sizeof(answer)};
    const uint32_t which = is_redo == 0 ? 0U : 1U + sim_choose(self, 3); // Any one but zero.
    const blk_result fits = blk_document_undo_room(of->document, which, &answer);
    sim_did(self, "blk_document_undo_room", fits,
        SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY));
    if (fits != BLK_OK) return;
    answer = (blk_answer){.size = sizeof(answer)};
    const blk_result done = is_redo == 0 ? blk_document_undo(of->document, &answer)
                                         : blk_document_redo(of->document, &answer);
    sim_did(self, "undo or redo with room", done, 0);
    TEST_CHECK(answer.undo_forgotten == 0);
}

void sim_do_undo(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t kind = sim_choose(self, 4);
    if (kind > 1) {
        app_undo_room(self, of, kind - 2U);
        return;
    }
    const uint32_t count = 1U + sim_choose(self, 4);
    for (uint32_t index = 0; index < count && !self->has_ended; index += 1) {
        blk_document_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_document_info_get(of->document, &info) == BLK_OK);
        const bool has_one = (kind == 0 ? info.can_undo : info.can_redo) != 0;
        const bool is_busy = sim_is_busy(self, of);
        blk_answer answer = {.size = sizeof(answer)};
        const blk_result done = kind == 0 ? blk_document_undo(of->document, &answer)
                                          : blk_document_redo(of->document, &answer);
        app_answer(of, &answer);
        TEST_CHECK(done != BLK_NOTHING_TO_DO || !has_one);
        sim_did(self, kind == 0 ? "blk_document_undo" : "blk_document_redo", done,
            SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | (is_busy ? SIM_BIT(BLK_BUSY) : 0U));
        if (done != BLK_OK) return;
    }
}

void sim_do_newline(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t newline = sim_choose(self, 2);
    const uint32_t flags = sim_choose(self, 2) * BLK_COMMAND_CONTINUES;
    blk_answer answer = {.size = sizeof(answer)};
    const blk_result done = blk_document_newline_set(of->document, newline, flags, &answer);
    app_answer(of, &answer);
    if (done == BLK_OK) app_wrote(of, 0);
    sim_did(self, "blk_document_newline_set", done,
        SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY));
    if (done != BLK_OK || self->has_ended) return;
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(of->document, &info) == BLK_OK);
    TEST_CHECK(info.newline == newline);
}

// Snapshots ---------------------------------------------------------------------------------------

/// The text of a snapshot is the one of when it was taken.
static void snapshot_check(const sim_snapshot *kept) {
    static uint8_t text[SIM_TEXT_MAX];
    uint64_t copied = 0;
    TEST_CHECK(
        blk_text_read(blk_snapshot_text(kept->snapshot), 0, text, sizeof(text), &copied) == BLK_OK);
    TEST_CHECK(copied == kept->text_bytes && sim_hash(text, copied) == kept->hash);
}

/// Writes some parts of the file, and releases it at the end.
static void snapshot_event(sim *self, const sim_event *event) {
    sim_snapshot *kept = &self->snapshots[event->who];
    if (kept->snapshot == NULL || kept->number != event->request) return;
    snapshot_check(kept);
    uint8_t part[PART_BYTES];
    uint64_t wrote = 1;
    for (uint32_t turn = sim_choose(self, 40); turn > 0 && wrote > 0; turn -= 1) {
        TEST_CHECK(blk_text_save(blk_snapshot_text(kept->snapshot), &kept->save, part, sizeof(part),
                       &wrote) == BLK_OK);
        TEST_CHECK(wrote <= sizeof(part));
        kept->saved_bytes += wrote;
    }
    if (wrote > 0 && sim_choose(self, 4) != 0) {
        sim_later(self, snapshot_event, event->who, event->request);
        return;
    }
    if (wrote == 0) TEST_CHECK(kept->saved_bytes >= kept->text_bytes);
    blk_snapshot_release(kept->snapshot);
    kept->snapshot = NULL;
    sim_done(self, "blk_snapshot_release");
}

void sim_do_snapshot(sim *self) {
    sim_document *of = sim_any_document(self);
    for (uint32_t index = 0; index < SIM_SNAPSHOTS_MAX; index += 1) {
        sim_snapshot *kept = &self->snapshots[index];
        if (kept->snapshot != NULL) continue;
        const blk_result done = blk_snapshot_take(of->document, &kept->snapshot);
        TEST_CHECK(done == BLK_OK);
        kept->of = of;
        kept->number = sim_number(self);
        kept->saved_bytes = 0;
        kept->text_bytes = of->model.text_bytes;
        kept->hash = sim_hash(of->model.text, of->model.text_bytes);
        kept->save = (blk_save){.size = sizeof(kept->save), .newline = sim_choose(self, 2)};
        sim_later(self, snapshot_event, index, kept->number);
        sim_did(self, "blk_snapshot_take", done, 0);
        return;
    }
    // Nobody released them in time: the app does it now.
    sim_snapshot *oldest = &self->snapshots[sim_choose(self, SIM_SNAPSHOTS_MAX)];
    snapshot_check(oldest);
    blk_snapshot_release(oldest->snapshot);
    oldest->snapshot = NULL;
    sim_done(self, "blk_snapshot_release");
}

// Room --------------------------------------------------------------------------------------------

void sim_do_room(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t kind = sim_choose(self, 4);
    if (kind == 1) { // The system has no more, in the first question or in another one.
        self->memory.fails_at = self->memory.allocations + 1U + sim_choose(self, 4);
        const uint32_t before = self->memory.allocations;
        const bool is_done = sim_reserve(self, of, 256);
        const bool has_failed = self->memory.allocations >= self->memory.fails_at;
        TEST_CHECK(is_done == !has_failed || self->memory.allocations == before);
        self->memory.fails_at = 0;
        return;
    }
    if (kind == 2) { // From now on it is another app.
        self->room = sim_choose(self, 3);
        return;
    }
    (void)sim_reserve(self, of, 1U + sim_choose(self, 4096));
}

// Opening and closing -----------------------------------------------------------------------------

void sim_do_open(sim *self) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        if (self->documents[index].document != NULL) continue;
        sim_document_open(self, &self->documents[index]);
        break;
    }
    sim_document *of = sim_any_document(self);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        if (self->editors[index].editor != NULL) continue;
        sim_editor_open(self, &self->editors[index], of);
        break;
    }
    sim_done(self, "opened");
}

void sim_do_close(sim *self) {
    sim_document *of = sim_any_document(self);
    uint32_t open = 0;
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        open += self->documents[index].document != NULL ? 1U : 0U;
    }
    sim_say(self, "  document %u", of->number);
    sim_document_close(self, of);
    if (open == 1) sim_document_open(self, of);
    if (sim_any_editor(self) == NULL) {
        sim_editor_open(self, &self->editors[0], sim_any_document(self));
    }
    sim_done(self, "closed");
}

/// One window goes, or another one comes.
void sim_do_window(sim *self) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    sim_editor *editor = &self->editors[first];
    if (editor->editor != NULL) {
        sim_editor_close(self, editor);
        sim_done(self, "closed");
        if (sim_any_editor(self) != NULL && sim_choose(self, 2) == 0) return;
    }
    sim_editor_open(self, editor, sim_any_document(self));
    sim_done(self, "opened");
}

void sim_language_set(sim *self, sim_document *of, uint32_t language) {
    of->language = language;
    if (of->colours != NULL) {
        TEST_CHECK(blk_document_colours_language_set(of->colours, of->language) == BLK_OK);
    }
    TEST_CHECK(blk_document_indents_language_set(of->indents, of->language) == BLK_OK);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL || editor->of != of) continue;
        TEST_CHECK(
            blk_editor_language_set(editor->editor, sim_languages(), of->language) == BLK_OK);
    }
    sim_done(self, "another language");
}

void sim_do_language(sim *self) {
    sim_document *of = sim_any_document(self);
    if (sim_is_busy(self, of)) return;
    sim_language_set(self, of, sim_choose(self, SIM_LANGUAGES));
}

// Marks -------------------------------------------------------------------------------------------

void sim_do_anchor(sim *self) {
    sim_document *of = sim_any_document(self);
    if (of->anchors_count == SIM_ANCHORS_MAX ||
        (of->anchors_count > 0 && sim_choose(self, 3) == 2)) {
        of->anchors_count -= 1;
        TEST_CHECK(blk_anchor_remove(of->document, of->anchors[of->anchors_count]) == BLK_OK);
        sim_done(self, "blk_anchor_remove");
        return;
    }
    const uint64_t place = sim_place(self, of);
    blk_anchor *anchor = &of->anchors[of->anchors_count];
    const blk_result done = blk_anchor_add(of->document, place, sim_choose(self, 2), anchor);
    if (done == BLK_OK) of->anchors_count += 1;
    sim_did(self, "blk_anchor_add", done, SIM_BIT(BLK_LIMIT_REACHED));
}

void sim_do_mark(sim *self) {
    sim_document *of = sim_any_document(self);
    const uint32_t kind = sim_choose(self, 5);
    blk_mark *mark = &of->marks[sim_choose(self, SIM_MARKS_MAX)];
    if (kind == 4) {
        blk_decorations_clear(of->decorations, 0);
        sim_done(self, "blk_decorations_clear");
        return;
    }
    if (kind == 3) {
        sim_did(self, "blk_decorations_remove", blk_decorations_remove(of->decorations, *mark),
            SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_INVALID));
        return;
    }
    const blk_range range = sim_range(self, of);
    const blk_decoration_options options = {.size = sizeof(options),
        .marks = sim_choose(self, 8),
        .start = range.start,
        .end = range.end,
        .decoration = {.look = sim_choose(self, 4),
            .paint = 1U << sim_choose(self, 6),
            .flags = sim_choose(self, 1024),
            .lane = sim_choose(self, 3)}};
    if (kind == 2) {
        sim_did(self, "blk_decorations_change",
            blk_decorations_change(of->decorations, *mark, &options),
            SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_INVALID));
        return;
    }
    sim_did(self, "blk_decorations_add", blk_decorations_add(of->decorations, &options, mark),
        SIM_BIT(BLK_LIMIT_REACHED) | SIM_BIT(BLK_INVALID));
}

void sim_given_set(sim *self, sim_document *of, const blk_given_answer *answer) {
    TEST_CHECK(answer->count <= SIM_TOKENS_MAX);
    uint32_t left_out = 0;
    const blk_result done = blk_given_set(of->given, answer, &left_out);
    if (done == BLK_OK) {
        // An answer of before goes through the edits, and then nobody here knows where it is.
        const bool is_known = left_out == 0 && answer->version == of->model.version;
        of->tokens_version = is_known ? answer->version : UINT64_MAX;
        of->tokens_count = answer->count;
        const size_t bytes = sizeof(of->tokens[0]) * answer->count;
        if (bytes > 0) (void)memcpy(of->tokens, answer->tokens, bytes);
    }
    sim_did(self, "blk_given_set", done, SIM_BIT(BLK_INVALID));
}

/// Another object for them, which may be where the old one was in the memory. It has its tokens
/// before the views know it.
static void app_given_replace(sim *self, sim_document *of, const blk_given_answer *answer) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL || editor->of != of || editor->view == NULL) continue;
        TEST_CHECK(blk_view_given_set(editor->view, 0, NULL) == BLK_OK);
    }
    blk_given_destroy(of->given);
    of->tokens_version = UINT64_MAX;
    TEST_CHECK(
        blk_given_create(&self->allocator, of->document, SIM_TOKENS_MAX, 0, &of->given) == BLK_OK);
    uint32_t left_out = 0;
    const blk_result done = blk_given_set(of->given, answer, &left_out);
    TEST_CHECK(done == BLK_OK || done == BLK_INVALID);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL || editor->of != of || editor->view == NULL) continue;
        TEST_CHECK(blk_view_given_set(editor->view, 0, of->given) == BLK_OK);
    }
    sim_done(self, "another blk_given");
}

/// Tokens of another parser, for the text of now or of some versions ago.
void sim_do_given(sim *self) {
    sim_document *of = sim_any_document(self);
    blk_given_token tokens[TOKENS_MAX];
    uint32_t count = 0;
    uint64_t end = 0;
    const uint32_t wanted = sim_choose(self, TOKENS_MAX + 1U);
    for (; count < wanted; count += 1) {
        const uint64_t start = end + sim_choose(self, 12);
        end = start + 1U + sim_choose(self, 12);
        if (end > of->model.text_bytes) break;
        tokens[count] = (blk_given_token){
            .start = (uint32_t)start, .end = (uint32_t)end, .value = sim_choose(self, 4)};
    }
    const uint32_t back = sim_choose(self, 4);
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = count,
        .version = of->model.version > back ? of->model.version - back : of->model.version,
        .start = 0,
        .end = of->model.text_bytes,
        .tokens = tokens};
    if (sim_choose(self, 4) == 3) app_given_replace(self, of, &answer);
    sim_given_set(self, of, &answer);
}

// The background ----------------------------------------------------------------------------------

/// Goes on with one thing. True if it has nothing left.
static bool app_background_step(sim *self, uint32_t which, uint32_t work) {
    if (which == 0 && self->finding_at != NULL) {
        self->is_replacing = false; // Nobody looks when it ends.
        return blk_finding_step(self->finding, work) != 0;
    }
    if ((which == 1 || which == 2) && self->echoes_at[which - 1U] != NULL) {
        return blk_echoes_step(self->echoes[which - 1U], work) != 0;
    }
    if (which < 3) return true;
    if (which < 3U + (3U * SIM_DOCUMENTS_MAX)) {
        const sim_document *of = &self->documents[(which - 3U) / 3U];
        const uint32_t part = (which - 3U) % 3U;
        if (of->document == NULL) return true;
        if (part == 0 && of->colours != NULL) {
            return blk_document_colours_run(of->colours, work) != 0;
        }
        if (part == 1 && of->brackets != NULL) {
            return blk_document_brackets_run(of->brackets, work) != 0;
        }
        return part != 2 || blk_document_indents_run(of->indents, work) != 0;
    }
    const sim_editor *editor = &self->editors[which - 3U - (3U * SIM_DOCUMENTS_MAX)];
    if (editor->editor == NULL || editor->folds == NULL) return true;
    uint32_t state = BLK_FOLDS_DONE;
    const blk_result done = blk_folds_step(editor->folds, &state);
    TEST_CHECK(done == BLK_OK || (done == BLK_BUSY && sim_is_busy(self, editor->of)));
    return done != BLK_OK || state != BLK_FOLDS_MORE;
}

#define BACKGROUND_COUNT (3U + (3U * SIM_DOCUMENTS_MAX) + SIM_EDITORS_MAX)

/// What a step of work may do is asked for, so the number of them depends on the text. `which` ends
/// in some of them, whatever there was before.
static void app_background_end(sim *self, uint32_t which) {
    uint64_t bytes = 1;
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        if (self->documents[index].document != NULL) {
            bytes += self->documents[index].model.text_bytes;
        }
    }
    const uint64_t turns_max = 200U + (bytes * 4U);
    uint64_t turns = 0;
    while (!app_background_step(self, which, which < 3 ? 10000U : 100U)) {
        turns += 1;
        TEST_CHECK(turns <= turns_max);
    }
}

void sim_background_end(sim *self) {
    for (uint32_t which = 0; which < BACKGROUND_COUNT; which += 1) {
        app_background_end(self, which);
        // A step of replacing all changes the text.
        sim_done(self, "background");
        if (self->has_ended) return;
    }
}

void sim_do_background(sim *self) {
    static const uint32_t works[] = {100, 1, 10, 10000};
    const uint32_t kind = sim_choose(self, 8);
    if (kind == 7) {
        sim_background_end(self);
        return;
    }
    const uint32_t which = sim_choose(self, BACKGROUND_COUNT);
    const uint32_t work = works[sim_choose(self, 4)];
    sim_say(self, "  part %u, %u of work", which, work);
    if (kind > 3) {
        app_background_end(self, which);
    } else {
        for (uint32_t turn = 0; turn <= kind; turn += 1) {
            if (app_background_step(self, which, work)) break;
        }
    }
    sim_done(self, "background");
}

void sim_do_wait(sim *self) {
    self->clock += 1U + sim_choose(self, 12);
    self->time += 1U + sim_choose(self, 2000);
}
