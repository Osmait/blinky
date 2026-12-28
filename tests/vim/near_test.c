// The reader of a line by pieces against the functions that have the whole line.
#define BLK_UNSTABLE
#include "vim/calls.h"
#include "vim/near.h"
#include "vim/patterns.h"

#include "blinky.h"
#include "blinky_vim.h"

#include "base/utf8.h"
#include "test.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RUNS 24U
#define EDITS 30U
#define TAB_SIZE 8U

/// Letters of each size, marks over others, flags, families, tabs and letters of control.
static struct blk_vim near_vim; // Of the windows that have nothing else.
static const char *const parts[] = {"a", "one two ", "   ", "\t", "\t\t", "\x01", "\x7F",
    "\xC3\xA9", "e\xCC\x81", "\xCC\x81", "\xCC\x81\xCC\x81\xCC\x81\xCC\x81\xCC\x81\xCC\x81",
    "\xE4\xB8\x80", "\xF0\x9F\x98\x80", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7",
    "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8", "\xF0\x9F\x87\xAA",
    "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8\xF0\x9F\x87\xAA",
    "\xE2\x80\x8D", "\xD8\x80", ".", "a.b!? ", "\xE1\x84\x80\xE1\x85\xA1",
    "0123456789012345678901234567890123456789"};

/// The line as it is read at once.
static bk_vim_text near_whole(vim_world *world) {
    static char text[WORLD_DOCUMENT_BYTES];
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    TEST_CHECK(size > 5U);
    TEST_CHECK(memcmp(text, "one\n", 4) == 0);
    return (bk_vim_text){.bytes = (const uint8_t *)text + 4U, .size = size - 5U};
}

/// The letter that a person sees and that has a place, from the start of the line.
static uint32_t near_model_grapheme(bk_vim_text line, uint32_t at) {
    uint32_t start = 0;
    for (uint32_t next = 0; next <= at && next < line.size; next = bk_vim_step_after(line, next)) {
        start = next;
    }
    return start;
}

/// How many columns there are before a letter.
static uint32_t near_model_columns(bk_vim_text line, uint32_t at, uint32_t tab_size) {
    TEST_CHECK(tab_size > 0);
    TEST_CHECK(line.bytes != NULL || line.size == 0);
    uint32_t columns = 0;
    uint32_t next = 0;
    while (next < at && next < line.size) {
        const uint32_t after = bk_vim_step_after(line, next);
        columns += bk_vim_letter_columns(line, next, after, columns, tab_size);
        next = after;
    }
    return at > line.size ? columns + (at - line.size) : columns;
}

/// The letter that has a column, or the last one of the line, or its end.
static uint32_t near_model_at_column(
    bk_vim_text line, uint32_t column, uint32_t tab_size, bool past_end) {
    TEST_CHECK(tab_size > 0);
    uint32_t columns = 0;
    uint32_t last = 0;
    uint32_t next = 0;
    while (next < line.size) {
        const uint32_t after = bk_vim_step_after(line, next);
        columns += bk_vim_letter_columns(line, next, after, columns, tab_size);
        if (columns > column) return next;
        last = next;
        next = after;
    }
    TEST_CHECK(last <= line.size);
    return past_end ? line.size : last;
}

static void near_check_place(bk_vim_near *near, bk_vim_text line, uint32_t at) {
    TEST_CHECK(bk_vim_near_is_blank(near, at) == bk_vim_is_blank_at(line, at));
    TEST_CHECK(bk_vim_near_before(near, at) == bk_vim_step_before(line, at));
    TEST_CHECK(bk_vim_near_after(near, at) == bk_vim_step_after(line, at));
    const uint32_t columns = near_model_columns(line, at, TAB_SIZE);
    TEST_CHECK(bk_vim_near_columns(near, at, TAB_SIZE) == columns);
    if (at == line.size) return;
    TEST_CHECK(bk_vim_near_byte(near, at) == line.bytes[at]);
    TEST_CHECK(bk_vim_near_letter(near, at) == bk_vim_letter_in(line, at));
    TEST_CHECK(bk_vim_near_grapheme(near, at) == near_model_grapheme(line, at));
    TEST_CHECK(bk_vim_near_width(near, at, columns, TAB_SIZE) ==
               bk_vim_letter_columns(line, at, bk_vim_step_after(line, at), columns, TAB_SIZE));
}

static bool near_is_passed(bk_vim_text line, uint32_t at) {
    const uint8_t letter = line.bytes[at];
    return letter < 0x80U && letter != '.' && letter != '!' && letter != '?';
}

