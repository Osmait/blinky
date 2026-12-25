// What the app and the other windows do between two keys: texts, clicks, edits and answers.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void open_text(vim_world *world, const char *text) {
    vim_world_open(world, vim_piece(text), 0, (vim_world_size){0});
}

static void write_text(vim_world *world, const char *text) {
    TEST_CHECK(blk_vim_text(world->vim, world->window, vim_piece(text), world->time) == BLK_OK);
}

/// The next request. Ends the test if there is none.
static blk_vim_event next_request(vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    do {
        TEST_CHECK(blk_vim_event_next(world->vim, &event) == BLK_OK);
    } while (event.kind != BLK_VIM_EVENT_REQUEST);
    return event;
}

/// A line end of Windows is one line break, and the cursor goes after what was written.
static void a_text_of_windows_has_one_break_for_each_line(void) {
    vim_world world;
    open_text(&world, "");
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    write_text(&world, "a\r\n");
    vim_world_check(&world, "a\n", 2);
    vim_world_close(&world);
    open_text(&world, "one two");
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    write_text(&world, "a\r\nb");
    TEST_CHECK(vim_world_keys(&world, "Z<Esc>") == BLK_OK);
    vim_world_check(&world, "a\nbZone two", 3);
    TEST_CHECK(vim_world_keys(&world, "$.") == BLK_OK);
    vim_world_check(&world, "a\nbZone twa\nbZo", 13);
    vim_world_close(&world);
    // Over other letters, and what was there comes back.
    open_text(&world, "one two");
    TEST_CHECK(vim_world_keys(&world, "R") == BLK_OK);
    write_text(&world, "a\r\nb");
    vim_world_check(&world, "a\nbe two", 3);
    TEST_CHECK(vim_world_keys(&world, "<BS><BS><BS>") == BLK_OK);
    vim_world_check(&world, "one two", 0);
    vim_world_close(&world);
    // In each row of a block.
    open_text(&world, "abc\nabc");
    TEST_CHECK(vim_world_keys(&world, "l<C-v>jI") == BLK_OK);
    write_text(&world, "x\r\ny");
    TEST_CHECK(vim_world_keys(&world, "Z") == BLK_OK);
    vim_world_check(&world, "ax\nyZbc\nax\nyZbc", 5);
    vim_world_close(&world);
}

// The document drops a `\r` that is written before the end of a line, and the module writes none.
static void a_document_of_windows_takes_a_literal_enter(void) {
    vim_world world;
    open_text(&world, "one\ntwo");
    TEST_CHECK(blk_document_newline_set(world.document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "A<C-v><CR>Z<Esc>") == BLK_OK);
    vim_world_check(&world, "one\nZ\ntwo", 4);
    TEST_CHECK(vim_world_keys(&world, "Go<C-v><CR>") == BLK_OK);
    vim_world_check(&world, "one\nZ\ntwo\n\n", 11);
    vim_world_close(&world);
}

