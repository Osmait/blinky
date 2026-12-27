// The line breaks that a pattern takes, row by row, as Neovim does it: the lines of a `:g` that are
// joined with another one, and the end of the last line, where the text has no line break.
#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>

#define CHECK_ROWS(rows) vim_world_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))

/// A line that `:s` joins with the one before is no more of the `:g`. With `^.*\n` all the text
/// went away, line by line.
static void a_joined_line_is_no_more_of_the_global(void) {
    static const vim_row rows[] = {
        {"a\nb\nc\nd\ne", ":g/^/s/^.*\\n//<CR>", "b\nd\n", 4},
        {"a\nb\nc\nd\ne", ":g/./s/.\\n/Y/<CR>", "Yb\nYd\nY", 6},
        {"a\nb\nc\nd\ne", ":g/./s/.\\n/Y\\rZ/<CR>", "Y\nZb\nY\nZd\nY\nZ", 12},
        {"a\nb\nc\nd\ne", ":g/./s/.\\n/Y\\r/<CR>", "Y\nb\nY\nd\nY\n", 10},
        {"a\nb\nc\nd\ne", ":g/./s/.\\n.\\n/Y/<CR>", "Yc\nY", 3},
        {"a\nb\nc\nd\ne", ":v/a/s/.\\n/Y/<CR>", "a\nYc\nYe", 5},
        {"a\nb\nc\nd\ne", ":g/./s/\\n/-/<CR>", "a-b\nc-d\ne-", 8},
        {"a\nb\nc\nd\ne", ":g/./s/.\\n//<CR>", "b\nd\n", 4},
        {"one\ntwo\nsix", ":g/\\w\\+\\n/s//Y/<CR>", "Ytwo\nY", 5},
        {"one\ntwo\nsix", ":g/\\w\\+\\_s*/s//Y/<CR>", "Ytwo\nY", 5},
        {"one\ntwo\nsix", ":g/o/s/o.*\\n//<CR>", "two\nsix", 0},
        {"ab\nx\nab\nx\nab", ":g/a/.,+1s/.\\n/Y/<CR>", "aYYab\nx\nab", 8},
        {"ab\nx\nab\nx\nab", ":g/a/s/^.*\\n.*\\n/T\\rU\\r/<CR>", "T\nU\nab\nx\nab", 9},
        {"ab\nx\nab\nx\nab", ":g/x/-1s/\\n//<CR>", "abx\nabx\nab", 6},
        {"x\na\n\na\ny", ":g/./+1s/.\\n/Y/e<CR>", "x\nY\nYy", 4},
        {"x\na\n\na\ny", ":g/^/s/\\n/,/<CR>", "x,a\n,a\ny,", 7},
        {"x\na\n\na\ny", ":g/a/s/\\n\\n/Q/<CR>", "x\naQa\ny", 2},
    };
    CHECK_ROWS(rows);
}

/// The rest of a line that `:s` breaks is the one where the `:g` goes.
static void a_broken_line_goes_with_its_rest(void) {
    static const vim_row rows[] = {
        {"ab\nx\nab\nx\nab", ":g/./.,+1s/./Z\\r/<CR>", "Z\nb\nZ\n\nZ\nZ\n\nZ\n\nZ\nb", 17},
        {"ab\nx\nab\nx\nab", ":v/a/+1s/b/Z\\r/<CR>", "ab\nx\naZ\n\nx\naZ\n", 14},
        {"ab\nx\nab\nx\nab", ":g/./.,+1s/./\\r&\\r/g<CR>",
            "\na\n\nb\n\n\nx\n\n\na\n\nb\n\n\nx\n\n\na\n\nb\n", 28},
        {"ab\nx\nab\nx\nab", ":g/^/.,+1s/.\\n\\=/Z\\r/<CR>", "Z\nb\nZ\nZ\nb\nZ\nab", 12},
        {"ab\nx\nab\nx\nab", ":g/./+1s/^/\\r/e<CR>", "ab\n\nx\n\nab\n\nx\n\nab", 14},
        {"ab\nx\nab\nx\nab", ":g/./.,+1s/$/\\r/e<CR>", "ab\n\nx\n\n\nab\n\n\nx\n\n\nab\n", 20},
    };
    CHECK_ROWS(rows);
}

