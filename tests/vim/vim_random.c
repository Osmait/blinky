#include "vim_random.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"
#include "blinky_vim.h"

#include "base/grapheme.h"
#include "base/utf8.h"
#include "odd.h"
#include "test.h"
#include "vim/structs.h"
#include "vim_phrases.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A text that is longer ends the run: `:%s` twice a key makes one of any size.
#define TEXT_MAX (1U << 20U)
#define PLENTY_BYTES (1U << 21U)
#define KEYS_MAX 120U
#define RANDOM_APP 16U         // What `random_app` knows. The last ones go to the other window.
#define RANDOM_STEP RANDOM_APP // One step back and forward.
#define RANDOM_PHRASE (RANDOM_APP + 1U) // The next bytes say which one, of `vim_phrases.h`.
#define RANDOM_KEYS (RANDOM_APP + 2U)   // The first key.
#define RANDOM_MORE 255U // The next byte says which one it is, of this one and the ones after it.
#define UNDO_MAX 20000U
#define ANSWERS_MAX 1000000U // Of a key that is typed: Vim does no more keys than that after it.
#define RANDOM_PLACES 4U     // Of a snippet that are selected at once.
#define RANDOM_BLANKS 64U    // The longest line that is looked at.
// The least room of one key that there is, and lines around it: some fit once, and some never.
#define STARVED_WORK_BYTES (1U << 16U)
#define STARVED_DOCUMENT_BYTES (1U << 18U) // A count of eleven digits fills it, a line at a time.
#define COUNT_DIGITS_MAX 4U
#define STARVED_ROOMS 4U // How many times the app has more.
#define STARVED_LINE_MIN 40000U
#define LONG_START 14U // Where the long line is.
// Many lines that take several rows of the screen, so most of them are not measured.
#define ROWS_LINES 70U
#define ROWS_BYTES_MAX 16384U
#define SESSION_KEYS_MAX 16U
#define KEY_BYTES 32U // The longest name of a key.

static const char *const random_keys[] = {"h", "j", "k", "l", "w", "b", "e", "W", "B", "E", "0",
    "^", "$", "G", "gg", "H", "M", "L", "{", "}", "(", ")", "%", "ge", "f ", "Fa", "to", "T(", ";",
    ",", "1", "2", "3", "9", "d", "c", "y", ">", "lt", "=", "g~", "gu", "gU", "g?", "gJ", "J", "x",
    "X", "D", "C", "S", "s", "r", "R", "i", "a", "I", "A", "o", "O", "gi", "p", "P", "gp", "]p",
    "u", "<C-r>", "U", "g-", "g+", ".", "v", "V", "<C-v>", "gv", "<Esc>", "<CR>", "<BS>", "<C-w>",
    "<C-u>", "<C-d>", "<C-o>", "<C-i>", "<Tab>", "iw", "aw", "i(", "a{", "i\"", "ip", "ap", "it",
    "is", "\"a", "\"A", "\"_", "\"+", "\"1", "qa", "q", "@a", "@@", "ma", "'a", "`a", "``", "''",
    "/one<CR>", "?a<CR>", "/", ":", "n", "N", "*", "#", "gn", "&", "g&", "~", "<C-a>", "<C-x>",
    "g<C-a>", "<C-e>", "<C-y>", "<C-f>", "<C-b>", "zz", "zt", "zb", "one ", "a(b", "x\ty",
    "\xC3\xA9", "e\xCC\x81", "\xF0\x9F\x98\x80", "7", "-3", ":s/a/bb/<CR>", ":%s/o/00/g<CR>",
    ":%s/\\n/,/<CR>", ":%s/\\(a\\)\\|b/\\1\\r/g<CR>", ":g/a/d<CR>", ":g/one/t.<CR>",
    ":g/o/normal! Ax<CR>", ":v/a/s/$/;/<CR>", ":2,3m0<CR>", ":1,2t$<CR>", ":sort<CR>", ":%j<CR>",
    ":%normal J<CR>", ":2,3normal ddp<CR>", ":%s/\\n/,/<CR>", ":g/a/j<CR>", ":%s/\\n\\+/\\r/gc<CR>",
    ":normal! xp<CR>", ":%normal! Iab<CR>", ":s/a/b/|s//c/|p<CR>", ":d|u<CR>", ":s/o/x/gc<CR>",
    ":%s/\\n\\{2,}/\\r/<CR>", ":%s/a\\_.\\{-}o/x/c<CR>", ":%s/\\_s\\+/\\r/<CR>", ":<lt>,><CR>",
    ":%><CR>", ":undo<CR>", ":redo<CR>", ":earlier 3<CR>", ":later<CR>", ":earlier 9s<CR>",
    ":later 4s<CR>", ":put a<CR>", ":y a|put!<CR>", ":set sw=3 et<CR>", ":set noet ts=4<CR>",
    ":set tw=20<CR>", ":set ai<CR>", ":set nosi<CR>", ":set si<CR>", ":nmap Q ddp<CR>", "Q",
    ":imap jk <lt>Esc><CR>", "jk", ":nmap QQ 3@a<CR>", "gcc", "gc", "ysiw)", "ds(", "cs({", "S]",
    "<C-r>a", "<C-r>=", "<C-v>u00e9", "<C-t>", "<C-w>s", "ZZ", "gqip", "gq", "!", "\"ap", "\"Ayy",
    "dd", "yy", "cc", "4ix<Esc>", "3ob<Esc>", "20@a", "<Del>", "<Left>", "<Right>", "<Up>",
    "<Down>", "<Home>", "<End>", "<Insert>", "gj", "gk", "g$", "9gj", "\\",
    ":%s/\\n\\{3,}/\\r\\r/<CR>", ":s/{\\_.\\{-}}/x/<CR>", ":%s/one/a/g<CR>",
    ":%s/a/one two three/g<CR>", ":set so=3<CR>", "[[", "]]", ":set cb=unnamedplus<CR>", "<C-g>u",
    "<C-g>j", "<C-g>k", "<C-Home>", "<C-End>", "<C-k>", "\"*", "gw", "gwip", "gwG", "gwgw", "Vgw",
    "g@", "zf", "r<C-v>065", "gR", ":g/\\n\\{2,}/s//-/<CR>", ":g/a\\_so/s//~/<CR>", "<C-r><C-o>\"",
    "<C-r><C-p>0", "<C-r><C-r>a", ":s/<C-r><C-w>/x/<CR>", "/o/e<CR>", "/a\\n/e<CR>", "?o?s-1<CR>",
    "/a/+1<CR>", "d//e<CR>", "[p", "]P", "[P", "gP", ":put +<CR>", ":g/o/put! +|s/$/a<CR>",
    ":0iput a<CR>", ":put .|put<CR>", "gU:put +<CR>", ":retab! 4<CR>",
    ":.,$retab -indentonly 3<CR>", ":g/a/retab! 9999<CR>", ":set tw=1<CR>",
    ":set tw=9 fo+=ro cms=//\\ %s<CR>", ":set cms=/*\\ %s\\ */<CR>", ":set fo+=l<CR>",
    ":set fo-=c noai<CR>", "A one // two<CR>", "o/* a b c<CR>/<Esc>", "R\xE6\x97\xA5 b ", " c d ",
    "g;", "g,", "9g;", ":changes<CR>", "gf", "gF", "<C-w>f", "<C-w>gF", "2gf", "gx", "mA", "mB",
    "`A", "'B", "d'A", "v`Bd", ":marks<CR>", ":delmarks A<CR>", "viwd", "viw~", "vjd", "V2k>",
    "v2w\"ad", "v/a<CR>d", "<C-v>jcx<Left>y<Esc>", "ia<Left>b<Esc>", "Ax<Down>y<Esc>", "vl<BS>x",
    "v<C-f>U", "2.", "w.", "j0.", "i<C-r>+", "<C-r><C-o>+", "3i<C-r><C-o>+ab<Esc>",
    "2o<C-r><C-p>*<Esc>", "<C-r>+c<C-o>", "<C-o>:", "normal ccq<CR>", "normal! ddOq<CR>",
    "normal 9Xaq<CR>", "%d<CR>", ":'[,']normal! v<CR>", "qaq", "<C-r><C-o>a",
    ":set sts=4 nosta<CR>", " ", "a "};

static const char *const random_texts[] = {"", "one", "f() {\n  if x\n}\n",
    "one two\n  three (a b)\n\nfour", "a(b{c}d) \"one\"\n\tif x\n\t\ty 9\n12 -7",
    "\xC3\xA9one e\xCC\x81 \xF0\x9F\x98\x80\nab\nabab", "<p>one <b>a</b></p>\n\n\n  o o o\n",
    "one a b\none b a\nb a one\na\no\n"};

