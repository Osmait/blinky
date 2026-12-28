#include "together/editors.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "together/desk.h"
#include "together/steps.h"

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
    // And how it ends its lines: the file is another one.
    hash = (hash ^ desk_info(&self->desks[index]).newline) * UINT64_C(0x100000001B3);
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
    TEST_CHECK(desk_info(a).newline == desk_info(b).newline);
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
    const uint32_t luck = next(self);
    const uint32_t what = luck % 8U;
    if (luck >= 248U) {
        // How the lines end, which is of both and has its own step of undo.
        const uint32_t newline = 1U - desk_info(one).newline;
        TEST_CHECK(blk_document_newline_set(one->document, newline, 0, NULL) != BLK_INVALID);
    } else if (what == 0) {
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

// A selection and its letters
// ----------------------------------------------------------------------

// Each letter from `a` to `z` is once in the text, or not any more. What others write are numbers.
typedef struct letters_there {
    uint32_t before; // The ones before the selection, one bit for each.
    uint32_t inside;
} letters_there;

static bool is_letter(uint8_t byte) {
    return byte >= 'a' && byte <= 'z';
}

static uint32_t letter_bit(uint8_t byte) {
    const uint32_t at = (uint32_t)byte - 'a';
    return at < 26U ? 1U << at : 0;
}

static letters_there letters_of(const uint8_t *text, uint32_t size, uint32_t first, uint32_t last) {
    letters_there there = {.before = 0};
    TEST_CHECK(first <= last && last <= size);
    for (uint32_t at = 0; at < last; at += 1) {
        if (at < first) there.before |= letter_bit(text[at]);
        if (at >= first) there.inside |= letter_bit(text[at]);
    }
    return there;
}

// The letters that a selection has, and its ends, are the ones of before that are still there.
// What others wrote beside it is not in it.
static void selection_has(const uint8_t *text, uint32_t size, blk_selection now, letters_there old,
    const uint8_t ends[2]) {
    const uint32_t alive = letters_of(text, size, 0, size).inside;
    const uint32_t first = (uint32_t)(now.anchor < now.cursor ? now.anchor : now.cursor);
    const uint32_t last = (uint32_t)(now.anchor < now.cursor ? now.cursor : now.anchor);
    const letters_there there = letters_of(text, size, first, last);
    TEST_CHECK(there.before == (old.before & alive));
    TEST_CHECK(there.inside == (old.inside & alive));
    if ((alive & letter_bit(ends[0])) != 0) TEST_CHECK(text[first] == ends[0]);
    if ((alive & letter_bit(ends[1])) != 0) TEST_CHECK(text[last - 1U] == ends[1]);
}

static void somebody_writes(editors *self, const desk *one) {
    const uint32_t size = (uint32_t)blk_text_end(blk_document_text(one->document)).byte;
    const uint32_t start = next(self) % (size + 1U);
    const uint32_t gone = next(self) % 2U == 0 ? 0 : next(self) % 6U;
    const blk_edit edit = {.start = start,
        .end = start + gone < size ? start + gone : size,
        .text = (const uint8_t *)"0123",
        .text_bytes = next(self) % 4U};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(one->document, &command, NULL) == BLK_OK);
}

