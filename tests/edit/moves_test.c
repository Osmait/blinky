#include "edit/moves.h"

#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static bk_spot at(uint32_t line, uint32_t column) {
    return (bk_spot){.line = {line}, .column = column};
}

static bk_cursor cursor_at(uint32_t line, uint32_t column) {
    return bk_cursor_of((bk_selection){.anchor = at(line, column), .place = at(line, column)});
}

static bool is_at(const bk_cursor *cursor, uint32_t line, uint32_t column) {
    return bk_spot_is_same(cursor->place, at(line, column));
}

// Accents, a flag and an emoji: the cursor jumps each grapheme at once.
static void left_and_right_by_graphemes(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(
        &memory, "e\xCC\x81x\xF0\x9F\x87\xA6\xF0\x9F\x87\xB7\n\xF0\x9F\x90\xB6", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 0)), at(0, 3)));
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 4)), at(0, 12)));
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 12)), at(1, 0)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(1, 0)), at(0, 12)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(0, 12)), at(0, 4)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(0, 0)), at(0, 0)));
    // Inside of a grapheme, as Monaco counts from there.
    TEST_CHECK(bk_spot_is_same(bk_moves_right_spot(&moves, at(0, 1)), at(0, 3)));
    TEST_CHECK(bk_spot_is_same(bk_moves_left_spot(&moves, at(0, 1)), at(0, 0)));
    TEST_CHECK(bk_moves_units(&moves, at(0, 12)) == 7);
    TEST_CHECK(bk_moves_column_of_units(&moves, at(1, 0).line, 1) == 0);
    TEST_CHECK(bk_moves_column_of_units(&moves, at(1, 0).line, 9) == 4);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// With sticky tab stops, four spaces of indentation move as one tab.
static void spaces_of_indentation_as_tabs(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "        x  y\n  \t z", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4, .is_sticky_tab_stops = true};
    const bk_cursor start = cursor_at(0, 0);
    const bk_cursor right = bk_moves_right(&moves, &start, false, 1);
    TEST_CHECK(is_at(&right, 0, 4));
    const bk_cursor left = bk_moves_left(&moves, &right, false, 1);
    TEST_CHECK(is_at(&left, 0, 0));
    const bk_cursor middle = cursor_at(0, 9);
    const bk_cursor after = bk_moves_right(&moves, &middle, false, 1);
    TEST_CHECK(is_at(&after, 0, 10));
    const bk_cursor tab = cursor_at(1, 0);
    const bk_cursor over = bk_moves_right(&moves, &tab, false, 1);
    TEST_CHECK(is_at(&over, 1, 3));
    TEST_CHECK(bk_moves_first_text(&moves, (bk_line){1}) == 4);
    TEST_CHECK(bk_moves_last_text(&moves, (bk_line){0}) == 12);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Going down keeps the visible column over a short line and a tab.
