// The keys that go to a place that the text knows: the changes of `g;`, and the names of `gf`. What
// Neovim 0.13.0 does.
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

#define TEXT "a1\nb2\nc3\nd4\ne5\nf6"
#define GROUPS_MAX 8U
#define TEXT_MAX 2048U

static bool says(vim_world *world, const char *start) {
    const blk_piece message = vim_world_state(world).message;
    const size_t size = strlen(start);
    if (message.text_bytes >= size && memcmp(message.text, start, size) == 0) return true;
    (void)fprintf(stderr, "[%.*s]\n", (int)message.text_bytes, (const char *)message.text);
    return false;
}

typedef struct places_row {
    const char *keys[GROUPS_MAX]; // One that fails ends only its own.
    const char *after;
} places_row;

static uint32_t places_check(const char *text, const places_row *row) {
    static char after[TEXT_MAX];
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
    for (uint32_t index = 0; index < GROUPS_MAX && row->keys[index] != NULL; index += 1) {
        (void)vim_world_keys(&world, row->keys[index]);
    }
    (void)vim_world_text(&world, after, sizeof(after));
    const bool is_wrong = strcmp(after, row->after) != 0;
    if (is_wrong) {
        for (uint32_t index = 0; index < GROUPS_MAX && row->keys[index] != NULL; index += 1) {
            (void)fprintf(stderr, "%s ", row->keys[index]);
        }
        (void)fprintf(stderr, "gives [%s], and not [%s]\n", after, row->after);
    }
    vim_world_close(&world);
    return is_wrong ? 1U : 0U;
}

static uint32_t places_row_of(vim_world *world, uint32_t *column) {
    static char text[TEXT_MAX];
    const uint64_t cursor = vim_world_state(world).cursor;
    uint32_t row = 0;
    (void)vim_world_text(world, text, sizeof(text));
    *column = 0;
    for (uint64_t index = 0; index < cursor; index += 1) {
        *column = text[index] == '\n' ? 0U : *column + 1U;
        if (text[index] == '\n') row += 1;
    }
    return row;
}

/// Where `. and `g;` go after each command that changes some lines. Neovim 0.13.0 is asked with
/// the keys one by one.
static const char changed_text[] = "a1 a a\n  b2 a (x)\nc3\n  d4 a\ne5\n\nf6 a\ng7";
static const struct {
    const char *keys;
    uint32_t row;
    uint32_t column;
} changed_rows[] = {
    // The first line that changed, and with `:g` the last one of its lines.
    {":2,$s/\\w\\+/Z/<CR>", 1, 0},
    {":2,4s/$/x/<CR>", 1, 0},
    {":s/a/b/g<CR>", 0, 0},
    {":g/a/s/a/Z/<CR>", 6, 0},
    {":2,$s/a/x/gc<CR>nyyn", 6, 0},
    {":2,$s/a/x/gc<CR>ya", 3, 0},
    {":s/a/x\\ry\\rz/c<CR>y", 2, 0},
    {":s/a/\\r/gc<CR>nyn", 1, 0},
    {":s/a/\\r/gc<CR>a", 0, 0},
    {":2t4<CR>", 4, 0},
    {":2t$<CR>", 8, 0},
    {":g/a/t.<CR>", 10, 0},
    {":2,6sort<CR>", 1, 0},
    {":2,3><CR>", 1, 0},
    {"jw<C-v>j>", 1, 0},
    // A line that goes away leaves it in the one after it.
    {"jJ", 2, 0},
    {"j3J", 2, 0},
    {"jgJ", 2, 0},
    {":2,4j<CR>", 2, 0},
    {"jvjd", 2, 0},
    {"jwdb", 1, 0},
    {"jjdd", 2, 0},
    {"jjwdj", 3, 0},
    // A number is of its line, and a block of the row after its first one.
    {"jw<C-a>", 1, 0},
    {"jl3<C-x>", 1, 0},
    {"jVjg<C-a>", 1, 0},
    {"j<C-v>jjIz<Esc>", 2, 0},
    {"j<C-v>jAz<Esc>", 2, 0},
    {"j<C-v>j$Az<Esc>", 2, 0},
    {"j<C-v>jcz<Esc>", 2, 0},
    // The place, in one line.
    {"jw~", 1, 2},
    {"jw3~", 1, 2},
    {"jw3rx", 1, 4},
    {"jwr<CR>", 1, 1},
    {"jwdw", 1, 2},
    {"jwgU3l", 1, 2},
    {"jwvjU", 1, 2},
    {"jwgUj", 1, 0},
    {"jw<C-v>jU", 1, 0},
    {"jgcc", 1, 0},
    {"jgcj", 1, 0},
    {"jjjgck", 2, 0},
};

