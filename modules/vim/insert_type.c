// What is typed in Insert mode: letters, codes after CTRL-V, and the text of a register.
#define BLK_UNSTABLE
#include "vim/insert_parts.h"
#include "vim/insert_places.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/utf8.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/put.h"
#include "vim/registers.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_BYTES 4U
#define DIGITS_RECORDED 3U
#define LETTERS_MAX                                                                                \
    256U // Letters that are typed one after another end in a few pieces of the text.
#define COMMENT_BYTES 64U // What a comment that goes on writes in its line, and more.

static void insert_type_raw(bk_vim_window *window, bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(window->insert.raw.room > 0);
    if (!bk_vim_kept_add(&window->insert.raw, text)) window->insert.is_raw_full = true;
}

void bk_vim_insert_record(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    window->insert.has_changed = true;
    if (window->insert.is_repeating) return;
    bk_vim_repeat_key(window, key);
    if (key == BK_VIM_KEY_ENTER || key == BK_VIM_CTRL('m') || key == BK_VIM_CTRL('j')) {
        insert_type_raw(window, BK_VIM_TEXT("\n"));
        return;
    }
    if (key < 0x20U || key == 0x7FU) { // A letter of a paste that `.` writes again, and not a key.
        const uint8_t byte = (uint8_t)key;
        bk_vim_insert_raw_text(window, (bk_vim_text){.bytes = &byte, .size = 1});
        return;
    }
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_raw_write(&build, key);
    insert_type_raw(window, bk_vim_build_text(&build));
}

void bk_vim_insert_record_letter(bk_vim_window *window, uint32_t letter) {
    BK_ASSERT(letter < BK_VIM_KEY_FIRST);
    BK_ASSERT(window->vim != NULL);
    window->insert.has_changed = true;
    if (window->insert.is_repeating) return;
    bk_vim_repeat_key(window, letter == '\n' ? BK_VIM_CTRL('j') : letter);
    uint8_t bytes[LETTER_BYTES];
    const uint32_t size = bk_utf8_write(letter, bytes);
    insert_type_raw(window, (bk_vim_text){.bytes = bytes, .size = size});
}

void bk_vim_insert_raw_text(bk_vim_window *window, bk_vim_text text) {
    uint32_t first = 0;
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint8_t byte = text.bytes[at];
        if (byte >= 0x20U && byte != 0x7FU) continue;
        // A line break without the indentation of an Enter.
        const uint8_t keys[2] = {0x16U, byte == '\n' ? (uint8_t)'\r' : byte};
        insert_type_raw(window, bk_vim_text_part(text, first, at));
        insert_type_raw(window, (bk_vim_text){.bytes = keys, .size = sizeof(keys)});
        first = at + 1U;
    }
    insert_type_raw(window, bk_vim_text_part(text, first, text.size));
    BK_ASSERT(first <= text.size);
}

void bk_vim_insert_paste(bk_vim_window *window, bool starts) {
    const uint32_t key = starts ? BK_VIM_KEY_PASTE_START : BK_VIM_KEY_PASTE_END;
    BK_ASSERT(window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE);
    BK_ASSERT(bk_vim_key_is_paste(key));
    if (!window->vim->closes_pairs) return;
    window->insert.is_pasting = starts;
    if (window->insert.is_repeating) return;
    bk_vim_repeat_key(window, key);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_raw_write(&build, key);
    insert_type_raw(window, bk_vim_build_text(&build));
}

