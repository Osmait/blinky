#include "together/steps.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include "test.h"
#include "text/app.h"
#include "together/desk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PROPOSALS_MAX 26U
#define WRITTEN_MAX 4U // By the other person, while some proposals are open.

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

void steps_open(steps *self, const char *text) {
    desk_open_with(&self->mine, text, 5, STEPS_TEXT_MAX);
    desk_open(&self->other, "", 9);
    TEST_CHECK(desk_gets(&self->other, &self->mine));
    const blk_allocator allocator = app_allocator(&self->mine.memory);
    const blk_grammar *grammar = blk_grammar_c();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->mine.editor, self->languages, 0) == BLK_OK);
    const blk_picks_options picks = {
        .size = sizeof(picks), .selection = BLK_PICKS_RECENT, .allocator = allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    const blk_completion_options options = {.size = sizeof(options),
        .items_max = 8,
        .text_bytes_max = STEPS_TEXT_MAX * 2U,
        .allocator = allocator,
        .editor = self->mine.editor,
        .picks = self->picks};
    TEST_CHECK(blk_completion_create(&options, &self->completion) == BLK_OK);
    const blk_piece letters = piece("");
    TEST_CHECK(blk_completion_sources_set(self->completion, &letters, 1) == BLK_OK);
}

void steps_close(steps *self) {
    blk_completion_destroy(self->completion);
    blk_picks_destroy(self->picks);
    TEST_CHECK(blk_editor_language_set(self->mine.editor, NULL, 0) == BLK_OK);
    blk_languages_destroy(self->languages);
    desk_close(&self->mine);
    desk_close(&self->other);
}

// Of the text of now: without a call after another person wrote, it says that nothing is seen.
static blk_completion_state proposals_state(const steps *self) {
    blk_completion_state state = {.size = sizeof(state)};
    blk_completion_follow(self->completion);
    TEST_CHECK(blk_completion_state_get(self->completion, &state) == BLK_OK);
    return state;
}

blk_result steps_answer(const steps *self, const blk_proposal *proposals, uint32_t count) {
    const blk_completion_list list = {.proposals = proposals, .count = count};
    const blk_completion_answer all = {.size = sizeof(all),
        .request = proposals_state(self).request,
        .lists = &list,
        .lists_count = 1};
    return blk_completion_answer_give(self->completion, &all);
}

blk_result steps_accept(
    const steps *self, const blk_proposal *proposals, uint32_t count, uint32_t flags) {
    TEST_CHECK(blk_completion_ask(self->completion, 0) == BLK_OK);
    TEST_CHECK(steps_answer(self, proposals, count) == BLK_OK);
    const blk_completion_accept accept = {.size = sizeof(accept), .flags = flags};
    return blk_completion_accept_one(self->completion, &accept, NULL);
}

blk_result steps_edits_come(const steps *self) {
    const blk_unit_edit late = {.range = {.line = 0}, .text = piece("!")};
    return blk_completion_late_edits(self->completion, &late, 1, NULL);
}

bool steps_snippet_is_open(const steps *self) {
    blk_snippet_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_editor_snippet_state(self->mine.editor, &state) == BLK_OK);
    return state.is_open != 0;
}

bool steps_snippet(const steps *self) {
    static uint8_t text[DESK_TEXT_MAX];
    const blk_snippet snippet = {.size = sizeof(snippet), .text = piece("<${1:aa}, ${2:bb}>")};
    if (blk_editor_snippet(self->mine.editor, &snippet, NULL) != BLK_OK) return false;
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self->mine.editor, &now, 1) == 1);
    TEST_CHECK(desk_text(&self->mine, text) >= now.cursor && now.cursor == now.anchor + 2U);
    TEST_CHECK(memcmp(&text[now.anchor], "aa", 2) == 0);
    TEST_CHECK(steps_snippet_is_open(self));
    return true;
}

static void other_writes(const steps *self, uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->other.document, &command, NULL) == BLK_OK);
}

void steps_other(const steps *self, uint64_t start, uint64_t end, const char *text) {
    other_writes(self, start, end, text);
    TEST_CHECK(desk_gets(&self->mine, &self->other));
}

void steps_theirs_out(const steps *self) {
    TEST_CHECK(desk_gets(&self->mine, &self->other));
    TEST_CHECK(desk_gets(&self->other, &self->mine));
    const uint64_t end = blk_text_end(blk_document_text(self->mine.document)).byte;
    steps_other(self, end, end, "z");
    const blk_edit edit = {.start = end, .end = end + 1U};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->mine.document, &command, NULL) == BLK_OK);
}

