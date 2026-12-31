// The module as an app uses it.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "text/app.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void open_text(vim_world *world, const char *text) {
    vim_world_open(world, vim_piece(text), 0, (vim_world_size){0});
}

static void it_moves_and_types(void) {
    vim_world world;
    open_text(&world, "one two\nthree\n");
    TEST_CHECK(vim_world_keys(&world, "ljlh") == BLK_OK);
    vim_world_check(&world, "one two\nthree\n", 9);
    TEST_CHECK(vim_world_keys(&world, "iab<Esc>") == BLK_OK);
    vim_world_check(&world, "one two\ntabhree\n", 10);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    vim_world_check(&world, "one two\nthree\n", 9);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    vim_world_close(&world);
}

/// What Insert mode writes is typed for the proposals, and what the other modes do is not.
static void the_proposals_hear_what_is_typed(void) {
    vim_world world;
    open_text(&world, "a\n");
    app_memory memory = {.allocations = 0};
    blk_picks *picks = NULL;
    const blk_picks_options kept = {
        .size = sizeof(kept), .selection = BLK_PICKS_RECENT, .allocator = app_allocator(&memory)};
    TEST_CHECK(blk_picks_create(&kept, &picks) == BLK_OK);
    blk_completion_options options = {.size = sizeof(options),
        .items_max = 10,
        .text_bytes_max = 4096,
        .allocator = app_allocator(&memory),
        .editor = world.editor,
        .picks = picks};
    blk_completion *completion = NULL;
    TEST_CHECK(blk_completion_create(&options, &completion) == BLK_OK);
    const blk_piece letters = vim_piece(".");
    TEST_CHECK(blk_completion_sources_set(completion, &letters, 1) == BLK_OK);
    blk_editor_focus_set(world.editor, 1);
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_vim_key(world.vim, world.window, 'A', 1, NULL) == BLK_OK);
    TEST_CHECK(blk_completion_state_get(completion, &state) == BLK_OK);
    TEST_CHECK(state.request == 0 && state.is_quick == 0);
    TEST_CHECK(blk_vim_key(world.vim, world.window, 'b', 2, NULL) == BLK_OK);
    TEST_CHECK(blk_completion_state_get(completion, &state) == BLK_OK);
    TEST_CHECK(state.is_quick == 1);
    TEST_CHECK(blk_vim_key(world.vim, world.window, '.', 3, NULL) == BLK_OK);
    TEST_CHECK(blk_completion_state_get(completion, &state) == BLK_OK);
    TEST_CHECK(state.request != 0 && state.letter == '.' && state.unit == 3);
    // Also when the key takes away the indentation that a click left in another line.
    const uint32_t request = state.request;
    TEST_CHECK(vim_world_keys(&world, "<Esc>I <Esc>o") == BLK_OK);
    vim_world_click(&world, 4);
    TEST_CHECK(blk_vim_key(world.vim, world.window, '.', 3, NULL) == BLK_OK);
    vim_world_check(&world, " ab..\n\n", 5);
    TEST_CHECK(blk_completion_state_get(completion, &state) == BLK_OK);
    TEST_CHECK(state.request > request && state.letter == '.');
    // Half of a pair of UTF-16 is no letter.
    TEST_CHECK(blk_vim_key(world.vim, world.window, 0xD800U, 4, NULL) == BLK_INVALID);
    // Nor is one that is refused, while a command of another window waits for its answer (#795).
    TEST_CHECK(
        blk_vim_command_define(world.vim, vim_piece("Save"), 4, BLK_VIM_COMMAND_WAITS) == BLK_OK);
    TEST_CHECK(blk_completion_state_get(completion, &state) == BLK_OK);
    const uint32_t last = state.request;
    vim_world_split(&world);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, ":Save<CR>") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
    TEST_CHECK(blk_vim_key(world.vim, world.window, '.', 5, NULL) == BLK_BUSY);
    vim_world_check(&world, " ab..\n\n", 5);
    TEST_CHECK(blk_completion_state_get(completion, &state) == BLK_OK);
    TEST_CHECK(state.request == last);
    blk_completion_destroy(completion);
    blk_picks_destroy(picks);
    vim_world_close(&world);
}

/// The text and what undo leaves, step by step, until there is nothing to undo.
static void undo_check(vim_world *world, const char *const texts[]) {
    static char text[2048];
    for (uint32_t step = 0; texts[step] != NULL; step += 1) {
        (void)vim_world_text(world, text, sizeof(text));
        if (strcmp(text, texts[step]) != 0) {
            (void)fprintf(stderr, "after %u undos: [%s], and not [%s]\n", step, text, texts[step]);
        }
        TEST_CHECK(strcmp(text, texts[step]) == 0);
        const bool is_last = texts[step + 1U] == NULL;
        TEST_CHECK((blk_document_undo(world->document, NULL) == BLK_OK) == !is_last);
    }
}

static void other_edit(vim_world *world, uint64_t place, const char *text, uint32_t flags) {
    const blk_edit edit = {
        .start = place, .end = place, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {
        .size = sizeof(command), .flags = flags, .edits = &edit, .count = 1, .tag = 7};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
}

/// Somebody else writes in the middle of an insert: the app, another window, or the undo of
/// another window. What is typed after it is another step of undo (#797).
static void what_is_typed_after_another_one_is_another_step(void) {
    static const char *const start = "one two\nthree\n";
    vim_world world;
    uint32_t tag = 0;
    open_text(&world, start);
    TEST_CHECK(vim_world_keys(&world, "ihi") == BLK_OK);
    other_edit(&world, 12, "NEW", 0);
    TEST_CHECK(blk_document_undo_tag(world.document, 0, &tag) == BLK_OK && tag == 7);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    TEST_CHECK(blk_document_undo_tag(world.document, 0, &tag) == BLK_OK);
    TEST_CHECK(tag >= BLK_VIM_TAG_FIRST);
    TEST_CHECK(vim_world_keys(&world, "y<Esc>") == BLK_OK);
    undo_check(&world, (const char *const[]){"hixyone two\nthNEWree\n", "hione two\nthNEWree\n",
                           "hione two\nthree\n", start, NULL});
    vim_world_close(&world);

    // If the app says that it goes on with the step that is open, all of it is one.
    open_text(&world, start);
    TEST_CHECK(vim_world_keys(&world, "ihi") == BLK_OK);
    other_edit(&world, 12, "NEW", BLK_COMMAND_CONTINUES);
    TEST_CHECK(vim_world_keys(&world, "x<Esc>") == BLK_OK);
    undo_check(&world, (const char *const[]){"hixone two\nthNEWree\n", start, NULL});
    vim_world_close(&world);

    // Another window of the same document writes, and goes back.
    open_text(&world, start);
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "ihi ") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "j$x") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "there ") == BLK_OK);
    undo_check(&world, (const char *const[]){"hi there one two\nthre\n", "hi one two\nthre\n",
                           "hi one two\nthree\n", start, NULL});
    vim_world_close(&world);
    open_text(&world, start);
    vim_world_split(&world);
    TEST_CHECK(vim_world_keys(&world, "jx") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "ihi ") == BLK_OK);
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK); // The `hi `, so nothing of it is left.
    vim_world_go(&world);
    TEST_CHECK(vim_world_keys(&world, "there ") == BLK_OK);
    undo_check(
        &world, (const char *const[]){"there one two\nhree\n", "one two\nhree\n", start, NULL});
    vim_world_close(&world);
}

typedef struct text_world {
    char text[256];
    char line[256];
    char keys[64];
    blk_vim_state state;
    blk_result done;
} text_world;

static void text_give(text_world *self, const char *before, const char *letters, bool is_text) {
    vim_world world;
    open_text(&world, "one two one\nthree one\nfour");
    TEST_CHECK(vim_world_keys(&world, "\"ayiw") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, before) == BLK_OK);
    const blk_piece piece = vim_piece(letters);
    self->done = is_text ? blk_vim_text(world.vim, world.window, piece, world.time)
                         : blk_vim_keys(world.vim, world.window, piece, 0, world.time);
    (void)vim_world_text(&world, self->text, sizeof(self->text));
    self->state = vim_world_state(&world);
    const blk_vim_state *state = &self->state;
    (void)snprintf(self->line, sizeof(self->line), "%.*s", (int)state->line.text_bytes,
        (const char *)state->line.text);
    (void)snprintf(self->keys, sizeof(self->keys), "%.*s", (int)state->keys.text_bytes,
        (const char *)state->keys.text);
    vim_world_close(&world);
}

/// What the header says of `blk_vim_text`: outside of Insert mode each letter of it is a key. So it
/// is wherever a letter is asked for, as in the question of `:s` with `c`, or after a CTRL-R
/// (#796).
static void a_text_is_keys_outside_of_insert_mode(void) {
    static const char *const before[] = {"", "3", "d", "f", "r", "\"", "q", "m", "'", "g", "z", "v",
        "V", "<C-v>", "vi", "<C-w>", "<C-Bslash>", ":", ":s/o/x/c<CR>", ":%s/o/x/gc<CR>",
        ":g/o/s//x/c<CR>", ":<C-r>", ":<C-r><C-r>", ":<C-v>", ":<C-v>u0", ":<C-k>", ":<C-k>a",
        ":<C-Bslash>", "/", "/<C-r>", "/<C-v>", "/<C-k>", "d/o", "i<C-o>:<C-r>"};
    static const char *const letters[] = {"a", "y", "n", "q", "l", "j", "e", "6", ":", "ya", "nq"};
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sizeof(before) / sizeof(before[0]); index += 1) {
        for (uint32_t which = 0; which < sizeof(letters) / sizeof(letters[0]); which += 1) {
            text_world text;
            text_world keys;
            text_give(&text, before[index], letters[which], true);
            text_give(&keys, before[index], letters[which], false);
            const bool is_right = text.done == keys.done && strcmp(text.text, keys.text) == 0 &&
                                  strcmp(text.line, keys.line) == 0 &&
                                  strcmp(text.keys, keys.keys) == 0 &&
                                  text.state.mode == keys.state.mode &&
                                  text.state.cursor == keys.state.cursor;
            if (is_right) continue;
            wrong += 1;
            (void)fprintf(stderr, "%s and the text %s: [%s] [%s], and not [%s] [%s]\n",
                before[index], letters[which], text.line, text.text, keys.line, keys.text);
        }
    }
    TEST_CHECK(wrong == 0);
}

