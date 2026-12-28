// An app whose language servers say anything, at any time: proposals with ranges that are wrong,
// answers that come late, and edits of lines that are not there. Whatever is refused changes
// nothing, and what is seen is always whole.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/any_command.h"
#include "odd.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define STEPS_MAX 200U
#define PROPOSALS_MAX 6U
#define ITEMS_MAX 8U
#define SOURCES 3U

typedef struct world {
    const uint8_t *data;
    size_t left;
    blk_document *document;
    blk_editor *editor;
    blk_picks *picks;
    blk_completion *completion;
} world;

static uint32_t take(world *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static const char *const words[] = {"foo", "f", "fooBar", "", "bar", "_f",
    "for (${1:a}) {\n\t$0\n}", "${1|one,two|} $1", "\xE4\xBD\xA0", "\xF0\x9F\x98\x80", "e\xCC\x81",
    "\xFF", " ", ".", "(", "\n", "$TM_SELECTED_TEXT", "FOO", "0"};

static blk_piece take_word(world *self) {
    const uint32_t which = take(self);
    if (which % 3U == 0) return (blk_piece){.text = NULL};
    const char *word = odd_word(words, sizeof(words) / sizeof(words[0]), which / 3U);
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

static uint32_t take_number(world *self) {
    const uint32_t any = take(self);
    return any >= 0xFC ? UINT32_MAX - (any & 3U) : any % 8U;
}

static blk_unit_range take_range(world *self) {
    const uint32_t line = take_number(self);
    const uint32_t start = take_number(self);
    const uint32_t shape = take(self);
    return (blk_unit_range){.line = line,
        .start = start,
        .line_end = shape % 8U == 0 ? take_number(self) : line,
        .end = shape % 3U == 0 ? start : take_number(self)};
}

static blk_completion_state state_of(const world *self) {
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(self->completion, &state) == BLK_OK);
    TEST_CHECK(state.count <= ITEMS_MAX);
    TEST_CHECK(state.selected == BLK_COMPLETION_NONE || state.selected < state.count);
    TEST_CHECK(state.seen >= BLK_COMPLETION_OPEN || state.count == 0);
    return state;
}

static void act_command(world *self) {
    const uint32_t first = take(self);
    const uint32_t kind = any_command(&any_commands_of_proposals, first, take(self));
    const blk_piece text = take_word(self);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = take(self) % 4U == 0 ? BLK_HOW_SELECTING : BLK_HOW_KEYBOARD,
        .text = text.text,
        .text_bytes = text.text_bytes};
    (void)blk_editor_do(self->editor, &command, NULL);
}

static void act_answer(world *self) {
    blk_proposal proposals[PROPOSALS_MAX];
    const uint32_t count = take(self) % (PROPOSALS_MAX + 1U);
    for (uint32_t index = 0; index < count; index += 1) {
        proposals[index] = (blk_proposal){.label = take_word(self),
            .filter = take_word(self),
            .sort = take_word(self),
            .insert = take_word(self),
            .kind = take(self) % (BLK_PROPOSAL_KINDS + 1U),
            .id = index,
            .flags = take(self) % 65U};
        proposals[index].range_insert = take_range(self);
        proposals[index].range_replace = take_range(self);
    }
    const uint32_t cut = count == 0 ? 0 : take(self) % (count + 1U);
    const blk_completion_list lists[] = {
        {.source = take(self) % 2U, .proposals = proposals, .count = cut},
        {.source = 2,
            .is_incomplete = take(self) % 2U,
            .proposals = &proposals[cut],
            .count = count - cut}};
    const blk_completion_state before = state_of(self);
    const blk_range blocks[] = {{.start = take_number(self), .end = take_number(self)},
        {.start = 0, .end = take_number(self)}};
    const blk_completion_answer answer = {.size = sizeof(answer),
        .request = before.request - (take(self) % 8U == 0 ? 1U : 0U),
        .lists = lists,
        .lists_count = 2,
        .blocks = blocks,
        .blocks_count = take(self) % 3U};
    const blk_result result = blk_completion_answer_give(self->completion, &answer);
    // Any other answer may come from an edit that nobody told, which ends the request.
    if (result == BLK_INVALID) TEST_CHECK(state_of(self).request == before.request);
}

