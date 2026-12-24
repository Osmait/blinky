#include "vim_random.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A text that is longer ends the run: `:%s` twice a key makes one of any size.
#define TEXT_MAX (1U << 20U)
#define PLENTY_BYTES (1U << 21U)
#define KEYS_MAX 120U
#define UNDO_MAX 20000U

static const char *const random_keys[] = {"h", "j", "k", "l", "w", "b", "e", "W", "B", "E", "0",
    "^", "$", "G", "gg", "H", "M", "L", "{", "}", "(", ")", "%", "ge", "f ", "Fa", "to", "T(", ";",
    ",", "1", "2", "3", "9", "d", "c", "y", ">", "lt", "=", "g~", "gu", "gU", "g?", "gJ", "J", "x",
    "X", "D", "C", "S", "s", "r", "R", "i", "a", "I", "A", "o", "O", "gi", "p", "P", "gp", "]p",
    "u", "<C-r>", "U", ".", "v", "V", "<C-v>", "gv", "o", "O", "<Esc>", "<Esc>", "<Esc>", "<CR>",
    "<BS>", "<C-w>", "<C-u>", "<C-d>", "<C-o>", "<C-i>", "<Tab>", "iw", "aw", "i(", "a{", "i\"",
    "ip", "ap", "it", "is", "\"a", "\"A", "\"_", "\"+", "\"1", "qa", "q", "@a", "@@", "ma", "'a",
    "`a", "``", "''", "/one<CR>", "?a<CR>", "/", ":", "n", "N", "*", "#", "gn", "&", "g&", "~",
    "<C-a>", "<C-x>", "g<C-a>", "<C-e>", "<C-y>", "<C-f>", "<C-b>", "zz", "zt", "zb", "one ", "a(b",
    "{", "}", "x\ty", "\xC3\xA9", "e\xCC\x81", "\xF0\x9F\x98\x80", "7", "-3", ":s/a/bb/<CR>",
    ":%s/o/00/g<CR>", ":%s/\\n/,/<CR>", ":%s/\\(a\\)\\|b/\\1\\r/g<CR>", ":g/a/d<CR>",
    ":g/one/t.<CR>", ":g/o/normal! Ax<CR>", ":v/a/s/$/;/<CR>", ":2,3m0<CR>", ":1,2t$<CR>",
    ":sort<CR>", ":%j<CR>", ":normal! xp<CR>", ":%normal! Iab<CR>", ":s/a/b/|s//c/|p<CR>",
    ":d|u<CR>", ":s/o/x/gc<CR>", "y", "n", ":<lt>,><CR>", ":%><CR>", ":undo<CR>", ":redo<CR>",
    ":put a<CR>", ":y a|put!<CR>", ":set sw=3 et<CR>", ":set noet ts=4<CR>", ":set tw=20<CR>",
    ":set ai<CR>", ":nmap Q ddp<CR>", "Q", ":imap jk <lt>Esc><CR>", "jk", ":nmap QQ 3@a<CR>", "gcc",
    "gc", "ysiw)", "ds(", "cs({", "S]", "<C-r>a", "<C-r>=", "<C-v>u00e9", "<C-t>", "<C-w>s", "ZZ",
    "gqip", "gq", "!", "\"ap", "\"Ayy", "dd", "yy", "cc", "4ix<Esc>", "3ob<Esc>", "20@a", "<Del>",
    "<Left>", "<Right>", "<Up>", "<Down>", "<Home>", "<End>", "<Insert>"};

static const char *const random_texts[] = {"", "one", "one two\n  three (a b)\n\nfour",
    "a(b{c}d) \"one\"\n\tif x\n\t\ty 9\n12 -7", "\xC3\xA9one e\xCC\x81 \xF0\x9F\x98\x80\nab\nabab",
    "<p>one <b>a</b></p>\n\n\n  o o o\n", "one a b\none b a\nb a one\na\no\n"};