static void a_clipboard_of_windows_has_one_break_for_each_line(void) {
    vim_world world;
    open_text(&world, "one");
    TEST_CHECK(vim_world_keys(&world, "i<C-r>+") == BLK_OK);
    const blk_vim_event event = next_request(&world);
    TEST_CHECK(event.request == BLK_VIM_REQUEST_CLIPBOARD_READ);
    const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("a\r\nb\r\n")};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, world.time) == BLK_OK);
    vim_world_check(&world, "a\nb\none", 4);
    // The register that the app sets is the same, but for the ones that may be a macro.
    const blk_piece written = vim_piece("x\r\ny\r");
    blk_piece text = {0};
    uint32_t kind = 0;
    TEST_CHECK(blk_vim_register_set(world.vim, '*', written, BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(world.vim, '*', &text, &kind) == BLK_OK);
    TEST_CHECK(text.text_bytes == 4 && memcmp(text.text, "x\ny\r", 4) == 0);
    TEST_CHECK(blk_vim_register_set(world.vim, 'a', written, BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(text.text_bytes == 5 && memcmp(text.text, "x\r\ny\r", 5) == 0);
    // As a text it has the same lines.
    TEST_CHECK(vim_world_keys(&world, "<Esc>gg\"agP") == BLK_OK);
    vim_world_check(&world, "x\ny\na\nb\none", 4);
    vim_world_close(&world);
}

static const char lines_of_a[] = "one a\ntwo a\nthree a\nfour a";

/// Whether an event of a new mode came for a window. All the events go.
static bool mode_changed(vim_world *world, uint32_t window) {
    blk_vim_event event = {.size = sizeof(event)};
    bool is_told = false;
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if (event.kind == BLK_VIM_EVENT_MODE && event.window_number == window) is_told = true;
    }
    return is_told;
}

/// `y` answers only what is asked, and not a place where the text is another one now.
static void a_question_ends_with_the_text_it_asks_about(void) {
    static const char *const others[] = {"dG", "Oimport x<Esc>", "ggdd", "Gx"};
    static const char *const texts[] = {"", "import x\none a\ntwo a\nthree a\nfour a",
        "two a\nthree a\nfour a", "one a\ntwo a\nthree a\nour a"};
    for (uint32_t index = 0; index < 4; index += 1) {
        vim_world world;
        open_text(&world, lines_of_a);
        vim_world_split(&world);
        TEST_CHECK(vim_world_keys(&world, ":%s/a/b/gc<CR>") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
        const uint32_t asks = world.window;
        (void)mode_changed(&world, asks);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, others[index]) == BLK_OK);
        // The app has to take the question away from the other window.
        TEST_CHECK(mode_changed(&world, asks));
        vim_world_go(&world);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        TEST_CHECK(vim_world_keys(&world, "y<Esc>") == BLK_OK);
        const uint64_t cursor = vim_world_state(&world).cursor;
        vim_world_check(&world, texts[index], cursor);
        vim_world_close(&world);
    }
}

/// The document only knows its last command, so nothing is where it was.
static void two_edits_of_the_app_end_what_was_open(void) {
    vim_world world;
    open_text(&world, lines_of_a);
    TEST_CHECK(vim_world_keys(&world, ":%s/a/b/gc<CR>") == BLK_OK);
    vim_world_edit(&world, 6, 26, "");
    vim_world_edit(&world, 0, 5, "");
    TEST_CHECK(vim_world_keys(&world, "y<Esc>") == BLK_OK);
    vim_world_check(&world, "\n", 0);
    vim_world_close(&world);
    open_text(&world, lines_of_a);
    TEST_CHECK(vim_world_keys(&world, ":%s/a/b/gc<CR>") == BLK_OK);
    vim_world_edit(&world, 0, 0, "import x\n");
    vim_world_edit(&world, 0, 0, "import y\n");
    TEST_CHECK(vim_world_keys(&world, "y<Esc>") == BLK_OK);
    vim_world_check(&world, "import y\nimport x\none a\ntwo a\nthree a\nfour a", 22);
    vim_world_close(&world);
    // The rows of a block that are left are only the one of the cursor.
    open_text(&world, lines_of_a);
    TEST_CHECK(vim_world_keys(&world, "<C-v>jjIx") == BLK_OK);
    vim_world_edit(&world, 8, 16, "");
    vim_world_edit(&world, 8, 18, "");
    TEST_CHECK(vim_world_keys(&world, "y") == BLK_OK);
    vim_world_check(&world, "xyone a\nxr a", 2);
    vim_world_close(&world);
    // The insert starts where the cursor went, and CTRL-U does not go before it.
    open_text(&world, lines_of_a);
    TEST_CHECK(vim_world_keys(&world, "jAbc") == BLK_OK);
    vim_world_edit(&world, 0, 6, "");
    vim_world_edit(&world, 0, 3, "");
    TEST_CHECK(vim_world_keys(&world, "x<C-u>") == BLK_OK);
    vim_world_check(&world, " abc\nthree a\nfour a", 4);
    vim_world_close(&world);
}

/// The keys of a `:g` that asked something are of nobody after its question went away.
static void a_question_that_ends_leaves_the_other_window_free(void) {
    vim_world world;
    open_text(&world, lines_of_a);
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, ":g/a/s/a/b/c<CR>") == BLK_OK);
    vim_world_edit(&world, 0, 0, "x");
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, lines_of_a, 0);
    vim_world_close(&world);
}