// One selects, others write, and the selection has the letters of before that are still there. Its
// first letter is still at its start, and the last one at its end, unless somebody took them out.
// The others see the same.
// False if there is not much to select.
static bool letters_step(editors *self, const desk *one, const desk *other) {
    static uint8_t text[DESK_TEXT_MAX];
    uint32_t size = desk_text(one, text);
    uint32_t first = next(self) % (size + 1U);
    uint32_t last = first + (next(self) % 8U);
    if (last > size) last = size;
    while (first < last && !is_letter(text[first])) first += 1;
    while (first < last && !is_letter(text[last - 1U])) last -= 1;
    const bool is_forward = next(self) % 2U == 0;
    const blk_selection wanted = {
        .anchor = is_forward ? first : last, .cursor = is_forward ? last : first};
    TEST_CHECK(blk_editor_select(one->editor, &wanted, 1, NULL) == BLK_OK);
    const letters_there old = letters_of(text, size, first, last);
    const uint8_t ends[2] = {first < last ? text[first] : 0, first < last ? text[last - 1U] : 0};
    const uint8_t left = first > 0 ? text[first - 1U] : 0;
    desk_shows(one, other);
    const uint32_t edits = 1U + (next(self) % 4U);
    for (uint32_t edit = 0; edit < edits; edit += 1) somebody_writes(self, other);
    TEST_CHECK(desk_gets(one, other));

    size = desk_text(one, text);
    const uint32_t alive = letters_of(text, size, 0, size).inside;
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(one->editor, &now, 1) == 1);
    const bool is_empty = now.anchor == now.cursor;
    TEST_CHECK(is_empty || ((now.anchor < now.cursor) == is_forward && old.inside != 0));
    selection_has(text, size, now, old, ends);
    const blk_selection seen = desk_sees(other);
    selection_has(text, size, seen, old, ends);
    // A cursor is where its letter of before is. If somebody took that one out, what they wrote
    // there may be at the other side of it.
    if (first == last && (first == 0 || (alive & letter_bit(left)) != 0)) {
        TEST_CHECK(seen.anchor == now.anchor && seen.cursor == now.cursor);
    }
    return size < DESK_TEXT_MAX / 2U && alive != 0;
}

static void letters_run(editors *self) {
    desk_open(&self->desks[0], "abcdefghijklmnopqrstuvwxyz", 5);
    desk_open(&self->desks[1], "", 9);
    TEST_CHECK(desk_gets(&self->desks[1], &self->desks[0]));
    bool goes_on = true;
    while (goes_on && self->at < self->size) {
        goes_on = letters_step(self, &self->desks[0], &self->desks[1]);
    }
    texts_are_equal(&self->desks[0], &self->desks[1]);
    desk_close(&self->desks[0]);
    desk_close(&self->desks[1]);
}

// What undo gives back ----------------------------------------------------------------------------

#define MARKS_MAX 10U
#define LETTERS_NEW 26U
#define MARK_ANY 255U

// A digit that the other person wrote between a new text of the first one and the letter that was
// after it when it was written, or the end of the text. That letter is still the next one when all
// of it is undone, so what the new text replaced comes back before the digit.
typedef struct undone_marks {
    uint8_t next[MARKS_MAX]; // The letter, zero for the end, or MARK_ANY.
    uint32_t count;
    uint8_t after[LETTERS_NEW]; // What was after each new text, by its last letter. The same.
    uint32_t letters;           // The new ones, from `A` on. None is twice.
} undone_marks;

static bool is_new_text(uint8_t byte) {
    return byte >= 'A' && byte <= 'Z';
}