/// All that waits has its answer, until nothing does.
static void random_answers(vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        TEST_CHECK(event.kind != BLK_VIM_EVENT_REQUEST || event.request_number > 0);
        if (event.kind != BLK_VIM_EVENT_REQUEST || (event.flags & BLK_VIM_EVENT_WAITS) == 0) {
            continue;
        }
        blk_vim_reply reply = {.size = sizeof(reply)};
        if (event.request == BLK_VIM_REQUEST_ROOM) {
            TEST_CHECK(event.missing_bytes > 0);
            TEST_CHECK(blk_document_reserve(world->document, event.missing_bytes) == BLK_OK);
            world->rooms_given += 1;
        } else if (event.request == BLK_VIM_REQUEST_CLIPBOARD_READ) {
            reply.text = vim_piece("from\nafar");
        } else {
            reply.is_failed = 1;
        }
        const blk_result done = blk_vim_answer(
            world->vim, event.request_number, &reply, world->time);
        TEST_CHECK(done != BLK_INVALID && done != BLK_BUSY);
    }
}

static uint64_t random_size(const vim_world *world) {
    return blk_text_end(blk_document_text(world->document)).byte;
}

/// The text of one is in the other, and both have the cursor in the same letter.
static void random_same(vim_world *little, vim_world *plenty) {
    static char text[TEXT_MAX * 2U];
    static char text_other[TEXT_MAX * 2U];
    const blk_vim_state state = vim_world_state(little);
    const blk_vim_state other = vim_world_state(plenty);
    TEST_CHECK(state.mode == other.mode);
    TEST_CHECK(state.cursor == other.cursor);
    TEST_CHECK(state.anchor == other.anchor);
    TEST_CHECK(state.recording == other.recording);
    TEST_CHECK(state.message_level == other.message_level);
    TEST_CHECK(state.message.text_bytes == other.message.text_bytes);
    TEST_CHECK(state.keys.text_bytes == other.keys.text_bytes);
    TEST_CHECK(state.line.text_bytes == other.line.text_bytes);
    TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0);
    const uint32_t size = vim_world_text(little, text, sizeof(text));
    TEST_CHECK(size == vim_world_text(plenty, text_other, sizeof(text_other)));
    TEST_CHECK(memcmp(text, text_other, size) == 0);
    TEST_CHECK(state.cursor <= size);
    // Not in the middle of a letter.
    TEST_CHECK(state.cursor == size || ((uint8_t)text[state.cursor] & 0xC0U) != 0x80U);
    if (state.mode != BLK_VIM_NORMAL || state.keys.text_bytes > 0 || state.cursor == 0) return;
    // In Normal mode it is on a letter, and only in an empty line on its end.
    const bool is_end = state.cursor == size || text[state.cursor] == '\n';
    TEST_CHECK(!is_end || text[state.cursor - 1U] == '\n');
}

static void random_type(vim_world *world, const char *keys) {
    world->time += 10;
    const blk_result done = blk_vim_keys(
        world->vim, world->window, vim_piece(keys), BLK_VIM_KEYS_MAP, world->time);
    TEST_CHECK(done != BLK_INVALID && done != BLK_BUSY);
    random_answers(world);
    const uint64_t until = blk_vim_wait_until(world->vim);
    if (until == UINT64_MAX) return;
    world->time = until > world->time ? until : world->time;
    TEST_CHECK(blk_vim_wait_end(world->vim, world->time) != BLK_INVALID);
    random_answers(world);
}

/// What the app does by itself between two keys.
/// Where a letter starts.
static uint64_t random_place(const vim_world *world, uint64_t choice) {
    uint64_t at = choice % (random_size(world) + 1U);
    blk_place place;
    while (blk_text_place(blk_document_text(world->document), at, &place) != BLK_OK) at -= 1;
    return at;
}

/// A click, or an area of the mouse.
static void random_select(vim_world *world, bool is_area) {
    const uint64_t anchor = random_place(world, world->time * 7U);
    const blk_selection at = {
        .anchor = anchor, .cursor = is_area ? random_place(world, world->time * 31U) : anchor};
    TEST_CHECK(blk_editor_select(world->editor, &at, 1, NULL) == BLK_OK);
    // The next key sees it by itself, if the app does not say it.
    if (world->time % 3U == 0) return;
    TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 1) == BLK_OK);
}