// What a good server says: only the sources that were asked, with proposals that are right. So the
// lists are seen and accepted, also after a letter that only one source has.
static void act_good_answer(world *self) {
    static const char *const good[] = {"foo", "fooBar", "bar", "f"};
    const blk_completion_state before = state_of(self);
    blk_proposal proposals[SOURCES] = {{.id = 0}};
    blk_completion_list lists[SOURCES] = {{.source = 0}};
    uint32_t count = 0;
    for (uint32_t source = 0; source < SOURCES; source += 1) {
        if (((before.sources >> source) & 1U) == 0) continue;
        const char *word = good[take(self) % (sizeof(good) / sizeof(good[0]))];
        proposals[count].label = (blk_piece){
            .text = (const uint8_t *)word, .text_bytes = strlen(word)};
        proposals[count].insert = proposals[count].label;
        lists[count] = (blk_completion_list){
            .source = source, .proposals = &proposals[count], .count = 1};
        count += 1;
    }
    if (before.request == 0) return;
    const blk_completion_answer answer = {
        .size = sizeof(answer), .request = before.request, .lists = lists, .lists_count = count};
    TEST_CHECK(blk_completion_answer_give(self->completion, &answer) != BLK_INVALID);
    TEST_CHECK(state_of(self).request != before.request);
}

static void act_accept(world *self) {
    const uint32_t count = take(self) % 3U;
    blk_unit_edit edits[2];
    for (uint32_t index = 0; index < count; index += 1) {
        edits[index] = (blk_unit_edit){.range = take_range(self), .text = take_word(self)};
    }
    if (take(self) % 4U == 0) {
        (void)blk_completion_late_edits(self->completion, edits, count, NULL);
        return;
    }
    blk_completion_accept accept = {.size = sizeof(accept),
        .at = take(self) % 4U,
        .flags = take(self) % 128U,
        .edits_count = count,
        .edits = count == 0 ? NULL : edits};
    if ((accept.flags & BLK_ACCEPT_INSTEAD) != 0) {
        (void)blk_completion_other(self->completion, take(self) % 2U, &accept.at);
    }
    if ((accept.flags & BLK_ACCEPT_BEST) != 0) accept.at = state_of(self).best;
    (void)blk_completion_accept_one(self->completion, &accept, NULL);
}

// The options of a snippet are proposals of the core, and the picks come from a file.
static void act_others(world *self) {
    static const blk_snippet snippet = {
        .size = sizeof(snippet), .text = {(const uint8_t *)"${1|one,two|} ${2|a,b|}$0", 25}};
    const uint32_t which = take(self) % 4U;
    if (which == 0) (void)blk_editor_snippet(self->editor, &snippet, NULL);
    if (which == 1) {
        const blk_pick pick = {.key = {(const uint8_t *)"/foo", 1U + (take(self) % 4U)},
            .insert = take_word(self),
            .kind = take(self) % (BLK_PROPOSAL_KINDS + 1U)};
        (void)blk_picks_restore(self->picks, &pick);
        TEST_CHECK(blk_picks_count(self->picks) <= 4U);
    }
    if (which == 2) blk_completion_ghost_set(self->completion, take(self) % 2U);
    if (which == 3) (void)blk_completion_is_word_end(self->completion);
    blk_pick kept;
    for (uint32_t at = 0; at < blk_picks_count(self->picks); at += 1) {
        TEST_CHECK(blk_picks_get(self->picks, at, &kept) == BLK_OK && kept.key.text_bytes > 0);
        // Its texts are lent, and are the same ones after that.
        TEST_CHECK(blk_picks_restore(self->picks, &kept) == BLK_INVALID);
        for (uint32_t other = 0; other < at; other += 1) {
            blk_pick before;
            TEST_CHECK(blk_picks_get(self->picks, other, &before) == BLK_OK);
            TEST_CHECK(before.key.text_bytes != kept.key.text_bytes ||
                       memcmp(before.key.text, kept.key.text, (size_t)kept.key.text_bytes) != 0);
        }
    }
}

