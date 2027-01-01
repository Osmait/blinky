// The proposals of an editor, as an app sees them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// Every order of up to four things, each one of six: none, or one of `late_edits_after`.
#define LATE_KEYS_MAX 4U
#define LATE_KEYS 1296U
#define LATE_TEXT_BYTES 128U

typedef struct proposals_world {
    view_world world;
    blk_picks *picks;
    blk_completion *completion;
} proposals_world;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_picks_options picks_options(proposals_world *self) {
    return (blk_picks_options){.size = sizeof(blk_picks_options),
        .selection = BLK_PICKS_RECENT,
        .allocator = app_allocator(&self->world.memory)};
}

static blk_completion_options completion_options(proposals_world *self) {
    blk_completion_options options = {.size = sizeof(options),
        .items_max = 100,
        .text_bytes_max = 65536,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor,
        .picks = self->picks};
    return options;
}

static void proposals_open(proposals_world *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_picks_options picks = picks_options(self);
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    const blk_completion_options options = completion_options(self);
    TEST_CHECK(blk_completion_create(&options, &self->completion) == BLK_OK);
    const blk_piece letters[] = {piece("."), piece("")};
    TEST_CHECK(blk_completion_sources_set(self->completion, letters, 2) == BLK_OK);
    blk_editor_focus_set(self->world.editor, 1);
    view_world_cursor(&self->world, strlen(text));
}

static void proposals_close(proposals_world *self) {
    blk_completion_destroy(self->completion);
    blk_picks_destroy(self->picks);
    view_world_close(&self->world);
}

static blk_completion_state state_of(const proposals_world *self) {
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(self->completion, &state) == BLK_OK);
    return state;
}

static void type(proposals_world *self, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
}

static blk_proposal word(const char *label, uint32_t id) {
    return (blk_proposal){
        .label = piece(label), .insert = piece(label), .kind = BLK_PROPOSAL_FUNCTION, .id = id};
}

// Answers what is asked with some proposals of the first source.
static blk_result answer(proposals_world *self, const blk_proposal *proposals, uint32_t count) {
    const blk_completion_list list = {.proposals = proposals, .count = count};
    const blk_completion_answer all = {
        .size = sizeof(all), .request = state_of(self).request, .lists = &list, .lists_count = 1};
    return blk_completion_answer_give(self->completion, &all);
}

static uint32_t id_at(proposals_world *self, uint32_t at) {
    blk_completion_item item;
    TEST_CHECK(blk_completion_get(self->completion, at, &item) == BLK_OK);
    return item.id;
}

static void text_is(const proposals_world *self, const char *expected) {
    uint8_t buffer[128];
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->world.document), 0, buffer, sizeof(buffer),
                   &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(buffer, expected, (size_t)size) == 0);
}

// What `type` does, or the key that deletes to the left if the text is empty, by an app that writes
// by itself.
static void type_outside(proposals_world *self, const char *text) {
    blk_selection now;
    TEST_CHECK(blk_editor_selections(self->world.editor, &now, 1) == 1);
    TEST_CHECK(blk_editor_typing_start(self->world.editor, piece(text)) == BLK_OK);
    TEST_CHECK(blk_editor_typing_start(self->world.editor, piece(text)) == BLK_BUSY);
    const uint64_t size = strlen(text);
    const uint64_t start = size == 0 ? now.cursor - 1U : now.cursor;
    const blk_edit edit = {
        .start = start, .end = now.cursor, .text = (const uint8_t *)text, .text_bytes = size};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->world.document, &command, NULL) == BLK_OK);
    const blk_selection after = {.anchor = start + size, .cursor = start + size};
    TEST_CHECK(blk_editor_select(self->world.editor, &after, 1, NULL) == BLK_OK);
    blk_editor_typing_end(self->world.editor);
}

// The same as `what_an_app_does` when it is the app who writes.
static void what_the_app_types(void) {
    static proposals_world self;
    proposals_open(&self, "a");
    type_outside(&self, ".");
    blk_completion_state state = state_of(&self);
    TEST_CHECK(state.request > 0 && state.cause == BLK_COMPLETION_LETTER && state.letter == '.');
    const blk_proposal words[] = {word("push", 7), word("pop", 8), word("shift", 9)};
    TEST_CHECK(answer(&self, words, 3) == BLK_OK);
    type_outside(&self, "p");
    type_outside(&self, "u");
    TEST_CHECK(state_of(&self).count == 1 && id_at(&self, 0) == 7);
    type_outside(&self, "");
    state = state_of(&self);
    TEST_CHECK(state.seen == BLK_COMPLETION_OPEN && state.count == 2 && id_at(&self, 0) == 8);
    // Without saying it, it is somebody else who writes.
    const blk_selection away = {.anchor = 0, .cursor = 0};
    TEST_CHECK(blk_editor_select(self.world.editor, &away, 1, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN);
    // A word waits a moment, as with the keyboard.
    view_world_cursor(&self.world, 3);
    TEST_CHECK(state_of(&self).is_quick == 0);
    type_outside(&self, " ");
    type_outside(&self, "w");
    TEST_CHECK(state_of(&self).is_quick == 1);
    text_is(&self, "a.p w");
    TEST_CHECK(blk_editor_typing_start(self.world.editor, piece("\xC3")) == BLK_INVALID);
    proposals_close(&self);
}

// A letter opens them, the next ones filter, and Enter accepts.
static void what_an_app_does(void) {
    static proposals_world self;
    proposals_open(&self, "a");
    TEST_CHECK(state_of(&self).request == 0);
    type(&self, ".");
    blk_completion_state state = state_of(&self);
    TEST_CHECK(state.request > 0 && state.cause == BLK_COMPLETION_LETTER);
    TEST_CHECK(state.letter == '.' && state.sources == 1);
    TEST_CHECK(state.line == 0 && state.unit == 2 && state.seen == BLK_COMPLETION_HIDDEN);
    const blk_proposal words[] = {word("push", 7), word("pop", 8), word("shift", 9)};
    TEST_CHECK(answer(&self, words, 3) == BLK_OK);
    state = state_of(&self);
    TEST_CHECK(state.request == 0 && state.seen == BLK_COMPLETION_OPEN);
    TEST_CHECK(state.count == 3 && state.selected == 0 && state.left_out == 0);
    TEST_CHECK(id_at(&self, 0) == 8);
    type(&self, "pu");
    TEST_CHECK(state_of(&self).count == 1 && id_at(&self, 0) == 7);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_DELETE_LEFT, NULL) == BLK_OK);
    state = state_of(&self);
    TEST_CHECK(state.count == 2 && id_at(&self, 0) == 8);
    uint32_t places[4];
    TEST_CHECK(blk_completion_letters(self.completion, 0, places, 4) == 1);
    TEST_CHECK(places[0] == 0);
    TEST_CHECK(blk_completion_letters(self.completion, 2, places, 4) == 0);
    TEST_CHECK(blk_completion_select(self.completion, BLK_COMPLETION_NEXT) == BLK_OK);
    TEST_CHECK(state_of(&self).selected == 1 && state_of(&self).is_enter == 1);
    const blk_completion_accept accept = {.size = sizeof(accept), .at = 1};
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, &accepted) == BLK_OK);
    TEST_CHECK(accepted.id == 7 && accepted.source == 0);
    text_is(&self, "a.push");
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN);
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_INVALID);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_UNDO, NULL) == BLK_OK);
    text_is(&self, "a.p");
    proposals_close(&self);
}