/// `gn` goes up to the end of the last line if the pattern takes it, as in any other line.
static void the_last_line_ends_as_the_others(void) {
    static const vim_row rows[] = {
        {"one\ntwo", "/\\w\\+\\n<CR>vgn", "one\ntwo", 7},
        {"one\ntwo", "/\\w\\+\\n<CR>vgnd", "one\n", 4},
        {"one\ntwo", "/\\w\\+\\n<CR>dgn", "one\n", 4},
        {"one\ntwo", "/two\\n<CR>dgN", "one\n", 4},
        {"one\ntwo", "/o\\n<CR>vgnd.", "one\ntw", 5},
        {"one\ntwo", "/o\\n<CR>vgnrx", "one\ntwx", 6},
        {"one\ntwo", "j/\\n<CR>vgnd", "one\ntw", 5},
        {"one\ntwo", "j/\\n<CR>vgNd", "one", 2},
        {"one\ntwo", "j/\\n<CR>vgnJ", "one\ntwo", 6},
        {"one\ntwo", "/two$<CR>vgn", "one\ntwo", 6},
        {"one\ntwo", "/two\\_.*<CR>vgn", "one\ntwo", 7},
        {"one\ntwo", "/two\\ze\\n<CR>vgn", "one\ntwo", 6},
        {"one\ntwo", "/two\\n\\ze<CR>vgn", "one\ntwo", 7},
        {"one\ntwo", "/\\(o\\n\\)<CR>vgn", "one\ntwo", 7},
        {"one\ntwo", "/two\\n\\=<CR>vgn", "one\ntwo", 7},
        {"one\ntwo", "/o\\_s*<CR>Gvgn", "one\ntwo", 7},
        {"ab\nab", "/\\w\\_.<CR>vgn", "ab\nab", 4},
        {"ab\nab", "/\\w\\_.<CR>G$vgn", "ab\nab", 0},
        {"ab\nab", "/\\w\\_.<CR>dgN", "ab\n", 3},
        {"ab\nab", "/\\w\\w\\_.<CR>vgn", "ab\nab", 5},
        {"one\ntwo\n", "/two\\n<CR>vgn", "one\ntwo\n", 7},
        {"one\ntwo\n", "/two\\n\\n<CR>vgn", "one\ntwo\n", 8},
        {"one\ntwo\n", "/^\\n<CR>vgn", "one\ntwo\n", 8},
        {"one\ntwo\n", "/o\\n<CR>vgnd", "one\ntw", 5},
        {"one\ntwo\n", "/\\n\\n<CR>dgn", "one\ntwo", 6},
    };
    CHECK_ROWS(rows);
}

/// `j` goes on in the column that it had before `gn`.
static void the_wanted_column_stays(void) {
    static const vim_row rows[] = {
        {"oneone\ntwoabcd\nsixs", "/ne$<CR>gg0llgnj", "oneone\ntwoabcd\nsixs", 9},
        {"oneone\ntwoabcd\nsixs", "/ab<CR>gg$gnk", "oneone\ntwoabcd\nsixs", 6},
        {"oneone\ntwoabcd\nsixs", "/ne$<CR>gg$vgNj", "oneone\ntwoabcd\nsixs", 14},
        {"oneone\ntwoabcd\nsixs", "/abc<CR>vgnyj", "oneone\ntwoabcd\nsixs", 18},
        // The same key closes an area, and Escape measures the column again.
        {"oneone\ntwoabcd\nsixs", "G$vggvj", "oneone\ntwoabcd\nsixs", 13},
        {"oneone\ntwoabcd\nsixs", "G$vvk", "oneone\ntwoabcd\nsixs", 13},
        {"oneone\ntwoabcd\nsixs", "G$v<Esc>k", "oneone\ntwoabcd\nsixs", 10},
    };
    CHECK_ROWS(rows);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_joined_line_is_no_more_of_the_global),
        TEST_CASE(a_broken_line_goes_with_its_rest), TEST_CASE(the_last_line_ends_as_the_others),
        TEST_CASE(the_wanted_column_stays)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
