// What the app and the other windows do between two keys: texts, clicks, edits and answers.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "text/app.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void open_text(vim_world *world, const char *text) {
    vim_world_open(world, vim_piece(text), 0, (vim_world_size){0});
}

static void write_text(vim_world *world, const char *text) {
    TEST_CHECK(blk_vim_text(world->vim, world->window, vim_piece(text), world->time) == BLK_OK);
}

/// A text of the app that comes while a key waits for another one goes before both, also in what a
/// count and `.` write again.
static void a_text_comes_in_the_middle_of_two_keys(void) {
    static const struct {
        const char *before;
        const char *text;
        const char *after;
        const char *wanted;
    } rows[] = {{"i<C-v>", "3", "<Esc><Esc>", "3\x1b"},
        {"2i<C-v>", "3", "<Esc><Esc>",
            "3\x1b"
            "3\x1b"},
        {"2i<C-v>", "3", "a<Esc>", "3a3a"}, {"i<C-v>", "3", "<Esc><Esc>.", "33\x1b\x1b"},
        {"2i<C-v>", "x", "a<Esc>", "xaxa"}, {"i<C-v>", "x", "a<Esc>.", "xxaa"},
        {"2i<C-v>1", "x", "2<Esc><Esc>", "x\x0cx\x0c"}, {"2i<C-v>u", "e", "41 <Esc>", "eA eA "},
        {"2i<C-r>", "x", "a<Esc>", "xx"}, {"2i<C-v>", "", "65 <Esc>", "A A "}};
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        open_text(&world, "");
        TEST_CHECK(vim_world_keys(&world, rows[index].before) == BLK_OK);
        write_text(&world, rows[index].text);
        (void)vim_world_keys(&world, rows[index].after);
        char text[32];
        const uint32_t size = vim_world_text(&world, text, sizeof(text));
        if (size != strlen(rows[index].wanted) || memcmp(text, rows[index].wanted, size) != 0) {
            (void)fprintf(
                stderr, "%s, %s: %.*s\n", rows[index].before, rows[index].after, (int)size, text);
            wrong += 1;
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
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
    // The lines stay in all the rows, and after an arrow only one cursor goes on.
    TEST_CHECK(vim_world_keys(&world, "<Left>W<Esc>") == BLK_OK);
    vim_world_check(&world, "ax\nyWZbc\nax\nyZbc", 4);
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
    // At the end of a line too, where the document would take a `\r` for half of a line break.
    TEST_CHECK(vim_world_keys(&world, "<Esc>gg$r<C-v><CR>") == BLK_OK);
    vim_world_check(&world, "on\n\nZ\ntwo\n\n", 1);
    TEST_CHECK(vim_world_keys(&world, "uvr<CR>") == BLK_OK);
    vim_world_check(&world, "on\n\nZ\ntwo\n\n", 1);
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

/// The question gives back the mark of `''` that its search took, and the marks of what it changed.
/// They are also marks that the edit of the other window moves, or takes away (#793).
static void a_question_ends_after_the_marks_moved(void) {
    static const char *const before[] = {"/baz<CR>", "/last<CR>", "G", "?foo<CR>", ""};
    static const char *const asks[] = {":%s/foo/X/c<CR>y", ":%s/foo/X/c<CR>", ":%s/foo/X/gc<CR>nn"};
    static const char *const others[] = {"dd", "dj", "x", "J", "yyP", "O<Esc>", "yyp", ">>", "dG",
        ":g/a/d<CR>", ":m$<CR>", ":%s/o/0/g<CR>", ":%j<CR>", "Gdd", ":2,3d<CR>", "ddu",
        "ip\nq<Esc>"};
    const uint32_t count = sizeof(others) / sizeof(others[0]);
    for (uint32_t index = 0; index < 5U * 3U * count; index += 1) {
        vim_world world;
        open_text(&world, "foo\nbar foo\nbaz\nfoo\nlast");
        vim_world_split(&world);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, before[index % 5U]) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, asks[index / 5U % 3U]) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, others[index / 15U]) == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        // Each place that it still has is one of the text.
        TEST_CHECK(vim_world_keys(&world, "``''`[`]'.") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "<C-o><C-o><C-i>") == BLK_OK);
        vim_world_close(&world);
    }
}