/// A message as large as the room of all of them sends the old ones away, and the ones that are
/// left keep their own text.
static void the_events_that_stay_keep_their_text(void) {
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    const blk_piece text = vim_piece("a");
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = text.text,
        .text_bytes = text.text_bytes,
        .text_bytes_max = 1U << 16U};
    blk_editor_options editor = {.size = sizeof(editor), .allocator = allocator};
    TEST_CHECK(blk_document_create(&document, &editor.document) == BLK_OK);
    blk_editor *own = NULL;
    TEST_CHECK(blk_editor_create(&editor, &own) == BLK_OK);
    for (uint32_t bytes = 1024; bytes < 1100; bytes += 1) {
        const blk_vim_options options = {.size = sizeof(options),
            .events_max = 6,
            .event_bytes_max = bytes,
            .allocator = allocator};
        blk_vim *vim = NULL;
        uint32_t window = 0;
        TEST_CHECK(blk_vim_create(&options, &vim) == BLK_OK);
        TEST_CHECK(blk_vim_window_open(vim, editor.document, own, NULL, &window) == BLK_OK);
        // The command of each message is `x` as many times: some have room for few others.
        static const uint32_t sizes[] = {90, 200, 7, 130, 240, 60, 230, 5, 250, 249, 1};
        for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
            char keys[300];
            keys[0] = ':';
            memset(&keys[1], 'x', sizes[index]);
            memcpy(&keys[1U + sizes[index]], "<CR>", 5);
            (void)blk_vim_keys(vim, window, vim_piece(keys), 0, 1);
        }
        blk_vim_event event = {.size = sizeof(event)};
        uint32_t messages = 0;
        while (blk_vim_event_next(vim, &event) == BLK_OK) {
            if (event.kind != BLK_VIM_EVENT_MESSAGE) continue;
            messages += 1;
            static const char before[] = "E492: Not an editor command: ";
            const uint64_t head = sizeof(before) - 1U;
            TEST_CHECK(event.text.text_bytes > head);
            TEST_CHECK(memcmp(event.text.text, before, sizeof(before) - 1U) == 0);
            for (uint64_t at = head; at < event.text.text_bytes; at += 1) {
                TEST_CHECK(event.text.text[at] == 'x');
            }
        }
        TEST_CHECK(messages > 0);
        blk_vim_destroy(vim);
    }
    blk_editor_destroy(own);
    TEST_CHECK(blk_document_destroy(editor.document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// The numbers of the header (#602): each one is enough, and one byte less is not.
static void the_least_of_each_limit(void) {
    app_memory memory = {.allocations = 0};
    const blk_vim_options small = {.size = sizeof(small),
        .work_bytes_max = 1U << 16U,
        .text_bytes_max = 1024,
        .allocator = app_allocator(&memory)};
    blk_vim_options least[] = {small, small, small, small};
    uint32_t *limits[] = {&least[0].work_bytes_max, &least[1].event_bytes_max,
        &least[2].history_bytes_max, &least[3].insert_bytes_max};
    static const uint32_t numbers[] = {1U << 16U, 1024, 2048, 16};
    for (uint32_t index = 0; index < 4; index += 1) {
        blk_vim *vim = NULL;
        *limits[index] = numbers[index] - 1U;
        TEST_CHECK(blk_vim_create(&least[index], &vim) == BLK_INVALID);
        *limits[index] = numbers[index];
        TEST_CHECK(blk_vim_create(&least[index], &vim) == BLK_OK);
        blk_vim_destroy(vim);
    }
    TEST_CHECK(memory.alive == 0);
}

static void its_memory_is_two_blocks(void) {
    app_memory memory = {.allocations = 0};
    blk_vim *vim = NULL;
    blk_vim_options options = {.size = sizeof(options), .allocator = app_allocator(&memory)};
    options.work_bytes_max = 1U << 16U;
    options.text_bytes_max = 1024;
    memory.fails_at = 1;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_OUT_OF_MEMORY);
    memory.fails_at = 3;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_OUT_OF_MEMORY);
    TEST_CHECK(memory.alive == 0);
    options.work_bytes_max = 100;
    memory.fails_at = 0;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_INVALID);
    options.work_bytes_max = UINT32_MAX;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_INVALID);
    options.work_bytes_max = 0;
    options.insert_bytes_max = 15; // `r` keeps a letter there, and it has to fit.
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_INVALID);
    options.insert_bytes_max = 0;
    options.size = 3;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_INVALID);
    options.size = sizeof(options);
    options.flags = 6; // It may mean something in another version.
    memory.allocations = 0;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_UNSUPPORTED);
    TEST_CHECK(memory.allocations == 0);
    options.flags = 0;
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_OK);
    TEST_CHECK(memory.allocations == 2);
    blk_vim_destroy(vim);
    blk_vim_destroy(NULL);
    TEST_CHECK(memory.alive == 0);
}

/// The next event of a kind. Ends the test if there is none.
static blk_vim_event next_event(vim_world *world, uint32_t kind) {
    blk_vim_event event = {.size = sizeof(event)};
    do {
        TEST_CHECK(blk_vim_event_next(world->vim, &event) == BLK_OK);
    } while (event.kind != kind);
    return event;
}

static bool is_text(blk_piece piece, const char *text) {
    return piece.text_bytes == strlen(text) &&
           (piece.text_bytes == 0 || memcmp(piece.text, text, (size_t)piece.text_bytes) == 0);
}

static void it_takes_keys_one_by_one(void) {
    vim_world world;
    open_text(&world, "one two");
    uint32_t is_unused = 9;
    TEST_CHECK(blk_vim_key(world.vim, world.window, 'w', 1, &is_unused) == BLK_OK);
    TEST_CHECK(is_unused == 0);
    vim_world_check(&world, "one two", 4);
    TEST_CHECK(blk_vim_key(world.vim, world.window, BLK_VIM_KEY_F1, 2, &is_unused) == BLK_OK);
    TEST_CHECK(is_unused == 1);
    TEST_CHECK(blk_vim_key(world.vim, world.window, 'i', 3, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_text(world.vim, world.window, vim_piece("a\nb"), 4) == BLK_OK);
    vim_world_check(&world, "one a\nbtwo", 7);
    TEST_CHECK(blk_vim_key(world.vim, world.window, BLK_VIM_KEY_ESCAPE, 5, NULL) == BLK_OK);
    vim_world_check(&world, "one a\nbtwo", 6);
    TEST_CHECK(blk_vim_key(world.vim, 7, 'x', 6, NULL) == BLK_INVALID);
    TEST_CHECK(blk_vim_key(world.vim, world.window, UINT32_MAX, 6, NULL) == BLK_INVALID);
    vim_world_close(&world);
}

static void it_shows_what_waits_and_forgets_it(void) {
    vim_world world;
    open_text(&world, "one two");
    TEST_CHECK(vim_world_keys(&world, "\"a2d") == BLK_OK);
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(is_text(state.keys, "\"a2d"));
    TEST_CHECK((state.flags & BLK_VIM_STATE_OPERATOR) != 0);
    TEST_CHECK(state.cursor_shape == BLK_VIM_CURSOR_HALF);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, 10) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).keys.text_bytes == 0);
    TEST_CHECK(vim_world_keys(&world, "w") == BLK_OK);
    vim_world_check(&world, "one two", 4);
    vim_world_close(&world);
}

static void it_follows_the_app(void) {
    vim_world world;
    open_text(&world, "one two three");
    TEST_CHECK(vim_world_keys(&world, "wma0") == BLK_OK);
    const blk_edit edit = {.text = (const uint8_t *)"> ", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &command, NULL) == BLK_OK);
    const blk_selection area = {.anchor = 2, .cursor = 5};
    TEST_CHECK(blk_editor_select(world.editor, &area, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_VISUAL);
    TEST_CHECK(vim_world_keys(&world, "<Esc>`a") == BLK_OK);
    vim_world_check(&world, "> one two three", 6);
    TEST_CHECK(blk_vim_window_follow(world.vim, 0, 0) == BLK_INVALID);
    // Any number but zero is a jump (#299).
    const blk_selection end = {.anchor = 14, .cursor = 14};
    TEST_CHECK(blk_editor_select(world.editor, &end, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 4) == BLK_OK);
    vim_world_check(&world, "> one two three", 14);
    TEST_CHECK(vim_world_keys(&world, "``") == BLK_OK);
    vim_world_check(&world, "> one two three", 6);
    vim_world_close(&world);
}