static void a_change_is_where_vim_says(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(changed_rows) / sizeof(changed_rows[0]); index += 1) {
        for (uint32_t way = 0; way < 2U; way += 1) {
            vim_world world;
            vim_world_open(&world, vim_piece(changed_text), 0, (vim_world_size){0});
            TEST_CHECK(vim_world_command(&world, "set cms=//%s") == BLK_OK);
            TEST_CHECK(vim_world_command(&world, "nmap gcc <Plug>(comment-line)") == BLK_OK);
            TEST_CHECK(vim_world_command(&world, "nmap gc <Plug>(comment)") == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, changed_rows[index].keys) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, "G$") == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, way == 0 ? "g;" : "`.") == BLK_OK);
            uint32_t column = 0;
            const uint32_t row = places_row_of(&world, &column);
            if (row != changed_rows[index].row || column != changed_rows[index].column) {
                (void)fprintf(stderr, "%s: %u %u\n", changed_rows[index].keys, row, column);
                wrong += 1;
            }
            vim_world_close(&world);
        }
    }
    TEST_CHECK(wrong == 0);
}

/// Letters that are already as they should be are a step of undo, and no change.
static void what_stays_the_same_is_no_change(void) {
    static const char *const keys[] = {"guu", "vjgu", "g??", "~", "2~", "<C-v>ju"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        const bool has_letters = index != 2U && index != 3U && index != 4U;
        vim_world world;
        vim_world_open(
            &world, vim_piece(has_letters ? "ab\ncd" : "1 2\n3"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
        TEST_CHECK(says(&world, "E664"));
        vim_world_close(&world);
    }
}

/// Each one ends with a letter that says where it went.
static void a_change_is_found_again(void) {
    static const places_row rows[] = {
        {{"x", "jx", "G", "g;", "rZ"}, "1\nZ\nc3\nd4\ne5\nf6"},
        {{"x", "jx", "G", "2g;", "rZ"}, "Z\n2\nc3\nd4\ne5\nf6"},
        {{"x", "jx", "G", "9g;", "g,", "rZ"}, "1\nZ\nc3\nd4\ne5\nf6"},
        {{"x", "jx", "G", "g,", "rZ"}, "1\nZ\nc3\nd4\ne5\nf6"},
        // It is no motion.
        {{"x", "jx", "G", "dg;", "rZ"}, "1\n2\nc3\nd4\ne5\nZ6"},
        {{"x", "jx", "G", "vg;", "rZ"}, "1\n2\nc3\nd4\ne5\nZ6"},
        // The lines around them come and go.
        {{"x", "jjx", "ggOnew<Esc>", "G", "2g;", "rZ"}, "new\n1\nb2\nZ\nd4\ne5\nf6"},
        {{"x", "jjx", "ggjdd", "G", "2g;", "rZ"}, "Z\n3\nd4\ne5\nf6"},
        {{"x", "jjx", "dd", "gg", "g;", "g;", "rZ"}, "Z\nb2\nd4\ne5\nf6"},
        {{"jx", "jx", ":2m$<CR>", "gg", "3g;", "rZ"}, "a1\n3\nd4\ne5\nf6\nZ"},
        {{"jlx", "ggJ", "G", "2g;", "rY"}, "a1Yb\nc3\nd4\ne5\nf6"},
        {{"jlx", "k0iabc<CR><Esc>", "G", "2g;", "rY"}, "abc\na1\nY\nc3\nd4\ne5\nf6"},
        // An undo is no change more, and takes the place of the last one.
        {{"x", "jx", "jx", "uu", "G", "g;", "rZ"}, "1\nZ2\nc3\nd4\ne5\nf6"},
        {{"x", "jx", "jx", "u", "u", "G", "g;", "g;"}, "1\nb2\nc3\nd4\ne5\nf6"},
        // A cursor key and CTRL-G `u` start another one in the same insert.
        {{"Aab<Down>cd<Esc>", "G", "2g;", "rZ"}, "a1aZ\nb2cd\nc3\nd4\ne5\nf6"},
        {{"ia<C-g>u<CR>b<Esc>", "G", "2g;", "rZ"}, "Z\nba1\nb2\nc3\nd4\ne5\nf6"},
        // All that one line or one macro did is one.
        {{"ylp", "jp", "ggOZ<Esc>", ":g/2/d<CR>", "2g;", "rY"}, "Y\naa1\nc3\nd4\ne5\nf6"},
        {{":%s/[a-c]/x/<CR>", "jjjx", "2g;", "rY"}, "Y1\nx2\nx3\nd4\ne5\n6"},
        {{":%normal Ax<CR>", "gg", "g;", "rY"}, "a1x\nb2x\nc3x\nd4x\ne5x\nf6Y"},
        {{"qaxjq", "3@a", "gg", "2g;", "rY"}, "Y\n2\n3\n4\ne5\nf6"},
        {{"jjx", "gg>j", "G", "g;", "rY"}, "Ya1\n\tb2\n3\nd4\ne5\nf6"},
        {{"x", "Gx", "g;", "g;", "jx", "g;", "g;", "rY"}, "1\n2\nc3\nd4\ne5\nY"},
        // It is no jump: CTRL-O goes back over `G` and not over it.
        {{"jx", "G", "g;", "<C-o>", "rZ"}, "a1\nZ\nc3\nd4\ne5\nf6"},
    };
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        wrong += places_check(TEXT, &rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

static void the_ends_of_the_changes_say_so(void) {
    vim_world world;
    vim_world_open(&world, vim_piece(TEXT), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(says(&world, "E664: Changelist is empty"));
    TEST_CHECK(vim_world_keys(&world, "g,") == BLK_OK);
    TEST_CHECK(says(&world, "E664: Changelist is empty"));
    TEST_CHECK(vim_world_keys(&world, "xjx") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "5g;") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).message.text_bytes == 0);
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(says(&world, "E662: At start of changelist"));
    TEST_CHECK(vim_world_keys(&world, "5g,") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "g,") == BLK_OK);
    TEST_CHECK(says(&world, "E663: At end of changelist"));
    vim_world_close(&world);
}

/// How many there are after two letters go away in one line, `apart` columns from each other.
static bool are_two(const char *option, uint32_t apart) {
    char line[201];
    char keys[64];
    vim_world world;
    (void)memset(line, 'a', sizeof(line));
    line[sizeof(line) - 1U] = 0;
    vim_world_open(&world, vim_piece(line), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_command(&world, option) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    (void)snprintf(keys, sizeof(keys), "%ulx", apart);
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "2g;") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).message.text_bytes == 0);
    TEST_CHECK(vim_world_keys(&world, "g,") == BLK_OK);
    const bool is_one = vim_world_state(&world).message.text_bytes > 0; // E663.
    vim_world_close(&world);
    return !is_one;
}

