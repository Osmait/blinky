// What is folded is one line for the operations by lines, as in Vim.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINES "int a() {\n  one;\n  two;\n}\nint b() {\n  two;\n}\nend"

typedef struct fold_case {
    const char *keys;
    uint32_t line; // From one, with the column too.
    uint32_t column;
    const char *text; // With `~` for each line break.
} fold_case;

/// What Neovim 0.13 does with the lines 1 to 3 and 5 to 6 folded and `set foldopen=`, as here only
/// the app opens a fold. With keys that wait, `V` takes less there.
static const fold_case cases_of_vim[] = {
    {"jj", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"Gkkk", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"Gkk", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"dd", 1, 1, "}~int b() {~  two;~}~end"},
    {"Vd", 1, 1, "}~int b() {~  two;~}~end"},
    {"yyGp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;"},
    {"ddp", 2, 1, "}~int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"2j", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"9j", 8, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"9jk", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"G9k", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"5Gk", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"+", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"2+", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"G2-", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"3_", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"2dd", 1, 1, "int b() {~  two;~}~end"},
    {"9dd", 1, 1, ""},
    {"dj", 1, 1, "int b() {~  two;~}~end"},
    {"dk", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"jdk", 1, 1, "int b() {~  two;~}~end"},
    {"jdj", 4, 1, "int a() {~  one;~  two;~}~end"},
    {"jjdk", 4, 1, "int a() {~  one;~  two;~}~end"},
    {"yy2jp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~int a() {~  one;~  two;~}~end"},
    {">>", 1, 1, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end"},
    {"2>>", 1, 1, "\tint a() {~\t  one;~\t  two;~\t}~int b() {~  two;~}~end"},
    {"gUU", 1, 1, "INT A() {~  ONE;~  TWO;~}~int b() {~  two;~}~end"},
    {"2gUU", 1, 1, "INT A() {~  ONE;~  TWO;~}~int b() {~  two;~}~end"},
    {"ccx<Esc>", 1, 1, "x~}~int b() {~  two;~}~end"},
    {"Sx<Esc>", 1, 1, "x~}~int b() {~  two;~}~end"},
    {"ox<Esc>", 4, 1, "int a() {~  one;~  two;~x~}~int b() {~  two;~}~end"},
    {"Ox<Esc>", 1, 1, "x~int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"jjox<Esc>", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~x~}~end"},
    {"jjOx<Esc>", 5, 1, "int a() {~  one;~  two;~}~x~int b() {~  two;~}~end"},
    {"yyP", 1, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"yyp", 4, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"jyyjp", 7, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~}~end"},
    {"jyyjP", 5, 1, "int a() {~  one;~  two;~}~}~int b() {~  two;~}~end"},
    {"jyyjgp", 8, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~}~end"},
    {"yyjj]p", 7, 3,
        "int a() {~  one;~  two;~}~int b() {~  two;~  int a() {~    one;~    two;~}~end"},
    {"Vy", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"Vjy", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"Vjd", 1, 1, "int b() {~  two;~}~end"},
    {"Vjjd", 1, 1, "}~end"},
    {"jVkd", 1, 1, "int b() {~  two;~}~end"},
    {"V9jd", 1, 1, ""},
    {"V>", 1, 1, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end"},
    {"Vjo<Esc>", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"VjjkkyP", 1, 1, "int a() {~  one;~  two;~int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"Vcx<Esc>", 1, 1, "x~}~int b() {~  two;~}~end"},
    {"VyjjVp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~}~end"},
    {"Vyjp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"jjVkyP", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~int b() {~  two;~}~end"},
    {"dG", 1, 1, ""},
    {"dgg", 1, 1, "}~int b() {~  two;~}~end"},
    {"Gdgg", 1, 1, ""},
    {"jdG", 1, 1, "int a() {~  one;~  two;"},
    {"d2j", 1, 1, "}~end"},
    {"2ddu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"ddu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"ddjj.", 4, 1, "}~int b() {~  two;~end"},
    {"ddj.", 2, 1, "}~}~end"},
    {"VdVd", 1, 1, "int b() {~  two;~}~end"},
    {"Yjp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"jVd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"jVjd", 4, 1, "int a() {~  one;~  two;~}~end"},
    {"jddP", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"jjddP", 5, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"2ddp", 3, 1, "int b() {~  two;~int a() {~  one;~  two;~}~}~end"},
    {"ddGp", 6, 1, "}~int b() {~  two;~}~end~int a() {~  one;~  two;"},
    {"YGp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;"},
    {"jddjp", 7, 1, "int a() {~  one;~  two;~int b() {~  two;~}~}~end"},
    {"9j3k", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"d_", 1, 1, "}~int b() {~  two;~}~end"},
    {"d+", 1, 1, "int b() {~  two;~}~end"},
    {"jd-", 1, 1, "int b() {~  two;~}~end"},
    {"jy-P", 1, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"yjjp", 5, 1, "int a() {~  one;~  two;~}~int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"<C-n>dd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"jj<C-p>dd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"jjj5kdd", 1, 1, "}~int b() {~  two;~}~end"},
    {"dVl", 1, 1, "}~int b() {~  two;~}~end"},
    {"dVjp", 3, 1, "int b() {~  two;~int a() {~  one;~  two;~}~}~end"},
    {"V2jd", 1, 1, "}~end"},
    {"VjVd", 4, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"yVl", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"V<Esc>dd", 1, 1, "}~int b() {~  two;~}~end"},
    {"Vj<Esc>dd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"jVj<Esc>kdd", 4, 1, "int a() {~  one;~  two;~int b() {~  two;~}~end"},
    {"Vj:d<CR>", 1, 1, "int b() {~  two;~}~end"},
    {"Vjygvd", 1, 1, "int b() {~  two;~}~end"},
    {"VydGu", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
    {"Vjkd", 1, 1, "}~int b() {~  two;~}~end"},
    // A line of a closed fold in a range of `:` is all of the fold.
    {":2d<CR>", 1, 1, "}~int b() {~  two;~}~end"},
    {":2,3d<CR>", 1, 1, "}~int b() {~  two;~}~end"},
    {":3,4d<CR>", 1, 1, "int b() {~  two;~}~end"},
    {":4,5d<CR>", 4, 1, "int a() {~  one;~  two;~}~end"},
    {"j:.,+1d<CR>", 4, 1, "int a() {~  one;~  two;~}~end"},
    {":.,.+1d<CR>", 1, 1, "int b() {~  two;~}~end"},
    {"2:d<CR>", 1, 1, "int b() {~  two;~}~end"},
    {":3d 2<CR>", 3, 1, "int a() {~  one;~int b() {~  two;~}~end"},
    {":2y<CR>Gp", 9, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;"},
    {":2><CR>", 3, 4, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end"},
    {":2,2><CR>", 3, 4, "\tint a() {~\t  one;~\t  two;~}~int b() {~  two;~}~end"},
    {":2j<CR>", 1, 1, "int a() { one; two;~}~int b() {~  two;~}~end"},
    {":2m$<CR>", 8, 1, "}~int b() {~  two;~}~end~int a() {~  one;~  two;"},
    {":2t$<CR>", 11, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end~int a() {~  one;~  two;"},
    {":5t3<CR>", 5, 1, "int a() {~  one;~  two;~int b() {~  two;~}~int b() {~  two;~}~end"},
    {":2s/$/x/<CR>", 3, 3, "int a() {x~  one;x~  two;x~}~int b() {~  two;~}~end"},
    {":s/$/x/<CR>", 3, 3, "int a() {x~  one;x~  two;x~}~int b() {~  two;~}~end"},
    {":2s/$/x/ 2<CR>", 4, 1, "int a() {~  one;~  two;x~}x~int b() {~  two;~}~end"},
    {":2g/n/s/$/x/<CR>", 2, 3, "int a() {x~  one;x~  two;~}~int b() {~  two;~}~end"},
    {":g/one/d<CR>", 2, 3, "int a() {~  two;~}~int b() {~  two;~}~end"},
    {":2normal Ax<CR>", 2, 7, "int a() {~  one;x~  two;~}~int b() {~  two;~}~end"},
    {":2,2normal Ax<CR>", 3, 7, "int a() {x~  one;x~  two;x~}~int b() {~  two;~}~end"},
    {":2sort!<CR>", 1, 1, "int a() {~  two;~  one;~}~int b() {~  two;~}~end"},
    {":%s/$/x/<CR>", 8, 1, "int a() {x~  one;x~  two;x~}x~int b() {x~  two;x~}x~endx"},
    {":2m2<CR>", 1, 1, "int a() {~  one;~  two;~}~int b() {~  two;~}~end"},
};

typedef struct fold_world {
    vim_world world;
    blk_document_indents *indents;
    blk_folds *folds; // NULL if the app hides the lines.
} fold_world;

static void folds_settle(blk_folds *folds) {
    uint32_t state = BLK_FOLDS_MORE;
    for (uint32_t step = 0; step < 100 && state == BLK_FOLDS_MORE; step += 1) {
        TEST_CHECK(blk_folds_step(folds, &state) == BLK_OK);
    }
    TEST_CHECK(state != BLK_FOLDS_MORE);
}

static void folds_open(fold_world *self) {
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&self->world.memory),
        .document = self->world.document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, self->indents) == BLK_OK);
    const blk_folds_options options = {.size = sizeof(options),
        .limit = 100,
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
    TEST_CHECK(blk_folds_create(&options, &self->folds) == BLK_OK);
    folds_settle(self->folds);
    const blk_folds_command all = {.size = sizeof(all), .kind = BLK_FOLDS_DO_FOLD_ALL};
    TEST_CHECK(blk_folds_do(self->folds, &all) == BLK_OK);
}

static void fold_open(fold_world *self, bool has_folds) {
    *self = (fold_world){.folds = NULL};
    vim_world_open(&self->world, vim_piece(LINES), 0, (vim_world_size){.columns = 40, .rows = 10});
    TEST_CHECK(vim_world_command(&self->world, "set noautoindent") == BLK_OK);
    if (has_folds) {
        folds_open(self);
    } else {
        TEST_CHECK(blk_view_lines_hide(self->world.view, 1, 2) == BLK_OK);
        TEST_CHECK(blk_view_lines_hide(self->world.view, 5, 1) == BLK_OK);
    }
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self->world.view, &info) == BLK_OK);
    TEST_CHECK(info.rows_count == 5);
}

static void fold_close(fold_world *self) {
    if (self->folds != NULL) {
        blk_folds_destroy(self->folds);
        TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
        blk_document_indents_destroy(self->indents);
    }
    vim_world_close(&self->world);
}

/// One by one. After each key the app finds the folds again, and opens the ones that have the
/// cursor.
static void fold_type(fold_world *self, const char *keys) {
    for (const char *at = keys; *at != 0;) {
        const char *end = *at == '<' && at[1] >= 'A' ? strchr(at, '>') : NULL;
        const size_t size = end == NULL ? 1U : (size_t)(end - at) + 1U;
        char key[16] = {0};
        TEST_CHECK(size < sizeof(key));
        (void)memcpy(key, at, size);
        TEST_CHECK(vim_world_keys(&self->world, strcmp(key, "<") == 0 ? "<lt>" : key) == BLK_OK);
        at += size;
        if (self->folds == NULL) continue;
        folds_settle(self->folds);
        const blk_result revealed = blk_folds_reveal(self->folds);
        TEST_CHECK(revealed == BLK_OK || revealed == BLK_NOTHING_TO_DO);
    }
}

/// Whether it is as in Vim. If not, it says how it is.
static bool fold_is_as(fold_world *self, const fold_case *wanted) {
    char text[256];
    blk_place place = {0};
    uint64_t start = 0;
    uint64_t end = 0;
    const uint32_t size = vim_world_text(&self->world, text, sizeof(text));
    for (uint32_t at = 0; at < size; at += 1) {
        if (text[at] == '\n') text[at] = '~';
    }
    const uint64_t cursor = vim_world_state(&self->world).cursor;
    const blk_text *now = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_place(now, cursor, &place) == BLK_OK);
    TEST_CHECK(blk_text_line(now, place.line, &start, &end) == BLK_OK);
    const uint32_t line = (uint32_t)place.line + 1U;
    const uint32_t column = (uint32_t)(cursor - start) + 1U;
    if (line == wanted->line && column == wanted->column && strcmp(text, wanted->text) == 0) {
        return true;
    }
    (void)printf("%s: %u,%u %s\n", wanted->keys, line, column, text);
    return false;
}

static void check_all(bool has_folds) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(cases_of_vim) / sizeof(cases_of_vim[0]); index += 1) {
        fold_world self;
        fold_open(&self, has_folds);
        fold_type(&self, cases_of_vim[index].keys);
        if (!fold_is_as(&self, &cases_of_vim[index])) wrong += 1;
        fold_close(&self);
    }
    TEST_CHECK(wrong == 0);
}

static void what_the_app_hides_is_one_line(void) {
    check_all(false);
}

static void a_fold_is_one_line(void) {
    check_all(true);
}

/// Until the app says how wide a letter is, nobody knows which lines have a row. Then each one is
/// alone: `dd` takes one line, and `j` goes to the next one.
static void what_is_not_known_is_not_folded(void) {
    static const char *const keys[] = {"30Gdd", "30GVd", "29Gjdd", "31Gkdd", "28G2jdd", "29GjVd"};
    enum { LINES_COUNT = 40 };
    for (uint32_t run = 0; run < sizeof(keys) / sizeof(keys[0]); run += 1) {
        char text[(LINES_COUNT * 2) + 1];
        for (uint32_t line = 0; line < LINES_COUNT; line += 1) {
            (void)memcpy(text + ((size_t)line * 2U), "a\n", 3);
        }
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 40, .rows = 10});
        blk_view_settings settings = vim_world_settings(40, 10);
        settings.flags |= BLK_VIEW_MEASURES_LETTERS;
        TEST_CHECK(blk_view_settings_set(world.view, &settings) == BLK_OK);
        TEST_CHECK(blk_view_lines_hide(world.view, 28, 8) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, keys[run]) == BLK_OK);
        text[(LINES_COUNT * 2) - 2] = 0;
        vim_world_check(&world, text, 58);
        vim_world_close(&world);
    }
}

