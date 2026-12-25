// An editor over a document that several people share. With nobody else in it, it does what it does
// without the module, and undo too. With others who write at any moment, nothing breaks, and all
// end with the same text.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 60000U
#define SELECTIONS_MAX 64U

typedef struct desk {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_together *together; // NULL without the module.
} desk;

static const char start_text[] = "one two(three) four\n    five \xC3\xA9 six\n\n<b>seven</b>\nlast";

static void desk_open(desk *self, const char *text, uint64_t person) {
    *self = (desk){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = allocator,
                                       .text = (const uint8_t *)text,
                                       .text_bytes = strlen(text),
                                       .text_bytes_max = 1U << 20U},
                   &self->document) == BLK_OK);
    if (person > 0) {
        const blk_together_options options = {.size = sizeof(options),
            .flags = text[0] == 0 ? 0 : BLK_TOGETHER_STARTS,
            .allocator = allocator,
            .document = self->document,
            .person = person};
        TEST_CHECK(blk_together_create(&options, &self->together) == BLK_OK);
    }
    TEST_CHECK(blk_editor_create(&(blk_editor_options){.size = sizeof(blk_editor_options),
                                     .cursors_max = SELECTIONS_MAX,
                                     .allocator = allocator,
                                     .document = self->document},
                   &self->editor) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
}

static void desk_close(desk *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_together_destroy(self->together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static uint32_t desk_text(const desk *self, uint8_t *text) {
    uint64_t size = 0;
    TEST_CHECK(
        blk_text_read(blk_document_text(self->document), 0, text, TEXT_MAX, &size) == BLK_OK);
    TEST_CHECK(size < TEXT_MAX);
    return (uint32_t)size;
}

static blk_document_info desk_info(const desk *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info;
}

// Commands ---------------------------------------------------------------------------------------

static const uint32_t commands[] = {BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE,
    BLK_DO_TYPE, BLK_DO_DELETE_LEFT, BLK_DO_DELETE_LEFT, BLK_DO_DELETE_RIGHT, BLK_DO_PASTE,
    BLK_DO_CUT, BLK_DO_TAB, BLK_DO_OUTDENT, BLK_DO_LEFT, BLK_DO_RIGHT, BLK_DO_UP, BLK_DO_DOWN,
    BLK_DO_WORD_LEFT, BLK_DO_WORD_DELETE_LEFT, BLK_DO_DELETE_LINES, BLK_DO_LINE_AFTER,
    BLK_DO_JOIN_LINES, BLK_DO_TRANSPOSE_LETTERS, BLK_DO_CASE, BLK_DO_LINE_COMMENT, BLK_DO_ADD_DOWN,
    BLK_DO_ONE_CURSOR, BLK_DO_MOVE_TO, BLK_DO_UNDO, BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_UNDO,
    BLK_DO_REDO, BLK_DO_ADD_NEXT_MATCH, BLK_DO_SELECT_ALL, BLK_DO_CURSOR_UNDO};

#define COMMANDS_COUNT (sizeof(commands) / sizeof(commands[0]))

static uint32_t letter_start(const uint8_t *text, uint32_t size, uint32_t at) {
    while (at > 0 && at < size && (text[at] & 0xC0U) == 0x80U) at -= 1;
    return at;
}

static blk_editor_command command_random(test_random *random, const desk *self) {
    static const char *const words[] = {"a", "b", " ", "\n", "(", "\"", "\xC3\xA9", "word"};
    static uint8_t text[TEXT_MAX];
    const uint32_t size = desk_text(self, text);
    const char *word = words[test_random_next(random) % 8U];
    const uint32_t kind = commands[test_random_next(random) % COMMANDS_COUNT];
    const uint32_t place = letter_start(text, size, test_random_next(random) % (size + 1U));
    blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .text = (const uint8_t *)word};
    const bool writes = kind == BLK_DO_TYPE || kind == BLK_DO_PASTE;
    if (writes) command.text_bytes = strlen(word);
    if (kind == BLK_DO_TYPE) command.flags = BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS;
    if (kind == BLK_DO_MOVE_TO) command.place = place;
    if (kind >= BLK_DO_LEFT && kind <= BLK_DO_DOWN && test_random_next(random) % 3U == 0) {
        command.flags = BLK_HOW_SELECTING;
    }
    // All the text goes away less often, and with it what there is to look at.
    if (kind == BLK_DO_SELECT_ALL && test_random_next(random) % 4U != 0) {
        command.kind = BLK_DO_ONE_CURSOR;
    }
    return command;
}

// The same ----------------------------------------------------------------------------------------

static void desks_are_equal(const desk *a, const desk *b) {
    static uint8_t texts[2][TEXT_MAX];
    const uint32_t size = desk_text(a, texts[0]);
    TEST_CHECK(desk_text(b, texts[1]) == size);
    TEST_CHECK(memcmp(texts[0], texts[1], size) == 0);
    blk_selection selections[2][SELECTIONS_MAX];
    const uint32_t count = blk_editor_selections(a->editor, selections[0], SELECTIONS_MAX);
    TEST_CHECK(blk_editor_selections(b->editor, selections[1], SELECTIONS_MAX) == count);
    TEST_CHECK(memcmp(selections[0], selections[1], sizeof(blk_selection) * count) == 0);
    const blk_document_info infos[2] = {desk_info(a), desk_info(b)};
    TEST_CHECK(infos[0].can_undo == infos[1].can_undo);
    TEST_CHECK(infos[0].can_redo == infos[1].can_redo);
}

static void test_alone_it_is_the_same_editor(void) {
    test_random random = {.state = 11};
    for (uint32_t session = 0; session < 40; session += 1) {
        desk alone;
        desk shared;
        desk_open(&alone, start_text, 0);
        desk_open(&shared, start_text, 5);
        const uint32_t steps = 20U + (test_random_next(&random) % 150U);
        for (uint32_t step = 0; step < steps; step += 1) {
            const blk_editor_command command = command_random(&random, &alone);
            const blk_result result = blk_editor_do(alone.editor, &command, NULL);
            TEST_CHECK(blk_editor_do(shared.editor, &command, NULL) == result);
            desks_are_equal(&alone, &shared);
        }
        // Every step of undo, and all of them again.
        const uint32_t kinds[2] = {BLK_DO_UNDO, BLK_DO_REDO};
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            const blk_editor_command command = {.size = sizeof(command), .kind = kinds[turn]};
            blk_result result = BLK_OK;
            while (result == BLK_OK) {
                result = blk_editor_do(alone.editor, &command, NULL);
                TEST_CHECK(blk_editor_do(shared.editor, &command, NULL) == result);
                desks_are_equal(&alone, &shared);
            }
            TEST_CHECK(result == BLK_NOTHING_TO_DO);
        }
        desk_close(&alone);
        desk_close(&shared);
    }
}