/// What an app maps, as the engine has no keys of its own for them.
static const char *const random_maps[] = {"nmap gcc <Plug>(comment-line)",
    "nmap gc <Plug>(comment)", "xmap gc <Plug>(comment)", "nmap ys <Plug>(surround-add)",
    "nmap yss <Plug>(surround-line)", "nmap ds <Plug>(surround-delete)",
    "nmap cs <Plug>(surround-change)", "xmap S <Plug>(surround-visual)",
    "set commentstring=/*\\ %s\\ */"};

/// What a line that does not fit is made of.
static const char *const random_parts[] = {"one (a {b}) \"c\" ", "\tx\\' y", "\xC3\xA9 e\xCC\x81",
    "\xF0\x9F\x98\x80. 12", "a", "    ", "\xCC\x81", "<p>o</p>"};

static uint64_t random_size(const vim_world *world) {
    return blk_text_end(blk_document_text(world->document)).byte;
}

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
    world->has_click = world->time % 3U == 0;
    if (world->has_click) return;
    TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 1) == BLK_OK);
}

static uint32_t random_answers(vim_world *world);

/// Whether a letter starts there, with all of its marks: one after a blank is of the blank.
static bool random_starts(const char *text, uint64_t size, uint64_t cursor) {
    uint64_t at = cursor;
    while (at > 0 && text[at - 1U] != '\n') at -= 1;
    if (at == cursor) return true;
    bk_grapheme state = {0};
    bool starts = true;
    while (at <= cursor && at < size) {
        const uint8_t *bytes = (const uint8_t *)&text[at];
        starts = bk_grapheme_next(&state, bk_utf8_point(bytes));
        at += bk_utf8_letter_bytes(bytes, size - at);
    }
    return starts;
}

/// The cursor is on a letter of the text, or in Insert mode between two of them. The other end of
/// an area starts at a letter too.
static void random_cursor(const blk_vim_state *state, const char *text, uint32_t size) {
    TEST_CHECK(state->cursor <= size);
    // Not in the middle of a letter.
    TEST_CHECK(state->cursor == size || ((uint8_t)text[state->cursor] & 0xC0U) != 0x80U);
    TEST_CHECK(state->anchor <= size);
    TEST_CHECK(state->anchor == size || ((uint8_t)text[state->anchor] & 0xC0U) != 0x80U);
    if (state->mode != BLK_VIM_NORMAL || state->keys.text_bytes > 0 || state->cursor == 0) return;
    // In Normal mode it is on a letter, and only in an empty line on its end.
    const bool is_end = state->cursor == size || text[state->cursor] == '\n';
    TEST_CHECK(!is_end || text[state->cursor - 1U] == '\n');
    TEST_CHECK(is_end || random_starts(text, size, state->cursor));
}

static void random_mark_same(const vim_world *little, const bk_vim_mark *mark,
    const vim_world *plenty, const bk_vim_mark *other) {
    uint64_t place = 0;
    uint64_t place_other = 0;
    TEST_CHECK(mark->is_set == other->is_set);
    if (!mark->is_set) return;
    TEST_CHECK(blk_anchor_place(little->document, mark->anchor, &place) == BLK_OK);
    TEST_CHECK(blk_anchor_place(plenty->document, other->anchor, &place_other) == BLK_OK);
    TEST_CHECK(place == place_other);
    TEST_CHECK(mark->over == other->over);
}

static void random_marks_all(const vim_world *little, const bk_vim_mark *marks,
    const vim_world *plenty, const bk_vim_mark *others, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        random_mark_same(little, &marks[index], plenty, &others[index]);
    }
}

/// A command that waits for room is done again from its start, and what it did before the question
/// is taken back: also where the marks, the jumps and the changes are, which nobody sees until some
/// key goes there (#805, #806).
static void random_places_same(const vim_world *little, const vim_world *plenty) {
    TEST_CHECK(little->vim->windows_max == plenty->vim->windows_max);
    for (uint32_t index = 0; index < little->vim->windows_max; index += 1) {
        const bk_vim_window *window = &little->vim->windows[index];
        const bk_vim_window *other = &plenty->vim->windows[index];
        TEST_CHECK((window->buffer == NULL) == (other->buffer == NULL));
        if (window->buffer == NULL) continue;
        TEST_CHECK(window->jumps_count == other->jumps_count);
        TEST_CHECK(window->jump_at == other->jump_at);
        TEST_CHECK(window->change_at == other->change_at);
        random_marks_all(little, window->jumps, plenty, other->jumps, window->jumps_count);
        random_mark_same(little, &window->jump_mark, plenty, &other->jump_mark);
        const bk_vim_buffer *buffer = window->buffer;
        const bk_vim_buffer *buffer_other = other->buffer;
        TEST_CHECK(buffer->changes_count == buffer_other->changes_count);
        random_marks_all(
            little, buffer->changes, plenty, buffer_other->changes, buffer->changes_count);
        random_marks_all(little, buffer->marks, plenty, buffer_other->marks, BK_VIM_MARKS);
        random_marks_all(
            little, buffer->specials, plenty, buffer_other->specials, BK_VIM_MARK_SPECIALS);
    }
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
    random_places_same(little, plenty);
    random_cursor(&state, text, size);
}

/// One digit more would make a count that writes until the document is full, a line at a time. It
/// takes a minute, and `vim_room_test` has one of those counts.
static bool random_is_too_many(vim_world *world, const char *keys) {
    if (keys[0] < '0' || keys[0] > '9' || keys[1] != 0) return false;
    const blk_piece typed = vim_world_state(world).keys;
    if (typed.text_bytes < COUNT_DIGITS_MAX) return false;
    for (uint64_t back = 1; back <= COUNT_DIGITS_MAX; back += 1) {
        const uint8_t key = typed.text[typed.text_bytes - back];
        if (key < '0' || key > '9') return false;
    }
    return true;
}

static uint32_t random_line(vim_world *world) {
    const uint64_t cursor = vim_world_state(world).cursor;
    blk_place place = {0};
    // It is of the text of before if the app wrote since the last key.
    if (blk_text_place(blk_document_text(world->document), cursor, &place) != BLK_OK) return 0;
    return (uint32_t)place.line;
}

/// A line that is folded has the row where the one before it ends.
static bool random_is_seen(const vim_world *world, uint32_t line) {
    const blk_text *text = blk_document_text(world->document);
    uint64_t start = 0;
    uint64_t end = 0;
    blk_view_box box = {.size = sizeof(box)};
    blk_view_box before = {.size = sizeof(before)};
    if (line == 0) return true;
    TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
    if (blk_view_box_get(world->view, start, 0, &box) != BLK_OK) return true;
    if (blk_view_box_get(world->view, start - 1U, 0, &before) != BLK_OK) return true;
    return box.row != before.row;
}

/// If CTRL-E or CTRL-Y takes the cursor to another line, it is one that is seen.
static void random_scrolled(vim_world *world, const char *keys, uint32_t line) {
    if (strcmp(keys, "<C-e>") != 0 && strcmp(keys, "<C-y>") != 0) return;
    if (world->view == NULL || random_line(world) == line) return;
    if (vim_world_state(world).mode != BLK_VIM_NORMAL) return;
    TEST_CHECK(random_is_seen(world, random_line(world)));
}

/// An editor is read-only, or not any more.
static void random_closed_set(blk_editor *editor, bool is_closed) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(editor, &settings) == BLK_OK);
    settings.flags &= ~BLK_SETTING_READ_ONLY;
    if (is_closed) settings.flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(blk_editor_settings_set(editor, &settings) == BLK_OK);
}

/// Somebody else has the file for the next keys, also in the middle of a command.
static void random_close(vim_world *world) {
    if (world->closed != NULL) random_closed_set(world->closed, false);
    world->closed = world->editor;
    world->closed_keys = 1U + (uint32_t)(world->time / 10U % 6U);
    random_closed_set(world->closed, true);
}

static blk_document_info random_info(const vim_world *world) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    return info;
}

static bool random_inserts(uint32_t mode) {
    return mode == BLK_VIM_INSERT || mode == BLK_VIM_REPLACE;
}

/// In an editor that is read-only no key writes, and none starts to insert. An insert that was open
/// stays so, also after CTRL-O.
static void random_closed_check(
    vim_world *world, const blk_vim_state *before, uint64_t version, bool is_same_window) {
    const bool was_insert = random_inserts(before->mode) ||
                            (before->flags & BLK_VIM_STATE_ONE_COMMAND) != 0;
    TEST_CHECK(random_info(world).version == version);
    if (is_same_window && !was_insert) TEST_CHECK(!random_inserts(vim_world_state(world).mode));
    world->closed_keys -= 1U;
    if (world->closed_keys > 0) return;
    random_closed_set(world->closed, false);
    world->closed = NULL;
}

/// Whether the world that has plenty of room gives these keys as a text of an input method. Outside
/// of Insert mode each letter of it is a key, so both worlds do the same.
static bool random_is_text(vim_world *world, const char *keys) {
    return world->types_text && strchr(keys, '<') == NULL &&
           !random_inserts(vim_world_state(world).mode);
}

