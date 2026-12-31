// A block insert with arrows, CTRL-T, CTRL-D and deletes, made by chance. The text has only small
// letters and only big ones are typed: so what each line got is seen without a model of columns.
#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ROUNDS 4000U
#define TEXT_MAX 512U
#define KEYS_MAX 160U
#define LINES_MAX 4U

static uint32_t below(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(random) % limit;
}

/// Adds one of `count` texts.
static void any_add(
    test_random *random, char *text, uint32_t size, const char *const *from, size_t count) {
    test_text_add(text, size, from[below(random, (uint32_t)count)]);
}

/// The letters of a line that are big, or the ones that are not, without blanks.
static void letters_take(const char *text, uint32_t line, bool is_big, char out[TEXT_MAX]) {
    for (; line > 0; line -= 1) {
        text = strchr(text, '\n');
        TEST_CHECK(text != NULL);
        text += 1;
    }
    uint32_t count = 0;
    for (; *text != 0 && *text != '\n'; text += 1) {
        if (*text == ' ' || *text == '\t') continue;
        if ((*text >= 'A' && *text <= 'Z') != is_big) continue;
        out[count] = *text;
        count += 1;
    }
    out[count] = 0;
}

static void block_make(
    test_random *random, char text[TEXT_MAX], char keys[KEYS_MAX], uint32_t *lines) {
    static const char *const indents[] = {"", "", "  ", "\t", "    \t"};
    static const char *const words[] = {"abcdef ghi jkl", "mnopqr stu vwx", "ab", "opq rs", ""};
    static const char *const options[] = {"", ":set sw=4 et<CR>", ":set sw=2 sts=2<CR>"};
    static const char *const moves[] = {"", "l", "w", "3l", "$"};
    static const char *const starts[] = {"I", "I", "A", "lA", "$A", "c", "lc"};
    static const char *const arrows[] = {
        "", "<Right>", "<Right>", "<Left>", "<End>", "<Home>", "<C-Right>", "<Right><Right>"};
    static const char *const typed[] = {
        "X", "Y", "ZT", "<C-t>", "<C-t>", "<C-d>", "<BS>", "0<C-d>", "^<C-d>"};
    // A letter that is typed after one of these goes to the other lines with a piece of the first
    // one, as in Vim: only the indentation changes there.
    static const char *const backs[] = {
        "", "", "<Home>", "<Home>", "<Left>", "<Left><Left>", "<C-Left>", "<Home><Right>", "<End>"};
    static const char *const shifts[] = {"<C-t>", "<C-d>", "<C-d>"};
    text[0] = 0;
    keys[0] = 0;
    *lines = 2U + below(random, LINES_MAX - 1U);
    for (uint32_t line = 0; line < *lines; line += 1) {
        if (line > 0) test_text_add(text, TEXT_MAX, "\n");
        any_add(random, text, TEXT_MAX, indents, sizeof(indents) / sizeof(indents[0]));
        any_add(random, text, TEXT_MAX, words, sizeof(words) / sizeof(words[0]));
    }
    any_add(random, keys, KEYS_MAX, options, sizeof(options) / sizeof(options[0]));
    any_add(random, keys, KEYS_MAX, moves, sizeof(moves) / sizeof(moves[0]));
    test_text_add(keys, KEYS_MAX, "<C-v>j");
    any_add(random, keys, KEYS_MAX, starts, sizeof(starts) / sizeof(starts[0]));
    any_add(random, keys, KEYS_MAX, arrows, sizeof(arrows) / sizeof(arrows[0]));
    for (uint32_t left = 1U + below(random, 5); left > 0; left -= 1) {
        any_add(random, keys, KEYS_MAX, typed, sizeof(typed) / sizeof(typed[0]));
    }
    any_add(random, keys, KEYS_MAX, backs, sizeof(backs) / sizeof(backs[0]));
    for (uint32_t left = below(random, 3); left > 0; left -= 1) {
        any_add(random, keys, KEYS_MAX, shifts, sizeof(shifts) / sizeof(shifts[0]));
    }
    test_text_add(keys, KEYS_MAX, "<Esc>");
}

static uint32_t lines_of(const char *text) {
    uint32_t count = 1;
    for (; *text != 0; text += 1) count += *text == '\n' ? 1U : 0U;
    return count;
}

/// No line has a small letter that it had not, and only the one of the cursor may have less, if the
/// block was not changed. All the ones that got something have the same.
static bool is_right(const char *before, const char *after, uint32_t lines, bool is_change) {
    char typed[TEXT_MAX] = "";
    uint32_t shorter = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        char had[TEXT_MAX];
        char has[TEXT_MAX];
        letters_take(before, line, false, had);
        letters_take(after, line, false, has);
        const char *next = had;
        for (const char *letter = has; *letter != 0; letter += 1) {
            next = strchr(next, *letter);
            if (next == NULL) return false;
            next += 1;
        }
        if (strlen(has) < strlen(had)) shorter += 1;
        letters_take(after, line, true, has);
        if (typed[0] == 0) (void)snprintf(typed, sizeof(typed), "%s", has);
        if (has[0] != 0 && strcmp(typed, has) != 0) return false;
    }
    return is_change || shorter <= 1;
}

static void the_other_lines_get_only_what_was_typed(void) {
    const test_part part = test_part_asked();
    test_random random = {.state = 755};
    uint32_t wrong = 0;
    uint32_t written = 0;
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[TEXT_MAX];
        char keys[KEYS_MAX];
        uint32_t lines = 0;
        block_make(&random, text, keys, &lines);
        if (round % part.count != part.at) continue;
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 80, .rows = 10});
        (void)vim_world_keys(&world, keys);
        char after[TEXT_MAX];
        (void)vim_world_text(&world, after, sizeof(after));
        vim_world_close(&world);
        if (lines_of(after) != lines) continue; // A Backspace joined two of them.
        char second[TEXT_MAX];
        letters_take(after, 1, true, second);
        if (second[0] != 0) written += 1;
        const char *start = strstr(keys, "<C-v>j");
        TEST_CHECK(start != NULL);
        start += strlen("<C-v>j");
        const bool is_change = start[0] == 'c' || strncmp(start, "lc", 2) == 0;
        if (!is_right(text, after, lines, is_change)) {
            wrong += 1;
            if (wrong < 40) (void)fprintf(stderr, "%s over [%s] gives [%s]\n", keys, text, after);
        }
    }
    if (wrong > 0) (void)fprintf(stderr, "%u are wrong, %u write below\n", wrong, written);
    TEST_CHECK(wrong == 0);
    TEST_CHECK(written > ROUNDS / 4U / part.count);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_other_lines_get_only_what_was_typed)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