/// What the app asks for in Insert mode leaves nothing open when the insert ends in another way.
static void the_end_of_an_insert_closes_the_commands_of_the_app(void) {
    static const char first[] = "one two\nthree";
    vim_world world;
    open_text(&world, first);
    TEST_CHECK(vim_world_keys(&world, "ihello") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "set hlsearch") == BLK_OK);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, world.time) == BLK_OK);
    vim_world_check(&world, "helloone two\nthree", 4);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    vim_world_check(&world, first, 0);
    // The mouse selects, and then it is a click.
    TEST_CHECK(vim_world_keys(&world, "ihello") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "set hlsearch") == BLK_OK);
    vim_world_select(&world, 2, 5);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
    vim_world_click(&world, 1);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    vim_world_check(&world, first, 0);
    // An operator that waited for the end of the line of `:`.
    TEST_CHECK(vim_world_keys(&world, "c:normal! xp<CR>") == BLK_OK);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, world.time) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    vim_world_check(&world, first, 0);
    // What is typed after the command is of the same insert.
    TEST_CHECK(vim_world_keys(&world, "ihel") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "set hlsearch") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "lo<Esc>u") == BLK_OK);
    vim_world_check(&world, first, 0);
    vim_world_close(&world);
}

/// Escape from the app ends what goes on in any window, and each one goes on after it.
static void an_escape_ends_the_commands_of_the_other_window(void) {
    vim_world world;
    vim_world_open(
        &world, vim_piece("one two\nthree"), 0, (vim_world_size){.document_bytes = 4096});
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "99999ix<Esc>") == BLK_OK);
    TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0);
    vim_world_go(&world);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, world.time) == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) == 0);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
    world.gives_room = true;
    TEST_CHECK(vim_world_keys(&world, "y<Esc>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    vim_world_close(&world);
}

/// A mapping that goes round ends the `:normal` that typed it, and what it did is a step of undo.
static void a_mapping_that_goes_round_leaves_nothing_open(void) {
    vim_world world;
    open_text(&world, "one two\nthree");
    TEST_CHECK(vim_world_command(&world, "nmap P Q") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "nmap Q P") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, ":%normal xP<CR>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).message_level == BLK_VIM_FAILS);
    vim_world_check(&world, "ne two\nthree", 0);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    vim_world_check(&world, "one two\nthree", 0);
    vim_world_close(&world);
}

/// `q` waits for its name in one window, and the macro of the other one goes on.
static void a_macro_of_another_window_goes_on(void) {
    vim_world world;
    open_text(&world, "one\ntwo");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "q") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "qa") == BLK_OK);
    vim_world_go(&world);
    const blk_vim_event nothing = {.size = sizeof(nothing)};
    blk_vim_event event = nothing;
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) event = nothing;
    TEST_CHECK(vim_world_keys(&world, "j") == BLK_OK);
    bool rings = false;
    while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
        if (event.kind == BLK_VIM_EVENT_BELL) rings = true;
    }
    TEST_CHECK(rings);
    TEST_CHECK(vim_world_state(&world).recording == 'a');
    TEST_CHECK(vim_world_state(&world).keys.text_bytes == 0);
    vim_world_check(&world, "one\ntwo", 0);
    vim_world_close(&world);
}

/// The key of one window ends the mapping that waits in the other one, which may ask something.
static void a_mapping_that_asks_keeps_the_keys(void) {
    static const char *const maps[] = {
        "nmap Q :g/a/s/a/b/gc<CR>", "nmap Q :s/a/b/gc<Bar>s/b/y/<CR>"};
    static const char *const texts[] = {"b b b\nb b\nx y", "y b b\na b\nx y"};
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world world;
        open_text(&world, "a b a\na b\nx y");
        vim_world_split(&world);
        TEST_CHECK(vim_world_command(&world, maps[index]) == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "nmap QQ x") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "Q") == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, "l") == BLK_BUSY);
        vim_world_go(&world);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
        TEST_CHECK(vim_world_keys(&world, index == 0 ? "yyy" : "yy") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_check(&world, texts[index], vim_world_state(&world).cursor);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, "l") == BLK_OK);
        vim_world_close(&world);
    }
}

typedef struct click_case {
    const char *keys;
    uint64_t place;
    const char *more;
    const char *text;
} click_case;