// With others -------------------------------------------------------------------------------------

static void desk_gets(desk *to, const desk *from) {
    uint8_t message[4096];
    uint64_t size = 0;
    while (blk_together_send(from->together, message, sizeof(message), &size) == BLK_OK) {
        const blk_result result = blk_together_receive(to->together, message, size, 0);
        TEST_CHECK(result == BLK_OK);
    }
    // While a sequence is open it is busy, and what came waits.
    const blk_result result = blk_together_step(to->together, 0, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_BUSY);
}

static void selections_are_good(const desk *self) {
    static uint8_t text[TEXT_MAX];
    const uint32_t size = desk_text(self, text);
    blk_selection selections[SELECTIONS_MAX];
    const uint32_t count = blk_editor_selections(self->editor, selections, SELECTIONS_MAX);
    TEST_CHECK(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t anchor = (uint32_t)selections[index].anchor;
        const uint32_t cursor = (uint32_t)selections[index].cursor;
        TEST_CHECK(anchor <= size && letter_start(text, size, anchor) == anchor);
        TEST_CHECK(cursor <= size && letter_start(text, size, cursor) == cursor);
    }
}

// What an editor has open while others write: a snippet, linked names, a composition.
static void desk_opens_something(desk *self, test_random *random) {
    const uint32_t what = test_random_next(random) % 8U;
    blk_editor_command command = {.size = sizeof(command)};
    if (what == 0) {
        const char *loop = "for ${1:name} in ${2:all} { $1 $0 }";
        const blk_snippet snippet = {.size = sizeof(snippet),
            .flags = BLK_SNIPPET_WITHOUT_TOKENS,
            .text = {.text = (const uint8_t *)loop, .text_bytes = strlen(loop)}};
        (void)blk_editor_snippet(self->editor, &snippet, NULL);
    } else if (what == 1) {
        command.kind = BLK_DO_SNIPPET_NEXT;
        (void)blk_editor_do(self->editor, &command, NULL);
    } else if (what == 2) {
        blk_selection main_one = {.anchor = 0};
        (void)blk_editor_selections(self->editor, &main_one, 1);
        const blk_range ranges[2] = {
            {.start = main_one.cursor, .end = main_one.cursor}, {.start = 0, .end = 0}};
        (void)blk_editor_link(self->editor, ranges, 2, NULL, NULL);
    } else if (what < 6) {
        const uint32_t kinds[3] = {BLK_DO_COMPOSE_START, BLK_DO_COMPOSE, BLK_DO_COMPOSE_END};
        command.kind = kinds[what - 3U];
        command.flags = BLK_HOW_WITHOUT_TOKENS;
        command.text = (const uint8_t *)"n\xC3\xA9";
        command.text_bytes = what == 4 ? 3 : 0;
        command.units_before = what == 4 ? test_random_next(random) % 3U : 0;
        (void)blk_editor_do(self->editor, &command, NULL);
    }
}