/// `:w` of a line of a closed fold asks the app for the fold. A command that the app made only has
/// it if two lines are said, as in Vim.
static void a_command_of_the_app_has_all_of_the_fold(void) {
    static const struct {
        const char *line;
        uint32_t first;
        uint32_t last;
    } cases[] = {{"2w x", 0, 2}, {"w x", 0, 7}, {"4w x", 3, 3}, {"4,5w x", 3, 5}, {"Own", 0, 0},
        {"2Own", 1, 1}, {"2,2Own", 0, 2}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        fold_world self;
        blk_vim_event event = {.size = sizeof(event)};
        fold_open(&self, false);
        TEST_CHECK(blk_vim_command_define(
                       self.world.vim, vim_piece("Own"), 3, BLK_VIM_COMMAND_RANGE) == BLK_OK);
        TEST_CHECK(vim_world_command(&self.world, cases[index].line) == BLK_OK);
        while (event.kind != BLK_VIM_EVENT_REQUEST) {
            TEST_CHECK(blk_vim_event_next(self.world.vim, &event) == BLK_OK);
        }
        TEST_CHECK(event.request == BLK_VIM_REQUEST_COMMAND);
        TEST_CHECK(event.line_first == cases[index].first);
        TEST_CHECK(event.line_last == cases[index].last);
        fold_close(&self);
    }
}