static blk_result random_type_open(vim_world *world, const char *keys) {
    if (random_is_too_many(world, keys)) return BLK_OK;
    const uint32_t line = random_line(world);
    world->has_moved_lines = world->has_moved_lines || strstr(keys, "m0") != NULL ||
                             strstr(keys, "m$") != NULL;
    world->time += world->time % 7U == 0 ? 3000U : 10U; // Some seconds go by.
    world->has_click = false;
    const blk_piece typed = vim_piece(keys);
    const blk_result done = random_is_text(world, keys)
                                ? blk_vim_text(world->vim, world->window, typed, world->time)
                                : blk_vim_keys(world->vim, world->window, typed, BLK_VIM_KEYS_MAP,
                                      world->time);
    TEST_CHECK(done != BLK_INVALID);
    if (done == BLK_BUSY) { // A `:g` asks something in the other window, so the person goes there.
        vim_world_go(world);
        TEST_CHECK(vim_world_state(world).mode == BLK_VIM_COMMAND_LINE);
    }
    // Once for each key of a person, whatever a register, a macro or a mapping types after it
    // (#800).
    TEST_CHECK(random_answers(world) <= typed.text_bytes);
    random_scrolled(world, keys, line);
    const uint64_t until = blk_vim_wait_until(world->vim);
    if (until == UINT64_MAX) return done;
    world->time = until > world->time ? until : world->time;
    TEST_CHECK(blk_vim_wait_end(world->vim, world->time) != BLK_INVALID);
    (void)random_answers(world);
    return done;
}

static blk_result random_type(vim_world *world, const char *keys) {
    if (world->closed != world->editor) return random_type_open(world, keys);
    const blk_vim_state before = vim_world_state(world);
    const uint32_t window = world->window;
    const uint64_t version = random_info(world).version;
    const blk_result done = random_type_open(world, keys);
    random_closed_check(world, &before, version, world->window == window);
    return done;
}

/// Changes the text without saying it. An edit that does not fit gets its room.
static void random_edit(vim_world *world, uint64_t start, uint64_t end, const char *text) {
    const blk_piece piece = vim_piece(text);
    const blk_edit edit = {
        .start = start, .end = end, .text = piece.text, .text_bytes = piece.text_bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    blk_answer answer = {.size = sizeof(answer)};
    blk_result done = blk_document_edit(world->document, &command, &answer);
    if (done == BLK_LIMIT_REACHED && answer.missing_bytes > 0) {
        TEST_CHECK(blk_document_reserve(world->document, answer.missing_bytes) == BLK_OK);
        done = blk_document_edit(world->document, &command, &answer);
    }
    TEST_CHECK(done == BLK_OK || done == BLK_NOTHING_TO_DO);
}

/// Two or three edits before the module looks, as a server or a reload does.
static void random_edits_many(vim_world *world, bool is_told) {
    static const char *const texts[] = {"", "one\n", "\xC3\xA9", "a\nb a"};
    static const char *const keys[] = {"y", "l", "x", "<Esc>", "u", ".", "<BS>", "a"};
    const uint64_t choice = world->time / 10U * 2654435761U;
    const uint32_t count = 2U + (uint32_t)(choice / 7U % 2U);
    for (uint64_t index = 0; index < count; index += 1) {
        const uint64_t one = random_place(world, (choice >> 3U) + (index * 13U));
        const uint64_t other = random_place(world, (choice >> 7U) + (index * 29U));
        const bool deletes = (choice >> index) % 2U == 0;
        const uint64_t end = deletes && other > one ? other : one;
        random_edit(world, one, end, texts[(choice >> (index * 2U)) % 4U]);
    }
    if (is_told) {
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
    } else { // The next key sees it by itself.
        (void)random_type(world, keys[choice / 11U % 8U]);
    }
}

/// A command of the app, as the ones of a menu. A question refuses it.
static void random_command(vim_world *world) {
    static const char *const lines[] = {"set hlsearch", "s/a/b/", "normal! x", "g/one/normal! Ax",
        "noh|d", "normal! ione", "set noai|set ai", "%s/o/x/gc"};
    const char *line = lines[world->time / 10U % (sizeof(lines) / sizeof(lines[0]))];
    const blk_result done = blk_vim_command(
        world->vim, world->window, vim_piece(line), world->time);
    TEST_CHECK(done != BLK_INVALID);
    const blk_vim_state state = vim_world_state(world);
    if (done != BLK_BUSY || state.mode == BLK_VIM_COMMAND_LINE) return;
    vim_world_go(world); // It asks in the other one.
    TEST_CHECK(vim_world_state(world).mode == BLK_VIM_COMMAND_LINE);
}

/// Puts two marks of the document where the cursor is, before the window is left.
static void random_marks_put(vim_world *world) {
    static const uint32_t sides[] = {BLK_SIDE_BEFORE, BLK_SIDE_AFTER};
    const blk_vim_state state = vim_world_state(world);
    if (state.mode != BLK_VIM_NORMAL || state.keys.text_bytes > 0 || world->has_click) return;
    for (uint32_t index = 0; index < 2; index += 1) {
        const blk_result added = blk_anchor_add(
            world->document, state.cursor, sides[index], &world->marks[index]);
        TEST_CHECK(added == BLK_OK || (added == BLK_LIMIT_REACHED && index == 0));
        if (added != BLK_OK) return;
    }
    world->has_marks = true;
}

/// Takes them away and answers where they are.
static void random_marks_take(vim_world *world, uint64_t places[2]) {
    for (uint32_t index = 0; index < 2; index += 1) {
        TEST_CHECK(
            blk_anchor_place(world->document, world->marks[index], &places[index]) == BLK_OK);
        TEST_CHECK(blk_anchor_remove(world->document, world->marks[index]) == BLK_OK);
    }
    world->has_marks = false;
}

/// Whether a place is in the middle of the letter of the cursor, as a mark that came after it.
static bool random_is_in_letter(const char *text, uint64_t cursor, uint64_t place) {
    const uint8_t *bytes = (const uint8_t *)text;
    bk_grapheme state = {0};
    TEST_CHECK(text != NULL);
    if (cursor >= place) return false;
    for (uint64_t at = cursor; at <= place; at += bk_utf8_letter_bytes(bytes + at, 4)) {
        const bool starts = bk_grapheme_next(&state, bk_utf8_point(bytes + at));
        if (starts && at > cursor) return false;
    }
    return true;
}

/// To the other window. Its cursor went with the text, whoever changed it and as many times as it
/// was, or to the last letter if the line ends there now.
static void random_go(vim_world *world) {
    static char text[TEXT_MAX * 2U];
    uint64_t places[2] = {0};
    const bool had_marks = world->has_marks;
    if (had_marks) random_marks_take(world, places);
    random_marks_put(world);
    vim_world_go(world);
    const uint32_t window = world->window;
    (void)random_type(world, "<Ignore>");
    if (!had_marks || world->has_moved_lines || world->window != window) return;
    const uint64_t cursor = vim_world_state(world).cursor;
    const uint32_t mode = vim_world_state(world).mode;
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    // Of two texts that went in where it was, one may be before it and the other one after it.
    bool is_there = cursor >= places[0] && cursor <= places[1];
    for (uint32_t index = 0; index < 2; index += 1) {
        const uint64_t place = places[index];
        const bool is_end = place == size || text[place] == '\n';
        const bool is_last = is_end && cursor < place &&
                             memchr(text + cursor, '\n', (size_t)(place - cursor)) == NULL;
        // The one command of CTRL-O in Insert ended, and the cursor is after its letter again.
        const bool is_after = mode == BLK_VIM_INSERT && !is_end && cursor > place &&
                              cursor - place ==
                                  bk_utf8_letter_bytes((const uint8_t *)&text[place], size - place);
        const bool is_inside = !is_end && random_is_in_letter(text, cursor, place);
        is_there = is_there || cursor == place || is_last || is_after || is_inside;
    }
    TEST_CHECK(is_there);
}

/// An edit in the middle of the text, as the one of a server.
static void random_edit_middle(vim_world *world) {
    static const char *const texts[] = {"", "a", "a\n", "a\nb"};
    const uint64_t a = random_place(world, world->time * 13U);
    const uint64_t b = random_place(world, world->time * 29U);
    random_edit(world, a < b ? a : b, a < b ? b : a, texts[world->time % 4U]);
    TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
}

/// Some lines are hidden, or all of them are seen again.
static void random_hide(vim_world *world) {
    if (world->view == NULL) return;
    const uint32_t lines = (uint32_t)blk_text_end(blk_document_text(world->document)).line + 1U;
    const uint32_t first = (uint32_t)(world->time * 7U % lines);
    const uint32_t count = 1U + (uint32_t)(world->time * 3U % (lines - first));
    if (world->time % 4U == 0) {
        TEST_CHECK(blk_view_lines_show(world->view, 0, lines) != BLK_LIMIT_REACHED);
    } else {
        // At least one line has to be seen.
        (void)blk_view_lines_hide(world->view, first, count);
    }
}

/// A paste, or what an input method wrote. The letters that are keys too are only letters here.
static void random_paste(vim_world *world) {
    static const char *const texts[] = {"app\r\n(\xC3\xA9",
        "\x16"
        "3",
        "a\x15"
        "b\t",
        "\x1b[31m \x7f\x16"};
    const char *text = texts[world->time / 10U % (sizeof(texts) / sizeof(texts[0]))];
    TEST_CHECK(
        blk_vim_text(world->vim, world->window, vim_piece(text), world->time) != BLK_INVALID);
}

/// The app says what happened, and a snippet that is open stays so, with the insert and with all of
/// its selections. False if it is not open.
static bool random_snippet_stays(vim_world *world) {
    blk_snippet_state state = {.size = sizeof(state)};
    blk_selection before[RANDOM_PLACES] = {{.anchor = 0}};
    blk_selection after[RANDOM_PLACES] = {{.anchor = 0}};
    TEST_CHECK(blk_editor_snippet_state(world->editor, &state) == BLK_OK);
    if (state.is_open == 0) return false;
    const uint32_t mode = vim_world_state(world).mode;
    const uint32_t count = blk_editor_selections(world->editor, before, RANDOM_PLACES);
    TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
    TEST_CHECK(vim_world_state(world).mode == mode);
    TEST_CHECK(blk_editor_selections(world->editor, after, RANDOM_PLACES) == count);
    TEST_CHECK(count <= RANDOM_PLACES && memcmp(before, after, sizeof(before)) == 0);
    TEST_CHECK(blk_editor_snippet_state(world->editor, &state) == BLK_OK);
    TEST_CHECK(state.is_open != 0);
    return true;
}

/// The app gives what a command of its own needs, but in the world that is never given enough.
/// Whether to do it again.
static bool random_app_room(vim_world *world, blk_result done, const blk_editor_answer *answer) {
    if (done != BLK_LIMIT_REACHED || world->rooms_max > 0) return false;
    if (answer->missing_bytes == 0) return false;
    return blk_document_reserve(world->document, answer->missing_bytes) == BLK_OK;
}

/// The proposal of a server that is a snippet, while Vim inserts or has a command of CTRL-O, and
/// some letters in its places as the guide says. The next key may come in the middle of it.
static void random_snippet(vim_world *world) {
    const blk_vim_state state = vim_world_state(world);
    const bool is_insert = state.mode == BLK_VIM_INSERT || state.mode == BLK_VIM_REPLACE;
    const bool has_insert = (state.flags & BLK_VIM_STATE_ONE_COMMAND) != 0;
    if (!is_insert && !has_insert) return;
    static const char *const texts[] = {"f(${1:i}, $1, ${2:n}) $0;", "${1:n}\n$0"};
    const blk_snippet snippet = {
        .size = sizeof(snippet), .text = vim_piece(texts[world->time / 10U % 2U])};
    blk_editor_answer answer = {.size = sizeof(answer)};
    blk_result done = blk_editor_snippet(world->editor, &snippet, &answer);
    if (random_app_room(world, done, &answer)) {
        done = blk_editor_snippet(world->editor, &snippet, &answer);
    }
    if (done != BLK_OK) return;
    if (!is_insert) { // The places are an area of that command, as any other selection of the app.
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
        return;
    }
    TEST_CHECK(random_snippet_stays(world));
    const uint64_t steps = world->time / 10U % 5U;
    for (uint64_t step = 0; step < steps; step += 1) {
        const bool goes_on = step % 2U == 1;
        const blk_editor_command command = {.size = sizeof(command),
            .kind = goes_on ? BLK_DO_SNIPPET_NEXT : BLK_DO_TYPE,
            .flags = goes_on ? 0 : BLK_HOW_KEYBOARD,
            .text = (const uint8_t *)"k",
            .text_bytes = goes_on ? 0 : 1};
        answer = (blk_editor_answer){.size = sizeof(answer)};
        done = blk_editor_do(world->editor, &command, &answer);
        if (random_app_room(world, done, &answer)) {
            (void)blk_editor_do(world->editor, &command, NULL);
        }
        if (!random_snippet_stays(world)) return;
    }
}

/// The clipboard of the app takes its time, and the person goes on: a click, an area, or a proposal
/// that is a snippet. Or there is none.
static void random_clipboard(vim_world *world, blk_vim_reply *reply) {
    // Another one for each answer to the same key, which may ask several times.
    const uint64_t choice = ((world->time / 10U) + random_size(world)) % 7U;
    if (choice < 3U) random_select(world, choice == 2U);
    if (choice == 6U) random_snippet(world);
    reply->text = vim_piece("from\nafar");
    if (choice == 0) reply->text = vim_piece("afar");
    if (choice == 5U) reply->is_failed = 1;
}

/// What a request of room asked for.
static void random_reserve(vim_world *world, uint64_t missing_bytes) {
    if (missing_bytes == WORLD_BYTES_NOT_MISSING) return; // `waiting.c` made it up.
    TEST_CHECK(blk_document_reserve(world->document, missing_bytes) == BLK_OK);
}

/// All that waits has its answer, until nothing does. How many times the app said that it has no
/// more room.
static uint32_t random_answers(vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    uint32_t answers = 0;
    uint32_t refused = 0;
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        TEST_CHECK(event.kind != BLK_VIM_EVENT_REQUEST || event.request_number > 0);
        if (event.kind != BLK_VIM_EVENT_REQUEST || (event.flags & BLK_VIM_EVENT_WAITS) == 0) {
            continue;
        }
        answers += 1;
        TEST_CHECK(answers <= ANSWERS_MAX);
        blk_vim_reply reply = {.size = sizeof(reply)};
        if (event.request == BLK_VIM_REQUEST_ROOM) {
            TEST_CHECK(event.missing_bytes > 0);
            if (world->rooms_max > 0 && world->rooms_given >= world->rooms_max) {
                reply.is_failed = 1; // The app has no more either.
                refused += 1;
            } else {
                random_reserve(world, event.missing_bytes);
                world->rooms_given += 1;
            }
        } else if (event.request == BLK_VIM_REQUEST_CLIPBOARD_READ) {
            random_clipboard(world, &reply);
        } else {
            reply.is_failed = 1;
        }
        const blk_result done = blk_vim_answer(
            world->vim, event.request_number, &reply, world->time);
        TEST_CHECK(done != BLK_INVALID && done != BLK_BUSY);
    }
    return refused;
}