static void test_others_write_at_any_moment(void) {
    test_random random = {.state = 12};
    for (uint32_t session = 0; session < 60; session += 1) {
        desk desks[2];
        desk_open(&desks[0], start_text, 5);
        desk_open(&desks[1], "", 9);
        desk_gets(&desks[1], &desks[0]);
        for (uint32_t step = 0; step < 150; step += 1) {
            desk *self = &desks[test_random_next(&random) % 2U];
            desk *other = self == &desks[0] ? &desks[1] : &desks[0];
            const uint32_t what = test_random_next(&random) % 6U;
            if (what == 0) desk_opens_something(self, &random);
            if (what == 1) desk_gets(self, other);
            if (what > 1) {
                const blk_editor_command command = command_random(&random, self);
                (void)blk_editor_do(self->editor, &command, NULL);
            }
            selections_are_good(self);
        }
        const blk_editor_command end = {
            .size = sizeof(end), .kind = BLK_DO_COMPOSE_END, .flags = BLK_HOW_WITHOUT_TOKENS};
        for (uint32_t index = 0; index < 2; index += 1) {
            (void)blk_editor_do(desks[index].editor, &end, NULL);
        }
        desk_gets(&desks[0], &desks[1]);
        desk_gets(&desks[1], &desks[0]);
        static uint8_t texts[2][TEXT_MAX];
        const uint32_t size = desk_text(&desks[0], texts[0]);
        TEST_CHECK(desk_text(&desks[1], texts[1]) == size);
        TEST_CHECK(memcmp(texts[0], texts[1], size) == 0);
        desk_close(&desks[0]);
        desk_close(&desks[1]);
    }
}

// A word is one step of undo also when somebody writes in the middle of it, and only it goes.
static void test_a_word_is_one_step(void) {
    desk desks[2];
    desk_open(&desks[0], "....", 5);
    desk_open(&desks[1], "", 9);
    desk_gets(&desks[1], &desks[0]);
    const char *word = "word";
    for (uint32_t index = 0; index < 4; index += 1) {
        const blk_editor_command mine = {.size = sizeof(mine),
            .kind = BLK_DO_TYPE,
            .flags = BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS,
            .text = (const uint8_t *)&word[index],
            .text_bytes = 1};
        TEST_CHECK(blk_editor_do(desks[0].editor, &mine, NULL) == BLK_OK);
        desk_gets(&desks[1], &desks[0]);
        const blk_edit edit = {.start = 1, .end = 1, .text = (const uint8_t *)"X", .text_bytes = 1};
        const blk_command theirs = {.size = sizeof(theirs), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(desks[1].document, &theirs, NULL) == BLK_OK);
        desk_gets(&desks[0], &desks[1]);
    }
    uint8_t text[TEXT_MAX];
    TEST_CHECK(desk_text(&desks[0], text) == 12);
    TEST_CHECK(memcmp(text, "wXXXXord....", 12) == 0);
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(desks[0].editor, &undo, NULL) == BLK_OK);
    TEST_CHECK(desk_text(&desks[0], text) == 8);
    TEST_CHECK(memcmp(text, "XXXX....", 8) == 0);
    TEST_CHECK(blk_editor_do(desks[0].editor, &undo, NULL) == BLK_NOTHING_TO_DO);
    const blk_editor_command redo = {.size = sizeof(redo), .kind = BLK_DO_REDO};
    TEST_CHECK(blk_editor_do(desks[0].editor, &redo, NULL) == BLK_OK);
    TEST_CHECK(desk_text(&desks[0], text) == 12);
    TEST_CHECK(memcmp(text, "wXXXXord....", 12) == 0);
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_a_word_is_one_step),
        TEST_CASE(test_alone_it_is_the_same_editor),
        TEST_CASE(test_others_write_at_any_moment),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