/// CTRL-E and CTRL-Y go over a closed fold in one step, and the cursor is never inside of it. The
/// answers are of Neovim 0.13, in a window of 10 rows with a number in each line.
static void a_scroll_goes_over_a_fold(void) {
    static const struct {
        uint32_t lines;
        uint32_t first; // The lines of the fold, from one.
        uint32_t last;
        uint32_t scroll_off;
        const char *keys;
        uint32_t line;
    } cases[] = {
        {15, 1, 3, 0, "<C-e>", 4},
        {15, 1, 3, 0, "2<C-e>", 5},
        {15, 1, 3, 0, "9<C-e>", 12},
        {15, 1, 3, 0, "5<C-e><C-y>", 8},
        {15, 1, 3, 0, "5<C-e>2<C-y>", 8},
        {15, 1, 3, 0, "5<C-e>9<C-y>H", 1},
        {40, 4, 9, 0, "3Gzt2<C-e>", 10},
        {40, 4, 9, 0, "3Gzt<C-e>", 4},
        {40, 4, 9, 0, "3Gzt<C-e><C-e>", 10},
        {40, 5, 20, 0, "9<C-e>H", 25},
        {40, 5, 20, 0, "21Gzt2<C-y>H", 4},
        {40, 5, 20, 0, "21Gzt<C-y>H", 5},
        {40, 5, 20, 0, "21Gzt<C-y><C-y>H", 4},
        {40, 5, 20, 0, "30Gzt9<C-y>H", 21},
        {40, 5, 20, 0, "30Gzt9<C-y>L", 30},
        {40, 5, 20, 0, "30Gzt99<C-y>", 25},
        {40, 5, 20, 0, "99<C-e>", 40},
        {40, 5, 20, 2, "3<C-e>", 21},
        {40, 5, 20, 2, "9<C-e>", 27},
        {40, 5, 20, 2, "30Gzt9<C-y>", 26},
        {40, 5, 20, 2, "25Gzt5<C-y>H", 5},
        {40, 30, 40, 0, "99<C-e>", 30},
        {40, 30, 40, 0, "25<C-e>", 26},
        {40, 30, 40, 0, "99<C-e><C-y>H", 29},
        {40, 30, 40, 3, "99<C-e>", 30},
        {40, 5, 20, 20, "<C-e>", 21},
        {40, 5, 20, 20, "G<C-y>", 34},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        char text[256];
        uint32_t starts[64];
        uint32_t size = 0;
        for (uint32_t line = 1; line <= cases[index].lines; line += 1) {
            starts[line] = size;
            const char *end = line == cases[index].lines ? "" : "\n";
            size += (uint32_t)snprintf(text + size, sizeof(text) - size, "%u%s", line, end);
        }
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 20, .rows = 10});
        const uint32_t hidden = cases[index].last - cases[index].first;
        TEST_CHECK(blk_view_lines_hide(world.view, cases[index].first, hidden) == BLK_OK);
        char option[32];
        (void)snprintf(option, sizeof(option), "set so=%u", cases[index].scroll_off);
        TEST_CHECK(vim_world_command(&world, option) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        const uint32_t cursor = (uint32_t)vim_world_state(&world).cursor;
        if (cursor != starts[cases[index].line]) {
            (void)fprintf(stderr, "%u: %s so=%u is at byte %u and not in line %u\n", index,
                cases[index].keys, cases[index].scroll_off, cursor, cases[index].line);
        }
        TEST_CHECK(cursor == starts[cases[index].line]);
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(what_the_app_hides_is_one_line),
        TEST_CASE(a_fold_is_one_line), TEST_CASE(what_is_not_known_is_not_folded),
        TEST_CASE(a_scroll_goes_over_a_fold), TEST_CASE(a_command_of_the_app_has_all_of_the_fold)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