/// Whether a line has blanks and nothing else.
static bool random_is_blank(vim_world *world, uint32_t line) {
    uint8_t bytes[RANDOM_BLANKS] = {0};
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_text *text = blk_document_text(world->document);
    if (blk_text_line(text, line, &start, &end) != BLK_OK) return false;
    if (start == end || end - start > sizeof(bytes)) return false;
    uint64_t read = 0;
    TEST_CHECK(blk_text_read(text, start, bytes, end - start, &read) == BLK_OK);
    TEST_CHECK(read == end - start);
    for (uint64_t at = 0; at < end - start; at += 1) {
        if (bytes[at] != ' ' && bytes[at] != '\t') return false;
    }
    return true;
}

/// Another person writes between an Enter and the next key: what Enter wrote by itself goes away
/// when the insert leaves the line, as with nobody else.
static void random_enter(vim_world *world) {
    if (vim_world_state(world).mode != BLK_VIM_INSERT || world->closed != NULL) return;
    if (random_type(world, "<CR>") != BLK_OK) return;
    if (vim_world_state(world).mode != BLK_VIM_INSERT) return;
    // With the cursor after them, they are not of who typed them before.
    const uint64_t cursor = vim_world_state(world).cursor;
    uint64_t start = 0;
    uint64_t end = 0;
    const uint32_t line = random_line(world);
    TEST_CHECK(blk_text_line(blk_document_text(world->document), line, &start, &end) == BLK_OK);
    if (cursor != end || !random_is_blank(world, line)) return;
    const uint64_t size = blk_text_end(blk_document_text(world->document)).byte;
    const bool is_before = world->time / 10U % 2U == 0;
    const uint64_t place = is_before ? 0 : size;
    random_edit(world, place, place, is_before ? "new\n" : "\nnew");
    if (world->time / 20U % 2U == 0) {
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
    }
    if (random_type(world, "<Esc>") != BLK_OK) return;
    if (vim_world_state(world).mode != BLK_VIM_NORMAL) return;
    TEST_CHECK(!random_is_blank(world, random_line(world)));
}