/// One letter over another one, which Backspace gives back.
static bool insert_type_over(bk_vim_window *window, bk_vim_text letter) {
    bk_vim_insert *insert = &window->insert;
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    const uint32_t size = bk_vim_line_size(window, at.row);
    BK_ASSERT(at.column <= size);
    const uint32_t end = window->cursor - at.column + size;
    const bool is_break = letter.bytes[0] == '\n';
    const uint32_t old_bytes = at.column < size && !is_break
                                   ? bk_vim_letter_after(window, at) - at.column
                                   : 0U;
    const bk_vim_text old = bk_vim_copy(window, window->cursor, window->cursor + old_bytes);
    if (!bk_vim_replaced_fits(insert, 1, old_bytes)) window->vim->scratch.is_full = true;
    if (window->vim->scratch.is_full) return false;
    if (!bk_vim_change(window, window->cursor, window->cursor + old_bytes, letter)) return false;
    window->cursor += letter.size;
    bk_vim_replaced_add(window, letter.size, old);
    // The insert of a block may have started after it. That is a column of this line, or, if it had
    // been joined, a letter of one below.
    const uint32_t end_now = end - old_bytes + letter.size;
    if (insert->start > end) {
        insert->start = insert->start - old_bytes + letter.size;
    } else if (insert->start > end_now) {
        insert->start = end_now;
    }
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool insert_type_rows(bk_vim_window *window, bk_vim_text text) {
    uint32_t *places = window->vim->block_places;
    const uint32_t count = window->insert.block_count;
    BK_ASSERT(count <= window->vim->block_places_max);
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.line = bk_vim_insert_line(window);
    for (uint32_t row = 0; row < count; row += 1) {
        bk_vim_edits_add(&edits, places[row], places[row], text);
    }
    if (!bk_vim_edits_apply(window, &edits)) return false;
    for (uint32_t row = 0; row < count; row += 1) places[row] += (row + 1U) * text.size;
    BK_ASSERT(window->insert.block_main < count);
    window->cursor = places[window->insert.block_main];
    return true;
}

bool bk_vim_insert_put(bk_vim_window *window, bk_vim_text given) {
    BK_ASSERT(window->change_depth > 0);
    BK_ASSERT(given.bytes != NULL || given.size == 0);
    window->insert.indent_row = BK_VIM_NOWHERE;
    // The cursor goes after what is written, and the document has no `\r`.
    const bk_vim_text text = bk_vim_text_breaks(&window->vim->scratch, given, true);
    if (text.size == 0) return given.size == 0;
    if (window->mode == BK_VIM_REPLACE) {
        uint32_t at = 0;
        // Letters of a register: each one takes the place of another.
        const uint32_t edits = text.size < LETTERS_MAX ? text.size : LETTERS_MAX;
        if (!bk_vim_room_ask(window, edits, text.size)) return false;
        while (at < text.size) {
            const uint32_t size = bk_utf8_letter_bytes(text.bytes + at, text.size - at);
            if (!insert_type_over(window, bk_vim_text_part(text, at, at + size))) return false;
            at += size;
        }
        return true;
    }
    if (window->insert.block_count > 0) return insert_type_rows(window, text);
    if (!bk_vim_change(window, window->cursor, window->cursor, text)) return false;
    window->cursor += text.size;
    return true;
}

static bool insert_type_letter(bk_vim_window *window, uint32_t letter) {
    BK_ASSERT(letter < BK_VIM_KEY_FIRST);
    BK_ASSERT(window->change_depth > 0);
    uint8_t bytes[LETTER_BYTES];
    const uint32_t size = bk_utf8_write(letter, bytes);
    return bk_vim_insert_letter(window, letter, (bk_vim_text){.bytes = bytes, .size = size});
}

/// CTRL and a letter is the control letter, as a terminal sends it.
static uint32_t insert_type_control(uint32_t key) {
    const uint32_t code = bk_vim_key_code(key);
    BK_ASSERT((key & BK_VIM_CODE_MASK) == code);
    if ((key & BK_VIM_MODIFIERS) != BK_VIM_CONTROL || code >= 0x80U) return key;
    if (bk_vim_is_alpha(code)) return bk_vim_lower(code) - 'a' + 1U;
    if (code == '@') return 0;
    if (code == '[') return 0x1BU;
    if (code >= '\\' && code <= '_') return code - '\\' + 0x1CU;
    BK_ASSERT(key > BK_VIM_CONTROL);
    return key;
}

/// The bases of a code. Vim keeps each one that is typed, also after some digits: with `x` a code
/// ends after two of them, and with `u` it is one of Unicode, whatever else there is.
#define LITERAL_HEX 1U
#define LITERAL_OCTAL 2U
#define LITERAL_UNICODE 4U
#define LITERAL_UNICODE_LONG 8U
#define LITERAL_UNICODE_ANY (LITERAL_UNICODE | LITERAL_UNICODE_LONG)

static uint32_t insert_type_base(uint32_t bases) {
    BK_ASSERT(bases < 16U);
    BK_ASSERT((bases & LITERAL_UNICODE_ANY) != LITERAL_UNICODE_ANY);
    if ((bases & (LITERAL_HEX | LITERAL_UNICODE_ANY)) != 0) return 16;
    return (bases & LITERAL_OCTAL) != 0 ? 8 : 10;
}

static uint32_t insert_type_digits(uint32_t bases) {
    BK_ASSERT(bases < 16U);
    BK_ASSERT((bases & LITERAL_UNICODE_ANY) != LITERAL_UNICODE_ANY);
    if ((bases & LITERAL_HEX) != 0) return 2;
    if ((bases & LITERAL_UNICODE) != 0) return 4;
    return (bases & LITERAL_UNICODE_LONG) != 0 ? 8 : 3;
}

/// One more letter of a code. False if it is not of it. `*is_done` says that it is complete.
static bool insert_type_digit(bk_vim_insert *insert, uint32_t letter, bool *is_done) {
    BK_ASSERT(insert->is_literal);
    *is_done = false;
    const uint32_t lower = bk_vim_lower(letter);
    const uint32_t others = insert->literal_bases & ~LITERAL_UNICODE_ANY;
    if (lower == 'x') {
        insert->literal_bases |= LITERAL_HEX;
    } else if (lower == 'o') {
        insert->literal_bases |= LITERAL_OCTAL;
    } else if (lower == 'u') {
        const uint32_t unicode = letter == 'U' ? LITERAL_UNICODE_LONG : LITERAL_UNICODE;
        insert->literal_bases = others | unicode;
    } else {
        const uint32_t base = insert_type_base(insert->literal_bases);
        const uint32_t digit = bk_vim_is_hex(letter) ? bk_vim_digit(letter) : 16U;
        if (digit >= base) return false;
        const uint64_t value = ((uint64_t)insert->literal_value * base) + digit;
        insert->literal_value = value < BK_VIM_KEY_LAST ? (uint32_t)value : BK_VIM_KEY_LAST;
        insert->literal_digits += 1;
    }
    const bool is_unicode = (insert->literal_bases & LITERAL_UNICODE_ANY) != 0;
    if (insert->literal_value > 0xFFU && !is_unicode) insert->literal_value = 0xFFU;
    *is_done = insert->literal_digits >= insert_type_digits(insert->literal_bases);
    BK_ASSERT(insert->literal_digits <= 8U);
    return true;
}

uint32_t bk_vim_literal_letter(uint32_t code) {
    BK_ASSERT(code != BK_VIM_NOWHERE);
    BK_ASSERT(BK_VIM_KEY_FIRST > 0x10FFFFU);
    const bool is_letter = code < BK_VIM_KEY_FIRST && (code < 0xD800U || code > 0xDFFFU);
    return is_letter ? code : 0xFFFDU;
}

/// Writes a letter that was made with CTRL-V. A NUL is a line break in the records of Vim.
static bool insert_type_code(bk_vim_window *window, uint32_t code) {
    const uint32_t letter = bk_vim_literal_letter(code);
    BK_ASSERT(letter < BK_VIM_KEY_FIRST);
    if (letter >= '0' && letter <= '9') {
        const uint32_t digits[DIGITS_RECORDED] = {'0', '0' + (letter / 10U), '0' + (letter % 10U)};
        BK_ASSERT(letter / 10U < 10U);
        for (uint32_t index = 0; index < DIGITS_RECORDED; index += 1) {
            bk_vim_insert_record(window, digits[index]);
        }
    } else {
        bk_vim_insert_record_letter(window, letter == 0 ? '\n' : letter);
    }
    return insert_type_letter(window, letter == '\n' ? 0 : letter);
}

/// The control letter that a special key is, or BK_VIM_NOWHERE.
static uint32_t insert_type_special(uint32_t key) {
    BK_ASSERT(key != BK_VIM_NOWHERE);
    BK_ASSERT(BK_VIM_KEY_ENTER > BK_VIM_KEY_FIRST);
    if (key == BK_VIM_KEY_ENTER) return '\r';
    if (key == BK_VIM_KEY_TAB) return '\t';
    if (key == BK_VIM_KEY_ESCAPE) return 0x1B;
    if (key == BK_VIM_KEY_BACKSPACE) return 0x08;
    return key < 0x80U ? key : BK_VIM_NOWHERE;
}

void bk_vim_literal_open(bk_vim_insert *insert) {
    BK_ASSERT(insert->literal_bases < 16U);
    insert->is_literal = true;
    insert->literal_bases = 0;
    insert->literal_value = 0;
    insert->literal_digits = 0;
    BK_ASSERT(insert->is_literal);
}

bool bk_vim_literal_key(bk_vim_insert *insert, uint32_t typed, bk_vim_literal *made) {
    const uint32_t key = insert_type_control(typed);
    uint32_t after = BK_VIM_NOWHERE;
    BK_ASSERT(insert->is_literal);
    if (bk_vim_key_is_letter(key)) {
        bool is_done = false;
        if (!insert_type_digit(insert, key, &is_done)) {
            after = key;
        } else if (!is_done) {
            return false;
        }
    }
    insert->is_literal = false;
    *made = (bk_vim_literal){.code = after, .rest = BK_VIM_NOWHERE};
    if (insert->literal_digits > 0) {
        made->code = insert->literal_value == 0 ? '\n' : insert->literal_value;
        // The key that ended the number is typed after it.
        const bool is_digit = after == BK_VIM_NOWHERE && bk_vim_key_is_letter(key);
        made->rest = is_digit ? BK_VIM_NOWHERE : typed;
    } else if (after == BK_VIM_NOWHERE) {
        made->code = insert_type_special(key);
    }
    BK_ASSERT(made->code != BK_VIM_NOWHERE || made->rest == BK_VIM_NOWHERE);
    return true;
}

bool bk_vim_insert_literal(bk_vim_window *window, uint32_t typed) {
    bk_vim_literal made = {0};
    BK_ASSERT(window->insert.is_literal);
    if (!bk_vim_literal_key(&window->insert, typed, &made)) return true;
    bk_vim_insert_record(window, BK_VIM_CTRL('v'));
    if (made.code != BK_VIM_NOWHERE) {
        if (!insert_type_code(window, made.code)) return false;
        return made.rest == BK_VIM_NOWHERE || bk_vim_stuff(window->vim, &made.rest, 1, false);
    }
    const uint32_t key = insert_type_control(typed);
    // A key that writes nothing is written as its name.
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_notation_write(window->vim, &build, key);
    const bk_vim_text name = bk_vim_build_text(&build);
    for (uint32_t at = 0; at < name.size; at += 1) bk_vim_insert_record(window, name.bytes[at]);
    BK_ASSERT(name.size > 0 || window->vim->scratch.is_full);
    return bk_vim_insert_put(window, name);
}

static bool insert_type_all(bk_vim_window *window, bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(window->change_depth > 0);
    uint32_t at = 0;
    // Vim takes the letters after the first one all at once, and sees no space in them.
    if (text.size > 0 && text.bytes[0] == ' ') window->insert.has_space = true;
    const uint32_t used = window->vim->scratch.used;
    while (at < text.size) {
        // What the letter before needed is not needed any more.
        if (!window->vim->scratch.is_full) bk_vim_scratch_return(&window->vim->scratch, used);
        const uint32_t letter = bk_utf8_point(text.bytes + at);
        at += bk_utf8_point_bytes(letter);
        if (letter == '\n' || letter == '\t') {
            const uint32_t key = letter == '\t' ? BK_VIM_KEY_TAB : BK_VIM_CTRL('j');
            bool is_known = false;
            if (!bk_vim_insert_act(window, key, &is_known)) return false;
            BK_ASSERT(is_known);
            continue;
        }
        if (letter < 0x20U || letter == 0x7FU) {
            bk_vim_insert_record(window, BK_VIM_CTRL('v'));
        }
        bk_vim_insert_record_letter(window, letter);
        if (!insert_type_letter(window, letter)) return false;
    }
    return true;
}

/// Asks for all that the letters of a register may write, before the first one: a command that
/// finds no room in its middle cannot wait for it. Each line starts with the indentation of the one
/// before and its own, and with `'textwidth'` it may be broken at each blank.
static bool insert_type_room(bk_vim_window *window, bk_vim_text text) {
    const bk_vim_text line = bk_vim_line(window, bk_vim_place_of(window, window->cursor).row);
    const uint64_t rows = window->insert.block_count > 0 ? window->insert.block_count : 1U;
    const bool breaks = window->buffer->options.text_width > 0 && !window->insert.is_whole;
    uint64_t indent = bk_vim_blanks(line);
    uint64_t lines = 0;
    uint64_t bytes = text.size;
    bool is_start = false;
    BK_ASSERT(rows <= window->vim->block_places_max || rows == 1U);
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint8_t byte = text.bytes[at];
        const bool is_blank = byte == ' ' || byte == '\t';
        const uint32_t wide = byte == '\t' ? bk_vim_tab_size(window) : 1U;
        bytes += wide - 1U;
        if (is_start && is_blank) indent += wide;
        is_start = byte == '\n' || (is_start && is_blank);
        if (byte != '\n' && !(is_blank && breaks)) continue;
        lines += 1;
        bytes += indent + COMMENT_BYTES;
    }
    BK_ASSERT(bytes >= text.size);
    // Each letter is one command for all the rows, and in each row they all go to one place. Only
    // what is broken or indented makes others: a register that is written whole has none of it.
    const uint64_t letters = text.size < LETTERS_MAX ? text.size : LETTERS_MAX;
    const uint64_t breaks_most = window->insert.is_whole ? 0U : 2U * lines;
    return bk_vim_room_ask(window, letters + breaks_most + rows, bytes * rows);
}

