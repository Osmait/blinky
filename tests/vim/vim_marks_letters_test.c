// Patterns over letters that are made of several, as `e` and U+0301 or two emoji that are joined.
// The answers are the ones of Neovim 0.13: what takes any letter takes all of one, and a letter of
// the pattern is only itself, and is not there if a mark comes after it.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/utf8.h"
#include "odd.h"
#include "test.h"
#include "vim/letters.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void a_pattern_takes_whole_letters(void) {
    static const vim_row rows[] = {
        {"\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", ":s/\xF0\x9F\x91\xA9/<lt>&>/g<CR>",
            "<\xF0\x9F\x91\xA9>\xE2\x80\x8D\xF0\x9F\x91\xA7", 0},
        {"\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", ":s/\xF0\x9F\x91\xA7/<lt>&>/g<CR>",
            "\xF0\x9F\x91\xA9\xE2\x80\x8D<\xF0\x9F\x91\xA7>", 0},
        {"\xF0\x9F\x91\x8B\xF0\x9F\x8F\xBD", ":s/\xF0\x9F\x91\x8B/<lt>&>/g<CR>",
            "<\xF0\x9F\x91\x8B>\xF0\x9F\x8F\xBD", 0},
        {"\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"
         "a",
            ":s/./<lt>&>/g<CR>", "<\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8><a>", 0},
        {"\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8", ":s/\xF0\x9F\x87\xAA/<lt>&>/g<CR>",
            "<\xF0\x9F\x87\xAA>\xF0\x9F\x87\xB8", 0},
        {"\xE0\xA4\x95\xE0\xA4\xBE", ":s/./<lt>&>/g<CR>", "<\xE0\xA4\x95\xE0\xA4\xBE>", 0},
        {"\xE0\xA4\x95\xE0\xA4\xBE", ":s/\xE0\xA4\x95/<lt>&>/g<CR>", "<\xE0\xA4\x95>\xE0\xA4\xBE",
            0},
        {"\xE1\x84\x80\xE1\x85\xA1", ":s/./<lt>&>/g<CR>", "<\xE1\x84\x80\xE1\x85\xA1>", 0},
        {"\xE1\x84\x80\xE1\x85\xA1", ":s/\xE1\x84\x80/<lt>&>/g<CR>", "<\xE1\x84\x80>\xE1\x85\xA1",
            0},
        {"e\xCC\x81", ":s/[^e]/<lt>&>/g<CR>", "e\xCC\x81", 0},
        {"e\xCC\x81x", ":s/[^e]/<lt>&>/g<CR>", "e\xCC\x81<x>", 0},
        {"e\xCC\x81"
         "e\xCC\x81",
            ":s/e*/<lt>&>/g<CR>", "<>e\xCC\x81<>e\xCC\x81", 0},
        {"e\xCC\x81"
         "e\xCC\x81",
            ":s/.*/<lt>&>/g<CR>",
            "<e\xCC\x81"
            "e\xCC\x81>",
            0},
        {"e\xCC\x81"
         "e\xCC\x81",
            ":s/.\\{-1,}/<lt>&>/g<CR>", "<e\xCC\x81><e\xCC\x81>", 0},
        {"ae\xCC\x81o", ":s/\\<lt>./<lt>&>/g<CR>", "<a>e\xCC\x81o", 0},
        {"ae\xCC\x81o", ":s/.\\>/<lt>&>/g<CR>", "ae\xCC\x81<o>", 0},
        {"ae\xCC\x81o", ":s/\\(e\\)\\@<lt>=./<lt>&>/g<CR>", "ae\xCC\x81o", 0},
        {"ae\xCC\x81o", ":s/\\(.\\)\\@<lt>=o/<lt>&>/g<CR>", "ae\xCC\x81<o>", 0},
        {"ae\xCC\x81o", ":s/\\([e]\\)\\@<lt>=o/<lt>&>/g<CR>", "ae\xCC\x81<o>", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

// Two emoji that are joined, one with its colour, and two flags.
static void nothing_is_found_inside_of_a_letter(void) {
    static const vim_row rows[] = {
        {"ab \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 ==\nx", ":s/$/-/<CR>",
            "ab \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 ==-\nx", 0},
        {"ab \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 ==\nx", ":g/x*/s/$/-/<CR>",
            "ab \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 ==-\nx-", 19},
        {"ab \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 ==\nx", "/$<CR>x",
            "ab \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 =\nx", 15},
        {"a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
         "b\nx",
            ":s/\\n/-/<CR>",
            "a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
            "b-x",
            0},
        {"a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
         "b\nx",
            ":%s/\\%$/-/<CR>",
            "a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
            "b\nx-",
            14},
        {"a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
         "b\nx",
            ":s/\\(.\\)\\@!/-/g<CR>",
            "a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
            "b-\nx",
            0},
        {"a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"
         "b\nx",
            ":s/\\(a.\\)\\@<=/-/g<CR>", "a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7-b\nx", 0},
        {"a\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD"
         "b\nx",
            ":s/$\\n/-/<CR>",
            "a\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD"
            "b-x",
            0},
        {"a\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"
         "b\nx",
            ":s/$/-/<CR>",
            "a\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"
            "b-\nx",
            0},
        {"a\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"
         "b\nx",
            ":s/./-/g<CR>", "----\nx", 0},
        {"a\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"
         "b\nx",
            ":s/x*/-/g<CR>",
            "-a-\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4-\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8-b\nx", 0},
        {"a\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8"
         "b\nx",
            "/[^a]<CR>nx",
            "a\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4"
            "b\nx",
            9},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

// `\@3<=` looks at what starts less than a letter more than 3 bytes back.
static void a_look_behind_may_have_a_limit(void) {
    static const vim_row rows[] = {
        {"foobar xbar", ":s/\\(foo\\)\\@3<=bar/X/g<CR>", "fooX xbar", 0},
        {"foobar xbar", ":s/\\(foo\\)\\@3<!bar/X/g<CR>", "foobar xX", 0},
        {"foobar xbar", ":s/\\(foo\\)\\@2<=bar/X/g<CR>", "foobar xbar", 0},
        {"foobar xbar", ":s/\\(foo\\)\\@2<!bar/X/g<CR>", "fooX xX", 0},
        {"foobar xbar", ":s/\\(foo\\)\\@0<=bar/X/g<CR>", "fooX xbar", 0},
        {"foobar xbar", ":s/\\v(foo)@99999999999<=bar/X/g<CR>", "fooX xbar", 0},
        {"fooabar fooaabar", ":s/\\(foo.*\\)\\@4<=bar/X/g<CR>", "fooaX fooaabar", 0},
        {"foo\nbar", ":%s/\\(foo\\n\\)\\@3<=bar/X/<CR>", "foo\nX", 4},
        {"foo\nbar", ":%s/\\(foo\\n\\)\\@2<=bar/X/<CR>", "foo\nbar", 0},
        {"foo\n\nbar", ":%s/\\(o\\n\\n\\)\\@1<=bar/X/<CR>", "foo\n\nbar", 0},
        {"aa\xC3\xA9"
         "b a\xC3\xA9"
         "b",
            ":s/\\(\xC3\xA9\\)\\@1<=b/X/g<CR>", "aa\xC3\xA9X a\xC3\xA9X", 0},
        {"aa\xC3\xA9"
         "b a\xC3\xA9"
         "b",
            ":s/\\(a\xC3\xA9\\)\\@2<=b/X/g<CR>",
            "aa\xC3\xA9"
            "b a\xC3\xA9"
            "b",
            0},
        {"ae\xCC\x81"
         "b",
            ":s/\\(.\\)\\@1<=b/X/g<CR>", "ae\xCC\x81X", 0},
        {"aab ab b", ":s/a\\@1<!b/X/g<CR>", "aab ab X", 0},
        {"aab ab b", ":s/\\(^\\s*aa\\)\\@2<=b/X/g<CR>", "aaX ab b", 0},
        {"foobar", ":s/\\(foo\\)\\@3=...bar/X/<CR>", "X", 0},
        {"foobar", ":s/\\(bar\\)\\@3!.../X/<CR>", "Xbar", 0},
        // Not farther than the line before.
        {"foo\n\nbar", ":%s/\\(\\n\\n\\)\\@<=bar/X/<CR>", "foo\n\nbar", 0},
        {"foo\nx\nbar", ":%s/\\(o\\nx\\n\\)\\@<=bar/X/<CR>", "foo\nx\nbar", 0},
        {"foo\nx\nbar", ":%s/\\(o\\nx\\n\\)\\@<!bar/X/<CR>", "foo\nx\nX", 6},
        {"foo\nx\nbar", ":%s/\\(x\\n\\)\\@<=bar/X/<CR>", "foo\nx\nX", 6},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

static void what_is_beside_a_mark(void) {
    static const vim_row rows[] = {
        {"ae\xCC\x81o", ":s/a\\ze/<lt>&>/g<CR>", "<a>e\xCC\x81o", 0},
        {"ae\xCC\x81o", ":s/ae\\@=/<lt>&>/g<CR>", "<a>e\xCC\x81o", 0},
        {"ae\xCC\x81o", ":s/e\\&./<lt>&>/g<CR>", "a<e\xCC\x81>o", 0},
        {"\xCC\x81"
         "a",
            ":s/^/<lt>&>/g<CR>",
            "<>\xCC\x81"
            "a",
            0},
        {"\xCC\x81"
         "a",
            ":s/^./<lt>&>/g<CR>", "<\xCC\x81>a", 0},
        {"e\xCC\x81x", ":s/\\cE/<lt>&>/g<CR>", "e\xCC\x81x", 0},
        {"e\xCC\x81x", ":s/\\c[E]/<lt>&>/g<CR>", "<e\xCC\x81>x", 0},
        {"\xC3\xA9\xCC\x81x", ":s/\xC3\xA9/<lt>&>/g<CR>", "\xC3\xA9\xCC\x81x", 0},
        {"e\xCC\x81x", ":s/e./<lt>&>/g<CR>", "<e\xCC\x81>x", 0},
        {"ae\xCC\x81 o", ":s/\\w\\+/<lt>&>/g<CR>", "<ae\xCC\x81> <o>", 0},
        {"ae\xCC\x81 o", ":s/\\S*/<lt>&>/g<CR>", "<ae\xCC\x81> <o>", 0},
        {"e\xCC\x81xe\xCC\x81x", ":s/\\(.\\)x\\1/<lt>&>/g<CR>", "<e\xCC\x81xe\xCC\x81>x", 0},
        {"exe\xCC\x81", ":s/\\(e\\)x\\1/<lt>&>/g<CR>", "exe\xCC\x81", 0},
        {" \xCC\x81"
         "a",
            ":s/\\s*/<lt>&>/g<CR>", "< \xCC\x81>a", 0},
        {" \xCC\x81"
         "a",
            ":s/\\s*a/<lt>&>/g<CR>",
            "< \xCC\x81"
            "a>",
            0},
        {"\t\xCC\x81"
         "a",
            ":s/./<lt>&>/g<CR>", "\t<\xCC\x81><a>", 1},
        {"x\n\xCC\x81"
         "a",
            ":%s/x\\n/<lt>&>/<CR>",
            "<x\n>\xCC\x81"
            "a",
            3},
        {"e\xCC\x81\nb", ":s/e\\n/<lt>&>/<CR>", "e\xCC\x81\nb", 0},
        {"e\xCC\x81\nb", ":s/.\\n/<lt>&>/<CR>", "<e\xCC\x81\n>b", 5},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

static void what_goes_over_several_letters(void) {
    static const vim_row rows[] = {
        {"ae\xCC\x81", ":s/$/<lt>&>/g<CR>", "ae\xCC\x81<>", 0},
        {"ae\xCC\x81", ":s//<lt>&>/g<CR>", "ae\xCC\x81", 0},
        {"e\xCC\x81"
         "b",
            ":s/.\\zsb/<lt>&>/g<CR>", "e\xCC\x81<b>", 0},
        {"e\xCC\x81\xCC\x81"
         "b",
            ":s/./<lt>&>/g<CR>", "<e\xCC\x81\xCC\x81><b>", 0},
        {"e\xCC\x81x", ":s/e/-/<CR>", "e\xCC\x81x", 0},
        {"e\xCC\x81x", ":s/[aeo]/-/<CR>", "-x", 0},
        {"e\xCC\x81x", ":s/./<lt>&>/g<CR>", "<e\xCC\x81><x>", 0},
        {"ae\xCC\x81", ":s/e\\_s*//<CR>", "ae\xCC\x81", 0},
        {"ae\xCC\x81", ":s/.$/Z/<CR>", "aZ", 0},
        {"ae\xCC\x81", ":s/\\w$/Z/<CR>", "aZ", 0},
        {"a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", ":s/.$/Z/<CR>", "aZ", 0},
        {"a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", ":s/./<lt>&>/g<CR>",
            "<a><\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7>", 0},
        {"\xCC\x81"
         "ab",
            ":s/./<lt>&>/g<CR>", "<\xCC\x81><a><b>", 0},
        {"a \xCC\x81"
         "b",
            ":s/ /-/<CR>",
            "a \xCC\x81"
            "b",
            0},
        {"a \xCC\x81"
         "b",
            ":s/\\s/-/<CR>", "a-b", 0},
        {"xe\xCC\x81"
         "e",
            ":s/e$/Z/<CR>", "xe\xCC\x81Z", 0},
        {"ae\xCC\x81"
         "b",
            ":s/eb/Z/<CR>",
            "ae\xCC\x81"
            "b",
            0},
        {"ae\xCC\x81"
         "b",
            ":s/e\xCC\x81/Z/<CR>", "aZb", 0},
        {"ae\xCC\x81"
         "b",
            ":s/a\\zs/Z/<CR>",
            "aZe\xCC\x81"
            "b",
            0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// The answers of Neovim 0.13. A `:s` changes the iota under a letter too, and `gU` does not.
static void a_change_of_case_leaves_the_marks(void) {
    static const vim_row rows[] = {
        {"cafe\xCC\x81 a\xCC\x81", ":s/.*/\\U&/<CR>", "CAFE\xCC\x81 A\xCC\x81", 0},
        {"cafe\xCC\x81 a\xCC\x81", ":s/\\w\\+/\\L&/g<CR>", "cafe\xCC\x81 a\xCC\x81", 0},
        {"\xE0\xA4\xA8\xE0\xA4\xAE\xE0\xA4\xB8\xE0\xA5\x8D\xE0\xA4\xA4\xE0\xA5\x87",
            ":s/.*/\\U&/<CR>",
            "\xE0\xA4\xA8\xE0\xA4\xAE\xE0\xA4\xB8\xE0\xA5\x8D\xE0\xA4\xA4\xE0\xA5\x87", 0},
        {"\xD7\xA9\xD6\xB8\xD7\x9C\xD7\x95\xD6\xB9\xD7\x9D", ":s/.*/\\u&/<CR>",
            "\xD7\xA9\xD6\xB8\xD7\x9C\xD7\x95\xD6\xB9\xD7\x9D", 0},
        {"\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB x", ":s/.*/\\U&/<CR>",
            "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB X", 0},
        {"\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD x", ":s/.*/\\U&/<CR>",
            "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD X", 0},
        {"\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8x", ":s/.*/\\U&/<CR>",
            "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8X", 0},
        {"e\xCC\x81"
         "a E\xCC\x81"
         "A",
            ":s/.*/\\u\\L&/<CR>",
            "E\xCC\x81"
            "a e\xCC\x81"
            "a",
            0},
        {"e\xCC\x81"
         "a",
            ":s/.*/\\U&\\ex&/<CR>",
            "E\xCC\x81"
            "Axe\xCC\x81"
            "a",
            0},
        {"\xCC\x81"
         "a",
            ":s/.*/\\u&/<CR>",
            "\xCC\x81"
            "a",
            0},
        {"a\xCE\xB1\xCD\x85"
         "b",
            ":s/.*/\\U&/<CR>",
            "A\xCE\x91\xCE\x99"
            "B",
            0},
        {"a\xCE\xB1\xCD\x85"
         "b",
            "gUU",
            "A\xCE\x91\xCD\x85"
            "B",
            0},
        {"a\xCE\xB1\xCD\x85"
         "b",
            "l~",
            "a\xCE\x91\xCD\x85"
            "b",
            5},
        // A `\` of the match is not the one letter of `\u`, and one of the replacement is.
        {"\\one", ":s/.*/\\u&/<CR>", "\\One", 0},
        {"one", ":s/.*/\\u\\\\&/<CR>", "\\one", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

#define CASE_BYTES_MAX 256U

/// Whether both have the same letters, one by one, and only the case of some is another one.
static bool case_is_all(const uint8_t *left, const uint8_t *right, uint32_t left_bytes) {
    uint32_t at = 0;
    uint32_t to = 0;
    while (at < left_bytes && right[to] != 0) {
        const uint32_t was = bk_utf8_point(left + at);
        const uint32_t is = bk_utf8_point(right + to);
        const bool is_same = was == is || bk_vim_upper(was) == is || bk_vim_lower(was) == is ||
                             bk_vim_other_case(was) == is;
        if (!is_same) return false;
        at += bk_utf8_point_bytes(was);
        to += bk_utf8_point_bytes(is);
    }
    return at == left_bytes && right[to] == 0;
}

/// The rule of every command that changes the case: over any text, it takes no code point away and
/// brings no new one.
static void a_change_of_case_changes_only_the_case(void) {
    static const char *const keys[] = {"gggUG", "ggguG", "ggg~G", "ggVG~", "ggVGU", "ggVGu",
        "gg<C-v>G$~", "gg9~", "gg:%s/.*/\\U&/<CR>", "gg:%s/.*/\\L&/<CR>", "gg:%s/.*/\\u&/<CR>",
        "gg:%s/./\\l&/g<CR>", "gg:%s/\\w\\+/\\u\\L&/g<CR>", "gg:%s/\\S\\+/\\L\\u&\\E/g<CR>",
        "gg:%s/\\(.\\)\\(.*\\)/\\u\\1\\U\\2/<CR>"};
    // Marks that `odd_texts.h` does not have: an iota, a vowel sign, a tone of skin, and half a
    // flag.
    static const char *const words[] = {"\xCE\xB1\xCD\x85", "\xE0\xA4\xA8\xE0\xA5\x87",
        "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", "\xF0\x9F\x87\xAA", "e\xCC\x81", "\xC3\x89\xCC\xA3",
        "Ab "};
    test_random random = {.state = 688};
    const uint32_t keys_count = sizeof(keys) / sizeof(keys[0]);
    for (uint32_t run = 0; run < 40U * keys_count; run += 1) {
        uint8_t text[CASE_BYTES_MAX];
        uint32_t size = 0;
        for (uint32_t piece = 0; piece < 6; piece += 1) {
            const char *word = odd_word(words, 7, test_random_next(&random));
            const uint32_t bytes = (uint32_t)strlen(word);
            // How a line ends is of the document, and not of the letters.
            if (strchr(word, '\r') != NULL || size + bytes >= sizeof(text)) continue;
            memcpy(text + size, word, bytes);
            size += bytes;
        }
        text[size] = 0;
        vim_world world;
        vim_world_open(&world, vim_piece((const char *)text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys[run % keys_count]) == BLK_OK);
        char after[CASE_BYTES_MAX * 2U];
        (void)vim_world_text(&world, after, sizeof(after));
        const bool is_all = case_is_all(text, (const uint8_t *)after, size);
        if (!is_all) {
            (void)fprintf(stderr, "%s made of [%s]\n[%s]\n", keys[run % keys_count],
                (const char *)text, after);
        }
        TEST_CHECK(is_all);
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_pattern_takes_whole_letters),
        TEST_CASE(nothing_is_found_inside_of_a_letter), TEST_CASE(what_is_beside_a_mark),
        TEST_CASE(a_look_behind_may_have_a_limit), TEST_CASE(what_goes_over_several_letters),
        TEST_CASE(a_change_of_case_leaves_the_marks),
        TEST_CASE(a_change_of_case_changes_only_the_case)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