/// `'[` is of the line where it started to look, which goes with the text as the match does. The
/// text may end before it now.
static void a_question_that_changed_something_ends_too(void) {
    for (uint32_t index = 0; index < 5; index += 1) {
        vim_world world;
        open_text(&world, "one\ntwo\nthree\nfoo foo foo");
        vim_world_split(&world);
        TEST_CHECK(vim_world_keys(&world, "G:s/foo/X/gc<CR>y") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
        if (index == 0) {
            vim_world_go(&world);
            TEST_CHECK(vim_world_keys(&world, "jdG") == BLK_OK);
            vim_world_go(&world);
        } else if (index == 4) { // The first one of the text, which is still there.
            vim_world_edit(&world, 0, 4, "");
        } else {
            vim_world_edit(&world, 3, 20, "");
            if (index == 3) vim_world_edit(&world, 2, 3, ""); // The document forgets the first.
        }
        if (index == 1) TEST_CHECK(vim_world_keys(&world, "y") == BLK_OK);
        if (index > 1) {
            TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        }
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        TEST_CHECK(vim_world_keys(&world, "<Esc>gg'[") == BLK_OK);
        static const char *const texts[] = {
            "one", "onefoo", "onefoo", "onfoo", "two\nthree\nX foo foo"};
        vim_world_check(&world, texts[index], index == 4 ? 10 : 0);
        vim_world_close(&world);
    }
}

/// The document only knows its last command, so nothing is where it was.
static void an_operator_ends_with_the_question_that_it_waits_for(void) {
    static const char *const text = "ao b\nco d\neo f\ngo h";
    static const char *const asks[] = {"d:g/o/s//x/c<CR>", "d:g/o/s//x/c<CR>y", "c:g/o/s//x/c<CR>"};
    for (uint32_t index = 0; index < 3; index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 6, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, asks[index]) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
        // Somebody else writes, so nothing is asked any more.
        vim_world_edit(&world, 0, 0, "import x\n");
        TEST_CHECK(vim_world_keys(&world, "<Ignore>") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        TEST_CHECK(vim_world_command(&world, "g/h/s/h/i/") == BLK_OK);
        char now[128];
        const uint32_t size = vim_world_text(&world, now, sizeof(now));
        now[size] = 0;
        const char *want = index == 1 ? "import x\nax b\nco d\neo f\ngo i"
                                      : "import x\nao b\nco d\neo f\ngo i";
        if (strcmp(now, want) != 0) (void)fprintf(stderr, "%s: [%s]\n", asks[index], now);
        TEST_CHECK(strcmp(now, want) == 0);
        vim_world_close(&world);
    }
}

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

/// The line that opens from Visual mode goes back to its area, whose start may be gone.
static void two_edits_of_the_app_move_the_area_below_a_line(void) {
    vim_world world;
    open_text(&world, "ab\ncd");
    TEST_CHECK(vim_world_keys(&world, "lvj/x") == BLK_OK);
    vim_world_edit(&world, 0, 0, "\xC3\xA9");
    vim_world_edit(&world, 0, 2, "\xF0\x9F\x98\x80");
    TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.mode == BLK_VIM_VISUAL);
    TEST_CHECK(state.anchor == state.cursor);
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
    TEST_CHECK(vim_world_keys(&world, "0x") == BLK_OK);
    vim_world_check(&world, lines_of_a, 0);
    vim_world_close(&world);
}

/// The app writes just where the cursors are, and each one stays on its letter, as after
/// `nvim_buf_set_text`.
static void an_edit_of_the_app_at_the_cursor_leaves_it_on_its_letter(void) {
    vim_world world;
    open_text(&world, "one two");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "w") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "w") == BLK_OK);
    vim_world_edit(&world, 4, 4, "new ");
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, "one new wo", 8);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "rz") == BLK_OK);
    vim_world_check(&world, "one new zo", 8);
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

