// `f`, `t`, `F` and `T` in the lines that the window shows, with BLK_VIM_FINDS_LINES: by hand, and
// against a model that has the text as one row of letters.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 64U

static void open_with(vim_world *self, const char *text, uint64_t cursor, uint32_t rows) {
    const vim_world_size size = {.columns = 40, .rows = rows, .flags = BLK_VIM_FINDS_LINES};
    vim_world_open(self, vim_piece(text), cursor, size);
}

/// The text after some keys, from the first letter, with a `|` where the cursor is.
static void check_at(vim_world *world, const char *expected) {
    char without[256];
    const char *mark = strchr(expected, '|');
    TEST_CHECK(mark != NULL && strlen(expected) < sizeof(without));
    const size_t cursor = (size_t)(mark - expected);
    (void)memcpy(without, expected, cursor);
    (void)memcpy(without + cursor, mark + 1, strlen(mark + 1) + 1U);
    vim_world_check(world, without, cursor);
}

static void gives_in(uint32_t rows, const char *text, const char *keys, const char *expected) {
    vim_world world;
    open_with(&world, text, 0, rows);
    (void)vim_world_keys(&world, keys);
    check_at(&world, expected);
    vim_world_close(&world);
}

static void gives(const char *text, const char *keys, const char *expected) {
    gives_in(20, text, keys, expected);
}

static void goes_on_in_other_lines(void) {
    gives("one\ntwo\nsix x", "fx", "one\ntwo\nsi|x x");
    gives("one\ntwo\nsix x", "fx;", "one\ntwo\nsix |x");
    gives("one\ntwo\nsix x", "2fx", "one\ntwo\nsix |x");
    gives("one\ntwo\nsix x", "3fx", "|one\ntwo\nsix x");
    gives("one\ntwo\nsix x", "fx;,", "one\ntwo\nsi|x x");
    gives("one\ntwo\nsix x", "GFn", "o|ne\ntwo\nsix x");
    gives("one\ntwo\nsix x", "tx", "one\ntwo\ns|ix x");
    gives("one\ntwo\nsix x", "G$Tn", "on|e\ntwo\nsix x");
}

static void what_is_till_stays_in_a_line(void) {
    gives("one\nxy\nxz", "tx", "on|e\nxy\nxz");
    gives("one\nxy\nxz", "tx;", "one\nx|y\nxz");
    gives("one\n\nxz", "tx", "one\n|\nxz");
    gives("ax\nbx\nc", "GTx", "ax\nbx\n|c");
    gives("ax\nbx\nc", "GTx;", "ax\n|bx\nc");
}

static void an_operator_takes_the_lines(void) {
    gives("one\ntwo\nsix", "ldfs", "o|ix");
    gives("one\ntwo\nsix", "ldtw", "o|wo\nsix");
    gives("ax\nbx\ncx", "dfx.", "|cx"); // As any `d` that takes all the letters of some lines.
    gives("ax b\nbx b\ncx", "dfb.", "|x b\ncx");
    gives("one\ntwo\nsix", "G$dFn", "o|x");
    gives("one\nxy", "ldtx", "|o\nxy");
    gives("one\ntwo\nsix", "lcfsX<Esc>", "o|Xix");
    gives("one\ntwo\nsix", "lvfsd", "o|ix");
    gives("one\ntwo\nsix", "lqqfoq@q", "one\ntw|o\nsix");
}

/// Nobody sees the other ones, so an operator does not take them.
static void only_what_is_seen(void) {
    gives_in(2, "one\ntwo\nsix x", "fx", "|one\ntwo\nsix x");
    gives_in(3, "one\ntwo\nsix x", "fx", "one\ntwo\nsi|x x");
    gives_in(2, "one\ntwo\nsix x", "dfx", "|one\ntwo\nsix x");
    gives_in(2, "one\ntwo\nsix x", "GFn", "one\ntwo\n|six x");
    gives_in(0, "one\ntwo\nsix x", "fx", "|one\ntwo\nsix x");
    gives_in(0, "one\ntwo\nsix x", "fe", "on|e\ntwo\nsix x");
}

static void what_is_folded_is_not_seen(void) {
    vim_world world;
    open_with(&world, "one\ntwx\nsix\nxy", 0, 20);
    TEST_CHECK(blk_view_lines_hide(world.view, 1, 1) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "fx") == BLK_OK);
    check_at(&world, "one\ntwx\nsi|x\nxy");
    TEST_CHECK(vim_world_keys(&world, "Fe") == BLK_OK);
    check_at(&world, "on|e\ntwx\nsix\nxy");
    vim_world_close(&world);
}

/// Where it goes from a place, or the same place. All the letters have one byte.
static uint32_t model_find(
    const char *text, uint32_t from, char command, char letter, uint32_t count) {
    const bool is_forward = command == 'f' || command == 't';
    const int32_t size = (int32_t)strlen(text);
    int32_t at = (int32_t)from;
    while (count > 0) {
        at += is_forward ? 1 : -1;
        if (at < 0 || at >= size) return from;
        if (text[at] == letter) count -= 1;
    }
    if (command == 'f' || command == 'F') return (uint32_t)at;
    at += is_forward ? -1 : 1;
    if (is_forward && text[at] == '\n' && at > 0 && text[at - 1] != '\n') at -= 1;
    if (!is_forward && at < size && text[at] == '\n') at += 1;
    if (is_forward ? at < (int32_t)from : at > (int32_t)from) return from;
    return (uint32_t)at;
}

static void goes_where_the_model_says(void) {
    static const char letters[] = "abcx\n\n";
    static const char commands[] = "ftFT";
    test_random random = {.state = 27};
    for (uint32_t round = 0; round < 3000U; round += 1U) {
        char text[TEXT_MAX] = {0};
        const uint32_t size = 1U + test_random_next(&random) % 24U;
        for (uint32_t at = 0; at < size; at += 1U) {
            text[at] = letters[test_random_next(&random) % (sizeof(letters) - 1U)];
        }
        text[size - 1U] = 'a'; // So that the cursor may be in every line.
        text[size] = 0;
        uint32_t from = test_random_next(&random) % size;
        if (text[from] == '\n' && from > 0 && text[from - 1U] != '\n') from -= 1U;
        const char command = commands[test_random_next(&random) % 4U];
        const char letter = letters[test_random_next(&random) % 4U];
        const uint32_t count = 1U + test_random_next(&random) % 3U;
        char keys[8];
        (void)snprintf(keys, sizeof(keys), "%u%c%c", count, command, letter);
        vim_world world;
        open_with(&world, text, from, 40);
        (void)vim_world_keys(&world, keys);
        const uint32_t to = model_find(text, from, command, letter, count);
        const blk_vim_state state = vim_world_state(&world);
        if (state.cursor != to) {
            printf("[%s] from %u, %s goes to %u and not to %u\n", text, from, keys,
                (uint32_t)state.cursor, to);
        }
        TEST_CHECK(state.cursor == to);
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(goes_on_in_other_lines),
        TEST_CASE(what_is_till_stays_in_a_line),
        TEST_CASE(an_operator_takes_the_lines),
        TEST_CASE(only_what_is_seen),
        TEST_CASE(what_is_folded_is_not_seen),
        TEST_CASE(goes_where_the_model_says),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