/// The end of an insert takes away the blanks that it wrote by itself, and then the text is shorter
/// than when the app selected.
static void a_selection_ends_an_insert_with_its_blanks(void) {
    vim_world world;
    open_text(&world, "    one");
    TEST_CHECK(vim_world_keys(&world, "o") == BLK_OK);
    vim_world_check(&world, "    one\n    ", 12);
    const blk_selection back = {.anchor = 12, .cursor = 4};
    TEST_CHECK(blk_editor_select(world.editor, &back, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_VISUAL);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, "    ", 3);
    TEST_CHECK(vim_world_keys(&world, "uuGo") == BLK_OK);
    // Only the blanks were selected.
    const blk_selection blanks = {.anchor = 8, .cursor = 12};
    TEST_CHECK(blk_editor_select(world.editor, &blanks, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    vim_world_check(&world, "    one\n", 8);
    vim_world_close(&world);
}

/// The other end of the last area was after what the insert takes away with it.
static void a_selection_ends_an_insert_at_the_end_of_the_text(void) {
    vim_world world;
    open_text(&world, "    abc");
    TEST_CHECK(vim_world_keys(&world, "$vo<Esc>S") == BLK_OK);
    const blk_selection blanks = {.anchor = 1, .cursor = 3};
    TEST_CHECK(blk_editor_select(world.editor, &blanks, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
    vim_world_check(&world, "", 0);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    vim_world_close(&world);
}

/// As in Vim, where a click or a cursor key in an insert leaves its count without use.
static void a_selection_in_an_insert_forgets_its_count(void) {
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world world;
        open_text(&world, "one two");
        TEST_CHECK(vim_world_keys(&world, "3ix") == BLK_OK);
        const blk_selection to = {.anchor = 5, .cursor = index == 0 ? 5 : 8};
        TEST_CHECK(blk_editor_select(world.editor, &to, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
        vim_world_check(&world, "xone two", index == 0 ? 4 : 7);
        vim_world_close(&world);
    }
}

/// An edit of the app may leave the cursor where a line ends, and in Normal mode that is no letter.
static void the_text_may_change_while_a_line_is_typed(void) {
    vim_world world;
    open_text(&world, "one two\nthree");
    TEST_CHECK(vim_world_keys(&world, "w:") == BLK_OK);
    const blk_edit edit = {.start = 4, .end = 7};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "s/x//e<CR>") == BLK_OK);
    vim_world_check(&world, "one \nthree", 3);
    vim_world_close(&world);
}

static void a_click_forgets_what_waits(void) {
    vim_world world;
    open_text(&world, "one two three");
    static const char *const waiting[] = {"vi", "v2a", "d", "di", "f", "\"", "ys"};
    for (uint32_t index = 0; index < sizeof(waiting) / sizeof(waiting[0]); index += 1) {
        TEST_CHECK(vim_world_keys(&world, waiting[index]) == BLK_OK);
        const blk_selection click = {.anchor = 4, .cursor = 4};
        TEST_CHECK(blk_editor_select(world.editor, &click, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 1) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        TEST_CHECK(vim_world_state(&world).keys.text_bytes == 0);
        TEST_CHECK(vim_world_keys(&world, "w") == BLK_OK);
        vim_world_check(&world, "one two three", 8);
        TEST_CHECK(vim_world_keys(&world, "0") == BLK_OK);
    }
    vim_world_close(&world);
}

/// As in Vim, a macro can be put, changed and taken again. A key without a letter is U+0080 and two
/// letters there, as a text is always UTF-8.
static void a_macro_with_special_keys_is_a_text(void) {
    vim_world world;
    open_text(&world, "one\n");
    TEST_CHECK(vim_world_keys(&world, "qai1<BS>2<Esc>q") == BLK_OK);
    vim_world_check(&world, "2one\n", 0);
    blk_piece text = {0};
    uint32_t kind = 9;
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(is_text(text, "i1\xC2\x80kb2\x1B"));
    TEST_CHECK(vim_world_keys(&world, "j\"ap") == BLK_OK);
    vim_world_check(&world, "2one\ni1\xC2\x80kb2\x1B", 12);
    TEST_CHECK(vim_world_keys(&world, "0\"by$k0@b") == BLK_OK);
    vim_world_check(&world, "22one\ni1\xC2\x80kb2\x1B", 0);
    // The letter U+0080 itself, alone and before others.
    TEST_CHECK(vim_world_keys(&world, "qci\xC2\x80kb\xC2\x80<Esc>q") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "uu@c") == BLK_OK);
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.mode == BLK_VIM_NORMAL);
    vim_world_close(&world);
}

static void it_maps_keys_and_waits_for_the_rest(void) {
    vim_world world;
    open_text(&world, "one two three");
    TEST_CHECK(
        blk_vim_map(world.vim, BLK_VIM_MAP_INSERT, vim_piece("jj"), vim_piece("<Esc>")) == BLK_OK);
    TEST_CHECK(blk_vim_map(world.vim, 0, vim_piece("jj"), vim_piece("x")) == BLK_INVALID);
    TEST_CHECK(vim_world_keys(&world, "ij") == BLK_OK);
    vim_world_check(&world, "one two three", 0);
    const uint64_t until = blk_vim_wait_until(world.vim);
    TEST_CHECK(until != UINT64_MAX);
    TEST_CHECK(blk_vim_wait_end(world.vim, until) == BLK_OK);
    vim_world_check(&world, "jone two three", 1);
    TEST_CHECK(blk_vim_wait_until(world.vim) == UINT64_MAX);
    TEST_CHECK(vim_world_keys(&world, "jj") == BLK_OK);
    vim_world_check(&world, "jone two three", 0);
    TEST_CHECK(blk_vim_unmap(world.vim, BLK_VIM_MAP_INSERT, vim_piece("jj")) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "xijj") == BLK_OK);
    vim_world_check(&world, "jjone two three", 2);
    vim_world_close(&world);
}

/// Every mode gives back a key that the app took, the lines of `:` and `/` too.
static void a_key_that_is_forgotten_is_unused_in_every_mode(void) {
    static const struct {
        const char *before;
        const char *name;
        uint32_t mode;
        uint32_t key;
    } rows[] = {
        {"", "<C-v>", BLK_VIM_MAP_NORMAL, BLK_VIM_CONTROL | (uint32_t)'v'},
        {"v", "<C-v>", BLK_VIM_MAP_VISUAL, BLK_VIM_CONTROL | (uint32_t)'v'},
        {"i", "<C-v>", BLK_VIM_MAP_INSERT, BLK_VIM_CONTROL | (uint32_t)'v'},
        {":", "<C-v>", BLK_VIM_MAP_LINE, BLK_VIM_CONTROL | (uint32_t)'v'},
        {"/", "<C-v>", BLK_VIM_MAP_LINE, BLK_VIM_CONTROL | (uint32_t)'v'},
        {":", "<C-c>", BLK_VIM_MAP_LINE, BLK_VIM_CONTROL | (uint32_t)'c'},
        {":", "<C-r>", BLK_VIM_MAP_LINE, BLK_VIM_CONTROL | (uint32_t)'r'},
        {":", "<Up>", BLK_VIM_MAP_LINE, BLK_VIM_KEY_UP},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        for (uint32_t is_taken = 0; is_taken < 2; is_taken += 1) {
            vim_world world;
            open_text(&world, "one two");
            uint32_t is_unused = 9;
            const uint32_t flags = rows[row].mode | BLK_VIM_MAP_OWN;
            if (is_taken == 1) {
                TEST_CHECK(blk_vim_unmap(world.vim, flags, vim_piece(rows[row].name)) == BLK_OK);
            }
            if (rows[row].before[0] != '\0') {
                const uint32_t first = (uint32_t)rows[row].before[0];
                TEST_CHECK(blk_vim_key(world.vim, world.window, first, 1, &is_unused) == BLK_OK);
            }
            const uint32_t key = rows[row].key;
            TEST_CHECK(blk_vim_key(world.vim, world.window, key, 2, &is_unused) == BLK_OK);
            TEST_CHECK(is_unused == is_taken);
            vim_world_close(&world);
        }
    }
}

static void an_action_of_the_app_gets_its_range(void) {
    vim_world world;
    open_text(&world, "one two three");
    TEST_CHECK(blk_vim_action_define(world.vim, vim_piece("shout"),
                   BLK_VIM_ACTION_OPERATOR | BLK_VIM_ACTION_WAITS, vim_piece("")) == BLK_OK);
    TEST_CHECK(blk_vim_map(world.vim, BLK_VIM_MAP_NORMAL, vim_piece("gs"),
                   vim_piece("<Plug>(shout)")) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "wgswx") == BLK_OK);
    const blk_vim_event event = next_event(&world, BLK_VIM_EVENT_REQUEST);
    TEST_CHECK(event.request == BLK_VIM_REQUEST_ACTION);
    TEST_CHECK(is_text(event.name, "shout"));
    TEST_CHECK((event.flags & BLK_VIM_EVENT_HAS_RANGE) != 0);
    TEST_CHECK(event.start == 4);
    TEST_CHECK(event.end == 8);
    TEST_CHECK((event.flags & BLK_VIM_EVENT_WAITS) != 0);
    vim_world_check(&world, "one two three", 4); // The `x` waits too.
    blk_vim_reply reply = {.size = sizeof(reply), .reserved = 7};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 9) == BLK_UNSUPPORTED);
    vim_world_check(&world, "one two three", 4);
    reply.reserved = 0;
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number + 9, &reply, 9) == BLK_INVALID);
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 9) == BLK_OK);
    vim_world_check(&world, "one wo three", 4);
    vim_world_close(&world);
}

static void its_registers_are_of_the_app_too(void) {
    vim_world world;
    open_text(&world, "one");
    TEST_CHECK(blk_vim_register_set(world.vim, 'a', vim_piece("two\n"), BLK_VIM_LINES) == BLK_OK);
    TEST_CHECK(blk_vim_register_set(world.vim, '!', vim_piece("x"), BLK_VIM_CHARS) == BLK_INVALID);
    TEST_CHECK(vim_world_keys(&world, "\"ap") == BLK_OK);
    vim_world_check(&world, "one\ntwo", 4);
    blk_piece text = {0};
    uint32_t kind = 9;
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(is_text(text, "two\n"));
    TEST_CHECK(kind == BLK_VIM_LINES);
    TEST_CHECK(blk_vim_register_get(world.vim, 'b', &text, &kind) == BLK_NOTHING_TO_DO);
    vim_world_close(&world);
}

static void a_window_that_closes_is_free_again(void) {
    vim_world world;
    open_text(&world, "one");
    uint32_t second = 0;
    TEST_CHECK(
        blk_vim_window_open(world.vim, world.document, world.editor, NULL, &second) == BLK_OK);
    TEST_CHECK(second != world.window);
    TEST_CHECK(blk_vim_window_close(world.vim, second) == BLK_OK);
    TEST_CHECK(blk_vim_window_close(world.vim, second) == BLK_INVALID);
    TEST_CHECK(blk_vim_matches(world.vim, second, 0, 3, NULL, 0) == 0);
    blk_piece value = {0};
    TEST_CHECK(
        blk_vim_option_get(world.vim, world.window, vim_piece("nothing"), &value) == BLK_INVALID);
    TEST_CHECK(blk_vim_command_define(world.vim, vim_piece("Shout"), 2, 0) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, "ne", 0);
    vim_world_close(&world);
}

/// `:m` in one window takes the cursor of the other one with its line, and undo too.
static void the_cursor_of_another_window_goes_with_its_line(void) {
    vim_world world;
    open_text(&world, "one\ntwo\nthree\nfour");
    uint32_t second = 0;
    TEST_CHECK(
        blk_vim_window_open(world.vim, world.document, world.editor, NULL, &second) == BLK_OK);
    const uint32_t first = world.window;
    world.window = second;
    TEST_CHECK(vim_world_keys(&world, "jl") == BLK_OK);
    world.window = first;
    TEST_CHECK(vim_world_keys(&world, "gg:2m$<CR>") == BLK_OK);
    world.window = second;
    TEST_CHECK(vim_world_state(&world).cursor == 16);
    world.window = first;
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    world.window = second;
    TEST_CHECK(vim_world_state(&world).cursor == 5);
    TEST_CHECK(blk_vim_window_close(world.vim, second) == BLK_OK);
    world.window = first;
    vim_world_close(&world);
}

/// Some keys over a text, and how it ends.
typedef struct typed_case {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
} typed_case;