static void what_the_editor_does_closes_them(void) {
    static proposals_world self;
    proposals_open(&self, "a\nb");
    const blk_proposal words[] = {word("bar", 1), word("baz", 2)};
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    const uint32_t request = state_of(&self).request;
    TEST_CHECK(state_of(&self).cause == BLK_COMPLETION_INVOKED && state_of(&self).sources == 3);
    TEST_CHECK(answer(&self, words, 2) == BLK_OK);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_OPEN);
    // The mouse goes to another place.
    view_world_cursor(&self.world, 0);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN);
    TEST_CHECK(blk_completion_select(self.completion, BLK_COMPLETION_NEXT) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_completion_select_at(self.completion, 0) == BLK_INVALID);
    // An answer that comes late, and one of a request that is no longer there.
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(state_of(&self).request > request);
    blk_completion_answer late = {.size = sizeof(late), .request = request};
    TEST_CHECK(blk_completion_answer_give(self.completion, &late) == BLK_NOTHING_TO_DO);
    late.request = state_of(&self).request;
    blk_completion_cancel(self.completion);
    TEST_CHECK(blk_completion_answer_give(self.completion, &late) == BLK_NOTHING_TO_DO);
    // Somebody else changes the text.
    view_world_cursor(&self.world, 3);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(answer(&self, words, 2) == BLK_OK);
    const blk_edit edit = {.start = 0, .end = 1, .text = (const uint8_t *)"\n\n", .text_bytes = 2};
    const blk_command change = {.size = sizeof(change), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &change, NULL) == BLK_OK);
    blk_completion_follow(self.completion);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN);
    proposals_close(&self);
}

static void on_their_own(void) {
    static proposals_world self;
    proposals_open(&self, "");
    type(&self, "p");
    TEST_CHECK(state_of(&self).is_quick == 1 && state_of(&self).request == 0);
    uint32_t line = 9;
    blk_completion_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_completion_settings_usual(&settings) == BLK_OK);
    TEST_CHECK(settings.quick_plain == BLK_QUICK_ON);
    TEST_CHECK(blk_completion_tick(self.completion, &line) == BLK_OK && line == 0);
    TEST_CHECK(state_of(&self).is_quick == 0 && state_of(&self).request > 0);
    TEST_CHECK(blk_completion_tick(self.completion, &line) == BLK_NOTHING_TO_DO);
    settings.quick_plain = BLK_QUICK_OFF;
    settings.quick_comments = BLK_QUICK_OFF;
    settings.quick_strings = BLK_QUICK_OFF;
    TEST_CHECK(blk_completion_settings_set(self.completion, &settings) == BLK_OK);
    TEST_CHECK(state_of(&self).request == 0);
    settings.hidden_kinds = 1U << BLK_PROPOSAL_KINDS;
    TEST_CHECK(blk_completion_settings_set(self.completion, &settings) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_completion_is_word_end(self.completion) == 1);
    proposals_close(&self);
}

// With `insertBestCompletion` nobody sees a list, and then there may be others.
static void the_best_and_the_others(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    const blk_proposal words[] = {word("foo", 1), word("far", 2)};
    TEST_CHECK(blk_completion_ask(self.completion, 1) == BLK_OK);
    TEST_CHECK(answer(&self, words, 2) == BLK_OK);
    blk_completion_state state = state_of(&self);
    TEST_CHECK(state.seen == BLK_COMPLETION_HIDDEN && state.task == BLK_COMPLETION_ACCEPT);
    blk_completion_accept accept = {
        .size = sizeof(accept), .at = state.best + 1U, .flags = BLK_ACCEPT_BEST};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_INVALID);
    accept.at = state.best;
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    text_is(&self, "far");
    TEST_CHECK(state_of(&self).others_are_ready == 1);
    accept.flags = BLK_ACCEPT_INSTEAD;
    TEST_CHECK(blk_completion_other(self.completion, 1, &accept.at) == BLK_OK);
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    text_is(&self, "foo");
    type(&self, " ");
    TEST_CHECK(blk_completion_other(self.completion, 1, &accept.at) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_INVALID);
    // Without any, the key does what it always does.
    TEST_CHECK(blk_completion_ask(self.completion, 1) == BLK_OK);
    TEST_CHECK(answer(&self, NULL, 0) == BLK_OK);
    TEST_CHECK(state_of(&self).task == BLK_COMPLETION_FALL_BACK);
    proposals_close(&self);
}

// What is refused may be asked for again (#678).
static void the_best_does_not_fit(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    blk_completion_destroy(self.completion);
    blk_completion_options options = completion_options(&self);
    options.insert_bytes_max = 2;
    TEST_CHECK(blk_completion_create(&options, &self.completion) == BLK_OK);
    const blk_piece letters[] = {piece(".")};
    TEST_CHECK(blk_completion_sources_set(self.completion, letters, 1) == BLK_OK);
    const blk_proposal words[] = {word("foo", 1)};
    TEST_CHECK(blk_completion_ask(self.completion, 1) == BLK_OK);
    TEST_CHECK(answer(&self, words, 1) == BLK_OK);
    const blk_completion_state before = state_of(&self);
    TEST_CHECK(before.task == BLK_COMPLETION_ACCEPT);
    const blk_completion_accept accept = {
        .size = sizeof(accept), .at = before.best, .flags = BLK_ACCEPT_BEST};
    for (uint32_t round = 0; round < 2; round += 1) {
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_LIMIT_REACHED);
        const blk_completion_state after = state_of(&self);
        TEST_CHECK(after.task == before.task && after.best == before.best);
        text_is(&self, "f");
    }
    proposals_close(&self);
}

static void document_edit(const proposals_world *self, uint64_t at, const char *text) {
    const blk_edit edit = {
        .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->world.document, &command, NULL) == BLK_OK);
}

// Accepts `far`, and there is `foo` to put in its place.
static void with_others(proposals_world *self, uint32_t flags) {
    const blk_proposal words[] = {word("foo", 1), word("far", 2)};
    TEST_CHECK(blk_completion_ask(self->completion, 0) == BLK_OK);
    TEST_CHECK(answer(self, words, 2) == BLK_OK);
    const blk_completion_accept accept = {.size = sizeof(accept),
        .at = id_at(self, 0) == 2 ? 0 : 1,
        .flags = BLK_ACCEPT_WITH_OTHERS | flags};
    TEST_CHECK(blk_completion_accept_one(self->completion, &accept, NULL) == BLK_OK);
    TEST_CHECK(state_of(self).others_are_ready == 1);
}

static void instead_is(proposals_world *self, const char *text) {
    blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_INSTEAD};
    TEST_CHECK(state_of(self).others_are_ready == 1);
    TEST_CHECK(blk_completion_other(self->completion, 1, &accept.at) == BLK_OK);
    TEST_CHECK(blk_completion_accept_one(self->completion, &accept, NULL) == BLK_OK);
    text_is(self, text);
}

// After what somebody else wrote there is nothing to put instead, and the text stays.
static void others_are_gone(proposals_world *self, uint32_t is_followed, const char *text) {
    blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_INSTEAD};
    if (is_followed != 0) blk_completion_follow(self->completion);
    TEST_CHECK(state_of(self).others_are_ready == 0);
    for (accept.at = 0; accept.at < 2; accept.at += 1) {
        TEST_CHECK(blk_completion_accept_one(self->completion, &accept, NULL) == BLK_INVALID);
    }
    TEST_CHECK(blk_completion_other(self->completion, 1, &accept.at) == BLK_NOTHING_TO_DO);
    TEST_CHECK(state_of(self).others_are_ready == 0);
    text_is(self, text);
}

// Another one in its place takes out only the one that was accepted (#357).
static void others_after_an_edit_of_somebody_else(void) {
    static proposals_world self;
    for (uint32_t is_followed = 0; is_followed < 2; is_followed += 1) {
        proposals_open(&self, "f\nend");
        view_world_cursor(&self.world, 1);
        with_others(&self, 0);
        document_edit(&self, 7, "ing");
        others_are_gone(&self, is_followed, "far\nending");
        proposals_close(&self);
        proposals_open(&self, "f\nend");
        view_world_cursor(&self.world, 1);
        with_others(&self, 0);
        document_edit(&self, 0, "a\n");
        others_are_gone(&self, is_followed, "a\nfar\nend");
        proposals_close(&self);
    }
    // Another editor of the same document, and then it takes back what it wrote.
    proposals_open(&self, "f\nend");
    view_world_cursor(&self.world, 1);
    with_others(&self, 0);
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = 2,
        .allocator = app_allocator(&self.world.memory),
        .document = self.world.document};
    blk_editor *other = NULL;
    TEST_CHECK(blk_editor_create(&options, &other) == BLK_OK);
    const blk_selection end = {.anchor = 7, .cursor = 7};
    TEST_CHECK(blk_editor_select(other, &end, 1, NULL) == BLK_OK);
    blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .text = (const uint8_t *)"!",
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(other, &command, NULL) == BLK_OK);
    blk_completion_follow(self.completion);
    TEST_CHECK(state_of(&self).others_are_ready == 0);
    text_is(&self, "far\nend!");
    command = (blk_editor_command){.size = sizeof(command), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(other, &command, NULL) == BLK_OK);
    blk_completion_follow(self.completion);
    instead_is(&self, "foo\nend");
    blk_editor_destroy(other);
    proposals_close(&self);
}