static void a_change_near_the_last_one_takes_its_place(void) {
    TEST_CHECK(!are_two("set tw=0", 79));
    TEST_CHECK(are_two("set tw=0", 80));
    TEST_CHECK(!are_two("set tw=20", 20));
    TEST_CHECK(are_two("set tw=20", 21));
}

static void changes_are_shown(void) {
    vim_world world;
    char line[256];
    vim_world_open(&world, vim_piece(TEXT), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_command(&world, "changes") == BLK_OK);
    TEST_CHECK(says(&world, "change line  col text\n>"));
    TEST_CHECK(vim_world_keys(&world, "xjlrYG") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "changes") == BLK_OK);
    TEST_CHECK(says(&world, "change line  col text\n"
                            "    2     1    0 1\n"
                            "    1     2    1 bY\n"
                            ">"));
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "changes") == BLK_OK);
    TEST_CHECK(says(&world, "change line  col text\n"
                            "    1     1    0 1\n"
                            ">   0     2    1 bY"));
    TEST_CHECK(vim_world_keys(&world, ":changes 3<CR>") == BLK_OK);
    TEST_CHECK(says(&world, "E488: Trailing characters"));
    // With more than fit, the ones around the one of now.
    for (uint32_t index = 0; index < 60U; index += 1) {
        (void)snprintf(line, sizeof(line), "G%s<Esc>",
            "o\xC3\xA9 and a lot of letters after it, "
            "more than the ones that are shown of it");
        TEST_CHECK(vim_world_keys(&world, line) == BLK_OK);
    }
    TEST_CHECK(vim_world_command(&world, "changes") == BLK_OK);
    TEST_CHECK(says(&world, "change line  col text\n    6    61   72 \xC3\xA9 and"));
    const blk_piece message = vim_world_state(&world).message;
    TEST_CHECK(message.text[message.text_bytes - 1U] == '>');
    vim_world_close(&world);
}

