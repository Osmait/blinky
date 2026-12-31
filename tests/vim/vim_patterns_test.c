// The patterns of Vim and what `:s` does with them, as Neovim 0.13 does it, and rules that need no
// Neovim.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ROWS(rows) vim_world_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))
#define PICK(all, random) ((all)[test_random_next(random) % (sizeof(all) / sizeof((all)[0]))])

/// Vim keeps a zero byte of a line as the letter 10, so in a class, or as a number, that letter is
/// one, and a line break is only of `\n` and of `\_`. The two engines of Neovim agree in all.
static void a_line_break_is_no_control_letter(void) {
    static const vim_row rows[] = {
        {"a\nb", ":g/[[:cntrl:]]/d<CR>", "a\nb", 0},
        {"a\nb", ":v/[[:cntrl:]]/d<CR>", "", 0},
        {"a\nb", ":%s/[[:cntrl:]]//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/[\\x00-\\x1f]//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/[\\t- ]//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/[\\x0a]//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/[\\d10-\\d12]//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/\\%x0a//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/\\%d10//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/\\%u000ab/x/<CR>", "a\nb", 0},
        {"a\nb", ":%s/\\%o12//g<CR>", "a\nb", 0},
        {"a\nb", ":%s/a[[:cntrl:]]*/x/<CR>", "x\nb", 0},
        {"a\nb", ":%s/a[[:cntrl:]]\\@!/x/<CR>", "x\nb", 0},
        {"a\nb", ":set isk=1-31<CR>:%s/\\k//g<CR>", "a\nb", 0},
        {"a\nb", "/[[:cntrl:]]<CR>x", "\nb", 0},
        // These stopped the program: a line of a `:g` is done with others if nothing takes its end.
        {"a\nb", ":g/a/s/[[:cntrl:]]/x/<CR>", "a\nb", 0},
        {"a\nb", ":g/a/s/[\\t- ]/x/<CR>", "a\nb", 0},
        // The letters of a line are still found.
        {"a\tb", ":s/[[:cntrl:]]/x/g<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/[[:cntrl:]]/x/<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/[\\x0a]/x/<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/[\\x00]/x/<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/[\\t- ]/x/<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/\\%x0a/x/<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/\\%d0/x/<CR>", "axb", 0},
        {"ab", "a<C-v>000<Esc>:s/[^\\x0a]/x/g<CR>:s/\\%d0/-/<CR>", "x-x", 0},
        {"ab", "a<C-v>000<Esc>:s/[^\\t- ]/x/g<CR>:s/\\%d0/-/<CR>", "x-x", 0},
        // With `\n` and with `\_` they are there.
        {"a\nb", ":%s/[\\x0a\\n]/x/g<CR>", "axbx", 0},
        {"a\nb", ":%s/[\\x00-\\x1f\\n]/x/g<CR>", "axbx", 0},
        {"a\nb", ":%s/\\_[[:cntrl:]]/x/g<CR>", "axbx", 0},
        {"a\nb", ":%s/\\_[\\x0a]/x/g<CR>", "axbx", 0},
    };
    ROWS(rows);
}

/// One letter, or the two ends of a range, as a number.
static void class_add_number(char *made, uint32_t made_max, uint32_t letter, uint32_t kind) {
    char number[16];
    const int size = kind == 0   ? snprintf(number, sizeof(number), "\\x%02x", letter)
                     : kind == 1 ? snprintf(number, sizeof(number), "\\d%u", letter)
                     : kind == 2 ? snprintf(number, sizeof(number), "\\u%04x", letter)
                                 : snprintf(number, sizeof(number), "\\o%o", letter);
    TEST_CHECK(size > 0 && (size_t)size < sizeof(number));
    test_text_add(made, made_max, number);
}

static void class_add_range(char *made, uint32_t made_max, test_random *random) {
    static const uint32_t last[] = {0x7F, 0xFF, 0x20, 0x0A, 0x0D};
    const uint32_t kind = test_random_next(random) % 4U;
    const uint32_t one = test_random_next(random) % (PICK(last, random) + 1U);
    const uint32_t other = test_random_next(random) % 12U;
    class_add_number(made, made_max, one < other ? one : other, kind);
    if (test_random_next(random) % 3U == 0) return;
    test_text_add(made, made_max, "-");
    class_add_number(made, made_max, one < other ? other : one, kind);
}