// No edits are no edits, whatever the pointer is: an empty list of Zig or of Rust has one (#823).
static void a_list_without_edits_is_none(void) {
    static proposals_world self;
    const blk_unit_edit late = {.range = {.line = 0}, .text = piece("import foo;\n")};
    for (uint32_t index = 0; index < 3; index += 1) {
        proposals_open(&self, "x\nf");
        const blk_proposal one = word("foo", 1);
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        TEST_CHECK(answer(&self, &one, 1) == BLK_OK);
        const blk_completion_accept accept = {.size = sizeof(accept),
            .flags = BLK_ACCEPT_LATE,
            .edits = index == 0 ? NULL : &late,
            .edits_count = index == 2 ? 1 : 0};
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        text_is(&self, index == 2 ? "import foo;\nx\nfoo" : "x\nfoo");
        // With edits, they are all that there are, and none comes later.
        const blk_result expected = index == 2 ? BLK_NOTHING_TO_DO : BLK_OK;
        TEST_CHECK(blk_completion_late_edits(self.completion, &late, 1, NULL) == expected);
        text_is(&self, "import foo;\nx\nfoo");
        proposals_close(&self);
    }
}

// Its own edits that come late are a part of it, but not if somebody else wrote before them.
static void others_after_late_edits(void) {
    static proposals_world self;
    const blk_unit_edit late = {.range = {.line = 0}, .text = piece("my ")};
    for (uint32_t is_other = 0; is_other < 2; is_other += 1) {
        proposals_open(&self, "end\nf\nend");
        view_world_cursor(&self.world, 5);
        with_others(&self, BLK_ACCEPT_LATE);
        if (is_other != 0) document_edit(&self, 11, "ing");
        TEST_CHECK(blk_completion_late_edits(self.completion, &late, 1, NULL) == BLK_OK);
        if (is_other == 0) {
            text_is(&self, "my end\nfar\nend");
            instead_is(&self, "end\nfoo\nend");
        } else {
            others_are_gone(&self, 0, "my end\nfar\nending");
        }
        proposals_close(&self);
    }
}

static blk_result does(const proposals_world *self, uint32_t kind) {
    const blk_editor_command command = {.size = sizeof(command), .kind = kind};
    const blk_result result = blk_editor_do(self->world.editor, &command, NULL);
    blk_completion_follow(self->completion);
    return result;
}

// The other edits of a proposal that a person took back go nowhere, and it may be done again
// (#676). `u` is undo, `r` is redo, and any other letter is typed.
static void late_edits_after_undo(void) {
    static proposals_world self;
    static const struct {
        const char *keys;
        const char *text;
        blk_result result;
    } rows[] = {
        {"", "my end\nfar", BLK_OK},
        {"u", "end\nf", BLK_NOTHING_TO_DO},
        {"uu", "end\nf", BLK_NOTHING_TO_DO},
        {"ur", "my end\nfar", BLK_OK},
        {"a", "my end\nfara", BLK_OK},
        {"ab", "my end\nfarab", BLK_OK},
        {"au", "my end\nfar", BLK_OK},
        {"auu", "end\nf", BLK_NOTHING_TO_DO},
        {"ua", "end\nfa", BLK_NOTHING_TO_DO},
        {"uab", "end\nfab", BLK_NOTHING_TO_DO},
        {"uau", "end\nf", BLK_NOTHING_TO_DO},
    };
    const blk_unit_edit late = {.range = {.line = 0}, .text = piece("my ")};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        proposals_open(&self, "end\nf");
        with_others(&self, BLK_ACCEPT_LATE);
        for (const char *key = rows[index].keys; *key != 0; key += 1) {
            if (*key == 'u' || *key == 'r') {
                (void)does(&self, *key == 'u' ? BLK_DO_UNDO : BLK_DO_REDO);
            } else {
                type(&self, (const char[]){*key, 0});
            }
        }
        TEST_CHECK(
            blk_completion_late_edits(self.completion, &late, 1, NULL) == rows[index].result);
        text_is(&self, rows[index].text);
        if (strcmp(rows[index].keys, "u") == 0) {
            TEST_CHECK(does(&self, BLK_DO_REDO) == BLK_OK);
            text_is(&self, "end\nfar");
        }
        proposals_close(&self);
    }
}

static blk_edit change_of(uint64_t start, uint64_t end, const char *text) {
    return (blk_edit){
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static uint32_t undo_tag_of(const proposals_world *self) {
    uint32_t tag = 0;
    return blk_document_undo_tag(self->world.document, 0, &tag) == BLK_OK ? tag : UINT32_MAX;
}

static uint32_t text_of(const proposals_world *self, char *text, uint32_t size) {
    uint64_t bytes = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->world.document), 0, (uint8_t *)text, size - 1U,
                   &bytes) == BLK_OK);
    text[bytes] = 0;
    return (uint32_t)bytes;
}

// Between a proposal and its late edits, `a` is typed, `u` and `r` are undo and redo, and the app
// writes at the end: `e` with a tag of its own, and `c` as a part of the last step.
static void late_edits_after(proposals_world *self, const char *keys) {
    for (uint32_t index = 0; keys[index] != 0; index += 1) {
        const char key = keys[index];
        if (key == 'a') type(self, "a");
        if (key == 'u' || key == 'r') (void)does(self, key == 'u' ? BLK_DO_UNDO : BLK_DO_REDO);
        if (key != 'e' && key != 'c') continue;
        char text[LATE_TEXT_BYTES];
        const uint32_t size = text_of(self, text, sizeof(text));
        const blk_edit edit = change_of(size, size, "\nE");
        const blk_command command = {.size = sizeof(command),
            .edits = &edit,
            .count = 1,
            .flags = key == 'c' ? BLK_COMMAND_CONTINUES : 0U,
            .tag = key == 'c' ? 0U : 7U + index};
        TEST_CHECK(blk_document_edit(self->world.document, &command, NULL) == BLK_OK);
    }
}

// They are a part of the step of their proposal, or a step of their own. In the one of an app, its
// tag would say that nobody wrote there later (#802).
static void late_edits_go_in_no_step_of_others(void) {
    static proposals_world self;
    static const char kinds[] = "aeucr";
    const blk_unit_edit late = {.range = {.line = 0}, .text = piece("my ")};
    uint32_t apart = 0;
    uint32_t joined = 0;
    for (uint32_t number = 0; number < LATE_KEYS; number += 1) {
        char keys[LATE_KEYS_MAX + 1U] = "";
        char before[LATE_TEXT_BYTES];
        char after[LATE_TEXT_BYTES];
        // The number in base six, where zero is no key.
        for (uint32_t left = number, at = 0; left > 0; left /= 6U) {
            if (left % 6U != 0) keys[at++] = kinds[(left % 6U) - 1U];
        }
        proposals_open(&self, "end\nf");
        with_others(&self, BLK_ACCEPT_LATE);
        late_edits_after(&self, keys);
        (void)text_of(&self, before, sizeof(before));
        const uint32_t tag = undo_tag_of(&self);
        if (blk_completion_late_edits(self.completion, &late, 1, NULL) == BLK_OK) {
            const bool is_of_app = undo_tag_of(&self) >= 7U;
            TEST_CHECK(blk_document_undo(self.world.document, NULL) == BLK_OK);
            (void)text_of(&self, after, sizeof(after));
            const bool is_apart = strcmp(before, after) == 0 && undo_tag_of(&self) == tag;
            const bool is_joined = tag < 7U && strcmp(after, "end\nf") == 0;
            if (is_of_app || (!is_apart && !is_joined)) {
                (void)fprintf(stderr, "%s: [%s], and before them [%s]\n", keys, after, before);
            }
            TEST_CHECK(!is_of_app && (is_apart || is_joined));
            apart += is_apart ? 1U : 0U;
            joined += is_joined ? 1U : 0U;
        }
        proposals_close(&self);
    }
    TEST_CHECK(apart > LATE_KEYS / 4U);
    TEST_CHECK(joined > 2U);
}