/// The oldest one goes, and a window that was there stays with its own.
static void there_are_a_hundred_changes(void) {
    vim_world world;
    vim_world_open(&world, vim_piece(TEXT), 0, (vim_world_size){0});
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "xjxjxg;") == BLK_OK);
    vim_world_go(&world);
    for (uint32_t index = 0; index < 98U; index += 1) {
        TEST_CHECK(vim_world_keys(&world, "Goab<Esc>") == BLK_OK);
    }
    TEST_CHECK(vim_world_keys(&world, "99g;") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(says(&world, ""));
    TEST_CHECK(vim_world_state(&world).cursor == 2); // The first one was the line of `a1`.
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(says(&world, "E662"));
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 2);
    TEST_CHECK(vim_world_keys(&world, "g,") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 4);
    vim_world_close(&world);
}

/// Each window has its place, and one that is after the last change stays there.
static void each_window_has_its_place_in_the_changes(void) {
    vim_world world;
    vim_world_open(&world, vim_piece(TEXT), 0, (vim_world_size){0});
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "lrZjrZ2g;") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 1);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "g;") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 4);
    // An edit of the app is no change of a person, and moves the places.
    vim_world_edit(&world, 0, 0, "new\n");
    TEST_CHECK(vim_world_keys(&world, "Gg;") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 5);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "g,") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 8);
    vim_world_close(&world);
}

typedef struct name_row {
    const char *text;
    const char *keys;
    const char *command; // NULL if the app is asked nothing.
    const char *name;
    uint32_t line; // Zero without one.
} name_row;

/// What the app is asked, and what is said if it is nothing.
static bool asks(vim_world *world, const name_row *row) {
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_REQUEST) continue;
        if (event.request != BLK_VIM_REQUEST_COMMAND) continue;
        const bool has_line = (event.flags & BLK_VIM_EVENT_HAS_COUNT) != 0;
        const bool is_of_keys = (event.flags & BLK_VIM_EVENT_OF_KEYS) != 0;
        const bool is_right = row->command != NULL &&
                              event.name.text_bytes == strlen(row->command) &&
                              memcmp(event.name.text, row->command, strlen(row->command)) == 0 &&
                              event.text.text_bytes == strlen(row->name) &&
                              memcmp(event.text.text, row->name, strlen(row->name)) == 0 &&
                              has_line == (row->line > 0) && is_of_keys == (row->keys[0] != ':') &&
                              (!has_line || event.count == row->line);
        if (!is_right) {
            (void)fprintf(stderr, "[%s] %s asks %.*s [%.*s] %u\n", row->text, row->keys,
                (int)event.name.text_bytes, (const char *)event.name.text,
                (int)event.text.text_bytes, (const char *)event.text.text, event.count);
        }
        return is_right;
    }
    if (row->command == NULL && (row->name == NULL || says(world, row->name))) return true;
    (void)fprintf(stderr, "[%s] %s asks nothing\n", row->text, row->keys);
    return false;
}

