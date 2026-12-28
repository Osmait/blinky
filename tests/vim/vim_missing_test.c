// What the module does not have, as the table of `docs/DIVERGENCES.md` says it. Each one is typed,
// and has to answer what the table says: if one is made, its name has to go from there. And the
// options that start with another value than in Neovim, which the same document has to name.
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

#define FILE_BYTES_MAX (1U << 18U)
#define TEXT "ab cd ab\nef ab"

static const char *file_name;

/// All of the file. It ends with a zero.
static void missing_read(char *bytes) {
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    const size_t size = fread(bytes, 1, FILE_BYTES_MAX, file);
    TEST_CHECK(size > 0 && size < FILE_BYTES_MAX);
    TEST_CHECK(fclose(file) == 0);
    bytes[size] = 0;
}

/// The part of the file from the title of the list on.
static const char *missing_section(char *bytes) {
    missing_read(bytes);
    const char *section = strstr(bytes, "\n## What is not here\n");
    TEST_CHECK(section != NULL);
    return section;
}

/// Types one of them. True if it did nothing, and answered `what`: a bell or the start of an error.
static bool missing_answers(const char *what, const char *keys) {
    vim_world world;
    char after[64];
    blk_vim_event event = {.size = sizeof(event)};
    uint32_t bells = 0;
    vim_world_open(&world, vim_piece(TEXT), 0, (vim_world_size){0});
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) continue;
    TEST_CHECK(blk_vim_keys(world.vim, world.window, vim_piece(keys), BLK_VIM_KEYS_MAP,
                   world.time) == BLK_OK);
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
        TEST_CHECK(event.kind != BLK_VIM_EVENT_REQUEST);
        if (event.kind == BLK_VIM_EVENT_BELL) bells += 1;
    }
    const blk_vim_state state = vim_world_state(&world);
    (void)vim_world_text(&world, after, sizeof(after));
    const bool is_bell = strcmp(what, "The bell") == 0;
    const size_t size = strlen(what);
    const bool is_said = is_bell ? state.message.text_bytes == 0
                                 : state.message.text_bytes > size &&
                                       memcmp(state.message.text, what, size) == 0;
    const bool is_right = is_said && bells > 0 && state.mode == BLK_VIM_NORMAL &&
                          state.cursor == 0 && strcmp(after, TEXT) == 0;
    vim_world_close(&world);
    return is_right;
}

/// One row: what it is, what happens, and each one between two backquotes.
static uint32_t missing_row(const char *row, uint32_t *wrong) {
    char kind[32];
    char what[32];
    char keys[64];
    int read = 0;
    TEST_CHECK(sscanf(row, "| %31[^|] | %31[^|] |%n", kind, what, &read) == 2);
    what[strcspn(what, "|") - 1U] = 0; // The blank before the bar.
    const bool is_pattern = strncmp(kind, "Patterns", 8) == 0;
    uint32_t count = 0;
    const char *end = row + strcspn(row, "\n");
    for (const char *at = strchr(row + read, '`'); at != NULL && at < end; at = strchr(at, '`')) {
        const char *close = strchr(at + 1, '`');
        TEST_CHECK(close != NULL && close < end);
        const bool is_line = is_pattern || at[1] == ':';
        (void)snprintf(keys, sizeof(keys), "%s%.*s%s", is_pattern ? "/" : "", (int)(close - at - 1),
            at + 1, is_line ? "<CR>" : "");
        if (!missing_answers(what, keys)) {
            (void)fprintf(stderr, "%s does not answer: %s\n", keys, what);
            *wrong += 1;
        }
        count += 1;
        at = close + 1;
    }
    TEST_CHECK(count > 0);
    return count;
}

static void what_is_said_to_be_missing_is_missing(void) {
    static char bytes[FILE_BYTES_MAX + 1U];
    const char *row = strstr(missing_section(bytes), "\n| --- |");
    uint32_t wrong = 0;
    uint32_t count = 0;
    TEST_CHECK(row != NULL);
    row = strchr(row + 1, '\n') + 1;
    while (*row == '|') {
        count += missing_row(row, &wrong);
        row = strchr(row, '\n') + 1;
    }
    TEST_CHECK(wrong == 0);
    TEST_CHECK(count > 50); // The table was read.
}

