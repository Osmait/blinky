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

/// Vim writes a match that takes the end of its line, and goes on in what is written and the rest
/// of the line. So a line that was joined does not start again.
static void a_joined_line_does_not_start_again(void) {
    static const vim_row rows[] = {
        {"> a\n> b", ":%s/^> \\|\\n//g<CR>", "a> b", 0},
        {"a\n  b\n  c", ":%s/^\\s\\+\\|\\n//g<CR>", "a  b  c", 0},
        {"one,\n  two,\n  three", ":%s/^ *\\|,\\n/;/g<CR>", ";one;  two;  three", 0},
        {"a\n\n\nb", ":%s/^\\n/;/<CR>", "a\n;\nb", 2},
        {"a\n  \n  \nb", ":%s/^\\s*\\n/-/<CR>", "a\n-  \nb", 2},
        {"a\nb\nb", ":%s/\\n\\|\\<b/x/g<CR>", "axbxbx", 0},
        {"a\nb\nc", ":%s/\\n/,/<CR>", "a,b,c,", 0},
        {"a\nb\na", ":%s/a\\n\\|b/x/<CR>", "xx\nx", 3},
        {"a\nb b\na", ":%s/a\\n\\|b/x/<CR>", "xx b\nx", 5},
        {"a\nb\nb", ":%s/\\n\\|\\>/x/g<CR>", "axbxbx", 0},
        {"a\nb\nb", ":%s/\\n\\|^/x/g<CR>", "xaxbxbx", 0},
        {"a\nb\nb", ":%s/\\n\\|^b/\\r/g<CR>", "a\n\n\n\n\n", 6},
        {"a\nb\nb", ":%s/\\n\\|^b/y\\r/g<CR>", "ay\ny\ny\ny\ny\n", 11},
        {"a\nb\nb", ":%s/\\n\\|^b/\\ry/g<CR>", "a\nyb\nyb\ny", 8},
        {"a\nab\nb", ":%s/a\\n\\|^a/\\r/g<CR>", "\n\nb\nb", 2},
        {"a\nb\n\nc\nd", ":%s/\\n\\|^$/-/g<CR>", "a-b--c-d-", 0},
        {"a\n\n\nb", ":%s/\\n\\zs^/;/g<CR>", "a\n\n\nb", 0},
        {"a\nb\nc", ":%s/\\n\\zs./x/g<CR>", "a\nx\nx", 4},
        {"a\nb\nc", ":%s/^.\\n/x/<CR>", "xb\nx", 3},
        {"a\nb\nc\nd", ":%s/^.\\n/x/g<CR>", "xb\nxd", 3},
        {"a\nb\nc\nd", ":1,2s/^.\\n/x/<CR>", "xb\nc\nd", 0},
        {"a\nb\nc\nd", ":1s/^.\\n\\|b/x/g<CR>", "xb\nc\nd", 0},
        {"a\nb\nc\nd", ":1,2s/\\n\\|^b/x/g<CR>", "axbxc\nd", 0},
        {"> a\n> b", ":%s/^> \\|\\n//gn<CR>", "> a\n> b", 0},
    };
    ROWS(rows);
}

/// The same, with other ranges and other texts.
static void a_joined_line_has_what_is_written(void) {
    static const vim_row rows[] = {
        {"> a\n> b\nc", ":%s/^> \\|\\n//gn<CR>", "> a\n> b\nc", 0},
        {"a\n\n\nb", ":%s/^\\n/;/n<CR>", "a\n\n\nb", 0},
        {"> a\n> b\n> a\n> b", ":g/a/s/^> \\|\\n//g<CR>", "a> b\na> b", 5},
        {"a\n\n\nb\n\n\nc", ":g/^$/s/^\\n/;/<CR>", "a\n;\nb\n;\nc", 6},
        {"a \xC3\xA9\n\xCC\x81"
         "b\nb",
            ":%s/\\n\\|\\<b/x/g<CR>",
            "a \xC3\xA9x\xCC\x81"
            "bxbx",
            0},
        {"a b\n b\nb", ":%s/ \\|\\n\\|\\<b/y/g<CR>", "ayyyyyyby", 0},
        {"foo\nbar\nbaz", ":%s/\\<b\\|\\n/-/g<CR>", "foo--ar--az-", 0},
        {"foo\nbar\nbaz", ":%s/\\<b\\|\\n/o/g<CR>", "fooobarobazo", 0},
        {"foo\nbar\nbaz", ":%s/\\<b\\|o\\n//g<CR>", "fobar\naz", 6},
        {"foo\nbar\nbaz", ":%s/\\>\\|o\\n//g<CR>", "fobar\nbaz", 6},
        {"a\nb", ":%s/\\n\\|\\%^b/x/g<CR>", "axbx", 0},
        {"a\nb", ":%s/\\%^a\\n\\|\\%^b//g<CR>", "", 0},
        {"a\nb", ":%s/\\%^a\\n\\|^b//g<CR>", "", 0},
        {"a\nb\nc", ":%s/^a\\n\\|^b\\n\\|^c//g<CR>", "", 0},
        {"a\n\nb", ":%s/\\n\\|\\_^b/x/g<CR>", "axxbx", 0},
        {"  a\n  b\n  c", ":2,3s/^ *\\|\\n//g<CR>", "  a\nb  c", 4},
        {"a\n  b\n  c", ":%s/\\n\\|\\%^\\|^ */x/g<CR>", "xax  bx  cx", 0},
        {"one\n  two\n\tthree\nfour", ":%s/^\\s*\\|\\n/ /g<CR>", " one   two \tthree four ", 1},
        {"foo\nfoo bar\nfoo", ":%s/\\n\\|\\<foo\\>/,/g<CR>u", "foo\nfoo bar\nfoo", 0},
        {"a\nb", ":%s/\\%^b\\|a\\n/x/g<CR>", "xb", 0},
        {"\nb\nb", ":%s/^b\\|^\\n/x/g<CR>", "xb\nx", 3},
        {"\nb\nb", ":%s/^b\\|^\\n//g<CR>", "\n", 1},
        {"a\nbb\nb\nb", ":g/a/.,+1s/\\n\\|\\<b/x/g<CR>", "axbbxb\nb", 0},
        {"a\nb\nb", ":%s/\\n\\|\\<b/x/g<CR>u:&&<CR>", "axb\nb", 0},
        {"a\nb\nb", ":%s/\\n\\|\\<b/x/gn<CR>", "a\nb\nb", 0},
    };
    ROWS(rows);
}