/// What the app does by itself between two keys.
static void random_app(vim_world *world, uint32_t what) {
    world->time += 10;
    const bool is_closed = world->closed == world->editor;
    const uint64_t version = random_info(world).version;
    if (what == 0) {
        TEST_CHECK(blk_vim_escape(world->vim, world->window, world->time) != BLK_INVALID);
    } else if (what == 1) {
        random_paste(world);
    } else if (what < 4) {
        random_edit(world, 0, what == 2 ? 0 : random_size(world), what == 2 ? "one\n" : "");
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
    } else if (what < 6) {
        random_select(world, what == 5);
    } else if (what < 8) {
        random_edits_many(world, what == 6);
    } else if (what == 8) {
        random_command(world);
    } else if (what == 9) {
        random_edit_middle(world);
    } else if (what == 10) {
        random_hide(world);
    } else if (what == 11) {
        random_snippet(world);
    } else if (what == 12) {
        random_enter(world);
    } else if (what == 13) {
        random_close(world);
    } else {
        random_go(world);
    }
    (void)random_answers(world);
    const bool is_of_vim = what < 2 || what == 8; // The others are of the app, which may write.
    if (is_closed && is_of_vim) TEST_CHECK(random_info(world).version == version);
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
    (void)random_type(world, "<Esc>u");
    (void)random_type(world, "<C-r>");
    TEST_CHECK(size == vim_world_text(world, again, sizeof(again)));
    TEST_CHECK(memcmp(text, again, size) == 0);
}

/// How many edits the document ever had: each one gives the text another number. It makes one more.
static uint32_t random_edits(vim_world *world) {
    const blk_edit edit = {.text = (const uint8_t *)"x", .text_bytes = 1};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    blk_document_info info = {.size = sizeof(info)};
    blk_answer answer = {.size = sizeof(answer)};
    blk_result done = blk_document_edit(world->document, &command, &answer);
    if (done == BLK_LIMIT_REACHED && answer.missing_bytes > 0) {
        TEST_CHECK(blk_document_reserve(world->document, answer.missing_bytes) == BLK_OK);
        done = blk_document_edit(world->document, &command, &answer);
    }
    TEST_CHECK(done == BLK_OK);
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    return info.content;
}

/// All that was done goes away, and comes again. Undo may say that it has no room to do something
/// again, and with more edits than the document keeps, the oldest steps are not there.
static void random_undo_all(vim_world *world, blk_piece first) {
    static char text[TEXT_MAX * 2U];
    static char again[TEXT_MAX * 2U];
    (void)random_type(world, "<Esc><Esc><Esc>");
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    uint32_t steps = 0;
    uint32_t forgotten = 0;
    blk_answer answer = {.size = sizeof(answer)};
    while (steps < UNDO_MAX && blk_document_undo(world->document, &answer) == BLK_OK) {
        steps += 1;
        forgotten += answer.undo_forgotten;
    }
    const uint32_t oldest = vim_world_text(world, again, sizeof(again));
    const bool is_first = oldest == first.text_bytes &&
                          (oldest == 0 || memcmp(again, first.text, oldest) == 0);
    if (forgotten == 0) {
        for (; steps > 0; steps -= 1) {
            TEST_CHECK(blk_document_redo(world->document, NULL) == BLK_OK);
        }
        TEST_CHECK(size == vim_world_text(world, again, sizeof(again)));
        TEST_CHECK(memcmp(text, again, size) == 0);
    }
    if (!is_first) TEST_CHECK(random_edits(world) > VIM_WORLD_UNDO_STEPS);
}

static const char *random_part(const uint8_t *data) {
    return random_parts[data[0] % (sizeof(random_parts) / sizeof(random_parts[0]))];
}

static uint32_t random_part_bytes(const uint8_t *data) {
    return (uint32_t)strlen(random_part(data));
}

/// With the least limits some of them do not fit.
static void random_map(vim_world *world, bool fits) {
    for (uint32_t index = 0; index < sizeof(random_maps) / sizeof(random_maps[0]); index += 1) {
        const blk_result done = vim_world_command(world, random_maps[index]);
        const bool is_refused = done == BLK_LIMIT_REACHED || done == BLK_UNSUPPORTED;
        TEST_CHECK(done == BLK_OK || (!fits && is_refused));
    }
}

/// Two short lines, a long one and two more. Answers how many bytes there are.
static uint32_t random_long_text(char *text, uint32_t text_max, const uint8_t *data) {
    const uint32_t part_bytes = random_part_bytes(data);
    const uint32_t line_bytes = STARVED_LINE_MIN + (data[1] * 256U);
    static const char first[] = "one two\n(a b)\n";
    static const char last[] = "\n{x} one\nend";
    uint32_t size = sizeof(first) - 1U;
    TEST_CHECK(size == LONG_START);
    TEST_CHECK(line_bytes + part_bytes + sizeof(first) + sizeof(last) < text_max);
    (void)memcpy(text, first, size);
    for (uint32_t line = 0; line < line_bytes; line += part_bytes) {
        (void)memcpy(text + size, random_part(data), part_bytes);
        size += part_bytes;
    }
    (void)memcpy(text + size, last, sizeof(last));
    return size + (uint32_t)sizeof(last) - 1U;
}

/// The language of the editor, which says how new lines are indented. NULL half of the times.
static const blk_grammar *random_grammar(uint32_t choice) {
    if (choice % 4U == 0) return blk_grammar_cpp();
    return choice % 4U == 1U ? blk_grammar_ruby() : NULL;
}

/// Whether pairs close by themselves, and whether `f` goes on in other lines. Each one half of the
/// times, with any language.
static uint32_t random_flags(uint32_t choice) {
    const uint32_t closes = choice / 4U % 2U == 0 ? BLK_VIM_CLOSES_PAIRS : 0U;
    return closes | (choice / 8U % 2U == 0 ? BLK_VIM_FINDS_LINES : 0U);
}

/// A phrase, and what the app does in the middle of it.
static void random_phrase(vim_world *world, const uint8_t *choices) {
    vim_phrase phrase;
    vim_phrase_make(choices, &phrase);
    for (uint32_t step = 0; step < phrase.count; step += 1) {
        const uint32_t what = choices[VIM_PHRASE_CHOICES + step] % (RANDOM_APP * 2U);
        if (step > 0 && what < RANDOM_APP) random_app(world, what);
        // Two changes before the module knows of the first one.
        if (step > 0 && what % 4U == 0) random_app(world, what % RANDOM_APP);
        if (random_size(world) > TEXT_MAX) return;
        (void)random_type(world, phrase.steps[step]);
    }
}

/// Does what a choice says, which has no more bytes than PHRASE_BYTES after it.
#define PHRASE_BYTES (VIM_PHRASE_CHOICES + VIM_PHRASE_STEPS)
static void random_do(vim_world *world, uint32_t choice, const uint8_t *phrase) {
    if (choice >= RANDOM_KEYS) {
        const blk_result done = random_type(world, random_keys[choice - RANDOM_KEYS]);
        const blk_vim_state state = vim_world_state(world);
        TEST_CHECK(done != BLK_LIMIT_REACHED || state.message.text_bytes > 0 || world->has_one_key);
    } else if (choice == RANDOM_PHRASE) {
        random_phrase(world, phrase);
    } else if (choice < RANDOM_APP) {
        random_app(world, choice);
    } else {
        random_step(world);
    }
}

/// The bytes of a phrase, which are zero after the end of the data.
static void random_phrase_read(const uint8_t *data, uint32_t size, uint32_t *at, uint8_t *phrase) {
    for (uint32_t index = 0; index < PHRASE_BYTES; index += 1) {
        *at += 1;
        phrase[index] = *at < size ? data[*at] : 0;
    }
}

#define RANDOM_COUNT (RANDOM_KEYS + (uint32_t)(sizeof(random_keys) / sizeof(random_keys[0])))
_Static_assert(RANDOM_COUNT <= RANDOM_MORE + 256U, "two bytes say which one it is");

/// What to do next: one of the app, a step, or a key from RANDOM_KEYS on.
static uint32_t random_choice(const uint8_t *data, uint32_t size, uint32_t *at) {
    uint32_t choice = data[*at];
    if (choice == RANDOM_MORE && RANDOM_COUNT > RANDOM_MORE) {
        *at += 1;
        choice = *at < size ? RANDOM_MORE + (data[*at] % (RANDOM_COUNT - RANDOM_MORE))
                            : RANDOM_STEP;
    }
    return choice < RANDOM_COUNT ? choice : RANDOM_STEP;
}

