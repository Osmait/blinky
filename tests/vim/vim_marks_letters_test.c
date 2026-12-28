// Patterns over letters that are made of several, as `e` and U+0301 or two emoji that are joined.
// The answers are the ones of Neovim 0.13: what takes any letter takes all of one, and a letter of
// the pattern is only itself, and is not there if a mark comes after it.
#include "test.h"
#include "vim_world.h"

#include <stdint.h>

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

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_pattern_takes_whole_letters),
        TEST_CASE(what_is_beside_a_mark), TEST_CASE(what_goes_over_several_letters)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