static void random_app(vim_world *world, uint32_t what) {
    world->time += 10;
    if (what == 0) {
        TEST_CHECK(blk_vim_escape(world->vim, world->window, world->time) != BLK_INVALID);
    } else if (what == 1) {
        TEST_CHECK(blk_vim_text(world->vim, world->window, vim_piece("app\n(\xC3\xA9"),
                       world->time) != BLK_INVALID);
    } else if (what >= 4) {
        random_select(world, what == 5);
    } else {
        const blk_edit edit = {.end = what == 2 ? 0 : random_size(world), .text = NULL};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        const blk_edit added = {.text = (const uint8_t *)"one\n", .text_bytes = 4};
        const blk_command adds = {.size = sizeof(adds), .edits = &added, .count = 1};
        blk_answer answer = {.size = sizeof(answer)};
        const blk_command *chosen = what == 2 ? &adds : &command;
        blk_result done = blk_document_edit(world->document, chosen, &answer);
        if (done == BLK_LIMIT_REACHED && answer.missing_bytes > 0) {
            TEST_CHECK(blk_document_reserve(world->document, answer.missing_bytes) == BLK_OK);
            done = blk_document_edit(world->document, chosen, &answer);
        }
        TEST_CHECK(done == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
    }
    random_answers(world);
}

/// One step back and forward leaves the text as it was.
static void random_step(vim_world *world) {
    static char text[TEXT_MAX * 2U];
    static char again[TEXT_MAX * 2U];
    const blk_vim_state state = vim_world_state(world);
    if (state.mode != BLK_VIM_NORMAL || state.keys.text_bytes > 0 || state.recording != 0) return;
    if ((state.flags & (BLK_VIM_STATE_ONE_COMMAND | BLK_VIM_STATE_OPERATOR)) != 0) return;
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    if (info.can_undo == 0) return;
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    random_type(world, "<Esc>u");
    random_type(world, "<C-r>");
    TEST_CHECK(size == vim_world_text(world, again, sizeof(again)));
    TEST_CHECK(memcmp(text, again, size) == 0);
}

/// All that was done goes away, and comes again.
static void random_undo_all(vim_world *world, blk_piece first) {
    static char text[TEXT_MAX * 2U];
    static char again[TEXT_MAX * 2U];
    random_type(world, "<Esc><Esc><Esc>");
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    uint32_t steps = 0;
    while (steps < UNDO_MAX && blk_document_undo(world->document, NULL) == BLK_OK) steps += 1;
    const uint32_t oldest = vim_world_text(world, again, sizeof(again));
    TEST_CHECK(oldest == first.text_bytes);
    TEST_CHECK(oldest == 0 || memcmp(again, first.text, oldest) == 0);
    for (; steps > 0; steps -= 1) {
        TEST_CHECK(blk_document_redo(world->document, NULL) == BLK_OK);
    }
    TEST_CHECK(size == vim_world_text(world, again, sizeof(again)));
    TEST_CHECK(memcmp(text, again, size) == 0);
}

void vim_random_run(const uint8_t *data, uint32_t size) {
    if (size < 3) return;
    const blk_piece text = vim_piece(
        random_texts[data[0] % (sizeof(random_texts) / sizeof(random_texts[0]))]);
    vim_world_size window = {.document_bytes = (uint32_t)text.text_bytes + (data[1] * 8U)};
    if (data[2] % 2U != 0) {
        window.columns = 1U + (data[2] / 16U);
        window.rows = 1U + (data[2] / 2U % 8U);
    }
    vim_world little;
    vim_world plenty;
    vim_world_open(&little, text, 0, window);
    window.document_bytes = PLENTY_BYTES;
    vim_world_open(&plenty, text, 0, window);
    const uint32_t keys_count = sizeof(random_keys) / sizeof(random_keys[0]);
    for (uint32_t at = 3; at < size && at < KEYS_MAX; at += 1) {
        const uint32_t key = data[at];
        if (key < keys_count) {
            random_type(&little, random_keys[key]);
            random_type(&plenty, random_keys[key]);
        } else if (key < keys_count + 6U) {
            random_app(&little, key - keys_count);
            random_app(&plenty, key - keys_count);
        } else {
            random_step(&little);
            random_step(&plenty);
        }
        if (random_size(&little) > TEXT_MAX) break;
        random_same(&little, &plenty);
    }
    if (random_size(&little) <= TEXT_MAX && random_size(&plenty) <= TEXT_MAX) {
        random_undo_all(&plenty, text);
        random_undo_all(&little, text);
    }
    vim_world_close(&little);
    vim_world_close(&plenty);
}