/// A click in Insert mode starts another insert, as an arrow key does.
static void a_click_starts_another_insert(void) {
    // What Vim 9.1 does with the mouse of a terminal.
    static const click_case cases[] = {{"ihello ", 3, "y<Esc>.", "helyylo one two"},
        {"ihello ", 3, "y<Esc>u", "hello one two"}, {"ihello ", 3, "y<Esc>uu", "one two"},
        {"5ix", 2, "<Esc>", "xone two"}, {"5ix", 2, "y<Esc>", "xoyne two"},
        {"ihello <C-v>", 3, "y<Esc>", "helylo one two"},
        // The same place is no move.
        {"ihello ", 6, "y<Esc>u", "one two"}, {"3ix", 1, "<Esc>", "xxxone two"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const click_case *one = &cases[index];
        vim_world world;
        open_text(&world, "one two");
        TEST_CHECK(vim_world_keys(&world, one->keys) == BLK_OK);
        vim_world_click(&world, one->place);
        TEST_CHECK(vim_world_keys(&world, one->more) == BLK_OK);
        vim_world_check(&world, one->text, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// The app closes a bracket and puts the cursor before it: the insert goes on.
static void a_bracket_of_the_app_does_not_end_the_insert(void) {
    vim_world world;
    open_text(&world, "one\ntwo");
    TEST_CHECK(vim_world_keys(&world, "if(") == BLK_OK);
    vim_world_edit(&world, 2, 2, ")");
    vim_world_click(&world, 2);
    TEST_CHECK(vim_world_keys(&world, "a<Esc>") == BLK_OK);
    vim_world_check(&world, "f(a)one\ntwo", 2);
    // `.` is what the person typed.
    TEST_CHECK(vim_world_keys(&world, "j0.") == BLK_OK);
    vim_world_check(&world, "f(a)one\nf(atwo", 10);
    vim_world_close(&world);
    // A proposal goes before the cursor, in the place of what was typed of it, and `.` has it.
    open_text(&world, "\n");
    TEST_CHECK(vim_world_keys(&world, "ipri") == BLK_OK);
    vim_world_edit(&world, 0, 3, "print");
    vim_world_click(&world, 5);
    TEST_CHECK(vim_world_keys(&world, "x<Esc>j.") == BLK_OK);
    vim_world_check(&world, "printx\nprintx", 12);
    vim_world_close(&world);
}

/// The count is of who types Escape. The other ways to end an insert leave one copy, and take away
/// no step of undo to write more.
static void only_escape_does_the_count(void) {
    for (uint32_t way = 0; way < 3; way += 1) {
        vim_world world;
        vim_world_open(
            &world, vim_piece("one two\nthree"), 0, (vim_world_size){.document_bytes = 4096});
        TEST_CHECK(vim_world_keys(&world, "x9999ihello") == BLK_OK);
        const char *text = "hellone two\nthree";
        if (way == 0) {
            TEST_CHECK(blk_vim_escape(world.vim, world.window, world.time) == BLK_OK);
        } else if (way == 1) {
            vim_world_select(&world, 2, 4);
            TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
            TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_VISUAL);
        } else {
            TEST_CHECK(vim_world_command(&world, "normal! x") == BLK_OK);
            text = "hellne two\nthree";
        }
        vim_world_check(&world, text, vim_world_state(&world).cursor);
        TEST_CHECK(vim_world_keys(&world, "<Esc>9u") == BLK_OK);
        vim_world_check(&world, "one two\nthree", 0);
        vim_world_close(&world);
    }
    vim_world world;
    open_text(&world, "one two");
    TEST_CHECK(vim_world_keys(&world, ":normal! 5ix<CR>") == BLK_OK);
    vim_world_check(&world, "xxxxxone two", 4);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_text_of_windows_has_one_break_for_each_line),
        TEST_CASE(a_document_of_windows_takes_a_literal_enter),
        TEST_CASE(a_clipboard_of_windows_has_one_break_for_each_line),
        TEST_CASE(a_question_ends_with_the_text_it_asks_about),
        TEST_CASE(two_edits_of_the_app_end_what_was_open),
        TEST_CASE(a_question_that_ends_leaves_the_other_window_free),
        TEST_CASE(the_end_of_an_insert_closes_the_commands_of_the_app),
        TEST_CASE(an_escape_ends_the_commands_of_the_other_window),
        TEST_CASE(a_mapping_that_goes_round_leaves_nothing_open),
        TEST_CASE(a_macro_of_another_window_goes_on), TEST_CASE(a_mapping_that_asks_keeps_the_keys),
        TEST_CASE(a_click_starts_another_insert),
        TEST_CASE(a_bracket_of_the_app_does_not_end_the_insert),
        TEST_CASE(only_escape_does_the_count)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
