// A screen reader that is not there: with only `blinky.h`, it hears what an app can tell the
// system after each command. It has its own copy of the text, that only the changes keep up to
// date, so if one of them is wrong or missing, it hears something else than what is written.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "api/view_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 8192U
#define SPEECH_MAX 32768U
#define CHANGES_MAX 256U
#define PAGE_ROWS 10U

typedef struct reader {
    view_world world;
    char known[TEXT_MAX]; // What it believes that the text is.
    uint64_t known_bytes;
    blk_reader_page page; // The last one.
    char speech[SPEECH_MAX];
    uint64_t speech_bytes;
} reader;

static reader self;

static uint64_t text_read(const blk_text *text, uint64_t from, uint64_t to, char *room) {
    uint64_t copied = 0;
    TEST_CHECK(from <= to && to - from < TEXT_MAX);
    TEST_CHECK(blk_text_read(text, from, (uint8_t *)room, to - from, &copied) == BLK_OK);
    TEST_CHECK(copied == to - from);
    room[copied] = 0;
    return copied;
}

static void say(const char *words, const char *text, uint64_t bytes) {
    const uint64_t room = SPEECH_MAX - self.speech_bytes;
    TEST_CHECK(bytes < TEXT_MAX);
    const int written = snprintf(
        &self.speech[self.speech_bytes], (size_t)room, "%s%.*s|", words, (int)bytes, text);
    TEST_CHECK(written > 0 && (uint64_t)written < room);
    self.speech_bytes += (uint64_t)written;
}

// Each change, in its order. What one adds may change again in the next ones, so it only marks the
// letters that it does not know, and at the end they are the ones of the text at the same places.
static void changes_hear(void) {
    static blk_change changes[CHANGES_MAX];
    static char now[TEXT_MAX];
    static bool is_new[TEXT_MAX];
    const uint32_t count = blk_document_changes(self.world.document, changes, CHANGES_MAX);
    TEST_CHECK(count > 0 && count <= CHANGES_MAX);
    memset(is_new, 0, sizeof(is_new));
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t start = changes[index].start.byte;
        const uint64_t end = changes[index].end_old.byte;
        TEST_CHECK(start <= end && end <= self.known_bytes);
        TEST_CHECK(changes[index].end_new.byte >= start);
        const uint64_t added = changes[index].end_new.byte - start;
        const uint64_t rest = self.known_bytes - end;
        TEST_CHECK(start + added + rest < TEXT_MAX);
        // What came and went in the same command was never written for who reads.
        for (uint64_t at = start; at < end; at += 1) {
            uint64_t to = at;
            while (to < end && !is_new[to]) to += 1;
            if (to > at) say("removed ", &self.known[at], to - at);
            at = to;
        }
        memmove(&self.known[start + added], &self.known[end], (size_t)rest);
        memmove(&is_new[start + added], &is_new[end], (size_t)rest);
        memset(&is_new[start], 1, (size_t)added);
        self.known_bytes = start + added + rest;
    }
    const blk_text *text = blk_document_text(self.world.document);
    TEST_CHECK(blk_text_end(text).byte == self.known_bytes);
    (void)text_read(text, 0, self.known_bytes, now);
    for (uint64_t at = 0; at < self.known_bytes; at += 1) {
        uint64_t to = at;
        while (to < self.known_bytes && is_new[to]) to += 1;
        if (to == at) continue;
        memcpy(&self.known[at], &now[at], (size_t)(to - at));
        say("added ", &now[at], to - at);
        at = to;
    }
}

// The copy of the reader is the text, and the page is around the selection.
static void known_check(void) {
    static char real[TEXT_MAX];
    const blk_text *text = blk_document_text(self.world.document);
    TEST_CHECK(text_read(text, 0, blk_text_end(text).byte, real) == self.known_bytes);
    TEST_CHECK(memcmp(real, self.known, (size_t)self.known_bytes) == 0);
    blk_selection main;
    TEST_CHECK(blk_editor_selections(self.world.editor, &main, 1) > 0);
    const blk_reader_page *page = &self.page;
    TEST_CHECK(page->selection.anchor == main.anchor && page->selection.cursor == main.cursor);
    const uint64_t first = main.anchor < main.cursor ? main.anchor : main.cursor;
    const uint64_t last = main.anchor < main.cursor ? main.cursor : main.anchor;
    TEST_CHECK(page->start <= first && page->end >= last && page->end <= self.known_bytes);
    TEST_CHECK(page->skipped_start <= page->skipped_end);
    TEST_CHECK(page->skipped_start >= first && page->skipped_end <= last);
    const bool is_after_break = last == 0 || self.known[last - 1U] == '\n';
    TEST_CHECK((page->is_last_line_empty == 1U) == (last == self.known_bytes && is_after_break));
    TEST_CHECK(page->rows_before < PAGE_ROWS);
}