/// Each letter as after CTRL-V, but the line breaks and the tabs. Those are the keys, so a tab goes
/// by `'expandtab'` and `'softtabstop'`, with any register. One with two lines or more has them as
/// they are, however long, and no comment goes on in them.
static bool insert_type_text(bk_vim_window *window, bk_vim_text text) {
    const uint32_t first = bk_vim_text_find(text, 0, '\n');
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(!window->insert.is_whole);
    bk_vim_insert_paste(window, true);
    window->insert.is_whole = first < text.size && first + 1U < text.size;
    const bool is_good = insert_type_room(window, text) && insert_type_all(window, text);
    window->insert.is_whole = false;
    if (is_good) bk_vim_insert_paste(window, false);
    return is_good;
}

/// The text of a register as keys, which close no pair. The room is asked for all of them at once.
static bool insert_type_keys(bk_vim_window *window, bk_vim_text text) {
    struct blk_vim *vim = window->vim;
    if (!insert_type_room(window, text)) return false;
    const uint32_t around[] = {BK_VIM_KEY_PASTE_START, BK_VIM_KEY_PASTE_END};
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(window->insert.paste == BK_VIM_PASTE_NONE);
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    bk_vim_raw_read(text, &keys);
    // The last ones go first, as each one goes before the ones that wait.
    if (vim->closes_pairs && !bk_vim_stuff(vim, &around[1], 1, false)) return false;
    if (!bk_vim_stuff(vim, keys.all, keys.count, false)) return false;
    return !vim->closes_pairs || bk_vim_stuff(vim, &around[0], 1, false);
}