// What somebody else writes in the lines above, before the other edits come.
typedef struct late_row {
    blk_edit change;
    blk_unit_range ranges[2];
    uint32_t ranges_count;
    blk_result result;
    const char *text;
} late_row;

// They go in only if nothing changed before their end: a range that somebody else wrote in, or
// that lost its end, would take out what is there now (#603).
static void late_edits_over_what_changed(void) {
    static proposals_world self;
    const late_row rows[] = {
        // Inside of it, over it, and over its end or its start.
        {change_of(1, 1, "NEW"), {{0, 0, 0, 6}}, 1, BLK_NOTHING_TO_DO, "aNEWbcdef\nij\nfoo"},
        {change_of(1, 5, "NEW"), {{0, 2, 0, 4}}, 1, BLK_NOTHING_TO_DO, "aNEWf\nij\nfoo"},
        {change_of(3, 5, ""), {{0, 2, 0, 4}}, 1, BLK_NOTHING_TO_DO, "abcf\nij\nfoo"},
        {change_of(1, 3, ""), {{0, 2, 0, 4}}, 1, BLK_NOTHING_TO_DO, "adef\nij\nfoo"},
        // Its end was there, and the line is shorter now.
        {change_of(3, 6, ""), {{0, 2, 0, 6}}, 1, BLK_NOTHING_TO_DO, "abc\nij\nfoo"},
        // Several lines, in the change and in the edit.
        {change_of(4, 8, "x"), {{1, 1, 1, 2}}, 1, BLK_NOTHING_TO_DO, "abcdxj\nfoo"},
        {change_of(8, 8, "x"), {{0, 5, 1, 2}}, 1, BLK_NOTHING_TO_DO, "abcdef\nixj\nfoo"},
        // One of them is enough to leave them all out, in any order.
        {change_of(8, 8, "x"), {{0, 0, 0, 1}, {1, 0, 1, 2}}, 2, BLK_NOTHING_TO_DO,
            "abcdef\nixj\nfoo"},
        {change_of(8, 8, "x"), {{1, 0, 1, 2}, {0, 0, 0, 1}}, 2, BLK_NOTHING_TO_DO,
            "abcdef\nixj\nfoo"},
        // Before all that changed, and until where it starts.
        {change_of(1, 1, "NEW"), {{0, 0, 0, 0}}, 1, BLK_OK, "ZaNEWbcdef\nij\nfoo"},
        {change_of(4, 8, "x"), {{0, 1, 0, 4}}, 1, BLK_OK, "aZxj\nfoo"},
        {change_of(8, 8, "x"), {{0, 0, 0, 1}, {0, 5, 1, 1}}, 2, BLK_OK, "ZbcdeZxj\nfoo"},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        const late_row *one = &rows[row];
        proposals_open(&self, "abcdef\nij\nf");
        const blk_proposal foo = word("foo", 1);
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        TEST_CHECK(answer(&self, &foo, 1) == BLK_OK);
        const blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_LATE};
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        const blk_command command = {.size = sizeof(command), .edits = &one->change, .count = 1};
        TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
        blk_completion_follow(self.completion);
        blk_unit_edit late[2];
        for (uint32_t at = 0; at < one->ranges_count; at += 1) {
            late[at] = (blk_unit_edit){.range = one->ranges[at], .text = piece("Z")};
        }
        TEST_CHECK(blk_completion_late_edits(self.completion, late, one->ranges_count, NULL) ==
                   one->result);
        text_is(&self, one->text);
        proposals_close(&self);
    }
}

static void a_letter_that_accepts(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    const blk_proposal one = word("foo", 1);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(answer(&self, &one, 1) == BLK_OK);
    uint32_t accepts = 9;
    blk_completion *completion = self.completion;
    TEST_CHECK(blk_completion_will_type(completion, piece("o"), piece("(;"), &accepts) == BLK_OK);
    TEST_CHECK(accepts == 0);
    type(&self, "o");
    TEST_CHECK(blk_completion_will_type(completion, piece("("), piece("(;"), &accepts) == BLK_OK);
    TEST_CHECK(accepts == 1);
    const blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_COMMIT};
    TEST_CHECK(blk_completion_accept_one(completion, &accept, NULL) == BLK_OK);
    type(&self, "(");
    text_is(&self, "foo(");
    TEST_CHECK(
        blk_completion_will_type(completion, piece("\xFF"), piece(""), &accepts) == BLK_INVALID);
    proposals_close(&self);
}

static blk_unit_edit import_at(uint32_t line, uint32_t unit) {
    return (blk_unit_edit){.range = {.line = line, .start = unit, .line_end = line, .end = unit},
        .text = piece("import foo;\n")};
}

static void read_only_set(proposals_world *self, bool is_read_only) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(self->world.editor, &settings) == BLK_OK);
    settings.flags &= ~BLK_SETTING_READ_ONLY;
    if (is_read_only) settings.flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(blk_editor_settings_set(self->world.editor, &settings) == BLK_OK);
}

// An editor that became read-only while the list was open writes nothing, so nothing was accepted.
// One whose text is there already is accepted where it could be written.
static void what_a_read_only_editor_accepts(void) {
    static const uint32_t flags[] = {0, BLK_ACCEPT_LATE, BLK_ACCEPT_LATE | BLK_ACCEPT_WITH_OTHERS,
        BLK_ACCEPT_LATE | BLK_ACCEPT_COMMIT, BLK_ACCEPT_LATE | BLK_ACCEPT_BEST};
    blk_proposal same = word("foo", 1);
    same.insert = piece("f");
    const blk_unit_edit late = import_at(0, 0);
    // One that changes nothing is never the best, so that one is only with the other text.
    for (uint32_t index = 0; index < 9; index += 1) {
        static proposals_world self;
        const blk_proposal words[] = {index % 2U == 0 ? word("foo", 1) : same, word("foobar", 2)};
        proposals_open(&self, "x\nf");
        TEST_CHECK(blk_completion_ask(self.completion, index / 8U) == BLK_OK);
        TEST_CHECK(answer(&self, words, 2) == BLK_OK);
        const blk_completion_state before = state_of(&self);
        TEST_CHECK((before.best != BLK_COMPLETION_NONE) == (index == 8U));
        const blk_completion_accept accept = {
            .size = sizeof(accept), .at = index < 8U ? 0 : before.best, .flags = flags[index / 2U]};
        read_only_set(&self, true);
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_NOTHING_TO_DO);
        read_only_set(&self, false);
        text_is(&self, "x\nf");
        TEST_CHECK(blk_picks_count(self.picks) == 0);
        const blk_completion_state after = state_of(&self);
        TEST_CHECK(memcmp(&before, &after, sizeof(before)) == 0);
        uint32_t other = 0;
        TEST_CHECK(blk_completion_other(self.completion, 1, &other) == BLK_NOTHING_TO_DO);
        TEST_CHECK(blk_completion_late_edits(self.completion, &late, 1, NULL) == BLK_NOTHING_TO_DO);
        text_is(&self, "x\nf");
        // And now it is.
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        TEST_CHECK(blk_picks_count(self.picks) == 1);
        TEST_CHECK(blk_completion_late_edits(self.completion, &late, 1, NULL) ==
                   (index < 2 ? BLK_NOTHING_TO_DO : BLK_OK));
        const uint32_t kind = (index < 2 ? 0U : 2U) + (index % 2U);
        static const char *const texts[] = {
            "x\nfoo", "x\nf", "import foo;\nx\nfoo", "import foo;\nx\nf"};
        text_is(&self, texts[kind]);
        proposals_close(&self);
    }
}

