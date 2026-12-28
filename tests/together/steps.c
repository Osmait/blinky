#include "together/steps.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"
#include "together/desk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PROPOSALS_MAX 26U

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

void steps_open(steps *self, const char *text) {
    desk_open(&self->mine, text, 5);
    desk_open(&self->other, "", 9);
    TEST_CHECK(desk_gets(&self->other, &self->mine));
    const blk_picks_options picks = {.size = sizeof(picks),
        .selection = BLK_PICKS_RECENT,
        .allocator = app_allocator(&self->mine.memory)};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    const blk_completion_options options = {.size = sizeof(options),
        .items_max = 4,
        .allocator = app_allocator(&self->mine.memory),
        .editor = self->mine.editor,
        .picks = self->picks};
    TEST_CHECK(blk_completion_create(&options, &self->completion) == BLK_OK);
    const blk_piece letters = piece("");
    TEST_CHECK(blk_completion_sources_set(self->completion, &letters, 1) == BLK_OK);
}

void steps_close(steps *self) {
    blk_completion_destroy(self->completion);
    blk_picks_destroy(self->picks);
    desk_close(&self->mine);
    desk_close(&self->other);
}

blk_result steps_accept(
    const steps *self, const blk_proposal *proposals, uint32_t count, uint32_t flags) {
    TEST_CHECK(blk_completion_ask(self->completion, 0) == BLK_OK);
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(self->completion, &state) == BLK_OK);
    const blk_completion_list list = {.proposals = proposals, .count = count};
    const blk_completion_answer all = {
        .size = sizeof(all), .request = state.request, .lists = &list, .lists_count = 1};
    TEST_CHECK(blk_completion_answer_give(self->completion, &all) == BLK_OK);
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

static void mine_does(session *self) {
    const desk *mine = &self->steps.mine;
    const uint32_t what = next(self) % 12U;
    if (what == 0) {
        (void)steps_snippet(&self->steps);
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
        desk_types(mine, "a");
    }
    if (next(self) % 2U == 0) blk_completion_follow(self->steps.completion);
}

void steps_run(const uint8_t *data, uint32_t size) {
    static session self;
    self = (session){.data = data, .size = size};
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