/// A class made by chance, or something else that takes one letter. None has a `\n` nor a `\_`.
static void class_make(char *made, uint32_t made_max, test_random *random) {
    static const char *const names[] = {"alpha", "digit", "alnum", "lower", "upper", "punct",
        "space", "blank", "xdigit", "cntrl", "print", "graph", "return", "tab", "escape",
        "backspace", "ident", "keyword", "fname"};
    static const char *const alone[] = {"\\s", "\\S", "\\d", "\\D", "\\w", "\\W", "\\a", "\\A",
        "\\l", "\\L", "\\u", "\\U", "\\x", "\\X", "\\o", "\\O", "\\h", "\\H", "\\i", "\\I", "\\k",
        "\\K", "\\f", "\\F", "\\p", "\\P", ".", "\\%d10", "\\%x0a", "\\%u000a", "\\%o12"};
    made[0] = 0;
    const uint32_t kind = test_random_next(random) % 4U;
    if (kind == 0) {
        test_text_add(made, made_max, PICK(alone, random));
        return;
    }
    test_text_add(made, made_max, kind == 1 ? "[^" : "[");
    for (uint32_t parts = 1U + (test_random_next(random) % 3U); parts > 0; parts -= 1) {
        if (test_random_next(random) % 3U == 0) {
            test_text_add(made, made_max, "[:");
            test_text_add(made, made_max, PICK(names, random));
            test_text_add(made, made_max, ":]");
        } else {
            class_add_range(made, made_max, random);
        }
    }
    test_text_add(made, made_max, "]");
}

/// Whether a match of a pattern has a line break of the text in it.
static bool class_takes_a_break(vim_world *world, const char *text, const char *made) {
    static blk_vim_match matches[256];
    char keys[160] = "gg/";
    test_text_add(keys, sizeof(keys), made);
    test_text_add(keys, sizeof(keys), "<CR>");
    TEST_CHECK(vim_world_keys(world, keys) == BLK_OK);
    const uint32_t count = blk_vim_matches(
        world->vim, world->window, 0, strlen(text) + 1U, matches, 256);
    TEST_CHECK(count <= 256);
    for (uint32_t index = 0; index < count; index += 1) {
        for (uint64_t at = matches[index].start; at < matches[index].end; at += 1) {
            if (text[at] == '\n') return true;
        }
    }
    return false;
}

/// Over any text, no class takes a line break, unless it has a `\n` or a `\_`.
static void no_class_takes_a_line_break(void) {
    static const char *const options[] = {"set isk&", "set isk=1-255", "set isk=1-31", "set ic"};
    char text[160];
    uint32_t size = 0;
    for (char letter = 1; letter < 127; letter += 1) { // The 10 is a line break too.
        if (letter == '\r') continue;
        text[size] = letter;
        size += 1;
        if (letter % 40 == 0) {
            text[size] = '\n';
            size += 1;
        }
    }
    text[size] = 0;
    test_random random = {.state = 808};
    uint32_t wrong = 0;
    for (uint32_t option = 0; option < sizeof(options) / sizeof(options[0]); option += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set hlsearch") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, options[option]) == BLK_OK);
        for (uint32_t run = 0; run < 400; run += 1) {
            char made[96];
            class_make(made, sizeof(made), &random);
            if (class_takes_a_break(&world, text, made)) {
                wrong += 1;
                (void)fprintf(stderr, "%s takes a line break, with %s\n", made, options[option]);
            }
        }
        // And it would be seen: these do.
        TEST_CHECK(class_takes_a_break(&world, text, "[[:cntrl:]\\n]"));
        TEST_CHECK(class_takes_a_break(&world, text, "\\_[[:cntrl:]]"));
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_line_break_is_no_control_letter), TEST_CASE(no_class_takes_a_line_break)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