static void act_proposals(world *self) {
    uint32_t number = 0;
    switch (take(self) % 9U) {
    case 0:
        (void)blk_completion_ask(self->completion, take(self) % 2U);
        break;
    case 1:
        (void)blk_completion_tick(self->completion, &number);
        break;
    case 2:
        blk_completion_cancel(self->completion);
        break;
    case 3:
        (void)blk_completion_select(self->completion, take(self) % 5U);
        break;
    case 4:
        (void)blk_completion_select_at(self->completion, take(self) % 8U);
        break;
    case 5:
        (void)blk_completion_will_type(self->completion, take_word(self), take_word(self), &number);
        break;
    case 6:
        blk_completion_follow(self->completion);
        break;
    case 7: {
        blk_completion_settings settings = {.size = sizeof(settings)};
        TEST_CHECK(blk_completion_settings_usual(&settings) == BLK_OK);
        settings.flags = (take(self) | (take(self) << 8U)) % 512U;
        settings.quick_plain = take(self) % 4U;
        settings.snippets = take(self) % 4U;
        settings.focus = take(self) % 4U;
        settings.enter = take(self) % 3U;
        TEST_CHECK(blk_completion_settings_set(self->completion, &settings) == BLK_OK);
        blk_completion_settings now = {.size = sizeof(now)};
        TEST_CHECK(blk_completion_settings_get(self->completion, &now) == BLK_OK);
        TEST_CHECK(memcmp(&now, &settings, sizeof(now)) == 0);
        break;
    }
    default: {
        const blk_edit edit = {.start = 0,
            .end = take(self) % 2U == 0 ? 0 : blk_text_end(blk_document_text(self->document)).byte,
            .text = (const uint8_t *)"\n",
            .text_bytes = 1};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        (void)blk_document_edit(self->document, &command, NULL);
        // Not every app says it.
        if (take(self) % 2U == 0) blk_completion_follow(self->completion);
        break;
    }
    }
}

// Everything that a list shows can be read.
static void look(world *self) {
    const blk_completion_state state = state_of(self);
    for (uint32_t at = 0; at < state.count; at += 1) {
        blk_completion_item item;
        TEST_CHECK(blk_completion_get(self->completion, at, &item) == BLK_OK);
        TEST_CHECK(item.kind < BLK_PROPOSAL_KINDS && item.label.text_bytes > 0);
        uint32_t places[8];
        const uint32_t count = blk_completion_letters(self->completion, at, places, 8);
        for (uint32_t index = 0; index < count && index < 8U; index += 1) {
            TEST_CHECK(places[index] < item.label.text_bytes);
        }
    }
}

static void world_open(world *self, app_memory *memory) {
    const blk_allocator allocator = app_allocator(memory);
    static const char text[] = "fo\n\t\xF0\x9F\x98\x80x fo\nfoo.";
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = sizeof(text) - 1U,
        .text_bytes_max = 2048};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = 4,
        .allocator = allocator,
        .document = self->document,
        .edits_max = 64,
        .text_bytes_max = 4096,
        .undo_groups_max = 16,
        .undo_selections_max = 64,
        .line_bytes_max = 1024,
        .closed_max = 8,
        .sort_lines_max = 64};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
    const blk_picks_options picks = {.size = sizeof(picks),
        .picks_max = 4,
        .text_bytes_max = 32,
        .selection = take(self) % 3U,
        .allocator = allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    blk_completion_options options = {.size = sizeof(options),
        .items_max = ITEMS_MAX,
        .text_bytes_max = 128,
        .near_max = ITEMS_MAX,
        .insert_bytes_max = 32,
        .edits_max = 2,
        .typed_bytes_max = 32,
        .letters_max = 4,
        .allocator = allocator,
        .editor = self->editor,
        .picks = self->picks};
    TEST_CHECK(blk_completion_create(&options, &self->completion) == BLK_OK);
    const blk_piece letters[] = {{.text = (const uint8_t *)".(", .text_bytes = 2}, {.text = NULL},
        {.text = (const uint8_t *)".", .text_bytes = 1}};
    TEST_CHECK(blk_completion_sources_set(self->completion, letters, 3) == BLK_OK);
}

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    world self = {.data = data, .left = size_bytes};
    app_memory memory = {.allocations = 0};
    world_open(&self, &memory);
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) {
        const uint32_t what = take(&self) % 11U;
        if (what < 3) act_command(&self);
        if (what == 3 || what == 4) act_answer(&self);
        if (what == 5) act_accept(&self);
        if (what == 6 || what == 7) act_proposals(&self);
        if (what == 8) act_others(&self);
        if (what > 8) act_good_answer(&self);
        look(&self);
    }
    blk_completion_destroy(self.completion);
    blk_picks_destroy(self.picks);
    blk_editor_destroy(self.editor);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
    return 0;
}