/// Escape from the app ends the question of `:s` with all that was around it, and what comes after
/// is another step of undo.
static void an_escape_ends_a_question(void) {
    static const char *const before[] = {"", "ihel", "2ohel"};
    for (uint32_t index = 0; index < 2U * (sizeof(before) / sizeof(before[0])); index += 1) {
        const bool is_typed = index % 2U == 0;
        char kept[64];
        vim_world world;
        open_text(&world, "one two\nthree");
        TEST_CHECK(vim_world_keys(&world, before[index / 2U]) == BLK_OK);
        if (is_typed) TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
        (void)vim_world_text(&world, kept, sizeof(kept));
        if (is_typed) {
            TEST_CHECK(vim_world_keys(&world, ":%s/o/x/gc<CR>y") == BLK_OK);
        } else {
            TEST_CHECK(vim_world_command(&world, "%s/o/x/gc") == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, "y") == BLK_OK);
        }
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
        TEST_CHECK(blk_vim_escape(world.vim, world.window, world.time) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
        vim_world_check(&world, kept, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// A line that the other window opens moves the one where CTRL-O was, also when undo takes it out.
static void after_ctrl_o_the_line_goes_with_the_other_window(void) {
    static const char *const keys[] = {"ggOnew<Esc>", "ggOnew<Esc>u", "ggdd"};
    static const char *const texts[] = {"new\none\ntwox\nthree", "one\ntwox\nthree", "twox\nthree"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        open_text(&world, "one\ntwo\nthree");
        vim_world_split(&world);
        TEST_CHECK(vim_world_keys(&world, "jA<C-o>") == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, "zzx") == BLK_OK);
        vim_world_check(&world, texts[index], vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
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

static void define_note(vim_world *world) {
    TEST_CHECK(blk_vim_action_define(
                   world->vim, vim_piece("note"), BLK_VIM_ACTION_WAITS, vim_piece("")) == BLK_OK);
    TEST_CHECK(blk_vim_map(world->vim, BLK_VIM_MAP_NORMAL, vim_piece("X"),
                   vim_piece("<Plug>(note)")) == BLK_OK);
}

static void answer(vim_world *world, uint32_t number) {
    const blk_vim_reply reply = {.size = sizeof(reply)};
    TEST_CHECK(blk_vim_answer(world->vim, number, &reply, world->time) == BLK_OK);
}

static bool is_waiting(vim_world *world) {
    return (vim_world_state(world).flags & BLK_VIM_STATE_WAITING) != 0;
}

/// An action of the app changes the text before it answers, and the lines that are left go with it.
static void a_global_goes_to_its_lines_after_an_edit_of_the_app(void) {
    static const char *const commands[] = {":g/fn/normal X<CR>", ":1,4normal X<CR>"};
    // `:normal` goes to the line 1, 2, 3 and 4, whatever goes in before them.
    static const uint64_t steps[] = {13, 8};
    static const char *const texts[] = {
        "// note\nfn a\n// note\nfn b\n// note\nfn c\n// note\nfn d",
        "// note\n// note\n// note\n// note\nfn a\nfn b\nfn c\nfn d"};
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world world;
        open_text(&world, "fn a\nfn b\nfn c\nfn d");
        define_note(&world);
        TEST_CHECK(vim_world_keys(&world, commands[index]) == BLK_OK);
        for (uint32_t line = 0; line < 4; line += 1) {
            const uint32_t number = next_request(&world).request_number;
            const uint64_t cursor = vim_world_state(&world).cursor;
            TEST_CHECK(cursor == line * steps[index]);
            vim_world_edit(&world, cursor, cursor, "// note\n");
            answer(&world, number);
        }
        TEST_CHECK(!is_waiting(&world));
        // On its letter, after the last note: the line 8 and the line 5 in Neovim.
        vim_world_check(&world, texts[index], (3U * steps[index]) + 8U);
        vim_world_close(&world);
    }
    // Nobody knows where the lines are after two edits, and it says so.
    vim_world world;
    open_text(&world, "fn a\nfn b\nfn c\nfn d");
    define_note(&world);
    TEST_CHECK(vim_world_keys(&world, ":g/fn/normal X<CR>") == BLK_OK);
    const uint32_t number = next_request(&world).request_number;
    vim_world_edit(&world, 0, 0, "x\n");
    vim_world_edit(&world, 0, 0, "y\n");
    answer(&world, number);
    TEST_CHECK(!is_waiting(&world));
    TEST_CHECK(vim_world_state(&world).message_level == BLK_VIM_FAILS);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, "y\nx\nn a\nfn b\nfn c\nfn d", 4);
    vim_world_close(&world);
}

#define NOTE_LINES 8U
#define NOTE_BYTES 5U

/// An edit of whole lines, or in one of them, that leaves the numbers of the others as they are.
/// Answers the number of the line that went away, or NOTE_LINES.
static uint32_t random_note(vim_world *world, test_random *random) {
    char text[1024];
    static const char *const added[] = {"new\n", " z", "one\ntwo\n", "\nx"};
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    uint32_t line = test_random_next(random) % size;
    while (line > 0 && text[line - 1U] != '\n') line -= 1;
    uint32_t end = line;
    while (end < size && text[end] != '\n') end += 1;
    const uint32_t kind = test_random_next(random) % 5U;
    if (kind < 4) {
        const uint32_t place = kind % 2U == 0 ? line : end; // Before the line, or at its end.
        vim_world_edit(world, place, place, added[kind]);
        return NOTE_LINES;
    }
    const bool is_note = strncmp(text + line, "fn ", 3) == 0;
    const uint32_t number = is_note ? (uint32_t)(text[line + 3U] - '0') : NOTE_LINES;
    if (end < size) {
        vim_world_edit(world, line, end + 1U, "");
    } else if (line > 0) {
        vim_world_edit(world, line - 1U, end, "");
    } else {
        return NOTE_LINES;
    }
    return number;
}

/// Each line that is still there when its turn comes has it once, and in order.
static void a_global_goes_once_to_each_line_that_is_left(void) {
    test_random random = {.state = 201};
    for (uint32_t run = 0; run < 400; run += 1) {
        char text[1024];
        bool is_gone[NOTE_LINES + 1U] = {false};
        vim_world world;
        open_text(&world, "fn 0\nfn 1\nfn 2\nfn 3\nfn 4\nfn 5\nfn 6\nfn 7");
        define_note(&world);
        TEST_CHECK(vim_world_keys(&world, ":g/fn/normal X<CR>") == BLK_OK);
        uint32_t wanted = 0;
        while (is_waiting(&world)) {
            const uint32_t number = next_request(&world).request_number;
            const uint64_t cursor = vim_world_state(&world).cursor;
            const uint32_t size = vim_world_text(&world, text, sizeof(text));
            while (wanted < NOTE_LINES && is_gone[wanted]) wanted += 1;
            TEST_CHECK(wanted < NOTE_LINES);
            TEST_CHECK(cursor + NOTE_BYTES - 1U <= size);
            TEST_CHECK(text[cursor] == 'f' && text[cursor + 3U] == (char)('0' + wanted));
            wanted += 1;
            is_gone[random_note(&world, &random)] = true;
            answer(&world, number);
        }
        while (wanted < NOTE_LINES && is_gone[wanted]) wanted += 1;
        TEST_CHECK(wanted == NOTE_LINES);
        vim_world_close(&world);
    }
}

/// A window that did not see an edit of the app still does not after an edit of the other window.
static void a_window_sees_all_the_edits_since_its_last_key(void) {
    static const char *const others[] = {"u", "ggdd", "ggx", "ggddu", "<C-r>"};
    static const char *const texts[] = {"one\ntwo\ntree\nfour", "one\ntwo\ntree\nfour",
        "se x\none\ntwo\ntree\nfour", "use x\none\ntwo\ntree\nfour", "use x\none\ntwo\ntree\nfour"};
    for (uint32_t index = 0; index < 5; index += 1) {
        vim_world world;
        open_text(&world, "one\ntwo\nthree\nfour");
        vim_world_split(&world);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, "3Gl") == BLK_OK);
        vim_world_edit(&world, 0, 0, "use x\n");
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, others[index]) == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
        vim_world_check(&world, texts[index], vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// An insert, or an area, of a window goes on after an edit in the other one.
static void an_edit_of_another_window_is_not_a_click(void) {
    vim_world world;
    open_text(&world, "one\ntwo\nthree");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "j2ihel") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "Onew<Esc>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "lo<Esc>") == BLK_OK);
    vim_world_check(&world, "new\none\nhellohellotwo\nthree", 17); // A click forgets the count.
    TEST_CHECK(vim_world_keys(&world, "ggjVj") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "jOmore<Esc>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_VISUAL_LINE);
    TEST_CHECK(vim_world_keys(&world, "d") == BLK_OK);
    vim_world_check(&world, "new\nmore\nthree", 13);
    vim_world_close(&world);
}

static bool line_is(vim_world *world, const char *text) {
    const blk_piece line = vim_world_state(world).line;
    return line.text_bytes == strlen(text) && memcmp(line.text, text, strlen(text)) == 0;
}

/// The history is of all the windows, and the other one changes it while a line is open here.
static void a_line_goes_back_in_a_history_that_changed(void) {
    vim_world world;
    open_text(&world, "abc");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "/a<CR>/b<CR>/c<CR>/zz") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, ":set hi=1<CR>/a<CR>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "<C-p>") == BLK_OK);
    TEST_CHECK(line_is(&world, "a"));
    TEST_CHECK(vim_world_keys(&world, "<C-n>") == BLK_OK);
    TEST_CHECK(line_is(&world, "zz")); // What was typed here comes back.
    vim_world_close(&world);
    // It was in the middle of the history when it became shorter.
    open_text(&world, "abc");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "/a<CR>/b<CR>/c<CR>/zz<C-p>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, ":set hi=1<CR>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "<C-n>") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "<C-p>") == BLK_OK);
    TEST_CHECK(line_is(&world, "c"));
    vim_world_close(&world);
    // A longer one: the last line is the one of the other window.
    open_text(&world, "abc");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "/a<CR>/zz") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "/b<CR>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "<C-p>") == BLK_OK);
    TEST_CHECK(line_is(&world, "b"));
    TEST_CHECK(vim_world_keys(&world, "<C-n>") == BLK_OK);
    TEST_CHECK(line_is(&world, "zz"));
    vim_world_close(&world);
}