void steps_theirs_out_too(const steps *self) {
    static uint8_t text[DESK_TEXT_MAX];
    const uint32_t size = desk_text(&self->other, text);
    // They may know by now that it is out.
    if (size == 0 || text[size - 1U] != 'z') return;
    steps_other(self, size - 1U, size, "");
}

blk_proposal steps_too_long(const char *label) {
    static uint8_t text[STEPS_TEXT_MAX];
    memset(text, 'x', sizeof(text));
    return (blk_proposal){.label = piece(label),
        .insert = {.text = text, .text_bytes = sizeof(text)},
        .id = STEPS_TOO_LONG};
}

uint32_t steps_proposal_at(const steps *self, uint32_t id) {
    blk_completion_item item = {.id = 0};
    uint32_t at = 0;
    while (blk_completion_get(self->completion, at, &item) == BLK_OK) {
        if (item.id == id) return at;
        at += 1;
    }
    return BLK_COMPLETION_NONE;
}

void steps_refused(const steps *self, uint32_t at, bool is_instead) {
    static uint8_t text[DESK_TEXT_MAX];
    static uint8_t now[DESK_TEXT_MAX];
    const blk_unit_edit edit = {.range = {.line = 0}, .text = piece("import\n")};
    // Which one goes in the place of the last one is chosen one by one.
    uint32_t chosen = BLK_COMPLETION_NONE;
    while (is_instead && chosen != at) {
        TEST_CHECK(blk_completion_other(self->completion, 1, &chosen) == BLK_OK);
    }
    const blk_completion_state state = proposals_state(self);
    const blk_completion_accept accept = {.size = sizeof(accept),
        .at = at,
        .flags = is_instead ? BLK_ACCEPT_INSTEAD : 0U,
        .edits_count = is_instead ? 0U : 1U,
        .edits = is_instead ? NULL : &edit};
    const uint32_t size = desk_text(&self->mine, text);
    blk_selection before = {.anchor = 0};
    blk_selection after = {.anchor = 0};
    const uint32_t cursors = blk_editor_selections(self->mine.editor, &before, 1);
    const blk_result refused = blk_completion_accept_one(self->completion, &accept, NULL);
    // The other person deleted a letter that the last one had taken out: nothing goes in its place.
    const bool is_over = is_instead && refused == BLK_NOTHING_TO_DO;
    TEST_CHECK(is_over || refused == BLK_LIMIT_REACHED);
    TEST_CHECK(desk_text(&self->mine, now) == size && memcmp(text, now, size) == 0);
    TEST_CHECK(blk_editor_selections(self->mine.editor, &after, 1) == cursors);
    TEST_CHECK(after.anchor == before.anchor && after.cursor == before.cursor);
    const blk_completion_state left = proposals_state(self);
    TEST_CHECK(left.seen == state.seen && left.count == state.count);
    TEST_CHECK(left.selected == state.selected);
    TEST_CHECK(left.others_are_ready == (is_over ? 0U : state.others_are_ready));
}

static void read_only_set(const steps *self, bool is_read_only) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(self->mine.editor, &settings) == BLK_OK);
    settings.flags &= ~BLK_SETTING_READ_ONLY;
    if (is_read_only) settings.flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(blk_editor_settings_set(self->mine.editor, &settings) == BLK_OK);
}

static void finding_wait(blk_finding *finding) {
    for (uint32_t calls = 0; blk_finding_step(finding, 256) == 0; calls += 1) {
        TEST_CHECK(calls < 100000U);
    }
}