static void check_typed(const typed_case *cases, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        vim_world world;
        open_text(&world, cases[index].text);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

/// What Neovim 0.13 does with each one, which the recorded cases do not have.
static void a_line_after_an_operator_is_its_motion(void) {
    static const typed_case cases[] = {
        {"a\nb\nc\nd", "d:2<CR>", "b\nc\nd", 0},
        {"a\nb\nc\nd", "d:2<CR>.", "c\nd", 0},
        {"abc def\nghi jkl", "2ld:+1<CR>", "abi jkl", 2},
        {"abc def\nghi jkl\nmno", "2ldV:+1<CR>", "mno", 2},
        {"abc def", "2ld:nosuch<CR>x", "ab def", 2},
        {"abc def", "2ld:<Esc>x", "ab def", 2},
        // As people write their own text objects.
        {"abc (def) x\nghi (jkl) y", "d:normal! f(vi(<CR>", "abc () x\nghi (jkl) y", 5},
        {"abc (def) x\nghi (jkl) y", "d:normal! f(vi(<CR>j0.", "abc () x\nghi () y", 14},
        {"abc (def) x", ":onoremap ih :normal! f(vi(<lt>CR><CR>cihz<Esc>", "abc (z) x", 5},
        {"abc (def) x", "c:normal! f(<CR>Z<Esc>", "Z(def) x", 0},
        {"one two one two one two", "d/two<CR>.", "two one two", 0},
        {"ab cd\nef", "ld/$<CR>", "ad\nef", 1},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void the_last_line_has_an_end_too(void) {
    static const typed_case cases[] = {
        {"a\nb", ":%s/\\n/,/g<CR>", "a,b,", 0},
        {"a\nb\n", ":1,$s/\\n/,/g<CR>", "a,b,,", 0},
        {"a\nb\nc", ":%s/\\n//<CR>", "abc", 2},
        {"a\nb\nc", ":1,2s/\\n\\=/;/g<CR>", ";a;b;c", 0},
        {"d", ":%s/b*/X/g<CR>", "Xd", 0},
        {"567", ":%s/\\(..\\|$\\)/<lt>\\1>/g<CR>", "<56>7<>", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static void a_question_may_be_in_each_line(void) {
    static const char text[] = "one one\none x\none one";
    vim_world world;
    open_text(&world, text);
    uint64_t time = 1;
    TEST_CHECK(vim_world_keys(&world, ":g/one/s//two/gc<CR>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).line_kind == 0);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
    TEST_CHECK(blk_vim_command(world.vim, world.window, vim_piece("d"), time) == BLK_BUSY);
    for (const char *key = "nya"; *key != 0; key += 1) {
        time += 1;
        TEST_CHECK(blk_vim_key(world.vim, world.window, (uint8_t)*key, time, NULL) == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
    }
    TEST_CHECK(blk_vim_key(world.vim, world.window, 'q', time, NULL) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    vim_world_check(&world, text, 0);
    vim_world_close(&world);
    // An Escape of the app ends all of it.
    open_text(&world, text);
    TEST_CHECK(vim_world_keys(&world, ":g/one/s//two/gc<CR>y") == BLK_OK);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, time) == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    vim_world_close(&world);
}

/// What the fuzzer found, `vim_random.c`.
static void what_random_keys_broke_stays_right(void) {
    vim_world world;
    open_text(&world, "ab");
    TEST_CHECK(vim_world_keys(&world, "i<C-r>=c<Esc>") == BLK_OK); // There are no expressions.
    vim_world_check(&world, "ab", 0);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT); // Only the expression ended.
    TEST_CHECK(vim_world_keys(&world, "c<Esc>") == BLK_OK);
    vim_world_check(&world, "cab", 0);
    vim_world_close(&world);
    // After the last letter, a change of an empty block ends before it starts, as in Vim.
    open_text(&world, "ab\n\n");
    TEST_CHECK(vim_world_keys(&world, "j<C-v>\"ayk$\"ap") == BLK_OK);
    vim_world_check(&world, "ab\n\n", 1);
    TEST_CHECK(vim_world_keys(&world, "3\"ap") == BLK_OK);
    vim_world_check(&world, "ab  \n\n", 2);
    vim_world_close(&world);
    // The insert ends, and an undo is of Normal mode again.
    open_text(&world, "one\ntwo\nthree");
    TEST_CHECK(vim_world_keys(&world, "c:g/two/d<CR><Esc>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    TEST_CHECK(vim_world_keys(&world, "9u") == BLK_OK);
    vim_world_check(&world, "one\ntwo\nthree", vim_world_state(&world).cursor);
    vim_world_close(&world);
    // The app takes the text away while a question waits.
    open_text(&world, "one\noo");
    TEST_CHECK(vim_world_keys(&world, ":%s/o/x/gc<CR>y") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_COMMAND_LINE);
    const blk_edit all = {.end = 6};
    const blk_command command = {.size = sizeof(command), .edits = &all, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "a") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_INSERT);
    vim_world_check(&world, "", 0);
    vim_world_close(&world);
}

/// `gq`, and `gw` without a width, ask the app for the same as `=`, with the lines of their motion.
static void it_asks_to_format_the_lines_of_a_motion(void) {
    static const char *const keys[] = {"=ip", "gqip", "gwj", "gqj", "Vjgq", "2gqq", "gqG"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        open_text(&world, "one two\nthree four");
        const blk_piece typed = vim_piece(keys[index]);
        for (uint64_t at = 0; at < typed.text_bytes; at += 1) {
            const blk_result done = blk_vim_key(world.vim, world.window, typed.text[at], 1, NULL);
            TEST_CHECK(done == BLK_OK);
        }
        const blk_vim_event event = next_event(&world, BLK_VIM_EVENT_REQUEST);
        TEST_CHECK(is_text(event.name, "format"));
        TEST_CHECK(event.line_first == 0 && event.line_last == 1);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_check(&world, "one two\nthree four", 0);
        vim_world_close(&world);
    }
}

static void a_command_of_the_app_gets_what_was_typed(void) {
    vim_world world;
    open_text(&world, "one\ntwo\nthree");
    TEST_CHECK(blk_vim_command_define(world.vim, vim_piece("Shout"), 2,
                   BLK_VIM_COMMAND_RANGE | BLK_VIM_COMMAND_BANG | BLK_VIM_COMMAND_ARGUMENTS |
                       BLK_VIM_COMMAND_WAITS) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, ":2,3Sh! very loud<CR>x") == BLK_OK);
    const blk_vim_event event = next_event(&world, BLK_VIM_EVENT_REQUEST);
    TEST_CHECK(event.request == BLK_VIM_REQUEST_COMMAND);
    TEST_CHECK(is_text(event.name, "Shout"));
    TEST_CHECK(is_text(event.text, "very loud"));
    TEST_CHECK((event.flags & BLK_VIM_EVENT_BANG) != 0);
    TEST_CHECK((event.flags & BLK_VIM_EVENT_HAS_RANGE) != 0);
    TEST_CHECK(event.start == 4);
    vim_world_check(&world, "one\ntwo\nthree", 0); // The `x` waits.
    const blk_vim_reply reply = {
        .size = sizeof(reply), .is_failed = 2, .message = vim_piece("Too loud")};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 2000) == BLK_OK);
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0);
    TEST_CHECK(is_text(state.message, "Too loud"));
    TEST_CHECK(state.message_level == BLK_VIM_FAILS);
    vim_world_close(&world);
}

/// What the flags of a command do not have is refused with the words of Vim, and nobody asks the
/// app.
static void a_command_of_the_app_takes_only_what_it_says(void) {
    static const struct {
        const char *line;
        uint32_t flags;
        const char *message; // Empty if it goes to the app.
    } cases[] = {{"Quiet", 0, ""}, {"Quiet ", 0, ""}, {"2,3Quiet", 0, "E481: No range allowed"},
        {"%Quiet", 0, "E481: No range allowed"},
        {"2Quiet", BLK_VIM_COMMAND_BANG, "E481: No range allowed"},
        {"8,9Quiet", 0, "E481: No range allowed"},
        {"8,9Quiet", BLK_VIM_COMMAND_RANGE, "E16: Invalid range"},
        {"2,3Quiet! a", 0, "E481: No range allowed"}, {"2,3Quiet", BLK_VIM_COMMAND_RANGE, ""},
        {"Quiet!", 0, "E477: No ! allowed"}, {"Quiet! a", 0, "E477: No ! allowed"},
        {"Quiet!", BLK_VIM_COMMAND_RANGE | BLK_VIM_COMMAND_ARGUMENTS, "E477: No ! allowed"},
        {"Quiet!", BLK_VIM_COMMAND_BANG, ""},
        {"Quiet a name", 0, "E488: Trailing characters: a name"},
        {"Quiet! a", BLK_VIM_COMMAND_BANG, "E488: Trailing characters: a"},
        {"Quiet a name", BLK_VIM_COMMAND_ARGUMENTS, ""},
        // The ones of the module too.
        {"2,3edit! a", 0, "E481: No range allowed"}, {"edit! a", 0, ""}, {"2,3write! a", 0, ""}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        const bool is_asked = cases[index].message[0] == 0;
        open_text(&world, "one\ntwo\nthree");
        TEST_CHECK(
            blk_vim_command_define(world.vim, vim_piece("Quiet"), 5, cases[index].flags) == BLK_OK);
        TEST_CHECK(
            vim_world_command(&world, cases[index].line) == (is_asked ? BLK_OK : BLK_UNSUPPORTED));
        bool was_asked = false;
        blk_vim_event event = {.size = sizeof(event)};
        while (blk_vim_event_next(world.vim, &event) == BLK_OK) {
            was_asked = was_asked || event.kind == BLK_VIM_EVENT_REQUEST;
        }
        TEST_CHECK(was_asked == is_asked);
        if (!is_asked) TEST_CHECK(is_text(vim_world_state(&world).message, cases[index].message));
        vim_world_close(&world);
    }
}

/// The range that `:` writes from an area is E16 for a command of Vim that takes no lines, also if
/// the app has its own of that name. If the app says that it takes them, it gets them.
static void a_command_with_a_name_of_vim_refuses_an_area(void) {
    static const struct {
        const char *name;
        uint32_t flags;
        const char *line;
        const char *message; // Empty if it goes to the app.
    } cases[] = {{"quit", BLK_VIM_COMMAND_BANG, "/two/quit!", "E16: Invalid range"},
        {"quit", BLK_VIM_COMMAND_BANG, "2quit!", "E481: No range allowed"},
        {"quit", BLK_VIM_COMMAND_RANGE, "/two/quit", ""},
        {"write", BLK_VIM_COMMAND_BANG, "/two/write", "E481: No range allowed"},
        {"Quiet", BLK_VIM_COMMAND_BANG, "/two/quit!", "E16: Invalid range"},
        {"Quiet", BLK_VIM_COMMAND_BANG, "2quit!", ""}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        const bool is_asked = cases[index].message[0] == 0;
        open_text(&world, "one\ntwo\nthree");
        TEST_CHECK(blk_vim_command_define(
                       world.vim, vim_piece(cases[index].name), 1, cases[index].flags) == BLK_OK);
        TEST_CHECK(
            vim_world_command(&world, cases[index].line) == (is_asked ? BLK_OK : BLK_UNSUPPORTED));
        if (!is_asked) TEST_CHECK(is_text(vim_world_state(&world).message, cases[index].message));
        vim_world_close(&world);
    }
}

/// A command of the app is the motion of an operator, and the app changes the text before it
/// answers. The operator still starts at its letter.
static void an_operator_waits_where_its_letter_goes(void) {
    static const struct {
        const char *keys;
        uint64_t start; // The edit of the app.
        uint64_t end;
        const char *text;
        uint64_t cursor; // Where the app goes then.
        const char *after;
        uint64_t at;
    } cases[] = {
        {"wd:Go|noh<CR>", 0, 0, "", 8, "one three", 4},
        {"wd:Go|noh<CR>", 0, 0, "> ", 10, "> one three", 6},
        {"wd:Go|noh<CR>", 0, 0, "zero\n", 13, "zero\none three", 9},
        {"wd:Go|noh<CR>", 0, 2, "", 6, "e three", 2},
        {"wd:Go|noh<CR>", 4, 4, "a ", 10, "one a three", 6},
        {"wd:Go|noh<CR>", 3, 5, "", 6, "onethree", 3},
        {"wd:Go|noh<CR>", 13, 13, "!", 8, "one three!", 4},
        // What the line itself changes does not move it, as in Vim.
        {"wd:s/one/1/|Go|noh<CR>", 0, 0, "> ", 8, "> 1 twthree", 6},
    };
    for (uint32_t index = 0; index < 2U * (sizeof(cases) / sizeof(cases[0])); index += 1) {
        const bool is_told = index % 2U == 0;
        const uint64_t cursor = cases[index / 2U].cursor;
        vim_world world;
        open_text(&world, "one two three");
        TEST_CHECK(
            blk_vim_command_define(world.vim, vim_piece("Go"), 2, BLK_VIM_COMMAND_WAITS) == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index / 2U].keys) == BLK_OK);
        const blk_vim_event event = next_event(&world, BLK_VIM_EVENT_REQUEST);
        vim_world_edit(
            &world, cases[index / 2U].start, cases[index / 2U].end, cases[index / 2U].text);
        if (is_told) TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        vim_world_select(&world, cursor, cursor);
        const blk_vim_reply reply = {.size = sizeof(reply)};
        TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 1) == BLK_OK);
        vim_world_check(&world, cases[index / 2U].after, cases[index / 2U].at);
        vim_world_close(&world);
    }
}

/// After several edits at once nobody knows where it was, and then it takes nothing away.
static void an_operator_that_lost_its_letter_does_nothing(void) {
    vim_world world;
    open_text(&world, "one two three");
    TEST_CHECK(
        blk_vim_command_define(world.vim, vim_piece("Go"), 2, BLK_VIM_COMMAND_WAITS) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "wd:Go|noh<CR>") == BLK_OK);
    const blk_vim_event event = next_event(&world, BLK_VIM_EVENT_REQUEST);
    vim_world_edit(&world, 0, 0, "a ");
    vim_world_edit(&world, 0, 0, "b ");
    vim_world_select(&world, 12, 12);
    const blk_vim_reply reply = {.size = sizeof(reply)};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 1) == BLK_OK);
    vim_world_check(&world, "b a one two three", 12);
    TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_OPERATOR) == 0);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, "b a one two hree", 12);
    vim_world_close(&world);
}