/// CTRL-R with CTRL-O or CTRL-P: what `gP` does, and in a block, the same letters in each row.
static bool insert_type_whole(
    bk_vim_window *window, uint32_t name, const bk_vim_register_text *source, bool indents) {
    bk_vim_insert *insert = &window->insert;
    const bool is_letters = source->kind == BK_VIM_CHARS &&
                            bk_vim_text_count(source->text, '\n') == 0;
    BK_ASSERT(bk_vim_register_is_name(name));
    BK_ASSERT(insert->paste == BK_VIM_PASTE_NONE);
    // These keys are what is recorded, for the text may be of any kind.
    BK_SEEN(VIM_REGISTER_WHOLE);
    bk_vim_insert_record(window, BK_VIM_CTRL('r'));
    bk_vim_insert_record(window, indents ? BK_VIM_CTRL('p') : BK_VIM_CTRL('o'));
    bk_vim_insert_record(window, name);
    if (is_letters && window->mode == BK_VIM_INSERT) return bk_vim_insert_put(window, source->text);
    if (!bk_vim_insert_rows_wait(window, source->text.size)) return false;
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    const bool stays = source->kind == BK_VIM_LINES && insert->indent_row == row;
    insert->indent_row = BK_VIM_NOWHERE;
    // It takes the place of nothing, also in Replace mode. An empty one leaves the letters that
    // were typed before it as the last ones, and Backspace still brings back what was there (#819).
    if (source->text.size > 0) bk_vim_replaced_forget(insert);
    if (source->text.size == 0 && insert->replaced_count > 0) BK_SEEN(VIM_REPLACED_KEPT);
    const bk_vim_put_how how = {
        .reg = name, .count = 1, .is_before = true, .goes_after = true, .indents = indents};
    if (!bk_vim_put_text(window, source, &how)) return false;
    // The lines go over the one of the cursor, and nobody typed its indentation yet.
    if (stays) insert->indent_row = bk_vim_place_of(window, window->cursor).row;
    return true;
}