bool steps_replace_stops(steps *self, uint32_t short_steps) {
    static uint8_t text[DESK_TEXT_MAX];
    static uint8_t now[DESK_TEXT_MAX];
    blk_selection before[DESK_SELECTIONS_MAX];
    blk_selection after[DESK_SELECTIONS_MAX];
    blk_finding *finding = NULL;
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->mine.memory),
        .text_bytes_max = 64,
        .matches_max = 64,
        .edits_max = 1,
        .written_bytes_max = 64};
    TEST_CHECK(blk_finding_create(&options, &finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(finding, self->mine.editor) == BLK_OK);
    const blk_finding_asked asked = {
        .size = sizeof(asked), .text = piece("e"), .replacement = piece("ie")};
    TEST_CHECK(blk_finding_change(finding, &asked) == BLK_OK);
    finding_wait(finding);
    const uint32_t size = desk_text(&self->mine, text);
    const uint32_t cursors = blk_editor_selections(self->mine.editor, before, DESK_SELECTIONS_MAX);
    TEST_CHECK(blk_finding_do(finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    for (uint32_t step = 0; step < short_steps; step += 1) (void)blk_finding_step(finding, 1);
    read_only_set(self, true);
    finding_wait(finding);
    read_only_set(self, false);
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(finding, &state) == BLK_OK);
    const bool is_stopped = state.result != BLK_OK;
    if (is_stopped) {
        TEST_CHECK(state.result == BLK_BUSY);
        TEST_CHECK(desk_text(&self->mine, now) == size && memcmp(text, now, size) == 0);
        TEST_CHECK(blk_editor_selections(self->mine.editor, after, DESK_SELECTIONS_MAX) == cursors);
        TEST_CHECK(memcmp(before, after, cursors * sizeof(before[0])) == 0);
    }
    blk_finding_destroy(finding);
    return is_stopped;
}

// At random --------------------------------------------------------------------------------------

// Only a snippet writes `<`, and each proposal has a capital letter of its own. Nobody deletes
// them, so they are in the text while their step is.
typedef struct session {
    steps steps;
    const uint8_t *data;
    uint32_t size;
    uint32_t at;
    uint32_t proposals;
    char late; // The proposal whose other edits did not come yet, or zero.
    // What the other person wrote while the last ones are open: both ends, in their own document.
    blk_anchor written[WRITTEN_MAX][2];
    uint32_t written_count;
} session;

static uint32_t next(session *self) {
    if (self->at >= self->size) return 0;
    self->at += 1;
    return self->data[self->at - 1U];
}

static bool text_has(const session *self, char letter) {
    static uint8_t text[DESK_TEXT_MAX];
    return memchr(text, letter, desk_text(&self->steps.mine, text)) != NULL;
}

// After a point, so there is no word that the proposal would have to be like.
static void accepts_proposal(session *self) {
    if (self->proposals == PROPOSALS_MAX) return;
    const char label[2] = {(char)('A' + self->proposals), '\0'};
    self->proposals += 1;
    desk_types(&self->steps.mine, ".");
    const blk_proposal word = {.label = piece(label), .insert = piece(label), .id = 1};
    TEST_CHECK(steps_accept(&self->steps, &word, 1, BLK_ACCEPT_LATE) == BLK_OK);
    self->late = label[0];
}

static void edits_come(session *self) {
    const bool goes_in = self->late != 0 && text_has(self, self->late);
    TEST_CHECK(steps_edits_come(&self->steps) == (goes_in ? BLK_OK : BLK_NOTHING_TO_DO));
    self->late = 0;
}

static uint64_t some_place(session *self, const desk *of) {
    return next(self) % (blk_text_end(blk_document_text(of->document)).byte + 1U);
}

// Typing over a place of a snippet, or another snippet there, may take out the proposal that is in
// it. That is not undo, so its other edits still go in.
static void writes_over(session *self, bool is_snippet) {
    const bool was_there = self->late != 0 && text_has(self, self->late);
    if (is_snippet) {
        (void)steps_snippet(&self->steps);
    } else {
        desk_types(&self->steps.mine, "a");
    }
    if (!was_there || text_has(self, self->late)) return;
    TEST_CHECK(steps_edits_come(&self->steps) == BLK_OK);
    self->late = 0;
}

static void mine_does(session *self) {
    const desk *mine = &self->steps.mine;
    const uint32_t what = next(self) % 12U;
    if (what == 0) {
        writes_over(self, true);
    } else if (what == 1) {
        accepts_proposal(self);
    } else if (what == 2) {
        edits_come(self);
    } else if (what == 3) {
        (void)desk_does(mine, BLK_DO_SNIPPET_NEXT);
    } else if (what == 4) {
        const uint64_t place = some_place(self, mine);
        const blk_selection there = {.anchor = place, .cursor = place};
        TEST_CHECK(blk_editor_select(mine->editor, &there, 1, NULL) == BLK_OK);
    } else if (what < 8) {
        (void)desk_does(mine, BLK_DO_UNDO);
    } else if (what == 8) {
        // By the app, which does not say it to the editor.
        (void)blk_document_undo(mine->document, NULL);
    } else if (what == 9) {
        (void)desk_does(mine, BLK_DO_REDO);
    } else {
        writes_over(self, false);
    }
    if (next(self) % 2U == 0) blk_completion_follow(self->steps.completion);
}

// How much there is of all that the other person wrote while these proposals are open.
static uint64_t written_bytes(const session *self) {
    const blk_document *document = self->steps.other.document;
    TEST_CHECK(desk_gets(&self->steps.other, &self->steps.mine));
    uint64_t bytes = 0;
    for (uint32_t at = 0; at < self->written_count; at += 1) {
        uint64_t start = 0;
        uint64_t end = 0;
        TEST_CHECK(blk_anchor_place(document, self->written[at][0], &start) == BLK_OK);
        TEST_CHECK(blk_anchor_place(document, self->written[at][1], &end) == BLK_OK);
        // Of a text that they deleted there is nothing, and what is written there parts both ends.
        bytes += start <= end ? end - start : 0;
    }
    return bytes;
}

static void written_forget(session *self) {
    for (uint32_t at = 0; at < self->written_count; at += 1) {
        for (uint32_t end = 0; end < 2; end += 1) {
            TEST_CHECK(
                blk_anchor_remove(self->steps.other.document, self->written[at][end]) == BLK_OK);
        }
    }
    self->written_count = 0;
}

// Where the other person writes: at the cursor of the first one, a letter or two after it, or
// anywhere. Or among the last letters before it.
static uint64_t written_place(session *self, uint64_t cursor, uint64_t size) {
    const uint32_t where = next(self) % 12U;
    uint64_t place = cursor + (where == 5U || where == 6U ? where - 4U : 0U);
    if (where == 7U) place = some_place(self, &self->steps.other);
    if (where > 7U) place = cursor > where - 7U ? cursor - (where - 7U) : 0U;
    return place > size ? size : place;
}

// The other person writes, also the ends of pairs, which are not the ones that the editor of the
// first one wrote. Or writes a letter again, or in capitals, and the word is as long as before
// (#784).
static void other_writes_there(session *self) {
    static const char *const texts[] = {"z", "z z", "z\n", "\nz", ")", " ", "foo", "}\n", "o", "f"};
    static uint8_t now_text[DESK_TEXT_MAX];
    const desk *mine = &self->steps.mine;
    blk_document *others = self->steps.other.document;
    if (next(self) % 2U == 0 || self->written_count == WRITTEN_MAX) return;
    TEST_CHECK(desk_gets(mine, &self->steps.other));
    TEST_CHECK(desk_gets(&self->steps.other, mine));
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(mine->editor, &now, 1) >= 1);
    const uint32_t size = desk_text(&self->steps.other, now_text);
    const uint64_t place = written_place(self, now.cursor, size);
    const char *text = texts[next(self) % 10U];
    char again[2] = {'\0', '\0'};
    const uint32_t how = next(self) % 4U;
    if (place < size && how > 1U && now_text[place] > ' ') {
        const bool is_letter = now_text[place] >= 'a' && now_text[place] <= 'z';
        again[0] = (char)(now_text[place] - (how == 2U && is_letter ? 'a' - 'A' : 0));
        text = again;
    }
    steps_other(&self->steps, place, place + (again[0] != '\0' ? 1U : 0U), text);
    blk_anchor *ends = self->written[self->written_count];
    self->written_count += 1;
    TEST_CHECK(blk_anchor_add(others, place, BLK_SIDE_AFTER, &ends[0]) == BLK_OK);
    TEST_CHECK(blk_anchor_add(others, place + strlen(text), BLK_SIDE_BEFORE, &ends[1]) == BLK_OK);
}