static void its_options_and_matches_are_seen(void) {
    vim_world world;
    open_text(&world, "one two one");
    blk_piece value = {0};
    TEST_CHECK(vim_world_command(&world, "set shiftwidth=3 ignorecase hlsearch") == BLK_OK);
    TEST_CHECK(
        blk_vim_option_get(world.vim, world.window, vim_piece("shiftwidth"), &value) == BLK_OK);
    TEST_CHECK(is_text(value, "3"));
    TEST_CHECK(vim_world_command(&world, "set nosuch") == BLK_UNSUPPORTED);
    TEST_CHECK(vim_world_keys(&world, "/ONE<CR>") == BLK_OK);
    TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_MATCHES) != 0);
    blk_vim_match matches[4] = {{.start = 99}};
    TEST_CHECK(blk_vim_matches(world.vim, world.window, 0, 11, matches, 4) == 2);
    TEST_CHECK(matches[0].start == 0 && matches[0].end == 3 && matches[0].is_current == 0);
    TEST_CHECK(matches[1].start == 8 && matches[1].end == 11 && matches[1].is_current == 1);
    TEST_CHECK(blk_vim_matches(world.vim, world.window, 0, 11, matches, 1) == 2);
    TEST_CHECK(vim_world_command(&world, "nohlsearch") == BLK_OK);
    TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_MATCHES) == 0);
    // A cut before the match would give the same one again and again.
    TEST_CHECK(vim_world_keys(&world, "/\\(\\zsw\\ze\\)\\@<=o<CR>") == BLK_OK);
    TEST_CHECK(blk_vim_matches(world.vim, world.window, 0, 11, matches, 4) == 1);
    TEST_CHECK(matches[0].start == 6 && matches[0].end == 7);
    vim_world_close(&world);
}

/// What does not fit leaves the text, and the next command is right.
static void its_limits_leave_the_text(void) {
    static char large[130001];
    (void)memset(large, 'x', sizeof(large) - 1U);
    vim_world world;
    vim_world_open(&world, vim_piece(large), 0, (vim_world_size){.document_bytes = 1U << 20U});
    TEST_CHECK(vim_world_keys(&world, "\"ayy\"byy") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "\"cyy") == BLK_LIMIT_REACHED); // 256 KiB of registers.
    TEST_CHECK(vim_world_state(&world).message_level == BLK_VIM_FAILS);
    TEST_CHECK(vim_world_state(&world).missing_bytes == 0);
    vim_world_check(&world, large, 0);
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    vim_world_check(&world, large + 1, 0);
    vim_world_close(&world);
    // A macro that calls itself without an end.
    open_text(&world, "one");
    TEST_CHECK(vim_world_keys(&world, "qa@aq") == BLK_OK);
    TEST_CHECK(blk_vim_register_set(world.vim, 'a', vim_piece("ix\x1b@a@a"), 0) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "@a") != BLK_INVALID);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, 9000) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "ggcceen<Esc>") == BLK_OK);
    vim_world_check(&world, "een", 2);
    vim_world_close(&world);
}

/// A text that all the matches share takes room once, so it is the places that fill a command.
static void many_substitutions_fit_in_little_room(void) {
    static char text[4096];
    static char after[WORLD_DOCUMENT_BYTES];
    for (uint32_t at = 0; at + 2U < sizeof(text); at += 2) (void)memcpy(text + at, "x\n", 3);
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0,
        (vim_world_size){.document_bytes = 1U << 20U, .work_bytes = 100000});
    TEST_CHECK(vim_world_command(&world, "%s/x/three words/") == BLK_OK);
    TEST_CHECK(is_text(vim_world_state(&world).message, "2047 substitutions on 2047 lines"));
    TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == 2047U * 12U);
    TEST_CHECK(memcmp(after + ((size_t)2046 * 12), "three words\n", 12) == 0);
    vim_world_close(&world);
    vim_world_open(&world, vim_piece(text), 0,
        (vim_world_size){.document_bytes = 1U << 20U, .work_bytes = 1U << 18U});
    TEST_CHECK(vim_world_command(&world, "%s/x/<&>/") == BLK_OK);
    TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == 2047U * 4U);
    TEST_CHECK(memcmp(after, "<x>\n<x>\n", 8) == 0);
    vim_world_close(&world);
}

#define LONG_BYTES 100000U // More than the least room of a key.

/// `one`, a line of LONG_BYTES that has an edit in its middle, and two short ones.
static void open_long(vim_world *world) {
    static char text[LONG_BYTES + 32U];
    const uint32_t size = LONG_BYTES - 1U;
    (void)memcpy(text, "one\n", sizeof("one\n"));
    for (uint32_t at = 0; at < size; at += 1) text[4U + at] = "ab (7) "[at % 7U];
    static const char last[] = "\ntwo three\nend";
    (void)memcpy(text + 4U + size, last, sizeof(last));
    vim_world_open(world, vim_piece(text), 4U + (size / 7U / 2U * 7U),
        (vim_world_size){.document_bytes = 1U << 20U, .work_bytes = 1U << 16U});
    TEST_CHECK(vim_world_keys(world, "iz<Esc>") == BLK_OK);
    TEST_CHECK(vim_world_state(world).cursor == 4U + (size / 7U / 2U * 7U));
}

/// A command that has to read all of a line that does not fit is refused, and nothing is another.
static void a_line_that_does_not_fit_is_refused(void) {
    static const char *const refused[] = {
        "gUU", "vi\"<Esc>", "gcc", "<C-a>", "g~~", "%", "yyp", "dd", "S"};
    static char before[WORLD_DOCUMENT_BYTES];
    static char after[WORLD_DOCUMENT_BYTES];
    for (uint32_t index = 0; index < sizeof(refused) / sizeof(refused[0]); index += 1) {
        vim_world world;
        open_long(&world);
        TEST_CHECK(vim_world_command(&world, "set commentstring=#%s") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "nmap gcc <Plug>(comment-line)") == BLK_OK);
        const uint64_t cursor = vim_world_state(&world).cursor;
        const uint32_t size = vim_world_text(&world, before, sizeof(before));
        TEST_CHECK(vim_world_keys(&world, refused[index]) == BLK_LIMIT_REACHED);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(is_text(state.message, "Too large for one command"));
        TEST_CHECK(state.message_level == BLK_VIM_FAILS);
        TEST_CHECK(state.missing_bytes == 0);
        TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == size);
        TEST_CHECK(memcmp(before, after, size) == 0);
        TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).cursor == cursor);
        // What comes after is as always: undo, and the other lines.
        TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
        TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == size - 1U);
        TEST_CHECK(vim_world_keys(&world, "<C-r>j0dw") == BLK_OK);
        TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == size - 4U);
        TEST_CHECK(strcmp(after + size - 4U - 9U, "three\nend") == 0);
        TEST_CHECK(vim_world_keys(&world, "ggx") == BLK_OK);
        TEST_CHECK(vim_world_text(&world, after, sizeof(after)) == size - 5U);
        TEST_CHECK(memcmp(after, "ne\nab", 5) == 0);
        vim_world_close(&world);
    }
}

/// The ones that need only what is around the cursor work in a line of any size.
static void the_keys_near_the_cursor_do_not_need_the_line(void) {
    static const char *const keys[] = {"x", "w", "b", "e", "ge", "h", "l", "0", "^", "$", "g_", "j",
        "k", "f7", "T(", "rq", "~", "D", "s<Esc>", "a", "A", "I", "i", "o", "O", "C", "dw", "diw",
        "ciw", "daw", "v", "vlld", "viwy", "<C-v>lj", "1|", "300|", "gi", "ga", "zz", "gj", "yl",
        "p", "P", "J", ">>"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        open_long(&world);
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        const bool inserts = vim_world_state(&world).mode == BLK_VIM_INSERT;
        TEST_CHECK(!inserts || vim_world_keys(&world, "q w<BS><C-w><Left><Del><Esc>") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, "<Esc>") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        vim_world_close(&world);
    }
}