// What it says when the cursor goes somewhere: the selected text, the line if it is another one, or
// the letter.
static void cursor_hear(uint64_t line_before) {
    const blk_selection *own = &self.page.selection;
    const uint64_t first = own->anchor < own->cursor ? own->anchor : own->cursor;
    const uint64_t last = own->anchor < own->cursor ? own->cursor : own->anchor;
    if (first < last) {
        say("selected ", &self.known[first], self.page.skipped_start - first);
        if (self.page.skipped_start == self.page.skipped_end) return;
        say("and ", &self.known[self.page.skipped_end], last - self.page.skipped_end);
        return;
    }
    blk_place place;
    const blk_text *text = blk_document_text(self.world.document);
    TEST_CHECK(blk_text_place(text, last, &place) == BLK_OK);
    uint64_t start = last;
    uint64_t end = last;
    if (place.line != line_before) {
        while (start > 0 && self.known[start - 1U] != '\n') start -= 1;
        while (end < self.known_bytes && self.known[end] != '\n') end += 1;
        say("line ", &self.known[start], end - start);
        return;
    }
    if (end < self.known_bytes) end += 1;
    while (end < self.known_bytes && ((uint8_t)self.known[end] & 0xC0U) == 0x80U) end += 1;
    say("letter ", &self.known[start], end - start);
}

static uint64_t cursor_line(void) {
    blk_selection main;
    blk_place place;
    TEST_CHECK(blk_editor_selections(self.world.editor, &main, 1) > 0);
    const blk_text *text = blk_document_text(self.world.document);
    TEST_CHECK(blk_text_place(text, main.cursor, &place) == BLK_OK);
    return place.line;
}

// A place of the text, which is not inside of a letter.
static uint64_t place_near(uint32_t number) {
    uint64_t place = number % (self.known_bytes + 1U);
    while (place > 0 && ((uint8_t)self.known[place] & 0xC0U) == 0x80U) place -= 1;
    return place;
}

static void reader_open(const char *text, const blk_view_settings *settings) {
    self = (reader){.page = {.size = sizeof(blk_reader_page)}};
    view_world_open(&self.world, text, settings);
    self.known_bytes = strlen(text);
    TEST_CHECK(self.known_bytes < TEXT_MAX);
    memcpy(self.known, text, (size_t)self.known_bytes);
}

static uint64_t version_now(void) {
    blk_document_info info = {.size = sizeof(info)};
    blk_document_info_get(self.world.document, &info);
    return info.version;
}

// A command, and everything that is heard after it.
static const char *hear(const blk_editor_command *command) {
    self.speech_bytes = 0;
    self.speech[0] = 0;
    const uint64_t line = cursor_line();
    const uint64_t version = version_now();
    const blk_result result = blk_editor_do(self.world.editor, command, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO || result == BLK_INVALID);
    const bool is_edited = version_now() != version;
    if (is_edited) changes_hear();
    TEST_CHECK(blk_view_reader_page(self.world.view, PAGE_ROWS, &self.page) == BLK_OK);
    known_check();
    if (!is_edited) cursor_hear(line);
    return self.speech;
}

static const char *hear_kind(uint32_t kind, uint32_t how, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = how,
        .text = (const uint8_t *)text,
        .text_bytes = text == NULL ? 0 : strlen(text)};
    return hear(&command);
}