// Accepting deletes what this person typed, and what was after it, and nothing of the other one
// (#767).
static void accepts_with_company(session *self) {
    static const char *const typed[] = {".", ".f", "(", "f", ".fo", " "};
    static const char *const after[] = {"", "f", "o", "(", "oo", "fo"};
    const steps *all = &self->steps;
    const blk_proposal words[] = {{.label = piece("foo"), .insert = piece("foo"), .id = 1},
        {.label = piece("f(o)"), .insert = piece("f(o)"), .id = 2},
        {.label = piece("fooo"), .insert = piece("fooo"), .id = 3}, steps_too_long("fooooo")};
    written_forget(self);
    if (next(self) % 2U == 0) {
        // The rest of a word after the cursor, which the mode `replace` takes out.
        desk_types(&all->mine, "wx");
        TEST_CHECK(desk_does(&all->mine, BLK_DO_LEFT) == BLK_OK);
        TEST_CHECK(desk_does(&all->mine, BLK_DO_LEFT) == BLK_OK);
    }
    desk_types(&all->mine, typed[next(self) % 6U]);
    TEST_CHECK(blk_completion_ask(all->completion, 0) == BLK_OK);
    other_writes_there(self);
    if (steps_answer(all, words, 4) != BLK_OK) return;
    other_writes_there(self);
    // What they write between two letters is only seen with the second one.
    for (uint32_t time = 0; time < 2U; time += 1) {
        const char *more = after[next(self) % 6U];
        if (more[0] != 0) desk_types(&all->mine, more);
        if (next(self) % 2U == 0) blk_completion_follow(all->completion);
        other_writes_there(self);
    }
    // Of BLK_ACCEPT_OTHER_MODE and BLK_ACCEPT_WITH_OTHERS, and most times both.
    const uint32_t flags = (next(self) % 4U) | (next(self) % 2U == 0 ? 3U : 0U);
    if (proposals_state(all).seen != BLK_COMPLETION_OPEN) return;
    if (next(self) % 4U == 0) {
        steps_theirs_out(all);
        if (next(self) % 2U == 0) steps_theirs_out_too(all);
    }
    const uint32_t too_long = steps_proposal_at(all, STEPS_TOO_LONG);
    if (next(self) % 4U == 0 && too_long != BLK_COMPLETION_NONE) {
        steps_refused(all, too_long, false);
    }
    if (proposals_state(all).seen != BLK_COMPLETION_OPEN) return;
    // The first one that fits.
    blk_completion_accept accept = {
        .size = sizeof(accept), .at = too_long == 0 ? 1U : 0U, .flags = flags};
    if (accept.at >= proposals_state(all).count) return;
    uint64_t written = written_bytes(self);
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(all->mine.editor, &now, 1) >= 1);
    TEST_CHECK(blk_completion_accept_one(all->completion, &accept, NULL) == BLK_OK);
    // Before they know it, the other person deletes a letter that it may have taken out, and then
    // that is not seen here, and undo does not bring it back (#785).
    const uint64_t deleted = now.cursor + (next(self) % 3U);
    const bool deletes = next(self) % 2U == 0 &&
                         deleted < blk_text_end(blk_document_text(all->other.document)).byte;
    if (deletes) steps_other(all, deleted, deleted + 1U, "");
    if (deletes) written = written_bytes(self);
    TEST_CHECK(written_bytes(self) == written);
    other_writes_there(self);
    if (next(self) % 4U == 0) steps_theirs_out_too(all);
    const bool is_ready = proposals_state(all).others_are_ready != 0;
    if (is_ready && next(self) % 4U == 0 && too_long != BLK_COMPLETION_NONE) {
        steps_refused(all, too_long, true);
    }
    if (blk_completion_other(all->completion, 1, &accept.at) != BLK_OK) return;
    if (accept.at == too_long) return;
    accept.flags = BLK_ACCEPT_INSTEAD;
    written = written_bytes(self);
    const blk_result done = blk_completion_accept_one(all->completion, &accept, NULL);
    TEST_CHECK(done == BLK_OK || done == BLK_NOTHING_TO_DO);
    TEST_CHECK(written_bytes(self) == written);
}