static void a_snippet_with_other_edits(void) {
    static proposals_world self;
    proposals_open(&self, "x\nf");
    blk_proposal one = word("foo", 1);
    one.insert = piece("foo(${1:$TM_FILENAME})$0");
    one.flags = BLK_PROPOSAL_TEMPLATE | BLK_PROPOSAL_EDITS | BLK_PROPOSAL_RANGE;
    one.range_insert = (blk_unit_range){.line = 1, .start = 0, .line_end = 1, .end = 1};
    one.range_replace = one.range_insert;
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(answer(&self, &one, 1) == BLK_OK);
    const blk_snippet values = {.size = sizeof(values), .path = piece("/tmp/a.ts")};
    blk_unit_edit edit = import_at(2, 0); // There is no such line.
    blk_completion_accept accept = {
        .size = sizeof(accept), .edits_count = 1, .edits = &edit, .values = &values};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_INVALID);
    edit = import_at(0, 0);
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    text_is(&self, "import foo;\nx\nfoo(a.ts)");
    TEST_CHECK(view_world_run(&self.world, BLK_DO_UNDO, NULL) == BLK_OK);
    text_is(&self, "x\nf");
    // The same, with edits that come later.
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(answer(&self, &one, 1) == BLK_OK);
    accept.edits = NULL;
    accept.edits_count = 0;
    accept.flags = BLK_ACCEPT_LATE;
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    text_is(&self, "x\nfoo(a.ts)");
    TEST_CHECK(blk_completion_late_edits(self.completion, &edit, 1, NULL) == BLK_OK);
    text_is(&self, "import foo;\nx\nfoo(a.ts)");
    TEST_CHECK(blk_completion_late_edits(self.completion, &edit, 1, NULL) == BLK_NOTHING_TO_DO);
    proposals_close(&self);
}

// Undo put back the last place of a snippet, and the cursor is beside it: the snippet is still
// open, and ends with the next change of the cursor. That is the import of a proposal, which moves
// it one line down, and both are one step of undo (#840).
static void edits_that_end_a_snippet(void) {
    static proposals_world self;
    static const uint32_t keys[] = {
        BLK_DO_RIGHT, BLK_DO_DELETE_RIGHT, BLK_DO_RIGHT, BLK_DO_DELETE_RIGHT, BLK_DO_UNDO};
    for (uint32_t kind = 0; kind < 3; kind += 1) {
        const bool is_late = kind == 1; // The line that comes later ends the others.
        proposals_open(&self, "line\n");
        view_world_cursor(&self.world, 0);
        const blk_snippet snippet = {.size = sizeof(snippet), .text = piece("f(${1:a}, ${2:b})$0")};
        TEST_CHECK(blk_editor_snippet(self.world.editor, &snippet, NULL) == BLK_OK);
        for (uint32_t at = 0; at < sizeof(keys) / sizeof(keys[0]); at += 1) {
            TEST_CHECK(view_world_run(&self.world, keys[at], NULL) == BLK_OK);
        }
        text_is(&self, "f(a b)line\n");
        const blk_proposal words[] = {word("abc", 1), word("abd", 2)};
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        TEST_CHECK(answer(&self, words, 2) == BLK_OK);
        const blk_unit_edit edit = import_at(0, 0);
        const blk_completion_accept accept = {.size = sizeof(accept),
            .flags = BLK_ACCEPT_WITH_OTHERS | (is_late ? BLK_ACCEPT_LATE : 0U),
            .edits = is_late ? NULL : &edit,
            .edits_count = is_late ? 0 : 1};
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        if (is_late) {
            TEST_CHECK(blk_completion_late_edits(self.completion, &edit, 1, NULL) == BLK_OK);
        }
        text_is(&self, "import foo;\nf(a abcb)line\n");
        if (kind < 2) {
            TEST_CHECK(view_world_run(&self.world, BLK_DO_UNDO, NULL) == BLK_OK);
            text_is(&self, "f(a b)line\n");
        } else {
            instead_is(&self, "f(a abdb)line\n");
        }
        proposals_close(&self);
    }
}

// The core copies the texts, and an answer that is wrong leaves the request as it was.
static void answers_that_are_wrong(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    blk_proposal one = word("foo", 1);
    one.kind = BLK_PROPOSAL_KINDS;
    TEST_CHECK(answer(&self, &one, 1) == BLK_UNSUPPORTED);
    one = word("f\xFF", 1);
    TEST_CHECK(answer(&self, &one, 1) == BLK_INVALID);
    one = word("foo", 1);
    one.flags = BLK_PROPOSAL_RANGE;
    one.range_insert = (blk_unit_range){.line = 0, .start = 1, .line_end = 0, .end = 0};
    TEST_CHECK(answer(&self, &one, 1) == BLK_INVALID);
    one.flags = BLK_PROPOSAL_EDITS * 2U;
    TEST_CHECK(answer(&self, &one, 1) == BLK_UNSUPPORTED);
    const blk_completion_list twice[] = {{.source = 1}, {.source = 1}};
    blk_completion_answer all = {
        .size = sizeof(all), .request = state_of(&self).request, .lists = twice, .lists_count = 2};
    TEST_CHECK(blk_completion_answer_give(self.completion, &all) == BLK_INVALID);
    const blk_completion_list nobody = {.source = 2}; // There are only two.
    all.lists = &nobody;
    all.lists_count = 1;
    TEST_CHECK(blk_completion_answer_give(self.completion, &all) == BLK_INVALID);
    const blk_range blocks[] = {{.start = 0, .end = 1}, {.start = 1, .end = 1}};
    all.lists_count = 0;
    all.blocks = blocks;
    all.blocks_count = 2; // The second one is not around the first one.
    TEST_CHECK(blk_completion_answer_give(self.completion, &all) == BLK_INVALID);
    all.blocks_count = BLK_COMPLETION_BLOCKS_MAX + 1U;
    TEST_CHECK(blk_completion_answer_give(self.completion, &all) == BLK_LIMIT_REACHED);
    TEST_CHECK(state_of(&self).request == all.request);
    char label[] = "foo";
    one = word(label, 5);
    TEST_CHECK(answer(&self, &one, 1) == BLK_OK);
    memset(label, 'z', 3);
    blk_completion_item item;
    TEST_CHECK(blk_completion_get(self.completion, 0, &item) == BLK_OK);
    TEST_CHECK(item.label.text_bytes == 3 && memcmp(item.label.text, "foo", 3) == 0);
    TEST_CHECK(blk_completion_get(self.completion, 1, &item) == BLK_INVALID);
    proposals_close(&self);
}

// Another window took out the line of the cursor, and the editor did not hear of it until now.
static void a_list_for_an_editor_that_is_late(void) {
    static proposals_world self;
    proposals_open(&self, "a\nb\nfoo");
    blk_completion_destroy(self.completion);
    const blk_edit edit = {.start = 0, .end = 7};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    const blk_completion_options options = completion_options(&self);
    TEST_CHECK(blk_completion_create(&options, &self.completion) == BLK_OK);
    const blk_piece letters = piece(".");
    TEST_CHECK(blk_completion_sources_set(self.completion, &letters, 1) == BLK_OK);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    const blk_completion_state state = state_of(&self);
    TEST_CHECK(state.request != 0 && state.line == 0);
    proposals_close(&self);
}

// The label that is seen while the rest of the list is asked is of a memory that the answer
// empties.
static void answers_with_what_is_seen(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    const blk_proposal words[] = {word("bar", 1), word("foo", 2)};
    const blk_completion_list first = {.is_incomplete = 1, .proposals = words, .count = 2};
    const blk_completion_answer all = {
        .size = sizeof(all), .request = state_of(&self).request, .lists = &first, .lists_count = 1};
    TEST_CHECK(blk_completion_answer_give(self.completion, &all) == BLK_OK);
    type(&self, "o");
    TEST_CHECK(state_of(&self).request != 0 && state_of(&self).count == 1);
    blk_completion_item item;
    TEST_CHECK(blk_completion_get(self.completion, 0, &item) == BLK_OK);
    const blk_proposal lent[] = {{.label = item.label, .insert = piece("foo")},
        {.label = piece("foo"), .filter = item.label, .insert = piece("foo")},
        {.label = piece("foo"), .sort = item.label, .insert = piece("foo")},
        {.label = piece("foo"), .insert = item.label}};
    for (uint32_t index = 0; index < 4U; index += 1) {
        TEST_CHECK(answer(&self, &lent[index], 1) == BLK_INVALID);
        TEST_CHECK(state_of(&self).request != 0 && state_of(&self).count == 1);
    }
    TEST_CHECK(answer(&self, words, 2) == BLK_OK);
    TEST_CHECK(id_at(&self, 0) == 2);
    proposals_close(&self);
}