/// The commands of the screen count lines, or do nothing.
static void without_a_view_it_works_too(void) {
    vim_world world;
    open_text(&world, "a\nb\nc\nd");
    TEST_CHECK(vim_world_keys(&world, "jH") == BLK_OK);
    vim_world_check(&world, "a\nb\nc\nd", 2);
    TEST_CHECK(vim_world_keys(&world, "<C-d>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor > 2);
    TEST_CHECK(vim_world_keys(&world, "gjgkzz<C-e><C-f><C-b>x") == BLK_OK);
    vim_world_close(&world);
}

/// Some short lines, many of them the same, and the last one may be empty.
static void write_lines(test_random *random, char *text, uint32_t text_max, uint32_t lines_max) {
    static const char *const lines[] = {
        "a", "one a", "  two a a", "", "b", "\tone", "a a\xC3\xA9 a", "x one two", "aa", " "};
    const uint32_t count = 1U + (test_random_next(random) % lines_max);
    uint32_t size = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const char *line = lines[test_random_next(random) % (sizeof(lines) / sizeof(lines[0]))];
        const int added = snprintf(
            text + size, text_max - size, "%s%s", index > 0 ? "\n" : "", line);
        TEST_CHECK(added >= 0 && size + (uint32_t)added < text_max);
        size += (uint32_t)added;
    }
}

static void check_same(vim_world *once, vim_world *each) {
    static char texts[2][WORLD_DOCUMENT_BYTES];
    (void)vim_world_text(once, texts[0], sizeof(texts[0]));
    (void)vim_world_text(each, texts[1], sizeof(texts[1]));
    const blk_vim_state states[] = {vim_world_state(once), vim_world_state(each)};
    if (strcmp(texts[0], texts[1]) != 0 || states[0].cursor != states[1].cursor) {
        printf("[%s] at %u\n[%s] at %u\n", texts[0], (uint32_t)states[0].cursor, texts[1],
            (uint32_t)states[1].cursor);
    }
    TEST_CHECK(strcmp(texts[0], texts[1]) == 0);
    TEST_CHECK(states[0].cursor == states[1].cursor);
    TEST_CHECK(states[0].mode == states[1].mode);
    const blk_piece says[] = {states[0].message, states[1].message};
    TEST_CHECK(says[0].text_bytes == says[1].text_bytes);
    TEST_CHECK(says[0].text_bytes == 0 ||
               memcmp(says[0].text, says[1].text, (size_t)says[0].text_bytes) == 0);
}

/// `:g` does many lines with one edit of the document, but not if its command has a range, as `.d`:
/// nobody can tell one from the other.
static void a_global_at_once_is_as_line_by_line(void) {
    static const char *const patterns[] = {"g/a/", "g/one/", "v/a/", "g/^$/", "g/./", "v/one/",
        "g/^/", "2,9g/a/", "g/two\\|b/", "g/a\\n/", "g/one\\_s\\=/", "g/a~\\=/"};
    static const char *const commands[] = {"d", "delete", "t.", "copy .", "t .", "s/a/b/",
        "s//xyz/g", "s/one/a\\rnew/", "s/a/-/ge", "s/\\s*$/;/", "s/^/> /",
        "s/\\(a\\) \\(a\\)/\\2\\1/", "s/\\w\\zsa//gi", "s/a/two\\rlines/g", "s/rare/x/",
        "s/a*/<&>/g", "s/~/x/", "s/a/~b/", "s/a/b/&", "s/a/b/n", "s/\\n/,/", "d a", "d_", "s",
        "s/a/b", "s/[^b]/c/g", "s/\\W/c/g"};
    enum { PATTERNS = sizeof(patterns) / sizeof(patterns[0]) };
    enum { COMMANDS = sizeof(commands) / sizeof(commands[0]) };
    // What it left in the registers, the marks and the undo.
    static const char *const after[] = {"j", "A!<Esc>", "u", "u", "<C-r>", "<C-r>", "'[ix<Esc>",
        "']ix<Esc>", "'.iy<Esc>", "mb'aiz<Esc>", "p", "\"2p", "\"9P", "\"-p", ":s<CR>", ":&&<CR>",
        "n", "u", "u", "``ij<Esc>", "g;ik<Esc>", "u"};
    static const char *const at_once[] = {"dd", "p", "u", "u"};
    test_random random = {.state = 1234};
    for (uint32_t run = 0; run < 2U * PATTERNS * COMMANDS; run += 1) {
        static char text[8192];
        char keys[128];
        vim_world worlds[2];
        const char *pattern = patterns[run % PATTERNS];
        const char *command = commands[run / PATTERNS % COMMANDS];
        // The long ones need several edits, for there is little room for them.
        const bool is_long = run % 16U == 0;
        write_lines(&random, text, sizeof(text), is_long ? 600U : 40U);
        // Only an empty first line may be left.
        const bool is_short = run % 5U == 1U;
        if (is_short) (void)snprintf(text, sizeof(text), "\na one\na");
        const uint32_t down = (uint32_t)(test_random_next(&random) % 30U);
        for (uint32_t index = 0; index < 2; index += 1) {
            vim_world_open(&worlds[index], vim_piece(text), 0,
                (vim_world_size){.work_bytes = is_long ? 1U << 16U : 0U});
            TEST_CHECK(vim_world_keys(&worlds[index], ":s/one/1/e<CR>x5jmak3k") == BLK_OK);
            (void)snprintf(keys, sizeof(keys), "gg%uj$:%s%s%s<CR>", down + 1U, pattern,
                index == 0 ? "" : ".", command);
            TEST_CHECK(vim_world_keys(&worlds[index], keys) == BLK_OK);
        }
        check_same(&worlds[0], &worlds[1]);
        for (uint32_t index = 0; is_short && index < 4U; index += 1) {
            TEST_CHECK(vim_world_keys(&worlds[0], at_once[index]) == BLK_OK);
            TEST_CHECK(vim_world_keys(&worlds[1], at_once[index]) == BLK_OK);
            check_same(&worlds[0], &worlds[1]);
        }
        for (uint32_t index = 0; index < sizeof(after) / sizeof(after[0]); index += 1) {
            TEST_CHECK(vim_world_keys(&worlds[0], after[index]) == BLK_OK);
            TEST_CHECK(vim_world_keys(&worlds[1], after[index]) == BLK_OK);
            check_same(&worlds[0], &worlds[1]);
        }
        vim_world_close(&worlds[0]);
        vim_world_close(&worlds[1]);
    }
}

/// The sign that separates a pattern is one byte. A letter with an accent has two.
static void a_command_with_an_accent_after_it_is_an_error(void) {
    static const char *const names[] = {"s", "g", "v", "&", "&&", "~", "d", "y", "j", "m", "t",
        "pu", "norm", "sor", "se", "noh", "k", "ma", "delm", "u", "red", "undo", "<", ">", "=",
        "map", "nun", "p", "marks", "reg", "ju", "1", "%", ".+", "/a/s", "sil", "2,", "'", "@", "*",
        ","};
    static const char *const letters[] = {"\xC3\xA9", "\xC3\xADo", "\xE6\x97\xA5|d", " \xC3\xB1"};
    vim_world world;
    open_text(&world, "\xC3\xB3ne\ntwo\n");
    for (uint32_t name = 0; name < sizeof(names) / sizeof(names[0]); name += 1) {
        for (uint32_t letter = 0; letter < 4; letter += 1) {
            char line[64];
            (void)snprintf(line, sizeof(line), "%s%s", names[name], letters[letter]);
            TEST_CHECK(vim_world_command(&world, line) != BLK_INVALID);
            TEST_CHECK(blk_vim_escape(world.vim, world.window, world.time) == BLK_OK);
        }
    }
    TEST_CHECK(vim_world_command(&world, "g\xC3\xA9") == BLK_UNSUPPORTED);
    TEST_CHECK(is_text(vim_world_state(&world).message,
        "E146: Regular expressions can't be delimited by letters"));
    TEST_CHECK(vim_world_command(&world, "s\xE6\x97\xA5o\xE6\x97\xA5") == BLK_UNSUPPORTED);
    TEST_CHECK(is_text(vim_world_state(&world).message,
        "E146: Regular expressions can't be delimited by letters"));
    vim_world_close(&world);
    // The other signs are as they were.
    open_text(&world, "one\ntwo\nthree");
    TEST_CHECK(vim_world_command(&world, "s,o,\xC3\xA9,") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "g1tw1d") == BLK_OK);
    vim_world_check(&world, "\xC3\xA9ne\nthree", 5);
    vim_world_close(&world);
}

typedef struct held_case {
    const char *keys;
    const char *text;
} held_case;

/// Where an operator starts is a letter also after its command of `:` changed the ones before it.
static void an_operator_over_a_command_starts_at_a_letter(void) {
    static const held_case cases[] = {{"d:s/\xC3\xB3/o/<CR>", "\xC3\xA1"},
        {"c:s/\xC3\xB3/o/<CR>x<Esc>", "x\xC3\xA1"}, {"d:%s/\xC3\xB3/o/<CR>", "\xC3\xA1"},
        {"d:normal! 0x<CR>", "\xC3\xA1"}, {"gU:s/\xC3\xB3/o/<CR>", "COMO EST\xC3\xA1"},
        {"y:s/\xC3\xB3/o/<CR>", "como est\xC3\xA1"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        open_text(&world, "c\xC3\xB3mo est\xC3\xA1");
        TEST_CHECK(vim_world_keys(&world, "$") == BLK_OK);
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].text, 0);
        vim_world_close(&world);
    }
}

static uint64_t scroll_top(const vim_world *world) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(world->view, &info) == BLK_OK);
    return info.scroll_top;
}

/// Nobody looks at the screen between two keys that nobody typed, and to move it there for each one
/// took most of the time of a macro. A command that reads it finds it where the cursor is.
static void the_screen_does_not_go_with_the_keys_of_a_macro(void) {
    static char text[4000];
    for (uint32_t at = 0; at + 1U < sizeof(text); at += 1) text[at] = at % 4U == 3U ? '\n' : 'a';
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.columns = 40, .rows = 10});
    TEST_CHECK(vim_world_command(&world, "nmap Q 900G500G") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "nmap T 900GHx") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "500Gzt") == BLK_OK);
    const uint64_t top = scroll_top(&world);
    TEST_CHECK(top > 0);
    TEST_CHECK(vim_world_keys(&world, "Q") == BLK_OK);
    TEST_CHECK(scroll_top(&world) == top);
    TEST_CHECK(vim_world_keys(&world, ":g/a/normal! $<CR>500G") == BLK_OK);
    // Typed, it goes with each of them.
    TEST_CHECK(vim_world_keys(&world, "500Gzt900G500G") == BLK_OK);
    TEST_CHECK(scroll_top(&world) != top);
    TEST_CHECK(vim_world_keys(&world, "ggT") == BLK_OK);
    const uint64_t cursor = vim_world_state(&world).cursor;
    TEST_CHECK(cursor > 3560 && cursor < 3600);
    vim_world_close(&world);
}

