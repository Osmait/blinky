#include "together/editors.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "together/desk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define DESKS 2U
#define TEXT_LARGE 4000U   // From here on the text is taken out: many cursors write a lot.
#define CONTENTS_MAX 8192U // Numbers of the text that are looked at.

typedef struct editors {
    const uint8_t *data;
    uint32_t size;
    uint32_t at;
    desk desks[DESKS];
    uint64_t texts[DESKS][CONTENTS_MAX]; // What each number of the text was. Zero is not known.
} editors;

static uint32_t next(editors *self) {
    if (self->at >= self->size) return 0;
    self->at += 1;
    return self->data[self->at - 1U];
}

// A number that may be larger than a byte: a place.
static uint32_t next_wide(editors *self) {
    const uint32_t high = next(self);
    return (high << 8U) | next(self);
}

// Checks -----------------------------------------------------------------------------------------

// "The same number means the same text."
static void content_check(editors *self, uint32_t index) {
    static uint8_t text[DESK_TEXT_MAX];
    const uint32_t size = desk_text(&self->desks[index], text);
    const uint32_t content = desk_info(&self->desks[index]).content;
    uint64_t hash = UINT64_C(0xCBF29CE484222325);
    for (uint32_t at = 0; at < size; at += 1) {
        hash = (hash ^ text[at]) * UINT64_C(0x100000001B3);
    }
    if (hash == 0) hash = 1;
    if (content >= CONTENTS_MAX) return;
    uint64_t *known = &self->texts[index][content];
    if (*known == 0) *known = hash;
    TEST_CHECK(*known == hash);
}

static void selections_check(const desk *self) {
    static uint8_t text[DESK_TEXT_MAX];
    const uint32_t size = desk_text(self, text);
    blk_selection selections[DESK_SELECTIONS_MAX];
    const uint32_t count = blk_editor_selections(self->editor, selections, DESK_SELECTIONS_MAX);
    TEST_CHECK(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t anchor = (uint32_t)selections[index].anchor;
        const uint32_t cursor = (uint32_t)selections[index].cursor;
        TEST_CHECK(anchor <= size && desk_letter_start(text, size, anchor) == anchor);
        TEST_CHECK(cursor <= size && desk_letter_start(text, size, cursor) == cursor);
    }
}

static void texts_are_equal(const desk *a, const desk *b) {
    static uint8_t texts[2][DESK_TEXT_MAX];
    const uint32_t size = desk_text(a, texts[0]);
    TEST_CHECK(desk_text(b, texts[1]) == size);
    TEST_CHECK(memcmp(texts[0], texts[1], size) == 0);
}

// What they do -----------------------------------------------------------------------------------

// What an editor has open while others write: a snippet, linked names, a composition.
static void desk_opens_something(editors *self, const desk *one) {
    const uint32_t what = next(self) % 8U;
    blk_editor_command command = {.size = sizeof(command)};
    if (what == 0) {
        const char *loop = "for ${1:name} in ${2:all} { $1 $0 }";
        const blk_snippet snippet = {.size = sizeof(snippet),
            .flags = BLK_SNIPPET_WITHOUT_TOKENS,
            .text = {.text = (const uint8_t *)loop, .text_bytes = strlen(loop)}};
        (void)blk_editor_snippet(one->editor, &snippet, NULL);
    } else if (what == 1) {
        (void)desk_does(one, BLK_DO_SNIPPET_NEXT);
    } else if (what == 2) {
        blk_selection main_one = {.anchor = 0};
        (void)blk_editor_selections(one->editor, &main_one, 1);
        const blk_range ranges[2] = {
            {.start = main_one.cursor, .end = main_one.cursor}, {.start = 0, .end = 0}};
        (void)blk_editor_link(one->editor, ranges, 2, NULL, NULL);
    } else if (what < 6) {
        const uint32_t kinds[3] = {BLK_DO_COMPOSE_START, BLK_DO_COMPOSE, BLK_DO_COMPOSE_END};
        command.kind = kinds[what - 3U];
        command.flags = BLK_HOW_WITHOUT_TOKENS;
        command.text = (const uint8_t *)"n\xC3\xA9";
        command.text_bytes = what == 4 ? 3 : 0;
        command.units_before = what == 4 ? next(self) % 3U : 0;
        (void)blk_editor_do(one->editor, &command, NULL);
    }
}