/// Only one document, for what is refused because of a limit would be done in another one. What is
/// refused says so, no key ends the program, and the text is right.
static void random_run_alone(
    const uint8_t *data, uint32_t size, blk_piece piece, uint64_t cursor, vim_world_size window) {
    static char now[TEXT_MAX * 2U];
    vim_world world;
    vim_world_open(&world, piece, cursor, window);
    world.rooms_max = STARVED_ROOMS;
    random_map(&world, window.least == 0);
    vim_world_split(&world);
    for (uint32_t at = 3; at < size && at < KEYS_MAX; at += 1) {
        const uint32_t choice = random_choice(data, size, &at);
        uint8_t phrase[PHRASE_BYTES];
        if (choice == RANDOM_PHRASE) random_phrase_read(data, size, &at, phrase);
        random_do(&world, choice, phrase);
        if (random_size(&world) > TEXT_MAX) break;
        const blk_vim_state state = vim_world_state(&world);
        random_cursor(&state, now, vim_world_text(&world, now, sizeof(now)));
    }
    if (random_size(&world) <= TEXT_MAX) random_undo_all(&world, piece);
    vim_world_close(&world);
}

/// The lines do not always fit in the room of a key.
static void random_run_starved(const uint8_t *data, uint32_t size) {
    static char text[STARVED_WORK_BYTES * 2U];
    const blk_piece piece = {
        .text = (const uint8_t *)text, .text_bytes = random_long_text(text, sizeof(text), data)};
    vim_world_size window = {.document_bytes = STARVED_DOCUMENT_BYTES,
        .work_bytes = STARVED_WORK_BYTES,
        .grammar = random_grammar(data[1]),
        .flags = random_flags(data[1])};
    if (data[2] % 4U == 0) {
        window.columns = 10U + data[2];
        window.rows = 1U + (data[2] / 4U % 8U);
    }
    // In the first line, or in some part of the long one.
    const uint64_t cursor = data[2] % 2U == 0
                                ? 0U
                                : LONG_START + (data[2] * 8U * random_part_bytes(data));
    random_run_alone(data, size, piece, cursor, window);
}

/// Some limits of the module at their least value, and the others as usual. The one of the keys
/// that `.` types is of a few of them, for what is cut in the middle of a command.
static void random_run_least(const uint8_t *data, uint32_t size, blk_piece text) {
    // Nearly everything is refused with room for one key, so it is one of four.
    const uint32_t least = data[1] + (data[2] * 256U);
    const uint32_t without = data[0] / 2U % 4U == 0 ? 0U : VIM_WORLD_LEAST_KEYS;
    const vim_world_size window = {.document_bytes = STARVED_DOCUMENT_BYTES,
        .grammar = random_grammar(data[1]),
        .flags = random_flags(data[1]),
        .columns = data[0] % 2U == 0 ? 20U : 0U,
        .rows = data[0] % 2U == 0 ? 6U : 0U,
        .repeat_keys = 1U + (data[1] % 9U),
        .least = least & ~without};
    random_run_alone(data, size, text, 0, window);
}

/// Lines of 0 to 13 times ten letters, some of them empty.
static uint32_t random_rows_text(char *text, uint32_t text_max, const uint8_t *data) {
    uint32_t size = 0;
    for (uint32_t line = 0; line < ROWS_LINES; line += 1) {
        for (uint32_t word = 0; word < (line * 37U + data[1]) % 14U; word += 1) {
            TEST_CHECK(size + 12U < text_max);
            const char *next = word % 5U == 4 ? "(b.) {c}. " : "one a two ";
            for (uint32_t letter = 0; letter < 10; letter += 1) {
                text[size++] = next[letter];
            }
        }
        if (line + 1U < ROWS_LINES || data[1] % 2U == 0) text[size++] = '\n';
    }
    return size;
}

/// The keys are typed in both, one with little room in its document and one with plenty.
static void random_run_both(
    const uint8_t *data, uint32_t size, blk_piece text, vim_world_size window) {
    vim_world little;
    vim_world plenty;
    vim_world_size other = window;
    other.document_bytes = PLENTY_BYTES;
    vim_world_open(&little, text, 0, window);
    vim_world_open(&plenty, text, 0, other);
#ifdef VIM_WORLD_WAITS // Each command of the other one waits once, and starts again.
    waiting_never = plenty.document;
#endif
    plenty.types_text = true;
    static char given[ROWS_BYTES_MAX]; // The text as the document has it, without a `\r`.
    const blk_piece first = {.text = (const uint8_t *)given,
        .text_bytes = vim_world_text(&little, given, sizeof(given))};
    random_map(&little, true);
    random_map(&plenty, true);
    vim_world_split(&little);
    vim_world_split(&plenty);
    for (uint32_t at = 3; at < size && at < KEYS_MAX; at += 1) {
        const uint32_t choice = random_choice(data, size, &at);
        uint8_t phrase[PHRASE_BYTES];
        if (choice == RANDOM_PHRASE) random_phrase_read(data, size, &at, phrase);
        random_do(&little, choice, phrase);
        random_do(&plenty, choice, phrase);
        if (random_size(&little) > TEXT_MAX) break;
        random_same(&little, &plenty);
    }
    if (random_size(&little) <= TEXT_MAX && random_size(&plenty) <= TEXT_MAX) {
        random_undo_all(&plenty, first);
        random_undo_all(&little, first);
    }
    vim_world_close(&little);
    vim_world_close(&plenty);
#ifdef VIM_WORLD_WAITS
    waiting_never = NULL;
#endif
}

/// Something that the app was asked, and what it answers.
typedef struct random_asked {
    uint32_t number; // Zero if nothing waits.
    uint32_t count;  // How many there were: each one has an answer of its own.
    bool is_clipboard;
    bool is_limited; // A command was too large after its answer, and the keys that wait go with it.
} random_asked;

/// Answers the requests of room at once, and says which other one waits.
static void random_ask(vim_world *world, random_asked *asked) {
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        const bool waits = (event.flags & BLK_VIM_EVENT_WAITS) != 0;
        if (event.kind != BLK_VIM_EVENT_REQUEST || !waits) continue;
        if (event.request != BLK_VIM_REQUEST_ROOM) {
            TEST_CHECK(asked->number == 0);
            asked->number = event.request_number;
            asked->is_clipboard = event.request == BLK_VIM_REQUEST_CLIPBOARD_READ;
            asked->count += 1;
            continue;
        }
        const blk_vim_reply reply = {.size = sizeof(reply)};
        random_reserve(world, event.missing_bytes);
        const blk_result done = blk_vim_answer(world->vim, event.request_number, &reply, 0);
        TEST_CHECK(done != BLK_INVALID && done != BLK_BUSY);
        if (done == BLK_LIMIT_REACHED) asked->is_limited = true;
    }
}

/// The answers, until nothing waits.
static void random_answer_all(vim_world *world, random_asked *asked) {
    static const char *const texts[] = {"xy", "from\nafar", "one two\n", "J"};
    const uint32_t before = asked->count;
    while (asked->number != 0) {
        const uint32_t which = asked->count % 9U;
        TEST_CHECK(asked->count - before <= ANSWERS_MAX);
        const blk_vim_reply reply = {.size = sizeof(reply),
            .is_failed = !asked->is_clipboard || which == 8U ? 1U : 0U,
            .text = vim_piece(texts[which % 4U])};
        const uint32_t number = asked->number;
        asked->number = 0;
        const blk_result done = blk_vim_answer(world->vim, number, &reply, 0);
        TEST_CHECK(done != BLK_INVALID && done != BLK_BUSY);
        random_ask(world, asked);
    }
}

/// The keys of a choice: one of the ones that ask for the clipboard, or that are done around them.
static void random_late_keys(uint32_t choice, const uint8_t *phrase, vim_phrase *keys) {
    static const char *const late[] = {"\"+p", "\"+P", "<C-o>.", "<C-o>", ".", "2.", "i", "A", "R",
        "S", "<C-r>+", "<Esc>", "qq", "q", "@q", "<C-o>@q", "x", "J", "dd", "u", "one ",
        ":put +<CR>", ":normal .<CR>", "<C-o>:normal .<CR>", "viw\"+p", "<C-o>viw.", "<C-v>j", "d",
        "w"};
    const uint32_t count = sizeof(late) / sizeof(late[0]);
    *keys = (vim_phrase){.count = 1};
    if (choice == RANDOM_PHRASE) {
        vim_phrase_make(phrase, keys);
    } else {
        const bool is_late = choice < RANDOM_KEYS || choice % 2U == 0;
        (void)snprintf(keys->steps[0], sizeof(keys->steps[0]), "%s",
            is_late ? late[choice % count] : random_keys[choice - RANDOM_KEYS]);
    }
}

/// The next key of some, as Vim writes it: a letter, or a name between `<` and `>`.
static const char *random_key_next(const char *keys, char key[KEY_BYTES]) {
    const char *end = keys + 1;
    const char *close = keys[0] == '<' ? strchr(keys, '>') : NULL;
    if (close != NULL && strchr("CSl", keys[1]) == NULL && (keys[1] < 'A' || keys[1] > 'Z')) {
        close = NULL; // As in the range `<,>`.
    }
    if (close != NULL) end = close + 1;
    while (((uint8_t)*end & 0xC0U) == 0x80U) end += 1;
    TEST_CHECK((size_t)(end - keys) < KEY_BYTES);
    (void)memcpy(key, keys, (size_t)(end - keys));
    key[end - keys] = 0;
    return end;
}