/// A look behind sees what was put there, also in the line above, which Vim writes before.
static void a_look_behind_sees_what_is_written(void) {
    static const vim_row rows[] = {
        {"a\nb\nb", ":%s/\\n\\|\\(a\\n\\)\\@<=b/x/g<CR>", "axbxbx", 0},
        {"a\nb\nb", ":%s/\\n\\|\\(x\\)\\@<=b/x/g<CR>", "axxxxx", 0},
        {"a\nb\nb", ":%s/\\n\\|\\(x\\)\\@<=b/[\\1]/g<CR>", "a[]b[]b[]", 0},
        {"a\nb\nb", ":%s/\\n\\|\\(a\\n\\)\\@<=b/[\\1]/g<CR>", "a[]b[]b[]", 0},
        {"a\nb\nb", ":%s/\\n\\|\\(\\]\\)\\@<=b/[\\1]/g<CR>", "a[][]][][]][]", 0},
        {"foo\nbar\nbaz", ":%s/\\(^.*\\)\\@<=b\\|\\n/-/g<CR>", "foo--ar--az-", 0},
        {"foo\nbar\nbaz", ":%s/\\(^f.*\\)\\@<=b\\|\\n/-/g<CR>", "foo--ar--az-", 0},
        {"foo\nbar\nbaz", ":%s/\\(^b.*\\)\\@<!b\\|\\n/-/g<CR>", "foo--ar--az-", 0},
        {"zz\nfoo\nbar\nbaz", ":2,$s/\\(zz\\nf.*\\)\\@<=b\\|\\n/-/g<CR>", "zz\nfoo--ar--az-", 3},
        {"zz\nfoo\nbar\nbaz", ":2,$s/\\(zz\\nf.*\\)\\@<=b\\|\\n/-/g<CR>u", "zz\nfoo\nbar\nbaz", 0},
        {"a\nb", ":%s/a\\|\\(x\\n\\)\\@<=b/x/<CR>", "x\nx", 2},
        {"a\nb", ":%s/a\\|\\(a\\n\\)\\@<=b/x/<CR>", "x\nb", 0},
        {"a\nb", ":%s/a\\|\\(a\\n\\)\\@<=b/x/g<CR>", "x\nb", 0},
        {"a\nb\nb", ":%s/a\\|\\(x\\n\\)\\@<=b/x/g<CR>", "x\nx\nx", 4},
        {"a\nb\nb", ":%s/a\\|\\(x\\n\\)\\@<!b/x/g<CR>", "x\nb\nx", 4},
        {"abb", ":%s/a\\|\\(x\\)\\@<=b/x/g<CR>", "xbb", 0},
        {"abb", ":%s/a\\|\\(a\\)\\@<=b/x/g<CR>", "xxb", 0},
        {"a\nb\nb", ":g/./s/a\\|\\(x\\n\\)\\@<=b/x/g<CR>", "x\nx\nx", 4},
        {"a\nabb\nc", ":%s/\\n\\|a\\|\\(x\\)\\@<=b/x/g<CR>", "xxxbbxcx", 0},
        {"a\nabb\nc", ":%s/\\n\\|a\\|\\(a\\)\\@<=b/x/g<CR>", "xxxxbxcx", 0},
        {"a\nabb\nc", ":%s/\\n\\|a\\|\\(xa\\)\\@<=b/x/g<CR>", "xxxxbxcx", 0},
        {"a\nabb\nbc", ":%s/\\n\\|a\\|\\(xab*\\)\\@<=b/x/g<CR>", "xxxxxxbcx", 0},
        {"a\nabb\nbc", ":%s/\\n\\|a\\|\\(xxbbx\\)\\@<=b/x/g<CR>", "xxxbbxxcx", 0},
        {"ab\nab\nab", ":%s/\\n\\|\\(b-\\)\\@<=a/\\=submatch(1).'-'/g<CR>", "ab-b--b-b--b-", 0},
        {"a,b\nc", ":%s/\\(,.*\\)\\@<=\\(b\\|c\\)\\|\\n/\\U\\1\\2/g<CR>", "a,,B,,BC", 0},
        {"a\nb\nc", ":1,2s/a\\|\\(x\\n\\)\\@<=[bc]/x/<CR>", "x\nx\nc", 2},
    };
    ROWS(rows);
}