static void company_run(session *self) {
    const desk *mine = &self->steps.mine;
    steps_open(&self->steps, "one two\n\nend");
    while (self->at < self->size) {
        const uint32_t what = next(self) % 8U;
        if (what == 0) {
            (void)desk_does(mine, BLK_DO_UNDO);
        } else if (what == 1) {
            (void)desk_does(mine, BLK_DO_REDO);
        } else if (what == 2) {
            const uint64_t place = some_place(self, mine);
            const blk_selection there = {.anchor = place, .cursor = place};
            TEST_CHECK(blk_editor_select(mine->editor, &there, 1, NULL) == BLK_OK);
        } else if (what == 3) {
            if (next(self) % 2U == 0) steps_theirs_out(&self->steps);
            steps_theirs_out_too(&self->steps);
            (void)steps_replace_stops(&self->steps, next(self) % 32U);
        } else {
            accepts_with_company(self);
        }
        if (next(self) % 2U == 0) blk_completion_follow(self->steps.completion);
    }
    written_forget(self);
    steps_close(&self->steps);
}

void steps_run(const uint8_t *data, uint32_t size) {
    static session self;
    self = (session){.data = data, .size = size};
    if (next(&self) % 3U == 0) {
        company_run(&self);
        return;
    }
    const desk *mine = &self.steps.mine;
    const desk *other = &self.steps.other;
    steps_open(&self.steps, "one two\n\nend");
    while (self.at < self.size) {
        mine_does(&self);
        TEST_CHECK(!steps_snippet_is_open(&self.steps) || text_has(&self, '<'));
        if (next(&self) % 3U == 0) {
            const uint64_t place = some_place(&self, other);
            other_writes(&self.steps, place, place, "x");
        }
        if (next(&self) % 2U == 0) TEST_CHECK(desk_gets(mine, other));
        if (next(&self) % 4U == 0) TEST_CHECK(desk_gets(other, mine));
        TEST_CHECK(!steps_snippet_is_open(&self.steps) || text_has(&self, '<'));
    }
    steps_close(&self.steps);
}