/// Types some keys, one by one. If one of them makes the app look for something, the app gives
/// others first in one world, and in the other one they are typed when that command is done: they
/// are not of the command that waits, and they are before what is typed later (#794).
static void random_first(vim_world *soon, vim_world *late, const char *keys, uint32_t choice) {
    static const char *const firsts[] = {"x", "<Esc>", "<Left>x", "<C-o>x", "j", "dd", "Z", "."};
    const blk_piece first = vim_piece(firsts[choice % (sizeof(firsts) / sizeof(firsts[0]))]);
    random_asked asked = {.number = 0};
    random_asked asked_late = {.number = 0};
    char key[KEY_BYTES];
    while (*keys != 0) {
        keys = random_key_next(keys, key);
        if (random_is_too_many(soon, key)) return;
        const blk_piece typed = vim_piece(key);
        // So the answers are the same ones, also if the key waits for room and `first` asks.
        asked_late.count = asked.count;
        asked_late.is_limited = false;
        TEST_CHECK(blk_vim_keys(soon->vim, soon->window, typed, 0, 0) != BLK_INVALID);
        random_ask(soon, &asked);
        TEST_CHECK(blk_vim_keys(late->vim, late->window, typed, 0, 0) != BLK_INVALID);
        const bool waits = (vim_world_state(late).flags & BLK_VIM_STATE_WAITING) != 0;
        if (waits) {
            const blk_result given = blk_vim_keys(
                late->vim, late->window, first, BLK_VIM_KEYS_FIRST, 0);
            TEST_CHECK(given == BLK_OK);
        }
        random_ask(late, &asked_late);
        random_answer_all(soon, &asked);
        random_answer_all(late, &asked_late);
        if (!waits || asked_late.is_limited) continue;
        TEST_CHECK(blk_vim_keys(soon->vim, soon->window, first, 0, 0) != BLK_INVALID);
        random_ask(soon, &asked);
        random_answer_all(soon, &asked);
        random_same(soon, late);
    }
}

/// The answers of the app come late in one of them, and the person goes on typing. Those keys wait,
/// so when the answers come changes nothing (#780).
static void random_run_late(
    const uint8_t *data, uint32_t size, blk_piece text, vim_world_size window) {
    vim_world soon;
    vim_world late;
    random_asked asked = {.number = 0};
    random_asked asked_late = {.number = 0};
    vim_world_open(&soon, text, 0, window);
    // Half of the times it has no room either, and asks for it.
    if (data[0] % 2U != 0 && data[1] % 2U != 0) {
        window.document_bytes = (uint32_t)text.text_bytes + (data[1] / 2U);
    }
    vim_world_open(&late, text, 0, window);
    for (uint32_t at = 3; at < size && at < KEYS_MAX; at += 1) {
        const uint32_t choice = random_choice(data, size, &at);
        uint8_t choices[PHRASE_BYTES];
        if (choice == RANDOM_PHRASE) random_phrase_read(data, size, &at, choices);
        vim_phrase keys;
        random_late_keys(choice, choices, &keys);
        const bool is_first = asked_late.number == 0 && data[0] % 2U != 0;
        for (uint32_t step = 0; step < keys.count; step += 1) {
            if (is_first) random_first(&soon, &late, keys.steps[step], data[2] / 16U + step);
            if (is_first) continue;
            if (random_is_too_many(&soon, keys.steps[step])) continue;
            const blk_piece typed = vim_piece(keys.steps[step]);
            TEST_CHECK(blk_vim_keys(soon.vim, soon.window, typed, 0, 0) != BLK_INVALID);
            random_ask(&soon, &asked);
            random_answer_all(&soon, &asked);
            TEST_CHECK(blk_vim_keys(late.vim, late.window, typed, 0, 0) != BLK_INVALID);
            random_ask(&late, &asked_late);
        }
        if (data[at < size ? at : 2U] % 5U < 2U || at + 1U >= size || at + 1U >= KEYS_MAX) {
            random_answer_all(&late, &asked_late);
        }
        if (random_size(&soon) > TEXT_MAX || random_size(&late) > TEXT_MAX) break;
        if (asked_late.number == 0) random_same(&soon, &late);
    }
    vim_world_close(&soon);
    vim_world_close(&late);
}

void vim_random_run(const uint8_t *data, uint32_t size) {
    if (size < 3) return;
    if (data[0] >= VIM_RANDOM_STARVED) {
        random_run_starved(data, size);
        return;
    }
    static char rows[ROWS_BYTES_MAX];
    const bool has_rows = data[0] >= VIM_RANDOM_ROWS;
    blk_piece text = vim_piece(
        random_texts[data[0] % (sizeof(random_texts) / sizeof(random_texts[0]))]);
    if (data[0] >= VIM_RANDOM_LEAST && data[0] < VIM_RANDOM_ODD) {
        random_run_least(data, size, text);
        return;
    }
    // Below the rows, some of what `odd_texts.h` has.
    if (!has_rows && data[0] >= VIM_RANDOM_ODD) {
        test_random odd = {.state = 1U + (data[0] * 256U) + data[1]};
        text = (blk_piece){.text = (const uint8_t *)rows,
            .text_bytes = odd_make(&odd, 1U + (data[1] % 12U), (uint8_t *)rows, sizeof(rows))};
    }
    if (has_rows) {
        text = (blk_piece){.text = (const uint8_t *)rows,
            .text_bytes = random_rows_text(rows, sizeof(rows), data)};
    }
    vim_world_size window = {.document_bytes = (uint32_t)text.text_bytes + (data[1] * 8U),
        .grammar = random_grammar(data[1]),
        .flags = random_flags(data[1])};
    if (data[2] % 2U != 0 || has_rows) {
        window.columns = 1U + (data[2] / 16U) + (has_rows ? 10U : 0U);
        window.rows = 1U + (data[2] / 2U % 8U) + (has_rows ? data[2] % 8U : 0U);
    }
    if (!has_rows && data[2] % 16U == VIM_RANDOM_LATE) {
        window.document_bytes = 0;
        random_run_late(data, size, text, window);
        return;
    }
    random_run_both(data, size, text, window);
}

// What a session has of `random_app`, by its number there.
#define SESSION_EMPTIES "app 3"
#define SESSION_PASTES "app 1"
#define SESSION_EDITS "app 6"
#define SESSION_GOES "app 14"
#define SESSION_SNIPPET "app 11"

/// Keys that are together for a reason, and what broke something once. They are the names of
/// `random_keys`, so another key there changes none of them, or something of the app.
typedef struct random_session {
    uint8_t start[3]; // The three first bytes of a run.
    const char *keys[SESSION_KEYS_MAX];
} random_session;

