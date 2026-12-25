// The largest number of Vim before each motion, each object and each command that does not write as
// much as it is asked. Nobody can stop the module, so all of them end soon.
#include "test.h"
#include "vim_world.h"

#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define ROWS 200U
#define LARGEST "99999999"

// Each one takes some milliseconds. When it did all of its turns, `is` took some minutes.
#define SECONDS_MAX 2

static const char *const count_motions[] = {"h", "j", "k", "l", "w", "b", "e", "W", "B", "E", "ge",
    "gE", "0", "^", "$", "G", "gg", "H", "M", "L", "{", "}", "(", ")", "]]", "[[", "][", "[]", "%",
    "fo", "Fo", "to", "To", ";", ",", "n", "N", "*", "#", "+", "-", "_", "g_", "go", "[(", "])",
    "[{", "]}", "|", " ", "<BS>", "<CR>", "`a", "'a"};

static const char *const count_objects[] = {"iw", "aw", "iW", "aW", "is", "as", "ip", "ap", "i(",
    "a(", "i[", "a[", "i{", "a{", "i\"", "a\"", "i'", "a'", "it", "at"};

static const char *const count_commands[] = {"gj", "gk", "zt", "zz", "zb", "x", "X", "J", "gJ", "~",
    "dd", "yy", ">>", "==", "g??", "gUU", "<C-a>", "<C-x>", "<C-d>", "<C-u>", "<C-f>", "<C-b>",
    "<C-e>", "<C-y>", "<C-o>", "<C-i>", "u", "<C-r>", "&", "g;", "rx", "v", "V", "<C-v>"};

static void count_open(vim_world *world) {
    char text[16384] = {0};
    for (uint32_t row = 0; row < ROWS; row += 1) {
        test_text_add(text, sizeof(text), "foo(bar, baz) one two. Three four.\n");
    }
    vim_world_open(world, vim_piece(text), 0, (vim_world_size){0});
}

/// From the middle of the text, and after a search, so that `n` has something to look for.
static void count_check(const char *before, const char *keys) {
    char typed[64] = {0};
    const int size = snprintf(typed, sizeof(typed), "ma100Gfo%s" LARGEST "%s<Esc>", before, keys);
    TEST_CHECK(size > 0 && (size_t)size < sizeof(typed));
    vim_world world;
    count_open(&world);
    TEST_CHECK(vim_world_keys(&world, "/two<CR>") == BLK_OK);
    const clock_t start = clock();
    TEST_CHECK(vim_world_keys(&world, typed) == BLK_OK);
    const clock_t end = clock();
    if (end - start > SECONDS_MAX * CLOCKS_PER_SEC) (void)fprintf(stderr, "slow: %s\n", typed);
    TEST_CHECK(end - start <= SECONDS_MAX * CLOCKS_PER_SEC);
    vim_world_close(&world);
}

static void each_motion_ends(void) {
    for (uint32_t at = 0; at < sizeof(count_motions) / sizeof(count_motions[0]); at += 1) {
        count_check("", count_motions[at]);
        count_check("d", count_motions[at]);
        count_check("v", count_motions[at]);
    }
}

static void each_object_ends(void) {
    for (uint32_t at = 0; at < sizeof(count_objects) / sizeof(count_objects[0]); at += 1) {
        count_check("d", count_objects[at]);
        count_check("v", count_objects[at]);
        count_check("vl", count_objects[at]);  // It grows on.
        count_check("vhh", count_objects[at]); // And back.
    }
}

static void each_command_ends(void) {
    for (uint32_t at = 0; at < sizeof(count_commands) / sizeof(count_commands[0]); at += 1) {
        count_check("", count_commands[at]);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(each_motion_ends), TEST_CASE(each_object_ends), TEST_CASE(each_command_ends)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