/// One long line takes out several short ones, also with the options as they are.
static void a_long_line_makes_the_history_shorter(void) {
    vim_world world;
    static char keys[16000];
    open_text(&world, "abc");
    vim_world_split(&world);
    for (uint32_t index = 0; index < 40; index += 1) {
        (void)snprintf(keys, sizeof(keys), "/%0400u<CR>", index);
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    }
    TEST_CHECK(vim_world_keys(&world, "/") == BLK_OK);
    vim_world_go(&world);
    (void)memset(keys, 'x', 1000);
    keys[1000] = 0;
    TEST_CHECK(vim_world_keys(&world, "/") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "<CR>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "<C-p>") == BLK_OK);
    TEST_CHECK(line_is(&world, keys));
    vim_world_close(&world);
}

static uint32_t ask_to_write(vim_world *world) {
    TEST_CHECK(vim_world_command(world, "w") == BLK_OK);
    const blk_vim_event event = next_request(world);
    TEST_CHECK((event.flags & BLK_VIM_EVENT_WAITS) == 0);
    TEST_CHECK(event.window_number == world->window);
    return event.request_number;
}

static void say(vim_world *world, uint32_t number, const char *message) {
    const blk_vim_reply reply = {
        .size = sizeof(reply), .is_failed = 1, .message = vim_piece(message)};
    TEST_CHECK(blk_vim_answer(world->vim, number, &reply, world->time) == BLK_OK);
}

static bool message_is(const vim_world *world, uint32_t window, const char *message) {
    blk_vim_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_vim_state_get(world->vim, window, &state) == BLK_OK);
    return state.message.text_bytes == strlen(message) &&
           (message[0] == 0 || memcmp(state.message.text, message, strlen(message)) == 0);
}

/// A file is written in its own time, and what went wrong is told where it was asked.
static void a_late_answer_shows_where_it_was_asked(void) {
    vim_world world;
    open_text(&world, "one two");
    TEST_CHECK(blk_vim_command_define(world.vim, vim_piece("write"), 1, 0) == BLK_OK);
    vim_world_split(&world);
    const uint32_t first = world.window;
    const uint32_t number_first = ask_to_write(&world);
    vim_world_go(&world);
    const uint32_t second = world.window;
    TEST_CHECK(first != second);
    const uint32_t number_second = ask_to_write(&world);
    say(&world, number_second, "No room on the disk");
    TEST_CHECK(message_is(&world, first, ""));
    TEST_CHECK(message_is(&world, second, "No room on the disk"));
    say(&world, number_first, "It is read only");
    TEST_CHECK(message_is(&world, first, "It is read only"));
    TEST_CHECK(message_is(&world, second, "No room on the disk"));
    // Sixty-four of them may be on their way.
    const uint32_t old = ask_to_write(&world);
    for (uint32_t index = 0; index < 63; index += 1) (void)ask_to_write(&world);
    say(&world, old, "This one is known");
    TEST_CHECK(message_is(&world, second, "This one is known"));
    (void)ask_to_write(&world);
    const uint32_t last = ask_to_write(&world);
    say(&world, old + 1U, "This one is too old");
    TEST_CHECK(!message_is(&world, first, "This one is too old"));
    TEST_CHECK(!message_is(&world, second, "This one is too old"));
    // The window was closed, and another one has its number.
    TEST_CHECK(blk_vim_window_close(world.vim, second) == BLK_OK);
    uint32_t again = 0;
    TEST_CHECK(
        blk_vim_window_open(world.vim, world.document, world.editor, NULL, &again) == BLK_OK);
    TEST_CHECK(again == second);
    say(&world, last, "Nobody asked this");
    TEST_CHECK(message_is(&world, first, "It is read only"));
    TEST_CHECK(message_is(&world, again, ""));
    TEST_CHECK(blk_vim_window_close(world.vim, again) == BLK_OK);
    world.window = first;
    vim_world_close(&world);
}