static void more_than_there_is_room_for(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    static blk_proposal many[105];
    for (uint32_t index = 0; index < 105U; index += 1) many[index] = word("foo", index);
    TEST_CHECK(answer(&self, many, 105) == BLK_OK);
    TEST_CHECK(state_of(&self).count == 100 && state_of(&self).left_out == 5);
    proposals_close(&self);
}

static void the_picks_of_the_app(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    const blk_proposal words[] = {word("far", 1), word("foo", 2)};
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(answer(&self, words, 2) == BLK_OK);
    TEST_CHECK(blk_completion_select_at(self.completion, 1) == BLK_OK);
    const blk_completion_accept accept = {.size = sizeof(accept), .at = 1};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    TEST_CHECK(blk_picks_count(self.picks) == 1);
    blk_pick pick;
    TEST_CHECK(blk_picks_get(self.picks, 0, &pick) == BLK_OK);
    TEST_CHECK(pick.kind == BLK_PROPOSAL_FUNCTION && pick.insert.text_bytes == 3);
    proposals_close(&self);
}

static void wrong_options(void) {
    static proposals_world self;
    proposals_open(&self, "f");
    blk_completion_options options = completion_options(&self);
    blk_completion *other = NULL;
    TEST_CHECK(blk_completion_create(&options, &other) == BLK_BUSY);
    blk_completion_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_completion_settings_usual(&settings) == BLK_OK);
    settings.enter = BLK_ENTER_SMART + 1U;
    options.settings = &settings;
    TEST_CHECK(blk_completion_create(&options, &other) == BLK_UNSUPPORTED);
    options = completion_options(&self);
    options.picks = NULL;
    TEST_CHECK(blk_completion_create(&options, &other) == BLK_INVALID);
    options = completion_options(&self);
    blk_completion_destroy(self.completion);
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_completion_create(&options, &other) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    TEST_CHECK(blk_completion_create(&options, &self.completion) == BLK_OK);
    const blk_piece wrong = piece("\xFF");
    TEST_CHECK(blk_completion_sources_set(self.completion, &wrong, 1) == BLK_INVALID);
    static const blk_piece many[BLK_COMPLETION_SOURCES_MAX + 1U] = {{.text = NULL}};
    TEST_CHECK(
        blk_completion_sources_set(self.completion, many, BLK_COMPLETION_SOURCES_MAX) == BLK_OK);
    TEST_CHECK(blk_completion_sources_set(self.completion, many, BLK_COMPLETION_SOURCES_MAX + 1U) ==
               BLK_LIMIT_REACHED);
    TEST_CHECK(blk_completion_select(self.completion, 4) == BLK_UNSUPPORTED);
    blk_completion_state state = {.size = 1};
    TEST_CHECK(blk_completion_state_get(self.completion, &state) == BLK_INVALID);
    proposals_close(&self);
}

static blk_result edit(proposals_world *self, uint64_t start, uint64_t end, const char *text) {
    const blk_edit one = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &one, .count = 1};
    return blk_document_edit(self->world.document, &command, NULL);
}

// With two editors over one text, the other one changes it and nobody tells the proposals (#85).
static void the_text_changes_and_nobody_says_it(void) {
    static proposals_world self;
    for (uint32_t call = 0; call < 9U; call += 1) {
        proposals_open(&self, "one\ntwo\nthree\nfo");
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        const uint32_t request = state_of(&self).request;
        const blk_proposal words[] = {word("foo", 7), word("fob", 8)};
        if (call % 2U == 0) TEST_CHECK(answer(&self, words, 2) == BLK_OK);
        TEST_CHECK(edit(&self, 0, 14, "") == BLK_OK);
        TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN && state_of(&self).count == 0);
        const blk_completion_accept accept = {.size = sizeof(accept)};
        uint32_t number = 0;
        blk_edit change;
        switch (call) {
        case 0:
            TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
            break;
        case 1: {
            const blk_completion_list list = {.proposals = words, .count = 2};
            const blk_completion_answer late = {
                .size = sizeof(late), .request = request, .lists = &list, .lists_count = 1};
            (void)blk_completion_answer_give(self.completion, &late);
            break;
        }
        case 2:
            (void)blk_completion_accept_one(self.completion, &accept, NULL);
            break;
        case 3:
            (void)blk_completion_preview(self.completion, 0, 0, NULL, 0, &change);
            break;
        case 4:
            TEST_CHECK(blk_completion_is_word_end(self.completion) == 1);
            break;
        case 5:
            (void)blk_completion_tick(self.completion, &number);
            break;
        case 6: {
            const blk_piece letters[] = {piece(".")};
            TEST_CHECK(blk_completion_sources_set(self.completion, letters, 1) == BLK_OK);
            break;
        }
        case 7:
            (void)blk_completion_other(self.completion, 1, &number);
            break;
        default:
            (void)blk_completion_late_edits(self.completion, NULL, 0, NULL);
            break;
        }
        // As if it had been told.
        blk_completion_follow(self.completion);
        type(&self, "o");
        proposals_close(&self);
    }
}

// The largest number of 32 bits is up to the end of the line, as in other servers (#86).
// The selection was longer than the text that is left, and the editor types before anybody looks.
static void typing_over_a_text_that_was_cut(void) {
    static proposals_world self;
    proposals_open(&self, "one\ntwo\nthree\nfo");
    const blk_selection all = {.anchor = 0, .cursor = 16};
    TEST_CHECK(blk_editor_select(self.world.editor, &all, 1, NULL) == BLK_OK);
    TEST_CHECK(edit(&self, 0, 14, "") == BLK_OK);
    type(&self, "x");
    TEST_CHECK(blk_text_end(blk_document_text(self.world.document)).byte == 1);
    proposals_close(&self);
}

static void a_column_after_any_line(void) {
    static proposals_world self;
    static const uint32_t ends[] = {UINT32_MAX, UINT32_MAX - 1U, UINT32_MAX / 2U};
    blk_proposal foo = word("foo", 7);
    for (uint32_t index = 0; index < 3U; index += 1) {
        proposals_open(&self, "x\nfo");
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        foo.flags = BLK_PROPOSAL_EDITS;
        TEST_CHECK(answer(&self, &foo, 1) == BLK_OK);
        const blk_unit_edit other = {.range = {.end = ends[index]}, .text = piece("y")};
        const blk_completion_accept accept = {
            .size = sizeof(accept), .edits_count = 1, .edits = &other};
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        text_is(&self, "y\nfoo");
        proposals_close(&self);
    }
    // In the range of the proposal, with the cursor somewhere else when it is accepted.
    proposals_open(&self, "");
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    foo = word("foobar", 7);
    foo.flags = BLK_PROPOSAL_RANGE;
    foo.range_insert.end = UINT32_MAX;
    foo.range_replace.end = UINT32_MAX;
    TEST_CHECK(answer(&self, &foo, 1) == BLK_OK);
    type(&self, "foo");
    TEST_CHECK(view_world_run(&self.world, BLK_DO_LEFT, NULL) == BLK_OK);
    const blk_completion_accept accept = {.size = sizeof(accept)};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    text_is(&self, "foobar");
    proposals_close(&self);
}

// The list is still there, and the answer says how to accept it (#84).
static void the_proposal_goes_in_later(
    proposals_world *self, const blk_completion_accept *accept, uint64_t missing_bytes) {
    TEST_CHECK(state_of(self).count == 1);
    TEST_CHECK(missing_bytes > 0);
    TEST_CHECK(blk_document_reserve(self->world.document, missing_bytes) == BLK_OK);
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    TEST_CHECK(blk_completion_accept_one(self->completion, accept, &accepted) == BLK_OK);
    TEST_CHECK(accepted.missing_bytes == 0);
    TEST_CHECK(blk_document_undo(self->world.document, NULL) == BLK_OK);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->world.document, &info) == BLK_OK);
    TEST_CHECK(info.can_undo == 0);
}