/// It goes only over letters of ASCII that are not signs, stops where a letter starts, and does
/// move if the letters beside it are of ASCII too.
static void near_check_pass(bk_vim_near *near, bk_vim_text line, uint32_t at) {
    static const uint8_t signs[3] = {'.', '!', '?'};
    if (at == line.size || near_model_grapheme(line, at) != at) return;
    const uint32_t next = bk_vim_near_pass(near, at, signs, true);
    TEST_CHECK(next >= at && next < line.size);
    TEST_CHECK(near_model_grapheme(line, next) == next);
    for (uint32_t over = at; over < next; over += 1) TEST_CHECK(near_is_passed(line, over));
    const bool goes_on = near_is_passed(line, at) && at + 1U < line.size;
    if (goes_on && line.bytes[at + 1U] < 0x80U) TEST_CHECK(next > at);
    const uint32_t before = bk_vim_near_pass(near, at, signs, false);
    TEST_CHECK(before <= at);
    TEST_CHECK(near_model_grapheme(line, before) == before);
    for (uint32_t over = at; over > before; over -= 1) TEST_CHECK(near_is_passed(line, over));
}

/// Places that go on, go back and jump, each one with the same reader.
static void near_check(const bk_vim_window *window, vim_world *world, test_random *random) {
    const bk_vim_text line = near_whole(world);
    bk_vim_near near = bk_vim_near_open(window, 1);
    TEST_CHECK(near.size == line.size);
    TEST_CHECK(bk_vim_near_blanks(&near) == bk_vim_blanks(line));
    uint32_t at = 0;
    for (; at < line.size; at = bk_vim_near_after(&near, at)) near_check_place(&near, line, at);
    near_check_place(&near, line, at);
    while (at > 0) {
        TEST_CHECK(bk_vim_step_back(line, at) == bk_vim_step_before(line, at));
        at = bk_vim_near_before(&near, at);
        near_check_place(&near, line, at);
    }
    for (uint32_t turn = 0; turn < 50U; turn += 1) {
        const uint32_t place = test_random_next(random) % (line.size + 1U);
        const uint32_t start = bk_vim_near_start(&near, place);
        TEST_CHECK(start == line.size || (line.bytes[start] & 0xC0U) != 0x80U);
        TEST_CHECK(place - start < 4U);
        near_check_place(&near, line, start);
        near_check_pass(&near, line, start);
        for (uint32_t past = 0; past < 2U; past += 1) {
            TEST_CHECK(bk_vim_near_at_column(&near, place, TAB_SIZE, past == 1U) ==
                       near_model_at_column(line, place, TAB_SIZE, past == 1U));
        }
    }
}

/// A line that grows in any place, so that it has many pieces.
static void it_reads_as_the_whole_line(void) {
    test_random random = {.state = 256};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("one\n\n"), 0, (vim_world_size){0});
        bk_vim_buffer buffer = {.document = world.document};
        const bk_vim_window window = {.vim = &near_vim, .buffer = &buffer};
        for (uint32_t edit = 0; edit < EDITS; edit += 1) {
            bk_vim_near near = bk_vim_near_open(&window, 1);
            const uint32_t at = near.start + bk_vim_near_start(&near,
                                                 test_random_next(&random) % (near.size + 1U));
            char text[256] = {0};
            for (uint32_t part = 0; part < 1U + (run % 5U); part += 1) {
                const uint32_t kind = test_random_next(&random) %
                                      (sizeof(parts) / sizeof(parts[0]));
                (void)strncat(text, parts[kind], sizeof(text) - strlen(text) - 1U);
            }
            const blk_edit added = {
                .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
            const blk_command command = {.size = sizeof(command), .edits = &added, .count = 1};
            blk_answer answer = {.size = sizeof(answer)};
            TEST_CHECK(blk_document_edit(world.document, &command, &answer) == BLK_OK);
            if (edit % 6U == 5U) near_check(&window, &world, &random);
        }
        vim_world_close(&world);
    }
}

/// The lines beside the last one that was asked, which need no search, are as in the document.
static void lines_check(const bk_vim_window *window, const vim_world *world, uint32_t row) {
    const blk_text *text = blk_document_text(world->document);
    uint64_t start = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_text_line(text, row, &start, &end) == BLK_OK);
    TEST_CHECK(bk_vim_line_start(window, row) == start);
    TEST_CHECK(bk_vim_line_end(window, row) == end);
    uint8_t top[5] = {0};
    uint8_t wanted[5] = {0};
    uint64_t count = end - start < sizeof(top) ? end - start : sizeof(top);
    TEST_CHECK(bk_vim_line_top(window, row, top, sizeof(top)) == count);
    if (count > 0) TEST_CHECK(blk_text_read(text, start, wanted, count, &count) == BLK_OK);
    TEST_CHECK(memcmp(top, wanted, sizeof(top)) == 0);
}