static void desk_acts(editors *self, uint32_t index) {
    const desk *one = &self->desks[index];
    const desk *other = &self->desks[(index + 1U) % DESKS];
    if (blk_text_end(blk_document_text(one->document)).byte > TEXT_LARGE) {
        (void)desk_does(one, BLK_DO_SELECT_ALL);
        (void)desk_does(one, BLK_DO_DELETE_LEFT);
    }
    const uint32_t what = next(self) % 8U;
    if (what == 0) {
        desk_opens_something(self, one);
    } else if (what == 1) {
        (void)desk_gets(one, other);
    } else if (what == 2) {
        // It may stop in the middle of what came.
        (void)blk_together_step(one->together, 1U + (next(self) % 8U), NULL);
    } else if (what == 3) {
        // The same as the other one, as two people who see the same error.
        const uint32_t kinds[4] = {
            BLK_DO_DELETE_LINES, BLK_DO_DELETE_LEFT, BLK_DO_UNDO, BLK_DO_REDO};
        const uint32_t kind = kinds[next(self) % 4U];
        (void)desk_does(one, kind);
        (void)desk_does(other, kind);
        content_check(self, (index + 1U) % DESKS);
    } else {
        uint32_t numbers[DESK_NUMBERS] = {next(self), next(self), 0};
        numbers[2] = next_wide(self);
        numbers[3] = next(self);
        numbers[4] = next(self);
        const blk_editor_command command = desk_command(one, numbers);
        (void)blk_editor_do(one->editor, &command, NULL);
    }
    content_check(self, index);
    selections_check(one);
}

// Somebody new gets all of the session, from each one of them.
static void somebody_comes(const desk *from) {
    desk one;
    desk_open(&one, "", 99);
    uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t at = 0;
    uint64_t size = 0;
    while (blk_together_missing(from->together, (blk_piece){.text = NULL}, &at, message,
               sizeof(message), &size) == BLK_OK) {
        TEST_CHECK(blk_together_receive(one.together, message, size, 0) == BLK_OK);
    }
    TEST_CHECK(desk_steps(&one, 0));
    texts_are_equal(&one, from);
    desk_close(&one);
}

void editors_run(const uint8_t *data, uint32_t size) {
    static const char start[] = "one two(three) four\n    five \xC3\xA9 six\n\n<b>seven</b>\nlast";
    editors *self = calloc(1, sizeof(*self));
    TEST_CHECK(self != NULL);
    self->data = data;
    self->size = size;
    desk_open(&self->desks[0], next(self) % 2U == 0 ? "" : start, 5);
    desk_open(&self->desks[1], "", 9);
    TEST_CHECK(desk_gets(&self->desks[1], &self->desks[0]));
    while (self->at < self->size) desk_acts(self, next(self) % DESKS);
    const blk_editor_command end = {
        .size = sizeof(end), .kind = BLK_DO_COMPOSE_END, .flags = BLK_HOW_WITHOUT_TOKENS};
    for (uint32_t index = 0; index < DESKS; index += 1) {
        (void)blk_editor_do(self->desks[index].editor, &end, NULL);
    }
    TEST_CHECK(desk_gets(&self->desks[0], &self->desks[1]));
    TEST_CHECK(desk_gets(&self->desks[1], &self->desks[0]));
    texts_are_equal(&self->desks[0], &self->desks[1]);
    for (uint32_t index = 0; index < DESKS; index += 1) {
        content_check(self, index);
        selections_check(&self->desks[index]);
        somebody_comes(&self->desks[index]);
        desk_close(&self->desks[index]);
    }
    free(self);
}