typedef struct recorded_case {
    const char *maps[2];
    const char *keys;
    const char *recorded; // The register a.
    const char *text;
} recorded_case;

/// As in Neovim: a macro has the keys that were typed, also the ones that a mapping took.
static void a_macro_has_the_keys_of_the_mappings(void) {
    static const recorded_case cases[] = {
        {{"inoremap jk <Esc>"}, "qaA;jkjq@a", "A;jkj", "one;\ntwo;\nthree"},
        {{"inoremap jk <Esc>"}, "qaA;j<Esc>jq", "A;j\x1Bj", "one;j\ntwo\nthree"},
        {{"inoremap jk <Esc>"}, "qaA;jjkjq@a", "A;jjkj", "one;j\ntwo;j\nthree"},
        {{"nnoremap <Space>d dw"}, "qa<Space>djq@a", " dj", "\n\nthree"},
        {{"nmap gj <Plug>(vim-j)", "noremap <Plug>(vim-j) jx"}, "qagjq@a", "gj", "one\nwo\nhree"},
        {{"nnoremap Q q"}, "qaxQj@a", "x", "ne\nwo\nthree"},
        {{"nnoremap Q q", "nmap RR Q"}, "qaxRRj@a", "x", "ne\nwo\nthree"},
        {{"nnoremap Q xq"}, "qajQ", "jQ", "one\nwo\nthree"},
        {{"nnoremap Y yy"}, "qaYpq", "Yp", "one\none\ntwo\nthree"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const recorded_case *one = &cases[index];
        vim_world world;
        open_text(&world, "one\ntwo\nthree");
        for (uint32_t map = 0; map < 2 && one->maps[map] != NULL; map += 1) {
            TEST_CHECK(vim_world_command(&world, one->maps[map]) == BLK_OK);
        }
        TEST_CHECK(vim_world_keys(&world, one->keys) == BLK_OK);
        blk_piece got = {0};
        uint32_t kind = 0;
        TEST_CHECK(blk_vim_register_get(world.vim, 'a', &got, &kind) == BLK_OK);
        TEST_CHECK(is_text(got, one->recorded));
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        char text[64] = {0};
        const uint32_t size = vim_world_text(&world, text, sizeof(text));
        TEST_CHECK(size == strlen(one->text));
        TEST_CHECK(memcmp(text, one->text, size) == 0);
        vim_world_close(&world);
    }
}

/// Two keys of the person for one mapping, and the first one waited for the other.
static void a_macro_has_a_key_that_waited(void) {
    vim_world world;
    open_text(&world, "one\ntwo\nthree");
    TEST_CHECK(vim_world_command(&world, "nnoremap g x") == BLK_OK);
    TEST_CHECK(vim_world_command(&world, "nnoremap gj dd") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "qag") == BLK_OK);
    TEST_CHECK(blk_vim_wait_end(world.vim, blk_vim_wait_until(world.vim)) == BLK_OK);
    vim_world_check(&world, "ne\ntwo\nthree", 0);
    TEST_CHECK(vim_world_keys(&world, "gjq") == BLK_OK);
    blk_piece got = {0};
    uint32_t kind = 0;
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &got, &kind) == BLK_OK);
    TEST_CHECK(is_text(got, "ggj"));
    vim_world_check(&world, "two\nthree", 0);
    vim_world_close(&world);
}

/// The names of the keys end at F12.
static void a_key_that_does_not_exist_is_refused(void) {
    static const char *const before[] = {
        "", "i", "i<C-v>", "R<C-v>", ":", ":<C-v>", "v", "d", "f", "qa", "\"", ":<C-r>"};
    static const uint32_t with[] = {
        0, BLK_VIM_SHIFT, BLK_VIM_CONTROL, BLK_VIM_ALT, BLK_VIM_CONTROL | BLK_VIM_SHIFT};
    static const uint32_t keys[] = {BLK_VIM_KEY_F1 + 12U, BLK_VIM_KEY_F1 + 23U, 0x110100U,
        0x110101U, 0x120000U, 0x1FFFFFU, 0xD800U};
    for (uint32_t index = 0; index < sizeof(before) / sizeof(before[0]); index += 1) {
        vim_world world;
        open_text(&world, "one two");
        TEST_CHECK(vim_world_keys(&world, before[index]) == BLK_OK);
        for (uint32_t key = 0; key < 7U * 5U; key += 1) {
            const uint32_t code = keys[key % 7U] | with[key / 7U];
            TEST_CHECK(blk_vim_key(world.vim, world.window, code, 5000, NULL) == BLK_INVALID);
        }
        // The last one that there is, after any of them.
        const uint32_t last = BLK_VIM_KEY_F1 + 11U;
        TEST_CHECK(blk_vim_key(world.vim, world.window, last, 5000, NULL) == BLK_OK);
        vim_world_close(&world);
    }
}

enum { COPIED = 5, COPIED_BYTES = 24 };

/// The registers of the copies, in the order that they have in the room.
static const char copied_names[] = "a+b*c";

static void check_copied(vim_world *world, char texts[COPIED][COPIED_BYTES]) {
    for (uint32_t index = 0; index < COPIED; index += 1) {
        blk_piece text = {0};
        uint32_t kind = 0;
        const blk_result got = blk_vim_register_get(
            world->vim, (uint32_t)copied_names[index], &text, &kind);
        TEST_CHECK(got == (texts[index][0] == 0 ? BLK_NOTHING_TO_DO : BLK_OK));
        TEST_CHECK(is_text(text, texts[index]));
    }
}