/// Some text in some place. Sometimes it is longer than what is read to go back.
static void lines_write(const vim_world *world, test_random *random, bool is_long) {
    static const char *const texts[] = {"\n", "\n\n", "one", "one\ntwo", "\xC3\xA9\n",
        "\xE4\xB8\x80", "0123456789012345678901234567890123456789\n"};
    const uint64_t size = blk_text_end(blk_document_text(world->document)).byte;
    uint64_t at = size == 0 ? 0U : test_random_next(random) % size;
    blk_place place = {0};
    while (blk_text_place(blk_document_text(world->document), at, &place) != BLK_OK) at -= 1;
    char text[8192] = {0};
    if (is_long) {
        (void)memset(text, 'x', 5000);
    } else {
        const uint32_t kind = test_random_next(random) % (sizeof(texts) / sizeof(texts[0]));
        test_text_add(text, sizeof(text), texts[kind]);
    }
    const blk_edit added = {
        .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &added, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
}

static void the_lines_beside_are_right(void) {
    test_random random = {.state = 246};
    vim_world world;
    vim_world_open(&world, vim_piece(""), 0, (vim_world_size){0});
    bk_vim_buffer buffer = {.document = world.document};
    const bk_vim_window window = {.vim = &near_vim, .buffer = &buffer};
    for (uint32_t run = 0; run < 500; run += 1) {
        lines_write(&world, &random, run % 40U == 39U);
        const uint32_t rows = bk_vim_rows(&window);
        uint32_t row = test_random_next(&random) % rows;
        for (uint32_t step = 0; step < 40U; step += 1) {
            const bool is_down = (run + (step / 15U)) % 2U == 0;
            lines_check(&window, &world, row);
            if (is_down && row + 1U < rows) row += 1;
            if (!is_down && row > 0) row -= 1;
        }
    }
    vim_world_close(&world);
}

/// The document may move its letters when it is asked for room, and its version is the same. Then
/// something else is where they were. The app may ask between two calls, and Vim inside of one.
static void the_letters_may_move_without_an_edit(void) {
    static uint8_t others[64];
    (void)memset(others, 'x', sizeof(others));
    vim_world world;
    vim_world_open(&world, vim_piece("one\ntwo\nthree\nfour\nfive\nsix\n"), 0, (vim_world_size){0});
    bk_vim_line_found *last = &world.vim->buffers[0].line_found;
    for (uint32_t row = 1; row < 5; row += 1) {
        for (uint32_t way = 0; way < 4; way += 1) {
            const bk_vim_window *window = bk_vim_call_window(world.vim, world.window);
            lines_check(window, &world, row - 1U);
            lines_check(window, &world, row);
            TEST_CHECK(last->row == row && last->letters_end > last->end);
            last->letters = others;
            if (way == 0) (void)bk_vim_call_window(world.vim, world.window);
            if (way == 1) TEST_CHECK(vim_world_keys(&world, "gg") == BLK_OK);
            if (way == 2) TEST_CHECK(vim_world_keys(&world, "G") == BLK_OK);
            if (way == 3) TEST_CHECK(vim_world_keys(&world, "ggjj") == BLK_OK);
            lines_check(window, &world, row + 1U);
            TEST_CHECK(last->letters != others);
        }
    }
    vim_world_close(&world);
}

#define KINDS_LETTERS 64U
#define KINDS_TEXT 8192U

/// Two letters of each kind, some of no word, and blanks.
static uint32_t kinds_letters(uint32_t letters[KINDS_LETTERS]) {
    static const uint32_t usual[] = {'a', '_', '7', 0xE9U, 0x3B1U, '.', ' ', 0x3001U, 0x300CU};
    uint32_t count = 0;
    for (uint32_t index = 0; index < sizeof(usual) / sizeof(usual[0]); index += 1) {
        letters[count++] = usual[index];
    }
    const bk_vim_keywords keywords = bk_vim_keywords_usual();
    const uint32_t scripts = count;
    for (uint32_t letter = 0x100U; letter <= 0x10FFFFU; letter += 1) {
        const uint32_t kind = bk_vim_letter_kind(&keywords, letter, false);
        if (kind <= 2U || (letter >= 0xD800U && letter <= 0xDFFFU)) continue;
        uint32_t at = scripts; // The first one of a kind, and the last one.
        while (at < count && bk_vim_letter_kind(&keywords, letters[at], false) != kind) at += 2;
        if (at == count) {
            TEST_CHECK(count + 2U <= KINDS_LETTERS);
            letters[at] = letter;
            count += 2;
        }
        letters[at + 1U] = letter;
    }
    TEST_CHECK(count >= 20U); // There are eight kinds of scripts.
    return count;
}

/// What is a blank for `w` is one for `W` too, and nothing else is.
static void a_blank_is_one_for_both_words(void) {
    const bk_vim_keywords keywords = bk_vim_keywords_usual();
    uint32_t blanks = 0;
    for (uint32_t letter = 0; letter <= 0x10FFFFU; letter += 1) {
        const bool is_blank = bk_vim_letter_kind(&keywords, letter, false) == 0;
        TEST_CHECK(bk_vim_letter_kind(&keywords, letter, true) == (is_blank ? 0U : 1U));
        blanks += is_blank;
    }
    TEST_CHECK(blanks >= 20U);
}

static uint32_t kinds_add(char *text, uint32_t size, uint32_t letter) {
    uint8_t bytes[4];
    const uint32_t count = bk_utf8_write(letter, bytes);
    TEST_CHECK(size + count < KINDS_TEXT);
    memcpy(text + size, bytes, count);
    text[size + count] = 0;
    return size + count;
}

static uint32_t kinds_at(const char *text, uint32_t at) {
    const bk_vim_keywords usual = bk_vim_keywords_usual();
    return bk_vim_letter_kind(&usual, bk_utf8_point((const uint8_t *)text + at), false);
}

/// The text with a sign where each word starts, or ends.
static void kinds_model(const char *text, bool is_start, char *marked) {
    uint32_t size = 0;
    uint32_t before = 0; // As a blank.
    for (uint32_t at = 0; text[at] != 0;) {
        const uint32_t letter = bk_utf8_point((const uint8_t *)text + at);
        const uint32_t kind = letter == '\n' ? 0U : kinds_at(text, at);
        const uint32_t word = is_start ? kind : before;
        if (kind != before && word >= 2U) size = kinds_add(marked, size, '|');
        size = kinds_add(marked, size, letter);
        before = kind;
        at += bk_utf8_point_bytes(letter);
    }
    if (!is_start && before >= 2U) (void)kinds_add(marked, size, '|');
}

/// `\<` and `\>` in each pair of letters.
static void a_word_ends_where_the_kind_changes(void) {
    static char text[KINDS_TEXT];
    static char marked[KINDS_TEXT];
    static char after[WORLD_DOCUMENT_BYTES + 1U];
    uint32_t letters[KINDS_LETTERS];
    const uint32_t count = kinds_letters(letters);
    uint32_t size = 0;
    for (uint32_t index = 0; index < count * count; index += 1) {
        if (index > 0) size = kinds_add(text, size, '\n');
        size = kinds_add(text, size, letters[index / count]);
        size = kinds_add(text, size, letters[index % count]);
        size = kinds_add(text, size, '.'); // `:s` skips an empty match at the end of a line.
    }
    for (uint32_t index = 0; index < 4; index += 1) { // Also with `\c`, which changes none.
        static const char *const keys[] = {
            ":%s/\\>/|/g<CR>", ":%s/\\<lt>/|/g<CR>", ":%s/\\c\\>/|/g<CR>", ":%s/\\c\\<lt>/|/g<CR>"};
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        (void)vim_world_text(&world, after, sizeof(after));
        kinds_model(text, index % 2U == 1U, marked);
        for (uint32_t at = 0; at <= strlen(marked); at += 1) {
            if (after[at] == marked[at]) continue;
            (void)fprintf(stderr, "%s: [%.24s] and not [%.24s]\n", keys[index],
                after + (at < 8 ? 0 : at - 8U), marked + (at < 8 ? 0 : at - 8U));
            break;
        }
        TEST_CHECK(strcmp(after, marked) == 0);
        vim_world_close(&world);
    }
}

#define BORDERS_WORDS 20U

/// A pattern of many whole words, and what it takes: each border is a few bytes, whatever Unicode
/// has.
static void a_pattern_may_have_many_borders(void) {
    static char keys[1024];
    static char text[1024];
    static char after[WORLD_DOCUMENT_BYTES + 1U];
    static uint8_t memory[4096];
    for (uint32_t count = 1; count <= BORDERS_WORDS; count += 1) {
        size_t size = 0;
        text[0] = 0;
        for (uint32_t word = 0; word < count; word += 1) {
            (void)snprintf(keys + size, sizeof(keys) - size, "%s\\<lt>w%u\\>",
                word == 0 ? ":s/" : "\\|", word);
            size = strlen(keys);
            (void)snprintf(text + strlen(text), sizeof(text) - strlen(text), "w%u ", word);
        }
        (void)snprintf(keys + size, sizeof(keys) - size, "/X/g<CR>");
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        (void)vim_world_text(&world, after, sizeof(after));
        TEST_CHECK(strlen(after) == (size_t)count * 2U);
        for (uint32_t word = 0; word < count; word += 1)
            TEST_CHECK(after[(size_t)word * 2U] == 'X');
        vim_world_close(&world);
    }
    const bk_vim_keywords keywords = bk_vim_keywords_usual();
    const bk_vim_pattern_how how = {.keywords = &keywords, .is_magic = true};
    bk_vim_scratch scratch = {.bytes = memory, .size = sizeof(memory)};
    TEST_CHECK(bk_vim_pattern_read(&scratch, BK_VIM_TEXT("\\<"), &how).source.size <= 8U);
}

/// Where the word of a place starts, or ends.
static uint32_t kinds_edge(const char *text, uint32_t at, bool is_end) {
    const uint32_t kind = kinds_at(text, at);
    uint32_t edge = 0;
    for (uint32_t next = 0; text[next] != 0;) {
        const uint32_t bytes = bk_utf8_point_bytes(bk_utf8_point((const uint8_t *)text + next));
        if (next <= at && (next == 0 || kinds_at(text, next) != kinds_at(text, edge))) edge = next;
        if (is_end && next >= at && kinds_at(text, next) != kind) return next;
        next += bytes;
    }
    return is_end ? (uint32_t)strlen(text) : edge;
}

/// `*` goes to the next word that is the same, and round to this one if there is no other.
static void a_star_finds_the_word_that_it_takes(void) {
    static const char *const words[] = {"foo", "x", "\xC3\xA9", "\xE5\xA4\x89\xE6\x95\xB0",
        "\xE3\x82\xAB", "\xE3\x81\xB2", "\xED\x95\x9C", "\xF0\x9F\x98\x80", "\xE3\x80\x81", " ",
        "-", "\xE2\x81\xB5"};
    test_random random = {.state = 659};
    for (uint32_t run = 0; run < 600; run += 1) {
        char text[256] = "";
        const uint32_t count = 2U + (test_random_next(&random) % 12U);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t word = test_random_next(&random) % (sizeof(words) / sizeof(words[0]));
            memcpy(text + strlen(text), words[word], strlen(words[word]) + 1U);
        }
        const uint32_t size = (uint32_t)strlen(text);
        uint32_t at = test_random_next(&random) % size;
        while (((uint8_t)text[at] & 0xC0U) == 0x80U) at -= 1;
        if (kinds_at(text, at) < 2U) continue;
        const uint32_t start = kinds_edge(text, at, false);
        const uint32_t bytes = kinds_edge(text, at, true) - start;
        uint32_t want = start;
        for (uint32_t step = 1; step < size && want == start; step += 1) {
            const uint32_t other = (start + step) % size;
            if (((uint8_t)text[other] & 0xC0U) == 0x80U || kinds_at(text, other) < 2U) continue;
            const bool is_word = kinds_edge(text, other, false) == other &&
                                 kinds_edge(text, other, true) == other + bytes;
            if (is_word && memcmp(text + other, text + start, bytes) == 0) want = other;
        }
        vim_world world;
        vim_world_open(&world, vim_piece(text), at, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, "*") == BLK_OK);
        const blk_vim_state state = vim_world_state(&world);
        if (state.cursor != want) {
            (void)fprintf(
                stderr, "[%s] at %u: %u and not %u\n", text, at, (uint32_t)state.cursor, want);
        }
        TEST_CHECK(state.cursor == want);
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(it_reads_as_the_whole_line),
        TEST_CASE(the_lines_beside_are_right), TEST_CASE(the_letters_may_move_without_an_edit),
        TEST_CASE(a_word_ends_where_the_kind_changes),
        TEST_CASE(a_star_finds_the_word_that_it_takes), TEST_CASE(a_pattern_may_have_many_borders),
        TEST_CASE(a_blank_is_one_for_both_words)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