static const random_session random_sessions[] = {
    {{3, 20, 1}, {"d", "iw", "w", ".", "u", "<C-r>", "yy", "p", "\"ap"}},
    {{3, 0, 0}, {"qa", "0", "x", "j", "q", "@a", "@@", "u"}},
    {{4, 40, 3}, {"<C-v>", "j", "I", "one ", "<Esc>", "gv", "d", "p", "."}},
    {{4, 20, 0}, {"d", "<C-v>", "3", "$", "u", "c", "<C-v>", "3", "$", "one ", "<Esc>", "j", "."}},
    {{6, 200, 0}, {"c", "it", "one ", "<Esc>", ".", "/one<CR>", "n", "gn", "d", "."}},
    {{5, 10, 33}, {":%s/o/00/g<CR>", "u", ":g/a/d<CR>", ":undo<CR>", "g&"}},
    {{2, 100, 0}, {"o", "one ", "<CR>", "{", "<CR>", "}", "<Esc>", "\"+", "p", "u"}},
    {{4, 20, 0}, {"e", "l", "R", "x\ty", "<Right>", "<BS>", "<Esc>"}},             // #196
    {{6, 20, 0}, {":%s/\\n\\{3,}/\\r\\r/<CR>", "u"}},                              // #197
    {{4, 20, 0}, {"<C-v>", "j", "l", "r", "<CR>", "u"}},                           // #258
    {{VIM_RANDOM_ROWS, 40, 30}, {"G", ":%s/one/a/g<CR>", "gj", "<C-b>", "<C-d>"}}, // #195
    {{VIM_RANDOM_ROWS, 41, 90}, {"qa", "dd", "<C-u>", "q", "G", "20@a", ".", "gk"}},
    {{VIM_RANDOM_ROWS, 255, 84}, {"gU", ":1,2t$<CR>", "u"}}, // Room for both, or for none.
    {{VIM_RANDOM_STARVED, 20, 32}, {"j", "yy", "p", "u", "f ", "x", "<C-r>"}},
    // Tags, far from the start of a long text.
    {{VIM_RANDOM_STARVED, 7, 33}, {"v", "it", "it", "<Esc>", "d", "it", "u"}},
    // The last insert did not fit in the room for it.
    {{VIM_RANDOM_LEAST, VIM_WORLD_LEAST_INSERT, 0},
        {"i", "one ", "one ", "one ", "one ", "one ", "<Esc>", ":put .|put<CR>", "u"}},
    // Lines go over an area where the line has nothing, or where there is none, in an insert.
    {{1, 20, 0}, {"S", "<C-o>", "v", "gp", "one ", "<Esc>", "u"}},
    {{1, 20, 0}, {"yy", "dd", "i", "<C-o>", "V", "gp", "one ", "<Esc>", "u"}},
    {{5, 10, 0}, {"yy", "j", "l", "v", "[p", "d", "u"}}, // #436
    // A question that changed something, not in the first line, and then another one edits. #418
    {{6, 20, 0}, {"G", "k", ":s/o/x/gc<CR>", "y", SESSION_GOES, "gg", "d", "G", SESSION_GOES, "y"}},
    {{6, 20, 0}, {"G", "k", ":s/o/x/gc<CR>", "y", SESSION_EMPTIES, "y", "u"}},
    {{6, 20, 0}, {"G", "k", ":s/o/x/gc<CR>", "y", SESSION_EDITS, "y", "u"}},
    // `:put` waits for the clipboard, with and without room in the document.
    {{5, 10, 33}, {":g/o/put! +|s/$/a<CR>", "u", "gU:put +<CR>", ":%s/o/00/g<CR>", ":put +<CR>"}},
    {{4, 20, 0}, {"i", "one ", "<Esc>", ":put .|put<CR>", "u", ".", ":0iput a<CR>", "u", "<C-r>"}},
    // The blanks of all lines, with room for them and without.
    {{3, 10, 33}, {"<C-r>", ":retab! 4<CR>", "u", ":g/a/retab! 9999<CR>", "u", "<C-r>"}},
    {{2, 10, 33}, {":set tw=9 fo+=ro cms=//\\ %s<CR>", "A one // two<CR>", "<BS>", "ma", "<Esc>",
                      "ma", ".", "u"}},
    {{3, 10, 33},
        {":set tw=1<CR>", "R\xE6\x97\xA5 b ", " c d ", "<BS>", "<C-w>", "<C-u>", "<Esc>", "u"}},
    // Letters of a paste that are keys too, typed again by a count. #437
    {{6, 20, 0}, {"2", "i", SESSION_PASTES, SESSION_PASTES, "<Esc>", "u", "."}},
    {{6, 20, 0}, {"2", "i", SESSION_PASTES, SESSION_PASTES, SESSION_PASTES, "<Esc>", "u", "."}},
    {{6, 20, 0},
        {"2", "i", SESSION_PASTES, SESSION_PASTES, SESSION_PASTES, SESSION_PASTES, "<Esc>", "u"}},
    // The place where an insert started is after the text that is left. #781 and #782
    {{4, 20, 0}, {"G", ">", ">", "cc", "<Up>", "<C-g>j", "one ", "<Esc>"}},
    {{4, 20, 0}, {"G", "cc", "one ", "\xF0\x9F\x98\x80", "<Esc>", "<C-v>", "I", "<C-u>", "<Insert>",
                     "<C-v>u00e9", "one ", "<Esc>"}},
    // A snippet while the line of CTRL-O is open. #783
    {{0, 20, 0}, {"j", "cc", "<C-o>:", SESSION_SNIPPET, "normal ccq<CR>", "<Esc>"}},
    // A snippet while the count of an insert waits for the clipboard. #779
    {{4, 20, 0}, {"2o<C-r><C-p>*<Esc>"}},
    {{4, 20, 0}, {"j", "3i<C-r><C-o>+ab<Esc>"}},
    // The question of a window, with a mark that it gives back, ends in the middle of an edit. #793
    {{7, 20, 0}, {"?a<CR>", ":%s/\\n\\+/\\r/gc<CR>", "y", SESSION_GOES, "dd"}},
    {{7, 20, 0}, {"?a<CR>", ":%s/\\n\\+/\\r/gc<CR>", "y", SESSION_GOES, "O", "<Esc>"}},
    // A `.` that leaves no area the second time, and a count for the motion of its operator. #792
    {{6, 20, 0}, {"yy", ":'[,']normal! v<CR>", "d", "y", "j", ".", "2", "w", "."}},
    // An empty register after what Replace mode typed, and then something that looks at it. #819
    {{4, 20, 0}, {"qaq", ":set noet ts=4<CR>", ":set sts=4 nosta<CR>", "R", "a ", "<C-r><C-o>a",
                     " ", "<Tab>", "<BS>", "<C-w>", "<Esc>", "u"}},
    {{4, 20, 0}, {"qaq", ":set tw=9 fo+=ro cms=//\\ %s<CR>", "R", "one ", "dd", "dd", "<C-r><C-o>a",
                     "one ", "one ", "<BS>", "<C-u>", "<Esc>"}},
};

static uint32_t random_key_of(const char *name) {
    const uint32_t count = sizeof(random_keys) / sizeof(random_keys[0]);
    uint32_t found = count;
    if (strncmp(name, "app ", 4) == 0) {
        const uint32_t what = (uint32_t)strtoul(name + 4, NULL, 10);
        TEST_CHECK(what < RANDOM_APP);
        return what;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        if (strcmp(random_keys[index], name) == 0) found = index;
    }
    TEST_CHECK(found < count);
    return RANDOM_KEYS + found;
}

uint32_t vim_random_session(uint32_t index, uint8_t *data, uint32_t size_max) {
    if (index >= sizeof(random_sessions) / sizeof(random_sessions[0])) return 0;
    const random_session *session = &random_sessions[index];
    uint32_t size = sizeof(session->start);
    TEST_CHECK(size_max >= VIM_RANDOM_SESSION_BYTES);
    (void)memcpy(data, session->start, size);
    for (uint32_t key = 0; key < SESSION_KEYS_MAX && session->keys[key] != NULL; key += 1) {
        const uint32_t choice = random_key_of(session->keys[key]);
        data[size] = choice < RANDOM_MORE ? (uint8_t)choice : (uint8_t)RANDOM_MORE;
        size += 1;
        if (choice < RANDOM_MORE) continue;
        data[size] = (uint8_t)(choice - RANDOM_MORE);
        size += 1;
    }
    return size;
}

uint32_t vim_random_phrases(test_random *random, uint8_t *data) {
    uint32_t size = 0;
    for (; size < 3U; size += 1) data[size] = (uint8_t)test_random_next(random);
    while (size + PHRASE_BYTES < VIM_RANDOM_PHRASES_BYTES) {
        const bool is_phrase = test_random_next(random) % 4U != 0;
        data[size] = is_phrase ? (uint8_t)RANDOM_PHRASE : (uint8_t)test_random_next(random);
        size += 1;
        for (uint32_t index = 0; index < PHRASE_BYTES && is_phrase; index += 1) {
            data[size] = (uint8_t)test_random_next(random);
            size += 1;
        }
    }
    return size;
}

uint32_t vim_random_phrases_each(
    test_random *random, uint32_t entry, uint32_t half, uint8_t *data) {
    // The kind of a phrase, its first choice, and which one of them is the entry:
    // `vim_phrase_make`.
    static const struct {
        uint8_t kind;
        uint8_t first;
        uint8_t place;
    } parts[] = {{1, 0, 3}, {0, 1, 5}, {1, 2, 5}, {2, 0, 2}, {2, 0, 3}, {2, 0, 9}, {5, 0, 2},
        {5, 1, 2}, {5, 1, 3}, {7, 0, 1}, {7, 0, 2}, {8, 1, 2}, {8, 0, 5}, {9, 0, 1}, {9, 1, 4},
        {9, 2, 5}};
    const uint32_t count = sizeof(parts) / sizeof(parts[0]) / VIM_RANDOM_EACH;
    uint32_t size = 0;
    TEST_CHECK(entry < VIM_PHRASE_ENTRIES);
    TEST_CHECK(half < VIM_RANDOM_EACH);
    TEST_CHECK(3U + (count * (1U + PHRASE_BYTES)) <= VIM_RANDOM_PHRASES_BYTES);
    for (; size < 3U; size += 1) data[size] = (uint8_t)test_random_next(random);
    for (uint32_t index = 0; index < count; index += 1) {
        data[size] = (uint8_t)RANDOM_PHRASE;
        uint8_t *phrase = &data[size + 1U];
        for (uint32_t at = 0; at < PHRASE_BYTES; at += 1) {
            phrase[at] = (uint8_t)test_random_next(random);
        }
        phrase[0] = parts[(half * count) + index].kind;
        phrase[1] = parts[(half * count) + index].first;
        phrase[parts[(half * count) + index].place] = (uint8_t)entry;
        size += 1U + PHRASE_BYTES;
    }
    return size;
}