/// The text that `blk_vim_register_get` gives is of the room of all of them, which moves.
static void a_register_goes_to_another_one(void) {
    vim_world world;
    open_text(&world, "one");
    TEST_CHECK(
        blk_vim_register_set(world.vim, '+', vim_piece("old text"), BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(
        blk_vim_register_set(world.vim, 'a', vim_piece("hello world"), BLK_VIM_CHARS) == BLK_OK);
    blk_piece text = {0};
    uint32_t kind = 0;
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(blk_vim_register_set(world.vim, '+', text, kind) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(world.vim, '+', &text, &kind) == BLK_OK);
    TEST_CHECK(is_text(text, "hello world"));
    TEST_CHECK(blk_vim_register_get(world.vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(is_text(text, "hello world"));
    vim_world_close(&world);
}

/// Any part of any register to any other one, or to itself, against a list of texts.
static void the_registers_are_as_a_list_of_texts(void) {
    test_random random = {.state = 242};
    vim_world world;
    char texts[COPIED][COPIED_BYTES] = {{0}};
    open_text(&world, "one");
    for (uint32_t step = 0; step < 4000; step += 1) {
        const uint32_t to = test_random_next(&random) % COPIED;
        const uint32_t from = test_random_next(&random) % COPIED;
        const uint32_t name = (uint32_t)copied_names[to];
        char now[COPIED_BYTES] = {0};
        blk_piece text = {0};
        uint32_t kind = 0;
        if (test_random_next(&random) % 3U == 0) {
            (void)snprintf(now, sizeof(now), "%.*s", (int)(test_random_next(&random) % 20U),
                "abcdefghijklmnopqrstuv");
            text = vim_piece(now);
        } else if (blk_vim_register_get(world.vim, (uint32_t)copied_names[from], &text, &kind) ==
                   BLK_OK) {
            const uint32_t skip = test_random_next(&random) % (uint32_t)(text.text_bytes + 1U);
            text.text += skip;
            text.text_bytes -= skip;
            text.text_bytes -= test_random_next(&random) % (uint32_t)(text.text_bytes + 1U);
            (void)memcpy(now, texts[from] + skip, (size_t)text.text_bytes);
        }
        // Half of the times it goes after what a letter has.
        const size_t had = strlen(texts[to]);
        const bool is_added = to % 2U == 0 && test_random_next(&random) % 2U == 0 &&
                              had + strlen(now) < sizeof(now);
        const uint32_t place = is_added ? name - 'a' + 'A' : name;
        TEST_CHECK(blk_vim_register_set(world.vim, place, text, BLK_VIM_CHARS) == BLK_OK);
        (void)memcpy(texts[to] + (is_added ? had : 0U), now, sizeof(now) - (is_added ? had : 0U));
        check_copied(&world, texts);
    }
    vim_world_close(&world);
}

/// The oldest deletes give their room, but not the one that is being copied.
static void a_register_that_is_copied_stays_when_there_is_no_room(void) {
    app_memory memory = {.allocations = 0};
    blk_vim *vim = NULL;
    const blk_vim_options options = {
        .size = sizeof(options), .allocator = app_allocator(&memory), .text_bytes_max = 1024};
    static char large[2][501];
    (void)memset(large[0], 'x', 500);
    (void)memset(large[1], 'y', 500);
    TEST_CHECK(blk_vim_create(&options, &vim) == BLK_OK);
    TEST_CHECK(blk_vim_register_set(vim, '9', vim_piece(large[0]), BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(blk_vim_register_set(vim, '8', vim_piece(large[1]), BLK_VIM_CHARS) == BLK_OK);
    blk_piece text = {0};
    uint32_t kind = 0;
    TEST_CHECK(blk_vim_register_get(vim, '9', &text, &kind) == BLK_OK);
    TEST_CHECK(blk_vim_register_set(vim, 'a', text, kind) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(vim, 'a', &text, &kind) == BLK_OK);
    TEST_CHECK(is_text(text, large[0]));
    TEST_CHECK(blk_vim_register_get(vim, '9', &text, &kind) == BLK_OK);
    TEST_CHECK(is_text(text, large[0]));
    TEST_CHECK(blk_vim_register_get(vim, '8', &text, &kind) == BLK_NOTHING_TO_DO);
    blk_vim_destroy(vim);
    TEST_CHECK(memory.alive == 0);
}

/// The app ends an insert, and nobody typed the Escape. `.` ends its own too.
static void the_dot_ends_the_insert_that_the_app_ended(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("a b"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "cwx") == BLK_OK);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, 0) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "w.") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
    vim_world_check(&world, "x x", 2);
    vim_world_close(&world);
}

/// What nobody types between two changes makes them one step of undo: `u_sync` of Vim. The marks
/// and the cursors are the ones of Vim 9.2.
static void what_a_mapping_does_is_one_step_of_undo(void) {
    static const typed_case cases[] = {
        {"one two", ":nnoremap K xp<CR>Ku", "one two", 0},
        {"one two", ":nnoremap K xp<CR>Ku<C-r>", "noe two", 0},
        {"one two", ":nnoremap K I(<lt>Esc>A)<lt>Esc><CR>Ku", "one two", 0},
        {"one two", ":nnoremap K :s/o/0/<lt>CR>:s/e/3/<lt>CR><CR>Ku", "one two", 0},
        {"one two", ":inoremap jk <lt>Esc>dd<CR>ixjku", "one two", 0},
        {"one two", ":inoremap jk <lt>Esc>xA<CR>Aabjkc<Esc>u", "one two", 0},
        {"one two", ":nnoremap K xi<CR>Kab<Esc>u", "one two", 0},
        {"one two", ":nnoremap K ia<lt>Left>b<lt>Esc><CR>Ku", "one two", 0},
        {"one two", ":nnoremap K ia<lt>C-g>ub<lt>Esc><CR>Ku", "aone two", 1},
        {"one two", ":nnoremap K wiab<lt>C-o>xZ<lt>Esc><CR>Ku", "one two", 0},
        {"one two", ":nnoremap K xuxx<CR>Ku", "one two", 0},
        {"one two", ":nnoremap K ix<lt>Esc><CR>xKu", "ne two", 0},
        {"one two\nthree", ":nnoremap K ddp<CR>jKu", "one two\nthree", 8},
        {"a b c d e f g h", "qaxwq5@au", " b c d e f g h", 1},
        {"a b c d e f g h", "qaxwq5@auu", "a b c d e f g h", 0},
        {"a b c d e f g h", "qaxwq5@auu<C-r><C-r>", "      g h", 1},
        // Somebody typed a key in between.
        {"abc", "xxu", "bc", 0},
        {"a b c d e f g h", "qaxwq@a@au", "  c d e f g h", 2},
        {"abc", "x..u", "c", 0},
        {"one two", "ifoo<Left>bar<Esc>u", "fooone two", 2},
        {"one two", "wiab<C-o>xZ<Esc>u", "one abwo", 6},
        {"one two", ":s/o/0/<CR>:s/e/3/<CR>u", "0ne two", 0},
        // What changes nothing opens no step, so the one before stays.
        {"one\n\ntwo", "xj:norm gUUoy<CR>u", "ne\n\ntwo", 3},
        {"one\n\ntwo", ":nnoremap K gUUoy<lt>Esc><CR>xjKu", "ne\n\ntwo", 3},
        // A command that changes nothing leaves the mark.
        {"one two\nthree", ":nnoremap K xj:s/q/r/e<lt>CR>0<CR>K`.", "ne two\nthree", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

static uint64_t text_version(const vim_world *world) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    return info.version;
}

#define UNDO_RUNS 400U
#define UNDO_PARTS 5U

typedef struct undo_part {
    const char *keys;
    bool has_two_steps; // If a person types it.
} undo_part;

/// Commands that change the text, one after another. In a macro or a mapping, `u` takes all of
/// them back and CTRL-R does them again. If a person types them, that is only the last one.
static void a_step_of_undo_is_what_one_key_did(void) {
    static const undo_part parts[] = {{"x", false}, {"3x", false}, {"dd", false}, {"p", false},
        {"yyP", false}, {"J", false}, {"iab<Esc>", false}, {"A,<Esc>", false},
        {"ox<CR>y<Esc>", false}, {"~", false}, {"rz", false}, {">>", false}, {"wdw", false},
        {"gUU", false}, {"ggdj", false}, {"Gyyp", false}, {":1m$<CR>", false},
        {":%s/e/3/e<CR>", false}, {":g/o/s/$/;/<CR>", false}, {":2t0<CR>", false},
        {":%norm Ab<CR>", false}, {"vlc--<Esc>", false}, {"ia<Left>b<Esc>", true},
        {"ia<C-o>xb<Esc>", true}, {".", true}};
    test_random random = {.state = 419};
    uint32_t compared = 0;
    for (uint32_t run = 0; run < UNDO_RUNS; run += 1) {
        const uint32_t way = run % 3U; // Of a mapping, a macro or a person.
        char keys[256] = "nnoremap K ";
        char before[2048];
        char after[2048];
        const undo_part *one = NULL;
        vim_world world;
        open_text(&world, "one two\nthree four\nfive\nsix seven\n");
        TEST_CHECK(vim_world_keys(&world, "ix<Esc>qa") == BLK_OK);
        for (uint32_t part = 0; part < UNDO_PARTS; part += 1) {
            one = &parts[(test_random_next(&random) >> 8U) % (sizeof(parts) / sizeof(parts[0]))];
            test_text_add(keys, sizeof(keys), one->keys);
            if (way != 0 && (way == 1 || part + 1U < UNDO_PARTS)) {
                (void)vim_world_keys(&world, one->keys);
            }
        }
        TEST_CHECK(vim_world_keys(&world, "q") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, keys) == BLK_OK);
        (void)vim_world_text(&world, before, sizeof(before));
        const uint64_t version = text_version(&world);
        (void)vim_world_keys(&world, way == 0 ? "K" : way == 1 ? "@a" : one->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const bool is_one = way != 2 || !one->has_two_steps;
        if (is_one && text_version(&world) != version) {
            compared += 1;
            // One that failed may have stayed in another mode.
            TEST_CHECK(vim_world_keys(&world, "<Esc>u") == BLK_OK);
            vim_world_check(&world, before, vim_world_state(&world).cursor);
            TEST_CHECK(vim_world_keys(&world, "<C-r>") == BLK_OK);
            vim_world_check(&world, after, vim_world_state(&world).cursor);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(compared > UNDO_RUNS / 2U);
}

/// Of more changes than a step may have, all are done, and undo never leaves a half of one.
static void a_long_macro_does_all_of_its_changes(void) {
    enum { LINES = 300 };
    char text[(4 * LINES) + 1] = "";
    char after[(3 * LINES) + 1] = "";
    for (uint32_t line = 0; line < LINES; line += 1) {
        memcpy(text + ((size_t)4 * line), "abc\n", 5);
        memcpy(after + ((size_t)3 * line), "bc\n", 4);
    }
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.undo_steps = 100});
    TEST_CHECK(vim_world_keys(&world, "qaxjq299@a") == BLK_OK);
    vim_world_check(&world, after, vim_world_state(&world).cursor);
    TEST_CHECK(vim_world_keys(&world, "9u") == BLK_OK);
    char now[(4 * LINES) + 1];
    const uint32_t size = vim_world_text(&world, now, sizeof(now));
    // Some of the last ones came back, of whole steps, and the ones before did not.
    const uint32_t back = size - (3U * LINES);
    TEST_CHECK(back > 0 && back <= 100U);
    TEST_CHECK(memcmp(now, after, (size_t)3 * (LINES - back)) == 0);
    TEST_CHECK(
        strcmp(now + ((size_t)3 * (LINES - back)), text + ((size_t)4 * (LINES - back))) == 0);
    TEST_CHECK(vim_world_keys(&world, "9<C-r>") == BLK_OK);
    vim_world_check(&world, after, vim_world_state(&world).cursor);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(it_moves_and_types),
        TEST_CASE(it_takes_keys_one_by_one), TEST_CASE(it_shows_what_waits_and_forgets_it),
        TEST_CASE(it_follows_the_app), TEST_CASE(a_selection_ends_an_insert_with_its_blanks),
        TEST_CASE(a_selection_ends_an_insert_at_the_end_of_the_text),
        TEST_CASE(a_selection_in_an_insert_forgets_its_count),
        TEST_CASE(the_text_may_change_while_a_line_is_typed),
        TEST_CASE(it_asks_to_format_the_lines_of_a_motion), TEST_CASE(a_click_forgets_what_waits),
        TEST_CASE(a_macro_with_special_keys_is_a_text),
        TEST_CASE(it_maps_keys_and_waits_for_the_rest),
        TEST_CASE(an_action_of_the_app_gets_its_range), TEST_CASE(its_registers_are_of_the_app_too),
        TEST_CASE(a_window_that_closes_is_free_again),
        TEST_CASE(the_cursor_of_another_window_goes_with_its_line),
        TEST_CASE(the_events_that_stay_keep_their_text), TEST_CASE(the_least_of_each_limit),
        TEST_CASE(the_events_that_stay_keep_their_text), TEST_CASE(its_memory_is_two_blocks),
        TEST_CASE(the_proposals_hear_what_is_typed),
        TEST_CASE(a_line_after_an_operator_is_its_motion), TEST_CASE(the_last_line_has_an_end_too),
        TEST_CASE(a_question_may_be_in_each_line), TEST_CASE(what_random_keys_broke_stays_right),
        TEST_CASE(a_command_of_the_app_gets_what_was_typed),
        TEST_CASE(a_command_of_the_app_takes_only_what_it_says),
        TEST_CASE(a_command_with_a_name_of_vim_refuses_an_area),
        TEST_CASE(an_operator_waits_where_its_letter_goes),
        TEST_CASE(an_operator_that_lost_its_letter_does_nothing),
        TEST_CASE(its_options_and_matches_are_seen), TEST_CASE(its_limits_leave_the_text),
        TEST_CASE(many_substitutions_fit_in_little_room),
        TEST_CASE(a_line_that_does_not_fit_is_refused),
        TEST_CASE(the_keys_near_the_cursor_do_not_need_the_line),
        TEST_CASE(without_a_view_it_works_too), TEST_CASE(a_global_at_once_is_as_line_by_line),
        TEST_CASE(a_command_with_an_accent_after_it_is_an_error),
        TEST_CASE(an_operator_over_a_command_starts_at_a_letter),
        TEST_CASE(the_screen_does_not_go_with_the_keys_of_a_macro),
        TEST_CASE(a_macro_has_the_keys_of_the_mappings), TEST_CASE(a_macro_has_a_key_that_waited),
        TEST_CASE(a_key_that_does_not_exist_is_refused), TEST_CASE(a_register_goes_to_another_one),
        TEST_CASE(the_registers_are_as_a_list_of_texts),
        TEST_CASE(a_register_that_is_copied_stays_when_there_is_no_room),
        TEST_CASE(the_dot_ends_the_insert_that_the_app_ended),
        TEST_CASE(what_a_mapping_does_is_one_step_of_undo),
        TEST_CASE(a_step_of_undo_is_what_one_key_did),
        TEST_CASE(a_long_macro_does_all_of_its_changes),
        TEST_CASE(a_text_is_keys_outside_of_insert_mode),
        TEST_CASE(what_is_typed_after_another_one_is_another_step),
        TEST_CASE(a_key_that_is_forgotten_is_unused_in_every_mode)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