/// The ones that are not in the table, for they do something else.
static void the_keys_of_the_list_do_something_else(void) {
    static const struct {
        const char *keys;
        const char *after;
        uint64_t cursor;
    } rows[] = {{"i<C-k>a:", TEXT, 0}, {"i<C-x><C-n>", TEXT, 0}, {"i<C-x><C-o><Esc>", TEXT, 0},
        {"i<C-x><C-t><Esc>", TEXT, 0}, {":<C-k>a:<Esc>", TEXT, 0}, {"g@j", TEXT, 0},
        {"zfj", TEXT, 0}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(TEXT), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        vim_world_check(&world, rows[index].after, rows[index].cursor);
        vim_world_close(&world);
    }
}

/// Whether an item of a list, or a row of a table, has this name and says how it is from the start.
/// The name alone is not enough: it may be there for something else.
static bool missing_has_default(const char *bytes, const char *quoted) {
    for (const char *at = strstr(bytes, quoted); at != NULL; at = strstr(at + 1, quoted)) {
        const char *start = at;
        while (start > bytes && !(start[0] == '\n' && (start[1] == '-' || start[1] == '|'))) {
            start -= 1;
        }
        const char *end = strchr(at, '\n');
        while (end != NULL && end[1] == ' ') end = strchr(end + 1, '\n');
        const char *said = strstr(start, "from the start");
        if (said != NULL && end != NULL && said < end) return true;
    }
    return false;
}

/// `nvim --clean` 0.13, as `:set all` writes each one here. Not here: `'scroll'`, which is of the
/// height of the window, and what Neovim does not have.
static void a_default_that_is_not_the_one_of_neovim_is_in_the_document(void) {
    static const struct {
        const char *name;
        const char *value;
    } defaults[] = {
        {"noignorecase", ""},
        {"nosmartcase", ""},
        {"  hlsearch", ""},
        {"  incsearch", ""},
        {"  wrapscan", ""},
        {"  magic", ""},
        {"  timeout", ""},
        {"  timeoutlen=", "1000"},
        {"nojoinspaces", ""},
        {"nostartofline", ""},
        {"  nrformats=", "bin,hex"},
        {"  whichwrap=", "b,s"},
        {"  clipboard=", ""},
        {"  maxmapdepth=", "1000"},
        {"  report=", "2"},
        {"  showcmd", ""},
        {"noshiftround", ""},
        {"  smarttab", ""},
        {"  undolevels=", "1000"},
        {"notildeop", ""},
        {"nogdefault", ""},
        {"  selection=", "inclusive"},
        {"  history=", "10000"},
        {"  scrolloff=", "0"},
        {"nonumber", ""},
        {"norelativenumber", ""},
        {"  wrap", ""},
        {"nolist", ""},
        {"nocursorline", ""},
        {"  colorcolumn=", ""},
        {"  signcolumn=", "auto"},
        {"  tabstop=", "8"},
        {"  shiftwidth=", "8"},
        {"  softtabstop=", "0"},
        {"noexpandtab", ""},
        {"  autoindent", ""},
        {"nosmartindent", ""},
        {"  iskeyword=", "@,48-57,_,192-255"},
        {"  filetype=", ""},
        {"  commentstring=", ""},
        {"  textwidth=", "0"},
        {"  formatoptions=", "tcqj"},
    };
    static char bytes[FILE_BYTES_MAX + 1U];
    char all[4096];
    vim_world world;
    missing_read(bytes);
    vim_world_open(&world, vim_piece(""), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_command(&world, "set all") == BLK_OK);
    const blk_vim_state state = vim_world_state(&world);
    (void)snprintf(all, sizeof(all), "\n%.*s\n", (int)state.message.text_bytes,
        (const char *)state.message.text);
    vim_world_close(&world);
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(defaults) / sizeof(defaults[0]); index += 1) {
        const char *name = defaults[index].name + 2; // After the blanks, or the `no`.
        char line[96];
        char quoted[64];
        (void)snprintf(line, sizeof(line), "\n%s%s\n", defaults[index].name, defaults[index].value);
        (void)snprintf(quoted, sizeof(quoted), "`'%.*s'`", (int)strcspn(name, "="), name);
        if (strstr(all, line) != NULL || missing_has_default(bytes, quoted)) continue;
        (void)fprintf(stderr, "%s has another value in Neovim, and no line says so\n", quoted);
        wrong += 1;
    }
    TEST_CHECK(wrong == 0);
}

int main(int argc, char **argv) {
    static const test_case cases[] = {TEST_CASE(what_is_said_to_be_missing_is_missing),
        TEST_CASE(the_keys_of_the_list_do_something_else),
        TEST_CASE(a_default_that_is_not_the_one_of_neovim_is_in_the_document)};
    TEST_CHECK(argc == 2);
    file_name = argv[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