/// The names of Neovim 0.13.0, whose `<cfile>` and sentences are these.
static const name_row name_rows[] = {
    {"a.txt", "gf", "edit", "a.txt", 0},
    {"see a.txt.", "wgf", "edit", "a.txt", 0},
    {"(src/c.h)", "gf", "edit", "src/c.h", 0},
    {"(src/c.h)", "$gf", NULL, "E446", 0},
    {"", "gf", NULL, "E446", 0},
    {"()", "gf", NULL, "E446", 0},
    {"  a.txt", "gf", "edit", "a.txt", 0},
    {"k=a.txt", "gf", "edit", "k=a.txt", 0},
    {"a\\ b.c", "gf", "edit", "a b.c", 0},
    {"pre:a.txt", "gf", "edit", "pre", 0},
    {"a..", "gf", "edit", "a..", 0},
    {"a.", "gf", "edit", "a.", 0},
    {"ab!", "gf", "edit", "ab", 0},
    {"~/x.c;", "gf", "edit", "~/x.c", 0},
    {"\u00e9.c", "gf", "edit", "\u00e9.c", 0},
    {"http://x.org/a?b=1&c=2, z", "gf", "edit", "http://x.org/a?b=1&c=2", 0},
    {"http://x.org/a?b=1&c=2.", "9lgf", "edit", "http://x.org/a?b=1&c=2", 0},
    {"1http://x/a?b", "gf", "edit", "1http://x/a", 0},
    {"a.txt:3", "gf", "edit", "a.txt", 0},
    // A number after it is the line.
    {"a.txt:3", "gF", "edit", "a.txt", 3},
    {"a.txt:3:2", "gF", "edit", "a.txt", 3},
    {"a.txt 3", "gF", "edit", "a.txt", 3},
    {"a.txt line 3", "gF", "edit", "a.txt", 3},
    {"a.txt(3)", "gF", "edit", "a.txt", 3},
    {"a.txt @ 3", "gF", "edit", "a.txt", 3},
    {"a.txt - 3", "gF", "edit", "a.txt", 3},
    {"a.txt, line 3", "gF", "edit", "a.txt", 0},
    {"a.txt line3", "gF", "edit", "a.txt", 0},
    {"a.txt::3", "gF", "edit", "a.txt", 0},
    {"a.txt", "gF", "edit", "a.txt", 0},
    {"a.txt:0", "gF", "edit", "a.txt", 0},
    {"a.txt:99999999999", "gF", "edit", "a.txt", 2147483647},
    // An area is the name, whatever it has.
    {"a b.c d", "v4lgf", "edit", "a b.c", 0},
    {"xa.txtx", "lv4lgf", "edit", "a.txt", 0},
    {"a.txt:3", "v4lgF", "edit", "a.txt", 3},
    {"a.txt 3", "v4lgF", "edit", "a.txt", 0},
    {"a.txt:3", "<C-v>4lgF", "edit", "a.txt", 3},
    {"a.txt:3", "<C-v>$gF", "edit", "a.txt:3", 0},
    {"a.txt:3", "VgF", "edit", "a.txt:3", 0},
    {"a.txt", "Vgf", "edit", "a.txt", 0},
    {"a.txt\nb", "vjgf", NULL, NULL, 0},
    {"xa.txtx\nb", "l<C-v>4lgf", "edit", "a.txt", 0},
    // In another window, or in a tab.
    {"a.txt:3", "<C-w>f", "split", "a.txt", 0},
    {"a.txt:3", "<C-w><C-f>", "split", "a.txt", 0},
    {"a.txt:3", "<C-w>F", "split", "a.txt", 3},
    {"a.txt:3", "<C-w>gf", "tabedit", "a.txt", 0},
    {"a.txt:3", "<C-w>gF", "tabedit", "a.txt", 3},
    {"a.txt", "v4l<C-w>f", "split", "a.txt", 0},
    {"", "<C-w>f", NULL, "E446", 0},
    // Another program opens an address. An area may have it cut in some lines.
    {"see http://x.org/a?b=1.", "wgx", "Open", "http://x.org/a?b=1", 0},
    {"a@b.org", "gx", "Open", "a@b.org", 0},
    {"a@b.org", "gf", "edit", "a", 0},
    {"a b.c d", "v4lgx", "Open", "a b.c", 0},
    {"  http://x/\n  a/b  \nc", "Vjgx", "Open", "http://x/a/b", 0},
    {"a:b", ":Open http://x/y<CR>", "Open", "http://x/y", 0},
    {"()", "gx", NULL, "E446", 0},
    {"  ", "Vgx", NULL, "E446", 0},
    {"a.txt", "dgx", NULL, NULL, 0},
    // There is one file with a name.
    {"a.txt", "2gf", NULL, "E347: No more file \"a.txt\" found in path", 0},
    {"a.txt", "dgf", NULL, NULL, 0},
};

static void a_name_is_asked_to_the_app(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(name_rows) / sizeof(name_rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(name_rows[index].text), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, name_rows[index].keys);
        if (!asks(&world, &name_rows[index])) wrong += 1;
        // Nothing waits for more keys, and the text is as it was.
        static char after[TEXT_MAX];
        (void)vim_world_text(&world, after, sizeof(after));
        if (strcmp(after, name_rows[index].text) != 0) wrong += 1;
        if (vim_world_state(&world).keys.text_bytes != 0) wrong += 1;
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_change_is_found_again),
        TEST_CASE(a_change_is_where_vim_says), TEST_CASE(what_stays_the_same_is_no_change),
        TEST_CASE(the_ends_of_the_changes_say_so),
        TEST_CASE(a_change_near_the_last_one_takes_its_place), TEST_CASE(changes_are_shown),
        TEST_CASE(there_are_a_hundred_changes), TEST_CASE(each_window_has_its_place_in_the_changes),
        TEST_CASE(a_name_is_asked_to_the_app)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