static void up_and_down_keep_the_column(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcdef\nab\n\tcdef\n", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const bk_cursor start = cursor_at(0, 5);
    const bk_cursor short_line = bk_moves_down(&moves, &start, false, 1);
    TEST_CHECK(is_at(&short_line, 1, 2));
    TEST_CHECK(short_line.leftover == 3);
    const bk_cursor tab = bk_moves_down(&moves, &short_line, false, 1);
    TEST_CHECK(is_at(&tab, 2, 2));
    const bk_cursor last = bk_moves_down(&moves, &tab, false, 5);
    TEST_CHECK(is_at(&last, 3, 0));
    const bk_cursor first = bk_moves_up(&moves, &last, true, 9);
    TEST_CHECK(is_at(&first, 0, 0));
    TEST_CHECK(bk_cursor_has_selection(&first));
    const bk_cursor end = bk_moves_end(&moves, &start, false, true);
    const bk_cursor below = bk_moves_down(&moves, &end, false, 2);
    TEST_CHECK(is_at(&below, 2, 5));
    const bk_cursor home = bk_moves_home(&moves, &below, false);
    TEST_CHECK(is_at(&home, 2, 1));
    const bk_cursor home_again = bk_moves_home(&moves, &home, false);
    TEST_CHECK(is_at(&home_again, 2, 0));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void blank_lines(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\nb\n \nc\n\nd", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const bk_cursor start = cursor_at(0, 1);
    const bk_cursor blank = bk_moves_blank_after(&moves, &start, false);
    TEST_CHECK(is_at(&blank, 2, 0));
    const bk_cursor next = bk_moves_blank_after(&moves, &blank, false);
    TEST_CHECK(is_at(&next, 4, 0));
    const bk_cursor last = bk_moves_blank_after(&moves, &next, false);
    TEST_CHECK(is_at(&last, 5, 0));
    const bk_cursor back = bk_moves_blank_before(&moves, &last, false);
    TEST_CHECK(is_at(&back, 4, 0));
    const bk_cursor top = bk_moves_blank_before(&moves, &blank, false);
    TEST_CHECK(is_at(&top, 0, 0));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Where a move to a blank line ends, one line at a time.
static uint32_t blank_after_slow(const char *blanks, uint32_t count, uint32_t line, bool is_down) {
    const uint32_t last = is_down ? count - 1U : 0;
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        while (line != last && (blanks[line] == ' ') == (turn == 0)) {
            line = is_down ? line + 1U : line - 1U;
        }
    }
    return line;
}

// The cursors of a command share what they saw, in whatever order they are and go.
static void blank_lines_of_many_cursors(void) {
    test_random random = {.state = 11};
    for (uint32_t turn = 0; turn < 400; turn += 1) {
        app_memory memory = {.allocations = 0};
        char blanks[40];
        char text[81];
        const uint32_t count = 1U + (test_random_next(&random) % 40U);
        const uint32_t blank_in = 1U + (test_random_next(&random) % 12U);
        for (uint32_t line = 0; line < count; line += 1) {
            blanks[line] = test_random_next(&random) % blank_in == 0 ? ' ' : 'a';
            text[(size_t)line * 2U] = blanks[line];
            text[((size_t)line * 2U) + 1U] = line + 1U == count ? '\0' : '\n';
        }
        bk_document *document = app_document(&memory, text, 4096);
        const bk_reader reader = bk_document_reader(document);
        bk_moves_blocks blocks = {.of = {{.first = 0}}};
        const bk_moves moves = {.reader = &reader, .tab_size = 4, .blocks = &blocks};
        for (uint32_t cursor = 0; cursor < 60; cursor += 1) {
            const uint32_t line = test_random_next(&random) % count;
            const bool is_down = test_random_next(&random) % 2U == 0;
            const bk_cursor start = cursor_at(line, 0);
            const bk_cursor moved = is_down ? bk_moves_blank_after(&moves, &start, false)
                                            : bk_moves_blank_before(&moves, &start, false);
            TEST_CHECK(is_at(&moved, blank_after_slow(blanks, count, line, is_down), 0));
        }
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// `Test atomicPosition`: where the cursor goes from each byte of a line, by the stops of its tabs.
// Where Monaco has no stop it moves one letter, and so do we.
static void the_atomic_places_of_monaco(void) {
    static const struct {
        const char *line;
        int32_t left[11];
        int32_t right[11];
    } rows[] = {
        {"        ", {-1, 0, 0, 0, 0, 4, 4, 4, 4}, {4, 4, 4, 4, 8, 8, 8, 8, -1}},
        {" \t", {-1, 0, 0}, {2, 2, -1}},
        {"\t ", {-1, 0, -1}, {1, -1, -1}},
        {" \t ", {-1, 0, 0, -1}, {2, 2, -1, -1}},
        {"        A", {-1, 0, 0, 0, 0, 4, 4, 4, 4, -1}, {4, 4, 4, 4, 8, 8, 8, 8, -1, -1}},
        {"      foo", {-1, 0, 0, 0, 0, -1, -1, -1, -1, -1}, {4, 4, 4, 4, -1, -1, -1, -1, -1, -1}},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, rows[row].line, 4096);
        const bk_reader reader = bk_document_reader(document);
        const bk_moves moves = {.reader = &reader, .tab_size = 4, .is_sticky_tab_stops = true};
        const uint32_t bytes = (uint32_t)strlen(rows[row].line);
        for (uint32_t column = 0; column <= bytes; column += 1) {
            const int32_t left = rows[row].left[column];
            const int32_t right = rows[row].right[column];
            const uint32_t before = column == 0 ? 0U : column - 1U;
            const uint32_t after = column == bytes ? bytes : column + 1U;
            const bk_cursor start = cursor_at(0, column);
            const bk_cursor to_left = bk_moves_left(&moves, &start, false, 1);
            TEST_CHECK(is_at(&to_left, 0, left < 0 ? before : (uint32_t)left));
            const bk_cursor to_right = bk_moves_right(&moves, &start, false, 1);
            TEST_CHECK(is_at(&to_right, 0, right < 0 ? after : (uint32_t)right));
        }
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// `getLineFirstNonWhitespaceColumn` and `getLineLastNonWhitespaceColumn`, which are zero for a
// line of blanks and count from one.
static void where_the_text_of_a_line_is(void) {
    static const uint32_t first[] = {1, 2, 2, 3, 3, 0, 0, 0, 0, 4, 0, 0};
    static const uint32_t last[] = {4, 4, 4, 4, 4, 0, 0, 0, 0, 4, 0, 0};
    app_memory memory = {.allocations = 0};
    bk_document *firsts = app_document(
        &memory, "asd\n asd\n\tasd\n  asd\n\t\tasd\n \n  \n\t\n\t\t\n  \tasd\n\n", 4096);
    bk_document *lasts = app_document(
        &memory, "asd\nasd \nasd\t\nasd  \nasd\t\t\n \n  \n\t\n\t\t\nasd  \t\n\n", 4096);
    const bk_reader first_reader = bk_document_reader(firsts);
    const bk_reader last_reader = bk_document_reader(lasts);
    const bk_moves first_moves = {.reader = &first_reader, .tab_size = 4};
    const bk_moves last_moves = {.reader = &last_reader, .tab_size = 4};
    for (uint32_t line = 0; line < 12; line += 1) {
        const uint32_t first_text = bk_moves_first_text(&first_moves, (bk_line){line});
        TEST_CHECK(first_text == (first[line] == 0 ? UINT32_MAX : first[line] - 1U));
        const uint32_t last_text = bk_moves_last_text(&last_moves, (bk_line){line});
        TEST_CHECK(last_text == (last[line] == 0 ? UINT32_MAX : last[line] - 1U));
    }
    TEST_CHECK(bk_document_destroy(firsts) == BK_OK);
    TEST_CHECK(bk_document_destroy(lasts) == BK_OK);
}

// Who remembers the last line answers the same, also when the lines come in any order.
static void a_line_that_is_remembered(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "uno\n\n  dos\n\ttres \ncuatro", 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_reader_seen seen = {.has_line = false};
    const bk_moves plain = {.reader = &reader, .tab_size = 4};
    const bk_moves moves = {.reader = &reader, .tab_size = 4, .seen = &seen};
    static const uint32_t lines[] = {0, 0, 4, 2, 2, 1, 3, 3, 0, 4};
    for (uint32_t index = 0; index < sizeof(lines) / sizeof(lines[0]); index += 1) {
        const bk_line line = {lines[index]};
        TEST_CHECK(bk_moves_line_bytes(&moves, line) == bk_moves_line_bytes(&plain, line));
        TEST_CHECK(bk_moves_base(&moves, line) == bk_moves_base(&plain, line));
        TEST_CHECK(bk_moves_first_text(&moves, line) == bk_moves_first_text(&plain, line));
        TEST_CHECK(seen.line == line.at);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Blanks that were written a few at a time, so they are in several pieces.
static void blanks_in_many_pieces(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "\n\n\n", 1U << 18U);
    static uint8_t text[8192];
    test_random random = {.state = 9};
    static const char *const texts[] = {" ", "\t", "  ", "\n", "x", " \n\t", "\t\xC3\xB1 "};
    uint32_t bytes = 3;
    for (uint32_t turn = 0; turn < 400; turn += 1) {
        const bk_reader before = bk_document_reader(document);
        uint32_t place = test_random_next(&random) % (bytes + 1U);
        if (!bk_reader_is_place(&before, place)) place -= 1;
        // Mostly blanks, so that some lines have many of them.
        const uint32_t kinds = turn % 3U == 0 ? 7U : 3U;
        app_edit(document, place, place, texts[test_random_next(&random) % kinds]);
        const bk_reader reader = bk_document_reader(document);
        bytes = (uint32_t)bk_reader_copy(&reader, (bk_byte){0}, text, sizeof(text));
        bk_reader_seen seen = {.has_line = false};
        const bk_moves plain = {.reader = &reader, .tab_size = 4};
        const bk_moves moves = {.reader = &reader, .tab_size = 4, .seen = &seen};
        uint32_t start = 0;
        for (uint32_t line = 0; line < bk_moves_line_count(&plain); line += 1) {
            uint32_t end = start;
            while (end < bytes && text[end] != '\n') end += 1;
            uint32_t first = start;
            while (first < end && (text[first] == ' ' || text[first] == '\t')) first += 1;
            const uint32_t wanted = first == end ? UINT32_MAX : first - start;
            TEST_CHECK(bk_moves_first_text(&plain, (bk_line){line}) == wanted);
            TEST_CHECK(bk_moves_first_text(&moves, (bk_line){line}) == wanted);
            start = end + 1U;
        }
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(left_and_right_by_graphemes),
        TEST_CASE(spaces_of_indentation_as_tabs),
        TEST_CASE(up_and_down_keep_the_column),
        TEST_CASE(blank_lines),
        TEST_CASE(blank_lines_of_many_cursors),
        TEST_CASE(the_atomic_places_of_monaco),
        TEST_CASE(where_the_text_of_a_line_is),
        TEST_CASE(a_line_that_is_remembered),
        TEST_CASE(blanks_in_many_pieces),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