// The import fits and the word does not: neither of them is written (#83).
static void a_proposal_that_does_not_fit(uint32_t text_max, uint32_t word_bytes, uint32_t room) {
    static uint8_t text[65536];
    static char insert[512];
    static uint8_t now[65536];
    const uint32_t bytes = text_max - room;
    memset(text, 'a', bytes);
    text[bytes - 2U] = '\n'; // A word is only looked for in lines up to `line_bytes_max`.
    text[bytes - 1U] = 'f';
    memset(insert, 'w', word_bytes);
    insert[word_bytes] = '\0';
    app_memory memory = {.allocations = 0};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&memory),
        .text = text,
        .text_bytes = bytes,
        .text_bytes_max = text_max};
    proposals_world self = {.picks = NULL};
    TEST_CHECK(blk_document_create(&document, &self.world.document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = 1,
        .allocator = app_allocator(&memory),
        .document = self.world.document,
        .edits_max = 64,
        .text_bytes_max = 1024,
        .line_bytes_max = 1024,
        .undo_groups_max = 8,
        .snippet_markers_max = 64,
        .snippet_bytes_max = 1024};
    TEST_CHECK(blk_editor_create(&editor, &self.world.editor) == BLK_OK);
    const blk_picks_options picks = {.size = sizeof(picks), .allocator = app_allocator(&memory)};
    TEST_CHECK(blk_picks_create(&picks, &self.picks) == BLK_OK);
    blk_completion_options options = completion_options(&self);
    options.items_max = 4;
    options.text_bytes_max = 4096;
    options.allocator = app_allocator(&memory);
    TEST_CHECK(blk_completion_create(&options, &self.completion) == BLK_OK);
    const blk_piece letters[] = {piece(".")};
    TEST_CHECK(blk_completion_sources_set(self.completion, letters, 1) == BLK_OK);
    blk_editor_focus_set(self.world.editor, 1);
    view_world_cursor(&self.world, bytes);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    const blk_proposal foo = {
        .label = piece("foo"), .insert = piece(insert), .flags = BLK_PROPOSAL_EDITS};
    TEST_CHECK(answer(&self, &foo, 1) == BLK_OK);
    const blk_unit_edit import = {.text = piece("import b;\n")};
    const blk_completion_accept accept = {
        .size = sizeof(accept), .edits_count = 1, .edits = &import};
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    const blk_result result = blk_completion_accept_one(self.completion, &accept, &accepted);
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self.world.document), 0, now, sizeof(now), &size) ==
               BLK_OK);
    if (result == BLK_OK) {
        TEST_CHECK(size == bytes + 10U + word_bytes - 1U);
    } else {
        TEST_CHECK(result == BLK_LIMIT_REACHED);
        TEST_CHECK(size == bytes && memcmp(now, text, bytes) == 0);
        blk_document_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_document_info_get(self.world.document, &info) == BLK_OK);
        TEST_CHECK(info.can_undo == 0 && info.can_redo == 0);
        the_proposal_goes_in_later(&self, &accept, accepted.missing_bytes);
    }
    blk_completion_destroy(self.completion);
    blk_picks_destroy(self.picks);
    blk_editor_destroy(self.world.editor);
    TEST_CHECK(blk_document_destroy(self.world.document) == BLK_OK);
}

static void neither_half_of_a_proposal(void) {
    static const uint32_t words[] = {16, 64, 256};
    for (uint32_t index = 0; index < 3U; index += 1) {
        for (uint32_t room = 0; room <= 300U; room += 1) {
            a_proposal_that_does_not_fit(65536, words[index], room);
        }
    }
}

// As in C, any number but zero is true (#146).
static void any_number_is_true(void) {
    static proposals_world self;
    proposals_open(&self, "a");
    blk_completion_ghost_set(self.completion, 4);
    TEST_CHECK(blk_completion_ask(self.completion, 2) == BLK_OK);
    proposals_close(&self);
}

static uint64_t document_bytes(const proposals_world *self) {
    return blk_text_end(blk_document_text(self->world.document)).byte;
}

#define FULL_BYTES 1040000U

// One that does not fit in the place of another one, and an import that comes late (#84).
static void what_is_refused_can_be_given_again(void) {
    static char text[FULL_BYTES + 1U];
    static char large[30001];
    memset(text, 'a', FULL_BYTES);
    static const char last[] = {'\n', 'f', 'o'};
    memcpy(&text[FULL_BYTES - sizeof(last)], last, sizeof(last));
    memset(large, 'w', sizeof(large) - 1U);
    static proposals_world self;
    proposals_open(&self, text);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    blk_proposal both[] = {word("foo", 1), word("foo2", 2)};
    both[1].insert = piece(large);
    TEST_CHECK(answer(&self, both, 2) == BLK_OK);
    blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_WITH_OTHERS};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    TEST_CHECK(document_bytes(&self) == FULL_BYTES + 1U);
    accept.flags = BLK_ACCEPT_INSTEAD | BLK_ACCEPT_LATE;
    TEST_CHECK(blk_completion_other(self.completion, 2, &accept.at) == BLK_OK);
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        TEST_CHECK(
            blk_completion_accept_one(self.completion, &accept, &accepted) == BLK_LIMIT_REACHED);
        // `foo` is there, and not the `fo` of before.
        TEST_CHECK(document_bytes(&self) == FULL_BYTES + 1U);
        TEST_CHECK(accepted.id == 2 && accepted.missing_bytes > 0);
    }
    TEST_CHECK(blk_document_reserve(self.world.document, 10000) == BLK_OK);
    TEST_CHECK(blk_document_reserve(self.world.document, 15000) == BLK_OK);
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, &accepted) == BLK_OK);
    TEST_CHECK(document_bytes(&self) == FULL_BYTES - 2U + 30000U);

    const blk_unit_edit import = {.text = piece(large)};
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        TEST_CHECK(
            blk_completion_late_edits(self.completion, &import, 1, &accepted) == BLK_LIMIT_REACHED);
        TEST_CHECK(accepted.id == 2 && accepted.missing_bytes > 0);
    }
    TEST_CHECK(blk_document_reserve(self.world.document, accepted.missing_bytes) == BLK_OK);
    TEST_CHECK(blk_completion_late_edits(self.completion, &import, 1, NULL) == BLK_OK);
    TEST_CHECK(document_bytes(&self) == FULL_BYTES - 2U + 60000U);
    proposals_close(&self);
}

// The core has another number inside for the source of the options (#114).
static void the_options_of_a_snippet_have_one_source(void) {
    static proposals_world self;
    proposals_open(&self, "");
    const blk_snippet snippet = {.size = sizeof(snippet), .text = piece("${1|one,two|}$0")};
    TEST_CHECK(blk_editor_snippet(self.world.editor, &snippet, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_OPEN);
    blk_completion_item item;
    TEST_CHECK(blk_completion_get(self.completion, 1, &item) == BLK_OK);
    TEST_CHECK(item.source == BLK_COMPLETION_CHOICES);
    const blk_completion_accept accept = {.size = sizeof(accept), .at = 1};
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, &accepted) == BLK_OK);
    TEST_CHECK(accepted.source == BLK_COMPLETION_CHOICES);
    TEST_CHECK(accepted.id == item.id);
    text_is(&self, "two");
    proposals_close(&self);
}

// An option goes in with another edit over the snippet, which ends it, and with the command that
// asks again. The options of the next place came in between, so nothing may take its place (#599).
static void an_option_that_ends_its_snippet(void) {
    static proposals_world self;
    proposals_open(&self, "\n\n");
    const blk_selection cursors[] = {{.anchor = 0, .cursor = 0}, {.anchor = 1, .cursor = 1}};
    TEST_CHECK(blk_editor_select(self.world.editor, cursors, 2, NULL) == BLK_OK);
    const blk_snippet snippet = {
        .size = sizeof(snippet), .text = piece("${1|one,two|} ${2|a,b|}$0")};
    TEST_CHECK(blk_editor_snippet(self.world.editor, &snippet, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_LEFT, NULL) == BLK_OK);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    TEST_CHECK(state_of(&self).count == 2);
    const blk_unit_edit edit = {.range = {.end = 1}, .text = piece("i")};
    const blk_completion_accept accept = {.size = sizeof(accept),
        .at = 1,
        .flags = BLK_ACCEPT_WITH_OTHERS | BLK_ACCEPT_COMMIT | BLK_ACCEPT_ASKS,
        .edits_count = 1,
        .edits = &edit};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    text_is(&self, "itwoa\ntwoone a\n");
    TEST_CHECK(state_of(&self).others_are_ready == 0);
    uint32_t at = 0;
    TEST_CHECK(blk_completion_other(self.completion, 1, &at) == BLK_NOTHING_TO_DO);
    proposals_close(&self);
}

