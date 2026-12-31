// What goes on in the middle of something else: a command of a `:normal`, half a command that a
// macro ends in, or a key that has no room and is done again. The rows have Neovim's answers.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK_ROWS(rows) vim_world_rows((rows), (uint32_t)(sizeof(rows) / sizeof((rows)[0])))
#define STEPS_MAX 4U
#define NOW_BYTES 16384U
#define LINES 40U
#define LINE_BYTES 48U
/// The rooms that are tried.
#define DOCUMENT_MORE 6000U
#define DOCUMENT_STEP 40U
#define WORK_BYTES (1U << 16U)
/// How long the lines are.
#define LONG_LINES 7U
/// Of the ones that are done for each one that is typed: a million takes too long in a test.
#define KEYS_LEAST 20000U
#define LONG_BYTES_MIN 200U
#define LONG_BYTES_MAX 3200U
#define LONG_STEP 40U

/// The keys of the last insert, `".p`, are typed again, and a `:normal` or a `:g` is one change.
static void the_last_insert_inside_of_a_line(void) {
    static const vim_row rows[] = {
        {"ab\ncd", "1liX<Esc>\".p:normal .<CR>", "aXXXb\ncd", 3},
        {"ab\ncd", "1liX<Esc>:normal \".p<CR>", "aXXb\ncd", 2},
        {"ab\ncd", "1liX<Esc>:g/./normal \".p<CR>", "aXXb\ncXd", 6},
        {"ab\ncd", "1liX<Esc>\".p:g/./normal .<CR>", "aXXXb\ncXd", 7},
        {"ab\ncd", "1liX<Esc>\".p:g/./normal .<CR>u", "aXXb\ncd", 2},
        {"ab\ncd", "1liX<Esc>qa\".pq:normal @a<CR>u", "aXXb\ncd", 2},
        {"ab\ncd", "1liX<Esc>:normal \".pix<CR>u", "aXb\ncd", 1},
        {"ab\ncd", "1liX<Esc>i<C-o>:normal \".p<CR>Y<Esc>", "aYXb\ncd", 1},
        {"ab\ncd", "1liX<Esc>i<C-o>\".pY<Esc>u", "aXb\ncd", 1},
        {"ab\ncd", "1liX<Esc>2\".p:normal .<CR>u", "aXXXb\ncd", 3},
        {"ab\ncd", "1liX<Esc>:put .<CR>:normal .<CR>u", "aXb\nX\ncd", 4},
        {"ab\ncd", "1liX<Esc>:g/./put .<CR>u", "aXb\ncd", 1},
    };
    CHECK_ROWS(rows);
}