bool bk_vim_insert_register(bk_vim_window *window, uint32_t key) {
    struct blk_vim *vim = window->vim;
    bk_vim_insert *insert = &window->insert;
    const bk_vim_paste paste = insert->paste;
    BK_ASSERT(paste != BK_VIM_PASTE_NONE);
    bool is_good = false;
    if (bk_vim_paste_takes(window, &insert->paste, key, &is_good)) return is_good;
    insert->paste = BK_VIM_PASTE_NONE;
    if (!bk_vim_key_is_letter(key) || !bk_vim_register_is_name(key)) {
        bk_vim_ring(window);
        return true;
    }
    if (key == '.' && !vim->has_insert_last) return bk_vim_put_untyped(window);
    bk_vim_register_text source = {0};
    const bk_vim_source got = bk_vim_register_source(window, key, &source);
    if (got == BK_VIM_SOURCE_WAITS) insert->paste = paste;
    const bool is_whole = paste == BK_VIM_PASTE_PUT || paste == BK_VIM_PASTE_INDENTED;
    const bool is_last = key == ':' || key == '/'; // Of these ones Vim says it always.
    if (got == BK_VIM_SOURCE_NONE && (is_whole || is_last)) return bk_vim_put_nothing(window, key);
    if (got != BK_VIM_SOURCE_TEXT) return true;
    bool is_done = false;
    const bool has_room = key == '.' || bk_vim_places_text(window, source.text, &is_done);
    if (is_done) return has_room;
    const bool is_named = bk_vim_is_alpha(key) || bk_vim_is_digit(key) || key == '*' || key == '+';
    const bool is_kept = is_named || key == '-' || key == '"';
    if (is_kept && is_whole) {
        return insert_type_whole(window, key, &source, paste == BK_VIM_PASTE_INDENTED);
    }
    if (key == '-' && source.kind == BK_VIM_CHARS && paste == BK_VIM_PASTE_NAME) {
        // It is put, and then these two keys are what is recorded.
        bk_vim_insert_record(window, BK_VIM_CTRL('r'));
        bk_vim_insert_record(window, '-');
        return bk_vim_insert_put(window, source.text);
    }
    if (is_named || (paste != BK_VIM_PASTE_NAME && key != '.')) {
        return insert_type_text(window, source.text);
    }
    if (key != '.') return insert_type_keys(window, source.text);
    // It has what was typed, which closes its pairs again, and says by itself what was pasted.
    bk_vim_keys keys = bk_vim_keys_open(&vim->scratch);
    bk_vim_raw_read(bk_vim_kept_text(&vim->insert_last), &keys);
    return bk_vim_stuff(vim, keys.all, keys.count, false);
}