static void undone_writes(const desk *one, uint32_t start, uint32_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const blk_result result = blk_document_edit(one->document, &command, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
}

// Replaces, deletes or writes, and never takes out a digit.
static void undone_step(editors *self, const desk *one, undone_marks *marks) {
    static uint8_t text[DESK_TEXT_MAX];
    const uint32_t size = desk_text(one, text);
    const uint32_t start = next(self) % (size + 1U);
    const uint32_t wanted = next(self) % 5U;
    uint32_t end = start;
    while (end < size && end - start < wanted && (is_letter(text[end]) || is_new_text(text[end]))) {
        end += 1;
    }
    char word[4] = "";
    const uint32_t letters = next(self) % 4U;
    for (uint32_t at = 0; at < letters && marks->letters < LETTERS_NEW; at += 1) {
        word[at] = (char)('A' + marks->letters);
        const uint8_t after = end < size ? text[end] : 0;
        // It was never next to any but the last one.
        if (at > 0) marks->after[marks->letters - 1U] = MARK_ANY;
        marks->after[marks->letters] = after == 0 || is_letter(after) ? after : MARK_ANY;
        marks->letters += 1;
    }
    undone_writes(one, start, end, word);
}

static void undone_mark(editors *self, const desk *other, undone_marks *marks) {
    static uint8_t text[DESK_TEXT_MAX];
    if (marks->count == MARKS_MAX) return;
    const uint32_t size = desk_text(other, text);
    // Often just after a new text, which is what it is about.
    uint32_t start = next(self) % (size + 1U);
    for (uint32_t turn = 0; turn < size && next(self) % 4U != 0; turn += 1) {
        if (start > 0 && is_new_text(text[start - 1U])) break;
        start = start < size ? start + 1U : 0;
    }
    uint8_t wanted = MARK_ANY;
    if (start > 0 && is_new_text(text[start - 1U])) {
        wanted = marks->after[text[start - 1U] - 'A'];
        if (wanted != (start < size ? text[start] : 0)) wanted = MARK_ANY;
    }
    const char digit[2] = {(char)('0' + marks->count), '\0'};
    marks->next[marks->count] = wanted;
    marks->count += 1;
    undone_writes(other, start, start, digit);
}

static void undone_run(editors *self) {
    static const char start[] = "abcdefghijkl";
    static uint8_t text[DESK_TEXT_MAX];
    undone_marks marks = {.count = 0};
    desk *desks = self->desks;
    desk_open(&desks[0], start, 5);
    desk_open(&desks[1], "", 9);
    TEST_CHECK(desk_gets(&desks[1], &desks[0]));
    while (self->at < self->size && marks.count < MARKS_MAX) {
        const uint32_t many = 1U + (next(self) % 3U);
        for (uint32_t step = 0; step < many; step += 1) undone_step(self, &desks[0], &marks);
        if (next(self) % 4U == 0) (void)blk_document_undo(desks[0].document, NULL);
        if (next(self) % 4U != 0) TEST_CHECK(desk_gets(&desks[1], &desks[0]));
        undone_mark(self, &desks[1], &marks);
        if (next(self) % 4U != 0) TEST_CHECK(desk_gets(&desks[0], &desks[1]));
    }
    TEST_CHECK(desk_gets(&desks[0], &desks[1]));
    while (desk_info(&desks[0]).can_undo != 0) {
        TEST_CHECK(blk_document_undo(desks[0].document, NULL) == BLK_OK);
    }
    TEST_CHECK(desk_gets(&desks[1], &desks[0]));
    texts_are_equal(&desks[0], &desks[1]);
    const uint32_t size = desk_text(&desks[0], text);
    TEST_CHECK(size == marks.count + strlen(start));
    uint8_t after = 0; // The first letter after a place.
    for (uint32_t at = size; at > 0; at -= 1) {
        const uint8_t byte = text[at - 1U];
        if (is_letter(byte)) {
            after = byte;
            continue;
        }
        const uint32_t mark = (uint32_t)byte - '0';
        TEST_CHECK(mark < MARKS_MAX);
        const uint8_t wanted = marks.next[mark];
        TEST_CHECK(wanted == MARK_ANY || wanted == after);
    }
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

static void editing_run(editors *self) {
    static const char start[] = "one two(three) four\n    five \xC3\xA9 six\n\n<b>seven</b>\nlast";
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
}

void editors_run(const uint8_t *data, uint32_t size) {
    editors *self = calloc(1, sizeof(*self));
    TEST_CHECK(self != NULL);
    self->data = data;
    self->size = size;
    const uint32_t kind = next(self) % 6U;
    if (kind == 0) {
        letters_run(self);
    } else if (kind == 1) {
        undone_run(self);
    } else if (kind == 2) {
        steps_run(&self->data[self->at], self->size - self->at);
    } else {
        editing_run(self);
    }
    free(self);
}