/// After CTRL-O, a macro that ends in half a command. One that waits for a letter goes away, and
/// the insert does not go on. After an operator or a count it does.
static void a_macro_ends_in_half_a_command(void) {
    static const vim_row rows[] = {
        {"foo bar a b\nroo dad", "\"ayli<C-o>@aX<Esc>", "foo bar a b\nroo dad", 0},
        {"foo bar a b\nroo dad", "\"aylwi<C-o>@abX<Esc>", "foo bar a b\nroo dad", 0},
        {"foo bar a b\nroo dad", "\"aylA<C-o>@aX<Esc>", "foo bar ab\nroo dad", 9},
        {"foo bar a b\nroo dad", "2G0\"aylwi<C-o>@aX<Esc>", "foo bar a b\nroodad", 15},
        {"foo bar a b\nroo dad", "2G0\"aylwR<C-o>@aXY<Esc>", "foo bar a b\nroodad", 15},
        {"foo bar a b\nroo dad", "2G4l\"ayl0i<C-o>@awX<Esc>", "foo bar a b\nwXroo dad", 13},
        {"gab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "gab bara b\nroo dad", 7},
        {"\"ab bar a b\nroo dad", "\"ayl2wi<C-o>@apX<Esc>", "\"ab \"ar a b\nroo dad", 4},
        {"2ab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "2ab bar Xa b\nroo dad", 8},
        {"mab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "mab bara b\nroo dad", 7},
        {"qab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "qab bar Xa b\nroo dad", 8},
        {"@ab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "@abbar a b\nroo dad", 3},
        {"]ab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "]abbar a b\nroo dad", 3},
        {"/ab bar a b\nroo dad", "\"ayl2wi<C-o>@abar<CR>X<Esc>", "/ab Xbar a b\nroo dad", 4},
        {":ab bar a b\nroo dad", "\"ayl2wi<C-o>@as/a/X/<CR>Y<Esc>", "Y:Xb bar a b\nroo dad", 0},
        {"iab bar a b\nroo dad", "\"ayl2wi<C-o>@aX<Esc>", "iab bar Xa b\nroo dad", 8},
        {"f bar a b\nroo dad", "\"aylwi<C-o>2@aX<Esc>", "fbar a b\nroo dad", 1},
        {"di bar a b\nroo dad", "\"ay2lwi<C-o>@aX<Esc>", "dibar a b\nroo dad", 2},
        {"df bar a b\nroo dad", "\"ay2lwi<C-o>@aX<Esc>", "dfbar a b\nroo dad", 2},
    };
    CHECK_ROWS(rows);
}

/// The first key of a mapping comes from a macro, and what is after it is not a key that somebody
/// typed: the mapping does not wait for more.
static void what_a_macro_starts_waits_for_no_mapping(void) {
    static const vim_row rows[] = {
        {"dab bar a b\nroo dad", ":nnoremap ds x<CR>\"aylA<C-o>@aX<Esc>", "dab bar a bX\nroo dad",
            11},
        {"dab bar a b\nroo dad", ":nnoremap ds x<CR>\"ayl2wi<C-o>@aX<Esc>", "dab bar Xa b\nroo dad",
            8},
        {"dab bar a b\nroo dad", ":nnoremap ds x<CR>\"ayl2wi<C-o>@as<Esc>", "dab bar sa b\nroo dad",
            8},
        {"dab bar a b\nroo dad", ":nnoremap ds x<CR>\"ayl2w@as", "dab bar  b\nroo dad", 8},
    };
    CHECK_ROWS(rows);
}

/// Lines that a put took out come back, and with them the changes and the jumps of their first
/// column. The document tells it as two changes: the lines of the put go, and then the others come.
static void what_a_put_took_out_comes_back(void) {
    static const vim_row rows[] = {
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxggVj[pu2g;", "aa\nxb\ncc\ndd\nee\nff", 6},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxVk[pu2g;", "aa\nxb\ncc\ndd\nee\nff", 6},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxVk[pug;", "aa\nxb\ncc\ndd\nee\nff", 0},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxVk[p2g;", "ee\nff\ncc\ndd\nee\nff", 6},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxggVjpu2g;", "aa\nxb\ncc\ndd\nee\nff", 6},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxggVjpu:changes<CR>g;", "aa\nxb\ncc\ndd\nee\nff", 0},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxGgg2GVpuG``", "aa\nxb\ncc\ndd\nee\nff", 3},
        {"aa\nbb\ncc\ndd\nee\nff", "5Gyj2G0rxG2GVpu`.", "aa\nxb\ncc\ndd\nee\nff", 3},
    };
    CHECK_ROWS(rows);
}

static const char *const middle_all[][STEPS_MAX] = {
    {"20Gy9j", "G<C-v>$A<Tab>", "<C-r><C-o>\"", "<Esc>."},
    {"20Gy9j", "G<C-v>k$A<Tab><Right>", "<C-r><C-p>\"x", "<Esc>u"},
    {"20Gy9j", "2G0rxVk[p", "u", "2g;"},
    {"20Gy9j", "2G0rxggjlrz", "Vk[p", "ug;g;"},
    {"l<C-v>9jy", "G", "3p", "u."},
    {"l<C-v>9jy", "Gix<C-r><C-p>\"y<Esc>", "u.", "."},
    {"qaqqayypq", "A<C-o>2@ab<Esc>", "u", "."},
};

/// A register that is put whole while typing is no command of its own, also when `.` types it again
/// after CTRL-O: the insert goes on where the one of `.` ended.
static void a_put_of_an_insert_is_no_command(void) {
    static const vim_row rows[] = {
        {"abc def\nlast", "\"ayiwAx<C-r><C-o>a<C-w><Esc>i<C-o>.Z<Esc>", "abc deZf\nlast", 6},
        {"last\nabc", "\"ayyGAx<C-r><C-o>a<BS><BS><Esc>i<C-o>.Z<Esc>", "last\nlaZslasabcxx", 7},
        {"last\nabc", "\"ayyGAx<C-r><C-p>a<BS><BS><Esc>i<C-o>.Z<Esc>", "last\nlaZslasabcxx", 7},
        {"last\nabc", "\"ayyGAx<C-r><C-o>ay<Left><BS><BS><Esc>i<C-o>.Z<Esc>",
            "last\nlaZsylasyabcxx", 7},
        {"last\nabc", "\"ayjGAx<C-r><C-o>a<Left><C-u><Esc>i<C-o>.Z<Esc>",
            "last\nlast\nlast\nabZcabcabcxx", 17},
        {"abc def\nlast", "yiw$i<C-o>pZ<Esc>", "abc defabcZ\nlast", 10},
    };
    CHECK_ROWS(rows);
}

/// After CTRL-O, `.` with an insert goes back to the one of before, and `.` with a `c` does not.
static void a_change_again_ends_the_insert(void) {
    static const vim_row rows[] = {
        {"abc def\nabc def", "Ax<Esc>ji<C-o>.Z<Esc>", "abc defx\nabc defZx", 16},
        {"abc def\nabc def", "ox<Esc>ji<C-o>.Z<Esc>", "abc def\nx\nabc def\nZx", 18},
        {"abc def\nabc def", "Rx<Esc>ji<C-o>.Z<Esc>", "xbc def\nZxbc def", 8},
        {"abc def\nabc def", "cwx<Esc>ji<C-o>.Z<Esc>", "x def\nx def", 6},
        {"abc def\nabc def", "ccx<Esc>ji<C-o>.Z<Esc>", "x\nx", 2},
        {"abc def\nabc def", "sx<Esc>ji<C-o>.Z<Esc>", "xbc def\nxbc def", 8},
        {"abc def\nabc def", "vlcx<Esc>ji<C-o>.Z<Esc>", "xc def\nxc def", 7},
        {"abc def\nabc def", "wCx<BS><Esc>j0wi<C-o>.Z<Esc>", "abc \nabc ", 8},
        {"abc def\nabc def", "wDj0wi<C-o>.Z<Esc>", "abc \nabc Z", 9},
    };
    CHECK_ROWS(rows);
}

static void middle_same(vim_world *little, vim_world *plenty) {
    static char text[NOW_BYTES];
    static char text_other[NOW_BYTES];
    const blk_vim_state state = vim_world_state(little);
    const blk_vim_state other = vim_world_state(plenty);
    TEST_CHECK(state.mode == other.mode);
    TEST_CHECK(state.cursor == other.cursor);
    TEST_CHECK(state.message_level == other.message_level);
    const uint32_t size = vim_world_text(little, text, sizeof(text));
    TEST_CHECK(size == vim_world_text(plenty, text_other, sizeof(text_other)));
    TEST_CHECK(memcmp(text, text_other, size) == 0);
}

/// Each limit of the document, from the one that only has the text. The app gives what is missing,
/// and all ends as if it had been there from the start.
static void any_room_of_the_document_ends_the_same(void) {
    static char text[LINES * LINE_BYTES];
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < LINES; line += 1) {
        bytes += (uint32_t)snprintf(
            text + bytes, sizeof(text) - bytes, "%u two (three) o four five six %u\n", line, line);
    }
    const blk_piece piece = {.text = (const uint8_t *)text, .text_bytes = bytes};
    for (uint32_t index = 0; index < sizeof(middle_all) / sizeof(middle_all[0]); index += 1) {
        uint32_t rooms = 0;
        for (uint32_t more = 0; more < DOCUMENT_MORE; more += DOCUMENT_STEP) {
            vim_world little;
            vim_world plenty;
            vim_world_open(
                &little, piece, 0, (vim_world_size){.document_bytes = bytes + 1U + more});
            vim_world_open(&plenty, piece, 0, (vim_world_size){.columns = 0});
            little.gives_room = true;
            for (uint32_t step = 0; step < STEPS_MAX; step += 1) {
                const char *keys = middle_all[index][step];
                TEST_CHECK(vim_world_keys(&little, keys) == vim_world_keys(&plenty, keys));
                middle_same(&little, &plenty);
            }
            rooms += little.rooms_given;
            vim_world_close(&little);
            vim_world_close(&plenty);
        }
        TEST_CHECK(rooms > 0);
    }
}

/// Lines so long that a block of them fills the memory of a key at one place or another. What does
/// not fit is refused, and never ends the program.
static void any_room_of_a_key_ends_nothing(void) {
    static const char *const keys[] = {
        "l<C-v>G$hy", "Gix<C-r><C-p>\"y<Esc>", "u", "4G9p", "Vk[p", "u", "G.", "1Gl<C-v>G$\"_dP"};
    static char text[LONG_LINES * LONG_BYTES_MAX];
    static char now[LONG_LINES * LONG_BYTES_MAX * 24U];
    uint32_t refused = 0;
    for (uint32_t bytes = LONG_BYTES_MIN; bytes < LONG_BYTES_MAX; bytes += LONG_STEP) {
        uint32_t size = 0;
        for (uint32_t line = 0; line < LONG_LINES; line += 1) {
            (void)memset(text + size, 'a' + (int32_t)line, bytes);
            size += bytes;
            text[size] = '\n';
            size += 1;
        }
        const blk_piece piece = {.text = (const uint8_t *)text, .text_bytes = size - 1U};
        vim_world world;
        vim_world_open(&world, piece, 0, (vim_world_size){.work_bytes = WORK_BYTES});
        for (uint32_t step = 0; step < sizeof(keys) / sizeof(keys[0]); step += 1) {
            const blk_result done = vim_world_keys(&world, keys[step]);
            TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
            if (vim_world_state(&world).message_level != 0) refused += 1;
            (void)vim_world_keys(&world, "<Esc>");
            const uint32_t end = vim_world_text(&world, now, sizeof(now));
            TEST_CHECK(vim_world_state(&world).cursor <= end);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(refused > 0);
}

/// Answers what waits, until nothing does. How many answers there were.
static uint32_t answer_all(vim_world *world) {
    uint32_t answers = 0;
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if ((event.flags & BLK_VIM_EVENT_WAITS) == 0) continue;
        const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("c")};
        if (event.request == BLK_VIM_REQUEST_ROOM) {
            TEST_CHECK(blk_document_reserve(world->document, event.missing_bytes) == BLK_OK);
        }
        TEST_CHECK(blk_vim_answer(world->vim, event.request_number, &reply, world->time) == BLK_OK);
        answers += 1;
        TEST_CHECK(answers <= KEYS_LEAST);
    }
    return answers;
}

/// A macro that calls itself ends after so many keys, also if the app answers something in each
/// turn: nobody typed a key since (#787). There is a row for each request that waits.
static void a_macro_that_calls_itself_ends(void) {
    static const struct {
        const char *keys;
        uint32_t document_bytes;
        uint32_t answers; // At least.
    } rows[] = {{"qavrb@aq@a", 0, 0}, {"qav\"+p@aq@a", 0, 1000}, {"qa:Go<CR>@aq@a", 0, 1000},
        {"qaax<Esc>@aq@a", 64, 1}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece("ab"), 0,
            (vim_world_size){.document_bytes = rows[index].document_bytes, .undo_steps = 64});
        TEST_CHECK(
            blk_vim_command_define(world.vim, vim_piece("Go"), 2, BLK_VIM_COMMAND_WAITS) == BLK_OK);
        struct blk_vim *vim = world.vim;
        vim->keys_budget = KEYS_LEAST;
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        const uint32_t answers = answer_all(&world);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(answers >= rows[index].answers);
        TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0);
        TEST_CHECK(state.message.text_bytes > 4 && memcmp(state.message.text, "E169", 4) == 0);
        // The next key is another one.
        TEST_CHECK(vim_world_keys(&world, "<Esc><Esc>ccz<Esc>") == BLK_OK);
        (void)answer_all(&world);
        vim_world_check(&world, "z", 0);
        vim_world_close(&world);
    }
}

/// The next request that waits, or false.
static bool event_waits(vim_world *world, blk_vim_event *event) {
    *event = (blk_vim_event){.size = sizeof(*event)};
    while (blk_vim_event_next(world->vim, event) == BLK_OK) {
        const bool waits = (event->flags & BLK_VIM_EVENT_WAITS) != 0;
        if (event->kind == BLK_VIM_EVENT_REQUEST && waits) return true;
    }
    return false;
}

/// Types keys. The first requests are refused, and while the next one waits the app gives others
/// with `BLK_VIM_KEYS_FIRST`, after `then` was typed.
static void type_first(
    vim_world *world, const char *keys, uint32_t refused, const char *first, const char *then) {
    TEST_CHECK(
        blk_vim_keys(world->vim, world->window, vim_piece(keys), BLK_VIM_KEYS_MAP, 0) == BLK_OK);
    blk_vim_event event;
    for (uint32_t count = 0; event_waits(world, &event); count += 1) {
        blk_vim_reply reply = {.size = sizeof(reply), .is_failed = count < refused ? 1U : 0U};
        if (count == refused) {
            TEST_CHECK(blk_vim_keys(world->vim, world->window, vim_piece(then), 0, 0) == BLK_OK);
            TEST_CHECK(blk_vim_keys(world->vim, world->window, vim_piece(first), BLK_VIM_KEYS_FIRST,
                           0) == BLK_OK);
        }
        if (event.request == BLK_VIM_REQUEST_ROOM && reply.is_failed == 0) {
            TEST_CHECK(blk_document_reserve(world->document, event.missing_bytes) == BLK_OK);
        }
        if (event.request == BLK_VIM_REQUEST_CLIPBOARD_READ) reply.text = vim_piece("clip");
        TEST_CHECK(blk_vim_answer(world->vim, event.request_number, &reply, 0) == BLK_OK);
    }
    TEST_CHECK((vim_world_state(world).flags & BLK_VIM_STATE_WAITING) == 0);
}

/// The keys that the app gives first go before the ones that wait, and the ones of the command that
/// asked do not wait: it is half done, and it is done again (#794).
static void the_keys_of_the_app_go_after_the_command_that_asked(void) {
    static const struct {
        const char *text;
        const char *before; // Everything has its answer.
        const char *keys;
        uint32_t refused; // The letters of an insert, which fit. The next one is its count.
        const char *first;
        const char *then;
        const char *after;
    } rows[] = {{"one two", "", "dw", 0, "x", "", "wo"},
        {"one two", "", "dw", 0, "x", "iY<Esc>", "Ywo"}, {"one two", "", "dw", 0, "x", "x", "o"},
        {"one two", "", ":put +<CR>", 0, "x", "", "one two\nlip"},
        {"one two", "", "\"+P", 0, "x", "", "clione two"},
        {"one two", "", "i<C-r>+", 0, "x", "", "clipxone two"},
        {"one two", "", "i<C-r>+", 0, "<Esc>", "x", "clione two"},
        {"one two", "", ":<C-r>+", 0, "x", "<CR>", "one two"},
        {"one two", "", "i<C-o>\"+P", 0, "x", "y<Esc>", "clipxyone two"},
        {"o a", "", "3ia<Esc>", 1, "<Esc>", "", "aaao a"},
        {"o a", "", "3ia<Esc>", 1, "<Left>x", "", "aao a"},
        {"o a", "", "3ia<Esc>", 1, "<C-o>x", "", "aao a"},
        {"o a", "", "3iab<Esc>", 2, "x", "", "ababao a"},
        {"o a", "", "3iab<Esc>", 2, "x", "iY<Esc>", "ababaYo a"},
        {"a b\na b", "", ":g/a/put +<CR>", 0, "x", "", "a b\nclip\na b\nlip"},
        {"one two", "", ":normal \"+P<CR>", 0, "x", "", "clione two"},
        {"one two", "", ":normal \"+PA.<CR>", 0, "x", "", "clipone two"},
        {"one two", "qa\"+PA.<Esc>q", "@a", 0, "x", "", "clipone twoclip."}};
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        const uint32_t size = (uint32_t)strlen(rows[index].text) + rows[index].refused;
        vim_world_open(
            &world, vim_piece(rows[index].text), 0, (vim_world_size){.document_bytes = size});
        if (rows[index].before[0] != 0) type_first(&world, rows[index].before, 0, "", "");
        type_first(
            &world, rows[index].keys, rows[index].refused, rows[index].first, rows[index].then);
        char after[NOW_BYTES];
        (void)vim_world_text(&world, after, sizeof(after));
        if (strcmp(after, rows[index].after) != 0) {
            wrong += 1;
            (void)fprintf(stderr, "%s, and %s first, gives [%s] and not [%s]\n", rows[index].keys,
                rows[index].first, after, rows[index].after);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// What an action of the app waits for is not half done: what the app types for it is before the
/// rest of its mapping.
static void the_keys_of_an_action_go_before_the_rest_of_its_mapping(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("one two three"), 4, (vim_world_size){0});
    TEST_CHECK(blk_vim_action_define(
                   world.vim, vim_piece("word"), BLK_VIM_ACTION_WAITS, vim_piece("")) == BLK_OK);
    TEST_CHECK(blk_vim_map(world.vim, BLK_VIM_MAP_NORMAL | BLK_VIM_MAP_AGAIN, vim_piece("X"),
                   vim_piece("<Plug>(word)d")) == BLK_OK);
    type_first(&world, "X", 0, "viw", "x");
    vim_world_check(&world, "one three", 4);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_last_insert_inside_of_a_line),
        TEST_CASE(a_macro_ends_in_half_a_command),
        TEST_CASE(what_a_macro_starts_waits_for_no_mapping),
        TEST_CASE(what_a_put_took_out_comes_back), TEST_CASE(a_put_of_an_insert_is_no_command),
        TEST_CASE(a_change_again_ends_the_insert),
        TEST_CASE(any_room_of_the_document_ends_the_same),
        TEST_CASE(any_room_of_a_key_ends_nothing), TEST_CASE(a_macro_that_calls_itself_ends),
        TEST_CASE(the_keys_of_the_app_go_after_the_command_that_asked),
        TEST_CASE(the_keys_of_an_action_go_before_the_rest_of_its_mapping)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