/// As an app that turns the Vim mode off and on. The history of the document stays.
static void open_again(vim_world *world) {
    const blk_vim_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world->memory)};
    blk_vim_destroy(world->vim);
    TEST_CHECK(blk_vim_create(&options, &world->vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(
                   world->vim, world->document, world->editor, NULL, &world->window) == BLK_OK);
}

/// The cursor of an old change is not the one of a new change.
static void undo_knows_the_changes_of_another_engine(void) {
    for (uint32_t with_app = 0; with_app < 2; with_app += 1) {
        vim_world world;
        open_text(&world, "1\n2\n3\n4\n5\n6");
        TEST_CHECK(vim_world_keys(&world, "5Gx") == BLK_OK);
        if (with_app != 0) vim_world_edit(&world, 10, 10, "!");
        open_again(&world);
        TEST_CHECK(vim_world_keys(&world, "ggxjx") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "uu") == BLK_OK);
        vim_world_check(&world, with_app != 0 ? "1\n2\n3\n4\n\n6!" : "1\n2\n3\n4\n\n6", 0);
        TEST_CHECK(vim_world_keys(&world, with_app != 0 ? "uu" : "u") == BLK_OK);
        vim_world_check(&world, "1\n2\n3\n4\n5\n6", 8);
        TEST_CHECK(vim_world_keys(&world, "3<C-r>") == BLK_OK);
        open_again(&world);
        TEST_CHECK(vim_world_keys(&world, "Gx") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "9u") == BLK_OK);
        vim_world_check(&world, "1\n2\n3\n4\n5\n6", vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// What the app does between `ys` with its motion and the letter that surrounds.
typedef struct surround_case {
    const char *text;
    const char *keys;
    uint32_t start; // Of the edit of the app.
    uint32_t end;
    const char *written;
    uint32_t edits; // How many times, at the same place.
    const char *after;
} surround_case;

static void open_surround(vim_world *world, const char *text) {
    open_text(world, text);
    TEST_CHECK(vim_world_command(world, "nmap ys <Plug>(surround-add)") == BLK_OK);
    TEST_CHECK(vim_world_command(world, "nmap yss <Plug>(surround-line)") == BLK_OK);
    TEST_CHECK(vim_world_command(world, "xmap S <Plug>(surround-visual)") == BLK_OK);
}

static void a_surround_goes_with_its_text(void) {
    static const char three[] = "one two\nthree four\nfive six";
    static const surround_case cases[] = {
        {three, "jysiw", 0, 0, "", 0, "one two\n(three) four\nfive six"},
        {three, "Gysiw", 0, 19, "", 1, "(five) six"},
        {three, "jysiw", 0, 0, "import a\n", 1, "import a\none two\n(three) four\nfive six"},
        {three, "ysiw", 0, 0, "import a\n", 1, "import a\n(one) two\nthree four\nfive six"},
        {three, "ysiw", 3, 3, "s", 1, "(one)s two\nthree four\nfive six"},
        {three, "ysiw", 1, 2, "NN", 1, "(oNNe) two\nthree four\nfive six"},
        {three, "jyss", 0, 8, "", 1, "(three four)\nfive six"},
        {three, "jVS", 0, 8, "", 1, "(three four)\nfive six"},
        {three, ":set surroundstyle=vim<CR>jVS", 0, 8, "", 1, "(\n\tthree four\n)\nfive six"},
        {three, "jl<C-v>jS", 0, 8, "", 1, "t(h)ree four\nf(i)ve six"},
        // What is not there any more is not surrounded, and nothing else is.
        {three, "jysiw", 0, 19, "", 1, "five six"},
        {three, "Gysiw", 0, 27, "", 1, ""},
        {three, "Gl<C-v>S", 18, 27, "", 1, "one two\nthree four"},
        {three, "Gysiw", 0, 27, "x", 1, "x"},
        // The document only knows the last one of some edits.
        {three, "Gysiw", 0, 9, "", 2, "\nfive six"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const surround_case *one = &cases[index];
        vim_world world;
        open_surround(&world, one->text);
        TEST_CHECK(vim_world_keys(&world, one->keys) == BLK_OK);
        for (uint32_t edit = 0; edit < one->edits; edit += 1) {
            vim_world_edit(&world, one->start, one->end, one->written);
        }
        TEST_CHECK(vim_world_keys(&world, ")") == BLK_OK);
        vim_world_check(&world, one->after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// With `sw=0` a level is one tab, as in the settings that the guide gives.
static void a_surround_of_lines_keeps_their_tabs(void) {
    static const struct {
        const char *settings;
        const char *keys;
        const char *after;
    } cases[] = {
        {"setlocal ts=4 sw=4 noet", "jVS}", "if (a)\n\t{\n\t\tfoo(\tb);\n\t}\nx"},
        {"setlocal ts=4 sw=0 noet", "jVS}", "if (a)\n\t{\n\t\tfoo(\tb);\n\t}\nx"},
        {"setlocal ts=8 sw=0 noet", "jVS}", "if (a)\n\t{\n\t\tfoo(\tb);\n\t}\nx"},
        {"setlocal ts=2 sw=2 et", "jVS}", "if (a)\n\t{\n    foo(  b);\n\t}\nx"},
        {"setlocal ts=2 sw=0 et", "jVS}", "if (a)\n\t{\n    foo(  b);\n\t}\nx"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        open_surround(&world, "if (a)\n\tfoo(\tb);\nx");
        TEST_CHECK(vim_world_command(&world, "set surroundstyle=vim") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, cases[index].settings) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// Each window has its own, and the edits of the other one move it.
static void a_surround_is_of_its_window(void) {
    static const struct {
        const char *keys; // In the other window, meanwhile.
        const char *after;
    } cases[] = {{"Gkysiw<Esc>", "one two\n(three) four\nfive six"},
        {"ggysiw]", "[one] two\n(three) four\nfive six"},
        {"ggOnew<Esc>", "new\none two\n(three) four\nfive six"}, {"ggdd", "(three) four\nfive six"},
        {"ggddu", "one two\n(three) four\nfive six"}, {"ggdG", ""}, {"ggjdd", "one two\nfive six"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        open_surround(&world, "one two\nthree four\nfive six");
        vim_world_split(&world);
        TEST_CHECK(vim_world_keys(&world, "ggjysiw") == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_go(&world);
        TEST_CHECK(vim_world_keys(&world, ")") == BLK_OK);
        vim_world_check(&world, cases[index].after, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// The rows of a block that wait for the end of the insert are of a text that nobody else changes.
static void an_edit_of_the_app_ends_the_rows_that_wait(void) {
    vim_world world;
    open_text(&world, "one\ntwo\nsix");
    TEST_CHECK(vim_world_keys(&world, "<C-v>jIab<Left>") == BLK_OK);
    vim_world_check(&world, "abone\ntwo\nsix", 1);
    vim_world_edit(&world, 6, 7, "\xC3\xA9"); // As many letters, and one byte more.
    TEST_CHECK(vim_world_keys(&world, "c<Esc>") == BLK_OK);
    vim_world_check(&world, "acbone\n\xC3\xA9wo\nsix", 0);
    vim_world_close(&world);
    // The sizes are the same, but the lines are others.
    open_text(&world, "one\ntwo\nsix");
    TEST_CHECK(vim_world_keys(&world, "<C-v>jIab<Left>") == BLK_OK);
    vim_world_edit(&world, 6, 13, "a\nbcdef");
    TEST_CHECK(vim_world_keys(&world, "c<Esc>") == BLK_OK);
    vim_world_check(&world, "acbone\na\nbcdef", 0);
    vim_world_close(&world);
}

/// The place where a command was typed goes with its text, and the one of an area of the mouse is
/// where the button went down.
static void an_undo_goes_where_the_text_of_its_command_is(void) {
    vim_world world;
    open_text(&world, "one two three\nfour");
    TEST_CHECK(vim_world_keys(&world, "wv") == BLK_OK);
    vim_world_edit(&world, 0, 0, "ab\n");
    TEST_CHECK(vim_world_keys(&world, "edG0u") == BLK_OK);
    vim_world_check(&world, "ab\none two three\nfour", 7);
    static const uint64_t ends[][3] = {{7, 10, 7}, {10, 7, 9}};
    for (uint32_t index = 0; index < 2; index += 1) {
        TEST_CHECK(vim_world_keys(&world, "<Esc>gg0") == BLK_OK);
        vim_world_select(&world, ends[index][0], ends[index][1]);
        TEST_CHECK(vim_world_keys(&world, "dG0u") == BLK_OK);
        vim_world_check(&world, "ab\none two three\nfour", ends[index][2]);
    }
    vim_world_close(&world);
}

/// The steps of undo that are older than the places that a buffer keeps leave the cursor in the
/// first line that changed.
static void an_undo_of_an_old_step_goes_to_its_line(void) {
    for (uint32_t more = BK_VIM_UNDO_CURSORS - 1U; more <= BK_VIM_UNDO_CURSORS; more += 1) {
        vim_world world;
        open_text(&world, "one two\n");
        TEST_CHECK(vim_world_keys(&world, "wxj") == BLK_OK);
        for (uint32_t step = 0; step < more; step += 1) {
            TEST_CHECK(vim_world_keys(&world, "ix<Esc>") == BLK_OK);
        }
        for (uint32_t step = 0; step < more; step += 1) {
            TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
        }
        TEST_CHECK(vim_world_keys(&world, "G0u") == BLK_OK);
        vim_world_check(&world, "one two\n", more < BK_VIM_UNDO_CURSORS ? 4 : 0);
        vim_world_close(&world);
    }
}

/// The clock of the app, in seconds, for the next key.
static void at_second(vim_world *world, uint64_t second) {
    world->time = second * 1000U;
}

static uint32_t letters_left(const vim_world *world) {
    return (uint32_t)blk_text_end(blk_document_text(world->document)).byte;
}

/// Neovim 0.13 answered these with four letters that went away, each one at a second, and the
/// commands at 7. It goes to the change that is nearest to the moment, and always to one more. Of
/// two that are as near, to the text of the older one.
static void a_moment_is_in_seconds(void) {
    static const struct {
        uint32_t seconds[4];
        const char *commands[5];
        uint32_t left[5];
    } cases[] = {
        {{0, 2, 3, 6}, {"earlier 1s"}, {5}},
        {{0, 2, 3, 6}, {"earlier 2s"}, {5}},
        {{0, 2, 3, 6}, {"earlier 3s"}, {6}},
        {{0, 2, 3, 6}, {"earlier 4s"}, {6}},
        {{0, 2, 3, 6}, {"earlier 5s"}, {7}},
        {{0, 2, 3, 6}, {"earlier 6s"}, {8}},
        {{0, 2, 3, 6}, {"earlier 7s"}, {8}},
        {{0, 2, 3, 6}, {"earlier 20s"}, {8}},
        {{0, 2, 3, 6}, {"earlier 1m"}, {8}},
        {{0, 2, 3, 6}, {"earlier 2s", "earlier 1s", "later 1s", "later 2s", "later 3s"},
            {5, 6, 5, 4, 4}},
        {{0, 2, 3, 6}, {"undo", "earlier 1s", "later 1s", "later 1s"}, {5, 6, 5, 4}},
        {{0, 2, 3, 6}, {"earlier 9", "later 1s", "later 2s", "later 1s"}, {8, 7, 6, 5}},
        {{0, 2, 3, 6}, {"earlier 9", "later 3s"}, {8, 5}},
        {{0, 2, 3, 6}, {"earlier 9", "later 4s"}, {8, 5}},
        {{0, 2, 3, 6}, {"earlier 9", "later 5s", "earlier 0s"}, {8, 4, 4}},
        {{0, 2, 3, 6}, {"earlier 9", "later 1m", "earlier 1h", "later 1d"}, {8, 4, 8, 4}},
        {{0, 2, 4, 6}, {"earlier 9", "later 1s", "later 3s"}, {8, 7, 6}},
        {{0, 2, 4, 6}, {"earlier 9", "later 5s", "earlier 1s"}, {8, 5, 7}},
        {{0, 2, 4, 4}, {"earlier 9", "later 3s"}, {8, 6}},
        {{0, 2, 4, 4}, {"earlier 9", "later 4s", "earlier 1s", "later 0s"}, {8, 4, 7, 6}},
        {{0, 2, 2, 4}, {"earlier 9", "later 1s"}, {8, 7}},
        {{0, 2, 2, 4}, {"earlier 2s", "later 1s"}, {7, 5}},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        open_text(&world, "abcdefgh");
        for (uint32_t step = 0; step < 4; step += 1) {
            at_second(&world, 1000U + cases[index].seconds[step]);
            TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
        }
        for (uint32_t at = 0; at < 5 && cases[index].commands[at] != NULL; at += 1) {
            at_second(&world, 1007);
            TEST_CHECK(vim_world_command(&world, cases[index].commands[at]) == BLK_OK);
            TEST_CHECK(letters_left(&world) == cases[index].left[at]);
        }
        vim_world_close(&world);
    }
}

/// What the app writes has no time of its own: it goes with the step before it, or alone if nothing
/// came after it.
static void a_moment_goes_over_the_steps_of_the_app(void) {
    vim_world world;
    open_text(&world, "abcdefgh");
    at_second(&world, 100);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_edit(&world, 0, 0, "----");
    at_second(&world, 200);
    TEST_CHECK(vim_world_command(&world, "earlier 5s") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 7);
    TEST_CHECK(vim_world_command(&world, "later 1s") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 11);
    at_second(&world, 210);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "earlier 50s") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 11);
    TEST_CHECK(vim_world_command(&world, "later 1s") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "earlier 100s") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 8);
    TEST_CHECK(vim_world_command(&world, "later 1s") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 7);
    TEST_CHECK(vim_world_command(&world, "later 9m") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 10);
    vim_world_close(&world);
}

/// The app may change the other lines, but not how many there are before the one that `U` knows.
/// What it writes in that one is not of `U`, which forgets the line then (#822).
static void big_u_after_the_app(void) {
    vim_world world;
    open_text(&world, "one\ntwo\nthree");
    TEST_CHECK(vim_world_keys(&world, "jx") == BLK_OK);
    vim_world_edit(&world, 0, 0, "-");
    TEST_CHECK(vim_world_keys(&world, "U") == BLK_OK);
    vim_world_check(&world, "-one\ntwo\nthree", 5);
    TEST_CHECK(vim_world_keys(&world, "U") == BLK_OK);
    vim_world_check(&world, "-one\nwo\nthree", 5);
    vim_world_edit(&world, 5, 5, "+");
    TEST_CHECK(vim_world_keys(&world, "U") == BLK_OK);
    vim_world_check(&world, "-one\n+wo\nthree", 6);
    // From there on it is the line with what the app wrote.
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, "-one\n+o\nthree", 6);
    TEST_CHECK(vim_world_keys(&world, "U") == BLK_OK);
    vim_world_check(&world, "-one\n+wo\nthree", 6);
    vim_world_edit(&world, 0, 0, "\n");
    TEST_CHECK(vim_world_keys(&world, "Ux") == BLK_OK);
    vim_world_check(&world, "\n-one\n+o\nthree", 7);
    // Of two edits between two keys only the last one is known.
    vim_world_edit(&world, 0, 0, "-");
    vim_world_edit(&world, 0, 0, "-");
    TEST_CHECK(vim_world_keys(&world, "U") == BLK_OK);
    vim_world_check(&world, "--\n-one\n+o\nthree", 9);
    vim_world_close(&world);
}

/// The line is of the text, so another window puts it back too.
static void big_u_in_another_window(void) {
    vim_world world;
    open_text(&world, "one\ntwo");
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "jx") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "U") == BLK_OK);
    vim_world_check(&world, "one\ntwo", 4);
    vim_world_close(&world);
}

/// A line that is larger than its place is only known by its number.
static void big_u_of_a_long_line(void) {
    static const char said[] = "The line is too long for U";
    static char line[BK_VIM_LAST_LINE_BYTES + 2U];
    for (uint32_t more = 0; more < 2; more += 1) {
        const uint32_t size = BK_VIM_LAST_LINE_BYTES + more;
        memset(line, 'a', size);
        line[size] = 0;
        vim_world world;
        open_text(&world, line);
        TEST_CHECK(vim_world_keys(&world, "xxU") == BLK_OK);
        const blk_vim_state state = vim_world_state(&world);
        const bool is_said = state.message.text_bytes == sizeof(said) - 1U &&
                             memcmp(state.message.text, said, sizeof(said) - 1U) == 0;
        TEST_CHECK(is_said == (more > 0));
        TEST_CHECK(letters_left(&world) == size - (more > 0 ? 2U : 0U));
        vim_world_close(&world);
    }
}

/// A step that is older than the ones that a buffer keeps has no time, so it goes up to it.
static void a_moment_ends_where_the_steps_are_too_old(void) {
    static const char said[] = "The time of older changes is not known";
    vim_world world;
    open_text(&world, "");
    at_second(&world, 100);
    for (uint32_t step = 0; step < BK_VIM_UNDO_CURSORS + 3U; step += 1) {
        TEST_CHECK(vim_world_keys(&world, "ix<Esc>") == BLK_OK);
    }
    TEST_CHECK(vim_world_command(&world, "earlier 1h") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 3);
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.message.text_bytes == sizeof(said) - 1U);
    TEST_CHECK(memcmp(state.message.text, said, sizeof(said) - 1U) == 0);
    TEST_CHECK(vim_world_command(&world, "earlier 1h") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 2);
    TEST_CHECK(vim_world_command(&world, "earlier 9") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 0);
    TEST_CHECK(vim_world_command(&world, "later 1h") == BLK_OK);
    TEST_CHECK(letters_left(&world) == 1);
    vim_world_close(&world);
}

/// A clock that nobody would have, and one that goes back.
static void a_moment_of_any_clock(void) {
    static const uint64_t clocks[] = {0, 1, UINT32_MAX, UINT64_MAX / 1000U, 5, 0};
    vim_world world;
    open_text(&world, "abcdefgh");
    for (uint32_t index = 0; index < 6; index += 1) {
        at_second(&world, clocks[index]);
        TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
        TEST_CHECK(letters_left(&world) == 7U - index);
    }
    for (uint32_t index = 0; index < 6; index += 1) {
        const uint32_t before = letters_left(&world);
        TEST_CHECK(vim_world_command(&world, "earlier 4294967295d") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "later 4294967295d") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "earlier 1s") == BLK_OK);
        TEST_CHECK(letters_left(&world) <= 8 && before <= 8);
    }
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_text_comes_in_the_middle_of_two_keys),
        TEST_CASE(a_text_of_windows_has_one_break_for_each_line),
        TEST_CASE(a_document_of_windows_takes_a_literal_enter),
        TEST_CASE(a_clipboard_of_windows_has_one_break_for_each_line),
        TEST_CASE(a_question_ends_with_the_text_it_asks_about),
        TEST_CASE(a_question_ends_after_the_marks_moved),
        TEST_CASE(a_question_that_changed_something_ends_too),
        TEST_CASE(two_edits_of_the_app_end_what_was_open),
        TEST_CASE(an_operator_ends_with_the_question_that_it_waits_for),
        TEST_CASE(two_edits_of_the_app_move_the_area_below_a_line),
        TEST_CASE(a_question_that_ends_leaves_the_other_window_free),
        TEST_CASE(an_edit_of_the_app_at_the_cursor_leaves_it_on_its_letter),
        TEST_CASE(the_end_of_an_insert_closes_the_commands_of_the_app),
        TEST_CASE(an_escape_ends_the_commands_of_the_other_window),
        TEST_CASE(a_mapping_that_goes_round_leaves_nothing_open),
        TEST_CASE(a_macro_of_another_window_goes_on), TEST_CASE(a_mapping_that_asks_keeps_the_keys),
        TEST_CASE(a_click_starts_another_insert),
        TEST_CASE(a_bracket_of_the_app_does_not_end_the_insert),
        TEST_CASE(only_escape_does_the_count),
        TEST_CASE(a_global_goes_to_its_lines_after_an_edit_of_the_app),
        TEST_CASE(a_global_goes_once_to_each_line_that_is_left),
        TEST_CASE(a_window_sees_all_the_edits_since_its_last_key),
        TEST_CASE(an_edit_of_another_window_is_not_a_click),
        TEST_CASE(a_line_goes_back_in_a_history_that_changed), TEST_CASE(an_escape_ends_a_question),
        TEST_CASE(after_ctrl_o_the_line_goes_with_the_other_window),
        TEST_CASE(a_long_line_makes_the_history_shorter),
        TEST_CASE(a_late_answer_shows_where_it_was_asked),
        TEST_CASE(undo_knows_the_changes_of_another_engine),
        TEST_CASE(a_surround_goes_with_its_text), TEST_CASE(a_surround_of_lines_keeps_their_tabs),
        TEST_CASE(a_surround_is_of_its_window),
        TEST_CASE(an_edit_of_the_app_ends_the_rows_that_wait),
        TEST_CASE(an_undo_goes_where_the_text_of_its_command_is),
        TEST_CASE(an_undo_of_an_old_step_goes_to_its_line), TEST_CASE(a_moment_is_in_seconds),
        TEST_CASE(a_moment_goes_over_the_steps_of_the_app),
        TEST_CASE(a_moment_ends_where_the_steps_are_too_old), TEST_CASE(a_moment_of_any_clock),
        TEST_CASE(big_u_after_the_app), TEST_CASE(big_u_in_another_window),
        TEST_CASE(big_u_of_a_long_line)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