/// And so it is with the flag `c`.
static void a_question_goes_on_as_without_it(void) {
    static const vim_row rows[] = {
        {"> a\n> b", ":%s/^> \\|\\n//gc<CR>yyy", "a> b", 0},
        {"> a\n> b", ":%s/^> \\|\\n//gc<CR>ya", "a> b", 0},
        {"> a\n> b", ":%s/^> \\|\\n//gc<CR>a", "a> b", 0},
        {"> a\n> b", ":%s/^> \\|\\n//gc<CR>nyyy", "> a> b", 0},
        {"> a\n> b", ":%s/^> \\|\\n//gc<CR>yny", "a\nb", 3},
        {"> a\n> b", ":%s/^> \\|\\n//gc<CR>nna", "> a\nb", 4},
        {"a\n\n\nb", ":%s/^\\n/;/c<CR>yyy", "a\n;\nb", 2},
        {"a\n\n\nb", ":%s/^\\n/;/c<CR>a", "a\n;\nb", 2},
        {"a\nb\nb", ":%s/a\\|\\(x\\n\\)\\@<=b/x/gc<CR>yyy", "x\nx\nx", 4},
        {"a\nb\nb\nb", ":%s/\\n\\|\\(\\(x\\)\\)\\@<=b/<\\1\\2>x/gc<CR>yyyyy",
            "a<>x<xx>x<>x<xx>x<>xb", 20},
        {"a\nb\nb\nb", ":%s/\\n\\|\\(\\(x\\)\\)\\@<=b/<\\1\\2>x/gc<CR>yya",
            "a<>x<xx>x<>x<xx>x<>x<xx>x<>x", 0},
        {"a\nb\nb", ":%s/a\\|\\(x\\n\\)\\@<=b/x/c<CR>yyy", "x\nx\nx", 4},
        {"a\nb\nb", ":%s/a\\|\\(x\\n\\)\\@<=b/x/c<CR>ya", "x\nx\nx", 4},
        {"a\nb\nb", ":%s/a\\|\\(x\\n\\)\\@<=b/x/c<CR>nya", "a\nb\nb", 0},
    };
    ROWS(rows);
}

/// Only the last letters of a long text are kept, and where it is cut nothing starts.
static void a_long_text_goes_before_too(void) {
    static const char *const letters[] = {"a", "\xC3\xA9", "\xE4\xB8\xAD", "\xF0\x9F\x98\x80"};
    static const struct {
        const char *keys;
        const char *after; // What there is in place of the second line and of the third one.
    } cases[] = {
        {":%s/\\n\\|^b/-/g<CR>", "-bc-bc-"},
        {":%s/\\n\\|\\(-\\)\\@<=b/x/g<CR>", "xbcxbcx"},
        {":%s/\\n\\|\\(-\\)\\@<=b/-/g<CR>", "--c--c-"},
        {":%s/\\n\\|\\(\\<.\\)\\@<=b/-/g<CR>", "-bc-bc-"},
        {":%s/\\n\\|\\(^.\\{,9}\\)\\@<=b/-/g<CR>", "-bc-bc-"},
    };
    static char text[8192];
    static char after[8192];
    static char wanted[8192];
    for (uint32_t size = 1000; size < 1100; size += 3) {
        const char *letter = letters[size % 4U];
        text[0] = '\0';
        // The first letter of the line is another one, and it is not among the ones that are kept.
        test_text_add(text, sizeof(text), "z");
        for (uint32_t at = 0; at < size; at += 1) test_text_add(text, sizeof(text), letter);
        for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
            const size_t line = strlen(text);
            (void)snprintf(wanted, sizeof(wanted), "%s%s", text, cases[index].after);
            test_text_add(text, sizeof(text), "\nbc\nbc");
            vim_world world;
            vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
            TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
            (void)vim_world_text(&world, after, sizeof(after));
            TEST_CHECK(strcmp(after, wanted) == 0);
            vim_world_close(&world);
            text[line] = '\0';
        }
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_line_break_is_no_control_letter),
        TEST_CASE(no_class_takes_a_line_break), TEST_CASE(a_joined_line_does_not_start_again),
        TEST_CASE(a_joined_line_has_what_is_written), TEST_CASE(a_look_behind_sees_what_is_written),
        TEST_CASE(a_question_goes_on_as_without_it), TEST_CASE(a_long_text_goes_before_too)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