static void each_command_is_heard(void) {
    static const struct {
        uint32_t kind;
        uint32_t how;
        const char *text;
        const char *heard;
    } steps[] = {
        {BLK_DO_RIGHT, 0, NULL, "letter n|"},
        {BLK_DO_DOWN, 0, NULL, "line two \xE4\xBD\xA0|"},
        {BLK_DO_END, 0, NULL, "letter \n|"},
        {BLK_DO_LEFT, 0, NULL, "letter \xE4\xBD\xA0|"},
        {BLK_DO_HOME, BLK_HOW_SELECTING, NULL, "selected two |"},
        {BLK_DO_TYPE, BLK_HOW_KEYBOARD, "2", "removed two |added 2|"},
        {BLK_DO_DELETE_RIGHT, 0, NULL, "removed \xE4\xBD\xA0|"},
        {BLK_DO_UNDO, 0, NULL, "added \xE4\xBD\xA0|"},
        {BLK_DO_UNDO, 0, NULL, "removed 2|added two |"},
        {BLK_DO_REDO, 0, NULL, "removed two |added 2|"},
        {BLK_DO_TYPE, BLK_HOW_KEYBOARD, "(", "added (|"},
        {BLK_DO_DOWN, 0, NULL, "line three|"},
        {BLK_DO_TYPE, BLK_HOW_KEYBOARD, "\n", "added \n|"},
        {BLK_DO_MOVE_LINES, 0, NULL, "removed thre\n|added \nthre|"},
        {BLK_DO_DELETE_LINES, 0, NULL, "removed e\n|"},
        {BLK_DO_BOTTOM, 0, NULL, "line |"},
        {BLK_DO_TYPE, BLK_HOW_KEYBOARD, "a(b", "added a(b|"},
        {BLK_DO_SELECT_ALL, 0, NULL, "selected one\n2\xE4\xBD\xA0(\nthre\na(b|"},
        {BLK_DO_CUT, 0, NULL, "removed one\n2\xE4\xBD\xA0(\nthre\na(b|"},
    };
    reader_open("one\ntwo \xE4\xBD\xA0\nthree\n", NULL);
    for (uint32_t index = 0; index < sizeof(steps) / sizeof(steps[0]); index += 1) {
        const char *heard = hear_kind(steps[index].kind, steps[index].how, steps[index].text);
        TEST_CHECK(strcmp(heard, steps[index].heard) == 0);
    }
    view_world_close(&self.world);
}

// Any command, with the whole text checked after each one.
static void sessions(bool is_wrapping, uint64_t seed) {
    static const char *const texts[] = {"a", "\n", "(", "\xE4\xBD\xA0", " ", "b c\nd", "}", "\t"};
    test_random random = {.state = seed};
    blk_view_settings settings = view_world_settings();
    settings.wrap = is_wrapping ? BLK_WRAP_ON : BLK_WRAP_OFF;
    reader_open(view_world_lines(60), &settings);
    for (uint32_t step = 0; step < 1500; step += 1) {
        uint32_t kind = test_random_next(&random) % (BK_API_DO_LAST + 1U);
        if (test_random_next(&random) % 3U == 0) kind = BLK_DO_TYPE;
        // The text has room for them.
        if (self.known_bytes > TEXT_MAX / 2U) kind = BLK_DO_DELETE_LINES;
        const char *text = texts[test_random_next(&random) % 8U];
        uint32_t how = test_random_next(&random) % 4U == 0 ? BLK_HOW_SELECTING : 0U;
        if (kind == BLK_DO_TYPE) how = test_random_next(&random) % 2U == 0 ? BLK_HOW_KEYBOARD : 0U;
        if (kind == BLK_DO_MOVE_LINES && step % 2U == 0) how = BLK_HOW_DOWN;
        const bool has_text = kind == BLK_DO_TYPE || kind == BLK_DO_PASTE;
        const blk_editor_command command = {.size = sizeof(command),
            .kind = kind,
            .flags = how,
            .place = kind == BLK_DO_MOVE_TO ? place_near(test_random_next(&random)) : 0,
            .text = has_text ? (const uint8_t *)text : NULL,
            .text_bytes = has_text ? strlen(text) : 0};
        (void)hear(&command);
    }
    view_world_close(&self.world);
}

static void sessions_are_heard(void) {
    for (uint64_t seed = 0; seed < 8; seed += 1) sessions(seed % 2U == 1U, seed);
}

// The one of `SimplePagedScreenReaderStrategy` with two pages and a gap, and what is refused.
static void the_page_of_a_long_selection(void) {
    reader_open(view_world_lines(45), NULL);
    const blk_selection back = {.anchor = 170, .cursor = 21};
    TEST_CHECK(blk_editor_select(self.world.editor, &back, 1, NULL) == BLK_OK);
    blk_reader_page page = {.size = sizeof(page)};
    TEST_CHECK(blk_view_reader_page(self.world.view, 10, &page) == BLK_OK);
    TEST_CHECK(page.start == 0 && page.end == 179 && page.rows_before == 5);
    TEST_CHECK(page.selection.anchor == 170 && page.selection.cursor == 21);
    TEST_CHECK(page.skipped_start == 40 && page.skipped_end == 160);
    TEST_CHECK(page.is_last_line_empty == 0 && page.reserved == 0);
    TEST_CHECK(blk_view_reader_page(self.world.view, 0, &page) == BLK_INVALID);
    page.size = 0;
    TEST_CHECK(blk_view_reader_page(self.world.view, 10, &page) == BLK_INVALID);
    view_world_close(&self.world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(each_command_is_heard),
        TEST_CASE(sessions_are_heard),
        TEST_CASE(the_page_of_a_long_selection),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