static blk_signatures *signatures_open(proposals_world *self) {
    const blk_signatures_options options = {.size = sizeof(options),
        .flags = BLK_SIGNATURES_AUTOMATIC,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
    blk_signatures *signatures = NULL;
    TEST_CHECK(blk_signatures_create(&options, &signatures) == BLK_OK);
    return signatures;
}

static uint32_t signatures_wait(blk_signatures *signatures) {
    blk_signatures_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_signatures_state_get(signatures, &state) == BLK_OK);
    TEST_CHECK(state.seen != 0);
    return state.is_waiting;
}

static void both_ask(proposals_world *self, blk_signatures *signatures) {
    const blk_proposal words[] = {word("foo", 1), word("far", 2)};
    TEST_CHECK(blk_completion_ask(self->completion, 0) == BLK_OK);
    TEST_CHECK(answer(self, words, 2) == BLK_OK);
    TEST_CHECK(state_of(self).seen == BLK_COMPLETION_OPEN);
    blk_signatures_ask(signatures);
    blk_signatures_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_signatures_state_get(signatures, &state) == BLK_OK);
    TEST_CHECK(blk_signatures_answer(signatures, state.request, 1, 0) == BLK_OK);
    TEST_CHECK(signatures_wait(signatures) == 0);
}

// What changes the editor and is no command of the app: the objects that look at it know it (#116).
static void what_blinky_does_is_told(void) {
    static proposals_world self;
    proposals_open(&self, "f f (f");
    blk_signatures *signatures = signatures_open(&self);
    both_ask(&self, signatures);
    blk_completion_accept accept = {.size = sizeof(accept), .at = 0, .flags = BLK_ACCEPT_LATE};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN);
    TEST_CHECK(signatures_wait(signatures) == 1);
    // The edits that come later.
    blk_signatures_ask(signatures);
    blk_signatures_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_signatures_state_get(signatures, &state) == BLK_OK);
    TEST_CHECK(blk_signatures_answer(signatures, state.request, 1, 0) == BLK_OK);
    TEST_CHECK(signatures_wait(signatures) == 0);
    const blk_unit_edit edit = import_at(0, 0);
    TEST_CHECK(blk_completion_late_edits(self.completion, &edit, 1, NULL) == BLK_OK);
    TEST_CHECK(signatures_wait(signatures) == 1);
    // Going to another echo moves the cursor.
    view_world_cursor(&self.world, 13);
    const blk_echoes_options options = {.size = sizeof(options),
        .text_bytes_max = 16,
        .matches_max = 8,
        .allocator = app_allocator(&self.world.memory)};
    blk_echoes *echoes = NULL;
    TEST_CHECK(blk_echoes_create(&options, &echoes) == BLK_OK);
    TEST_CHECK(blk_echoes_open(echoes, self.world.editor) == BLK_OK);
    TEST_CHECK(blk_echoes_of_word(echoes) == BLK_OK);
    while (blk_echoes_step(echoes, 16) == 0) continue;
    both_ask(&self, signatures);
    TEST_CHECK(blk_echoes_go(echoes, 0) == BLK_OK);
    TEST_CHECK(state_of(&self).seen == BLK_COMPLETION_HIDDEN);
    TEST_CHECK(signatures_wait(signatures) == 1);
    blk_echoes_destroy(echoes);
    blk_signatures_destroy(signatures);
    proposals_close(&self);
}

static void find_wait(blk_finding *finding) {
    while (blk_finding_step(finding, 16) == 0) continue;
}

static void what_a_find_does_is_told(void) {
    static proposals_world self;
    proposals_open(&self, "f f f");
    blk_signatures *signatures = signatures_open(&self);
    const blk_finding_options options = {
        .size = sizeof(options), .allocator = app_allocator(&self.world.memory), .edits_max = 8};
    blk_finding *finding = NULL;
    TEST_CHECK(blk_finding_create(&options, &finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(finding, self.world.editor) == BLK_OK);
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING,
        .text = piece("f"),
        .replacement = piece("g")};
    TEST_CHECK(blk_finding_change(finding, &asked) == BLK_OK);
    find_wait(finding);
    const uint32_t commands[] = {BLK_FINDING_NEXT, BLK_FINDING_SELECT_ALL, BLK_FINDING_REPLACE_ALL};
    for (uint32_t index = 0; index < 3U; index += 1) {
        view_world_cursor(&self.world, 1);
        both_ask(&self, signatures);
        TEST_CHECK(blk_finding_do(finding, commands[index], 0) == BLK_OK);
        find_wait(finding);
        // The cursor stays when all is replaced, and nothing matches the word that is there now.
        const bool stays = commands[index] == BLK_FINDING_REPLACE_ALL;
        TEST_CHECK(state_of(&self).seen == (stays ? BLK_COMPLETION_FROZEN : BLK_COMPLETION_HIDDEN));
        blk_signatures_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_signatures_state_get(signatures, &state) == BLK_OK);
        TEST_CHECK(state.is_waiting == 1);
    }
    text_is(&self, "g g g");
    blk_finding_destroy(finding);
    blk_signatures_destroy(signatures);
    proposals_close(&self);
}

// Tab waits for the best proposal, something else changes the text, and the app closes the file.
// The cursor of the editor is then of the text of before.
static void closing_after_the_text_changed(void) {
    static const struct {
        const char *text;
        uint64_t cursor;
        uint64_t deleted;
    } rows[] = {{"one\ntwo.fo", 10, 4}, {"a\u00F1o a\u00F1o.fo", 6, 1}};
    for (uint32_t row = 0; row < 2; row += 1) {
        static proposals_world self;
        proposals_open(&self, rows[row].text);
        view_world_cursor(&self.world, rows[row].cursor);
        TEST_CHECK(blk_completion_ask(self.completion, 1) == BLK_OK);
        const blk_edit edit = {.start = 0, .end = rows[row].deleted};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
        proposals_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does),
        TEST_CASE(what_the_app_types),
        TEST_CASE(what_the_editor_does_closes_them),
        TEST_CASE(on_their_own),
        TEST_CASE(the_best_and_the_others),
        TEST_CASE(the_best_does_not_fit),
        TEST_CASE(others_after_an_edit_of_somebody_else),
        TEST_CASE(a_list_without_edits_is_none),
        TEST_CASE(others_after_late_edits),
        TEST_CASE(late_edits_after_undo),
        TEST_CASE(late_edits_go_in_no_step_of_others),
        TEST_CASE(late_edits_over_what_changed),
        TEST_CASE(a_letter_that_accepts),
        TEST_CASE(what_a_read_only_editor_accepts),
        TEST_CASE(a_snippet_with_other_edits),
        TEST_CASE(edits_that_end_a_snippet),
        TEST_CASE(answers_that_are_wrong),
        TEST_CASE(answers_with_what_is_seen),
        TEST_CASE(a_list_for_an_editor_that_is_late),
        TEST_CASE(more_than_there_is_room_for),
        TEST_CASE(the_picks_of_the_app),
        TEST_CASE(wrong_options),
        TEST_CASE(the_text_changes_and_nobody_says_it),
        TEST_CASE(typing_over_a_text_that_was_cut),
        TEST_CASE(a_column_after_any_line),
        TEST_CASE(neither_half_of_a_proposal),
        TEST_CASE(any_number_is_true),
        TEST_CASE(what_is_refused_can_be_given_again),
        TEST_CASE(the_options_of_a_snippet_have_one_source),
        TEST_CASE(an_option_that_ends_its_snippet),
        TEST_CASE(what_blinky_does_is_told),
        TEST_CASE(what_a_find_does_is_told),
        TEST_CASE(closing_after_the_text_changed),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
