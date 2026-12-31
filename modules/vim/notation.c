#define BLK_UNSTABLE
#include "vim/notation.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include "vim/key.h"
#include "vim/letters.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ROOM_FIRST 16U
#define SPECIAL 0x80U // The letter that is K_SPECIAL of Vim, which has it as a byte.
#define SPECIAL_BYTES 2U

typedef struct notation_name {
    const char *text;
    uint32_t key;
} notation_name;

/// The first name of each key is the one that is written.
static const notation_name notation_names[] = {
    {"Esc", BK_VIM_KEY_ESCAPE},
    {"CR", BK_VIM_KEY_ENTER},
    {"Return", BK_VIM_KEY_ENTER},
    {"Enter", BK_VIM_KEY_ENTER},
    {"NL", BK_VIM_KEY_ENTER},
    {"Tab", BK_VIM_KEY_TAB},
    {"BS", BK_VIM_KEY_BACKSPACE},
    {"BackSpace", BK_VIM_KEY_BACKSPACE},
    {"Del", BK_VIM_KEY_DELETE},
    {"Delete", BK_VIM_KEY_DELETE},
    {"Insert", BK_VIM_KEY_INSERT},
    {"Ins", BK_VIM_KEY_INSERT},
    {"Home", BK_VIM_KEY_HOME},
    {"End", BK_VIM_KEY_END},
    {"PageUp", BK_VIM_KEY_PAGE_UP},
    {"PageDown", BK_VIM_KEY_PAGE_DOWN},
    {"Left", BK_VIM_KEY_LEFT},
    {"Right", BK_VIM_KEY_RIGHT},
    {"Up", BK_VIM_KEY_UP},
    {"Down", BK_VIM_KEY_DOWN},
    {"Nop", BK_VIM_KEY_NOTHING},
    {"Ignore", BK_VIM_KEY_IGNORE},
    {"kEnter", BK_VIM_KEY_ENTER},
    {"kPlus", '+'},
    {"kMinus", '-'},
    {"kMultiply", '*'},
    {"kDivide", '/'},
    {"kPoint", '.'},
    {"lt", '<'},
    {"Space", ' '},
    {"Bar", '|'},
    {"Bslash", '\\'},
};
#define NAMES (sizeof(notation_names) / sizeof(notation_names[0]))

typedef struct notation_modifier {
    const char *text;
    uint32_t bits;
} notation_modifier;

static const notation_modifier notation_modifiers[] = {
    {"S", BK_VIM_SHIFT},
    {"C", BK_VIM_CONTROL},
    {"M", BK_VIM_ALT},
    {"D", BK_VIM_SUPER},
    {"A", BK_VIM_ALT},
    {"Shift", BK_VIM_SHIFT},
    {"Ctrl", BK_VIM_CONTROL},
    {"Alt", BK_VIM_ALT},
    {"Meta", BK_VIM_ALT},
    {"Cmd", BK_VIM_SUPER},
};
#define MODIFIERS (sizeof(notation_modifiers) / sizeof(notation_modifiers[0]))
#define MODIFIERS_WRITTEN 4U

typedef struct notation_code {
    uint32_t key;
    uint8_t bytes[2];
} notation_code;

static const notation_code notation_codes[] = {
    {BK_VIM_KEY_BACKSPACE, {'k', 'b'}},
    {BK_VIM_KEY_DELETE, {'k', 'D'}},
    {BK_VIM_KEY_INSERT, {'k', 'I'}},
    {BK_VIM_KEY_HOME, {'k', 'h'}},
    {BK_VIM_KEY_END, {'@', '7'}},
    {BK_VIM_KEY_PAGE_UP, {'k', 'P'}},
    {BK_VIM_KEY_PAGE_DOWN, {'k', 'N'}},
    {BK_VIM_KEY_LEFT, {'k', 'l'}},
    {BK_VIM_KEY_RIGHT, {'k', 'r'}},
    {BK_VIM_KEY_UP, {'k', 'u'}},
    {BK_VIM_KEY_DOWN, {'k', 'd'}},
    {BK_VIM_KEY_F1, {'k', '1'}},
    {BK_VIM_KEY_F1 + 1, {'k', '2'}},
    {BK_VIM_KEY_F1 + 2, {'k', '3'}},
    {BK_VIM_KEY_F1 + 3, {'k', '4'}},
    {BK_VIM_KEY_F1 + 4, {'k', '5'}},
    {BK_VIM_KEY_F1 + 5, {'k', '6'}},
    {BK_VIM_KEY_F1 + 6, {'k', '7'}},
    {BK_VIM_KEY_F1 + 7, {'k', '8'}},
    {BK_VIM_KEY_F1 + 8, {'k', '9'}},
    {BK_VIM_KEY_F1 + 9, {'F', 'A'}},
    {BK_VIM_KEY_F1 + 10, {'F', 'B'}},
    {BK_VIM_KEY_F1 + 11, {'F', 'C'}},
    {BK_VIM_KEY_PASTE_START, {'P', 'S'}},
    {BK_VIM_KEY_PASTE_END, {'P', 'E'}},
    {SPECIAL, {'X', 'X'}}, // The letter U+0080 itself.
};
#define CODES (sizeof(notation_codes) / sizeof(notation_codes[0]))

static bk_vim_text notation_string(const char *string) {
    uint32_t size = 0;
    BK_ASSERT(string != NULL);
    while (string[size] != '\0') size += 1;
    BK_ASSERT(size > 0);
    return (bk_vim_text){.bytes = (const uint8_t *)string, .size = size};
}

bool bk_vim_text_is_like(bk_vim_text text, bk_vim_text other) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(other.bytes != NULL || other.size == 0);
    if (text.size != other.size) return false;
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint32_t a = text.bytes[at];
        const uint32_t b = other.bytes[at];
        if (a != b && !(bk_vim_is_alpha(a) && (a ^ 0x20U) == b)) return false;
    }
    return true;
}

bk_vim_keys bk_vim_keys_open(bk_vim_scratch *scratch) {
    BK_ASSERT(scratch != NULL);
    BK_ASSERT(scratch->bytes != NULL);
    return (bk_vim_keys){.scratch = scratch};
}

void bk_vim_keys_add(bk_vim_keys *keys, uint32_t key) {
    BK_ASSERT(keys->count <= keys->room);
    if (keys->count == keys->room) {
        const uint32_t room = keys->room == 0 ? ROOM_FIRST : keys->room * 2U;
        uint32_t *all = bk_vim_scratch_grow(keys->scratch, keys->all,
            keys->room * (uint32_t)sizeof(uint32_t), (uint64_t)room * sizeof(uint32_t));
        if (all == NULL) return;
        keys->all = all;
        keys->room = room;
    }
    keys->all[keys->count] = key;
    keys->count += 1;
    BK_ASSERT(keys->count <= keys->room);
}

void bk_vim_keys_number(bk_vim_keys *keys, uint32_t number) {
    BK_ASSERT(number > 0);
    bk_vim_build build = bk_vim_build_open(keys->scratch);
    bk_vim_build_number(&build, number, 10);
    const bk_vim_text text = bk_vim_build_text(&build);
    BK_ASSERT(text.size <= 10U);
    // The keys grow at the end of the room, so these go after the digits.
    for (uint32_t at = 0; at < text.size; at += 1) bk_vim_keys_add(keys, text.bytes[at]);
}

uint32_t bk_vim_key_normal(uint32_t key) {
    const uint32_t code = bk_vim_key_code(key);
    uint32_t modifiers = key & BK_VIM_MODIFIERS;
    BK_ASSERT((code & BK_VIM_MODIFIERS) == 0);
    if (code >= BK_VIM_KEY_FIRST || (modifiers & BK_VIM_SHIFT) == 0) return code | modifiers;
    // A letter has the Shift in it.
    const bool is_alone = modifiers == BK_VIM_SHIFT;
    modifiers &= ~BK_VIM_SHIFT;
    BK_ASSERT((modifiers & BK_VIM_SHIFT) == 0);
    if (is_alone || !bk_vim_is_alpha(code)) return code | modifiers;
    return (code & ~0x20U) | modifiers;
}

uint32_t bk_vim_action_place(struct blk_vim *vim, bk_vim_text name) {
    BK_ASSERT(vim->actions_count <= vim->actions_max);
    if (name.size == 0 || name.size >= BK_VIM_NAME_BYTES) return BK_VIM_NOWHERE;
    for (uint32_t index = 0; index < vim->actions_count; index += 1) {
        const bk_vim_action *action = &vim->actions[index];
        const bk_vim_text own = {.bytes = action->name, .size = action->name_bytes};
        if (bk_vim_text_is(own, name)) return index;
    }
    if (vim->actions_count == vim->actions_max) return BK_VIM_NOWHERE;
    bk_vim_action *action = &vim->actions[vim->actions_count];
    *action = (bk_vim_action){.name_bytes = name.size};
    bk_memory_copy(action->name, name.bytes, name.size);
    vim->actions_count += 1;
    BK_ASSERT(vim->actions_count <= vim->actions_max);
    return vim->actions_count - 1U;
}

bk_vim_text bk_vim_plug_name(const struct blk_vim *vim, uint32_t key) {
    BK_ASSERT(bk_vim_key_is_plug(key));
    const uint32_t place = key - BK_VIM_KEY_PLUG;
    if (place >= vim->actions_count) return (bk_vim_text){0};
    BK_ASSERT(vim->actions[place].name_bytes > 0);
    return (bk_vim_text){.bytes = vim->actions[place].name, .size = vim->actions[place].name_bytes};
}

/// The letter at a place, or false if it is not UTF-8.
static bool notation_letter(bk_vim_text text, uint32_t at, uint32_t *point) {
    BK_ASSERT(at < text.size);
    const uint32_t bytes = bk_utf8_letter_bytes(text.bytes + at, text.size - at);
    if (bytes == 0) return false;
    *point = bk_utf8_point(text.bytes + at);
    BK_ASSERT(bk_utf8_point_bytes(*point) == bytes);
    return true;
}

/// The modifiers at the start of what is between `<` and `>`. `*at` ends after them.
static uint32_t notation_read_modifiers(bk_vim_text inner, uint32_t *at) {
    uint32_t bits = 0;
    BK_ASSERT(*at == 0);
    for (;;) {
        const uint32_t dash = bk_vim_text_find(inner, *at, '-');
        // The last letter may be a dash itself: `<C-->`.
        if (dash == *at || dash + 1U >= inner.size) return bits;
        const bk_vim_text name = bk_vim_text_part(inner, *at, dash);
        uint32_t found = 0;
        for (uint32_t index = 0; index < MODIFIERS && found == 0; index += 1) {
            const bk_vim_text own = notation_string(notation_modifiers[index].text);
            if (bk_vim_text_is_like(name, own)) found = notation_modifiers[index].bits;
        }
        if (found == 0) return bits;
        bits |= found;
        *at = dash + 1U;
        BK_ASSERT(*at < inner.size);
    }
}

/// A single letter with modifiers. Zero if it is not one.
static uint32_t notation_with_modifiers(uint32_t letter, uint32_t modifiers) {
    BK_ASSERT(letter < BK_VIM_KEY_FIRST);
    BK_ASSERT(modifiers != 0);
    uint32_t point = letter;
    if ((modifiers & BK_VIM_CONTROL) != 0 && bk_vim_is_alpha(letter)) {
        // `<C-R>` is `<C-r>`, and `<C-S-r>` is the other one.
        point = (modifiers & BK_VIM_SHIFT) != 0 ? letter & ~0x20U : letter | 0x20U;
    }
    const uint32_t bits = modifiers & ~BK_VIM_SHIFT;
    if (bits == BK_VIM_CONTROL && point == '[') return BK_VIM_KEY_ESCAPE;
    return point | bits;
}

/// F1 to F12, or zero.
static uint32_t notation_function_key(bk_vim_text name) {
    BK_ASSERT(name.size > 0);
    if (name.size < 2 || (name.bytes[0] | 0x20U) != 'f') return 0;
    uint32_t at = 1;
    const uint32_t number = bk_vim_number_read(name, &at);
    if (at != name.size || number < 1 || number > 12) return 0;
    BK_ASSERT(BK_VIM_KEY_F1 + number - 1U <= BK_VIM_KEY_F12);
    return BK_VIM_KEY_F1 + number - 1U;
}

uint32_t bk_vim_notation_key(bk_vim_text inner) {
    BK_ASSERT(inner.size > 0);
    uint32_t at = 0;
    const uint32_t modifiers = notation_read_modifiers(inner, &at);
    const bk_vim_text rest = bk_vim_text_part(inner, at, inner.size);
    uint32_t point = 0;
    if (!notation_letter(rest, 0, &point)) return 0;
    if (bk_utf8_point_bytes(point) == rest.size) {
        return modifiers == 0 ? 0 : notation_with_modifiers(point, modifiers);
    }
    for (uint32_t index = 0; index < NAMES; index += 1) {
        if (!bk_vim_text_is_like(rest, notation_string(notation_names[index].text))) continue;
        const uint32_t key = notation_names[index].key;
        const bool is_shift_alone = modifiers == BK_VIM_SHIFT && key < BK_VIM_KEY_FIRST;
        return is_shift_alone ? key : key | modifiers;
    }
    const uint32_t function_key = notation_function_key(rest);
    BK_ASSERT(function_key == 0 || function_key >= BK_VIM_KEY_F1);
    return function_key == 0 ? 0 : function_key | modifiers;
}

/// `<Plug>(name)` or `<Plug>name`. `*at` is after `<Plug>`, and ends after the name.
static bool notation_read_plug(
    struct blk_vim *vim, bk_vim_text text, uint32_t *at, bk_vim_keys *keys) {
    uint32_t start = *at;
    uint32_t end = start;
    BK_ASSERT(start <= text.size);
    if (start < text.size && text.bytes[start] == '(') {
        start += 1;
        end = bk_vim_text_find(text, start, ')');
        if (end == text.size) return false;
        *at = end + 1U;
    } else {
        while (end < text.size && text.bytes[end] != '<' && text.bytes[end] != ' ') end += 1;
        *at = end;
    }
    const uint32_t place = bk_vim_action_place(vim, bk_vim_text_part(text, start, end));
    if (place == BK_VIM_NOWHERE) return false;
    BK_ASSERT(BK_VIM_KEY_PLUG + place <= BK_VIM_KEY_LAST);
    bk_vim_keys_add(keys, BK_VIM_KEY_PLUG + place);
    return true;
}

/// Adds the keys of `<Leader>` or `<LocalLeader>`, if `inner` is one. They have no notation of
/// their own inside.
static bool notation_read_leader(const struct blk_vim *vim, bk_vim_text inner, bk_vim_keys *keys) {
    const bool is_local = bk_vim_text_is_like(inner, BK_VIM_TEXT("localleader"));
    const uint8_t *leader = is_local ? vim->options.local_leader : vim->options.leader;
    BK_ASSERT(leader[BK_VIM_NAME_BYTES - 1U] == 0);
    BK_ASSERT(keys->scratch == &vim->scratch);
    if (!is_local && !bk_vim_text_is_like(inner, BK_VIM_TEXT("leader"))) return false;
    bk_vim_raw_read(notation_string(leader[0] == 0 ? "\\" : (const char *)leader), keys);
    return true;
}

/// The key of a byte of control.
static uint32_t notation_of_control(uint8_t byte) {
    BK_ASSERT(byte < ' ' || byte == 0x7FU);
    switch (byte) {
    case 0x1BU:
        return BK_VIM_KEY_ESCAPE;
    case '\r':
        return BK_VIM_KEY_ENTER;
    case '\t':
        return BK_VIM_KEY_TAB;
    case 0x7FU:
        return BK_VIM_KEY_BACKSPACE;
    default:
        break;
    }
    const uint32_t letter = byte > 0 && byte <= 26 ? 0x60U + byte : 0x40U + byte;
    BK_ASSERT(letter >= '@');
    return BK_VIM_CTRL(letter);
}

/// A letter of control that is written as itself, which is its key, or what comes after a CTRL-V,
/// which means nothing else. One at the end is nothing. False if it is another letter.
static bool notation_read_raw(bk_vim_text text, uint32_t *at, bk_vim_keys *keys) {
    BK_ASSERT(*at < text.size);
    const bool is_literal = text.bytes[*at] == 0x16U;
    if (is_literal) *at += 1;
    if (*at == text.size) return true;
    const uint8_t byte = text.bytes[*at];
    if (byte < ' ') {
        bk_vim_keys_add(keys, notation_of_control(byte));
        *at += 1;
        return true;
    }
    uint32_t point = 0;
    if (!is_literal || !notation_letter(text, *at, &point)) return false;
    bk_vim_keys_add(keys, point);
    *at += bk_utf8_point_bytes(point);
    BK_ASSERT(*at <= text.size);
    return true;
}

static bool notation_read(struct blk_vim *vim, bk_vim_text text, bool has_raw, bk_vim_keys *keys) {
    const bk_vim_text plug = BK_VIM_TEXT("<plug>");
    uint32_t at = 0;
    BK_ASSERT(keys->scratch == &vim->scratch);
    while (at < text.size) {
        if (has_raw && notation_read_raw(text, &at, keys)) continue;
        uint32_t point = 0;
        if (!notation_letter(text, at, &point)) return false;
        if (point == '<') {
            if (bk_vim_text_is_like(bk_vim_text_part(text, at, at + plug.size), plug)) {
                at += plug.size;
                if (!notation_read_plug(vim, text, &at, keys)) return false;
                continue;
            }
            const uint32_t end = bk_vim_text_find(text, at + 1U, '>');
            const bk_vim_text inner = bk_vim_text_part(text, at + 1U, end);
            const bool is_closed = end < text.size && inner.size > 0;
            if (is_closed && notation_read_leader(vim, inner, keys)) {
                at = end + 1U;
                continue;
            }
            const uint32_t key = is_closed ? bk_vim_notation_key(inner) : 0;
            if (key != 0) {
                bk_vim_keys_add(keys, key);
                at = end + 1U;
                continue;
            }
        }
        bk_vim_keys_add(keys, point);
        at += bk_utf8_point_bytes(point);
    }
    BK_ASSERT(at == text.size);
    return true;
}

bool bk_vim_notation_read(struct blk_vim *vim, bk_vim_text text, bk_vim_keys *keys) {
    return notation_read(vim, text, false, keys);
}

bool bk_vim_notation_read_map(struct blk_vim *vim, bk_vim_text text, bk_vim_keys *keys) {
    return notation_read(vim, text, true, keys);
}

void bk_vim_notation_write(const struct blk_vim *vim, bk_vim_build *build, uint32_t key) {
    uint32_t code = bk_vim_key_code(key);
    uint32_t modifiers = key & BK_VIM_MODIFIERS;
    BK_ASSERT(build->scratch != NULL);
    if (bk_vim_key_is_plug(key)) {
        bk_vim_build_add(build, BK_VIM_TEXT("<Plug>("));
        bk_vim_build_add(build, bk_vim_plug_name(vim, key));
        bk_vim_build_fill(build, ')', 1);
        return;
    }
    const char *name = NULL;
    for (uint32_t index = 0; index < NAMES && name == NULL; index += 1) {
        const bool is_written = notation_names[index].key >= BK_VIM_KEY_FIRST ||
                                (code == '<' && modifiers == 0);
        if (is_written && notation_names[index].key == code) name = notation_names[index].text;
    }
    if (name == NULL && modifiers == 0 && code < BK_VIM_KEY_FIRST) {
        bk_vim_build_letter(build, code);
        return;
    }
    const bool is_capital = code >= 'A' && code <= 'Z';
    if (is_capital && (modifiers & BK_VIM_CONTROL) != 0) {
        modifiers |= BK_VIM_SHIFT;
        code |= 0x20U;
    }
    bk_vim_build_fill(build, '<', 1);
    // CTRL goes before Shift for a letter, as in `<C-S-r>`.
    if (is_capital && (modifiers & BK_VIM_CONTROL) != 0) {
        bk_vim_build_add(build, BK_VIM_TEXT("C-"));
        modifiers &= ~BK_VIM_CONTROL;
    }
    for (uint32_t index = 0; index < MODIFIERS_WRITTEN; index += 1) {
        if ((modifiers & notation_modifiers[index].bits) == 0) continue;
        bk_vim_build_add(build, notation_string(notation_modifiers[index].text));
        bk_vim_build_fill(build, '-', 1);
    }
    if (name != NULL) {
        bk_vim_build_add(build, notation_string(name));
    } else if (code >= BK_VIM_KEY_F1 && code <= BK_VIM_KEY_F12) {
        bk_vim_build_fill(build, 'F', 1);
        bk_vim_build_number(build, code - BK_VIM_KEY_F1 + 1U, 10);
    } else {
        BK_ASSERT(code < BK_VIM_KEY_FIRST);
        bk_vim_build_letter(build, code);
    }
    bk_vim_build_fill(build, '>', 1);
}

/// The byte of a key with Control, or BK_VIM_NOWHERE if it has none.
static uint32_t notation_control(uint32_t code) {
    BK_ASSERT(code < BK_VIM_KEY_FIRST);
    if (bk_vim_is_alpha(code)) return (code & ~0x20U) - 'A' + 1U;
    if (code == '@' || code == ' ') return 0;
    if (code >= '[' && code <= '_') return code - '[' + 0x1BU;
    BK_ASSERT(code != '_');
    return BK_VIM_NOWHERE;
}

void bk_vim_raw_write(bk_vim_build *build, uint32_t key) {
    const uint32_t code = bk_vim_key_code(key);
    BK_ASSERT(build->scratch != NULL);
    if ((key & BK_VIM_CONTROL) != 0 && code < BK_VIM_KEY_FIRST) {
        const uint32_t byte = notation_control(code);
        if (byte != BK_VIM_NOWHERE) {
            bk_vim_build_fill(build, (uint8_t)byte, 1);
            return;
        }
    }
    for (uint32_t index = 0; index < CODES; index += 1) {
        if (notation_codes[index].key != code) continue;
        bk_vim_build_letter(build, SPECIAL);
        bk_vim_build_add(build, (bk_vim_text){.bytes = notation_codes[index].bytes, .size = 2});
        return;
    }
    if (code == BK_VIM_KEY_ESCAPE) bk_vim_build_fill(build, 0x1BU, 1);
    if (code == BK_VIM_KEY_ENTER) bk_vim_build_fill(build, '\r', 1);
    if (code == BK_VIM_KEY_TAB) bk_vim_build_fill(build, '\t', 1);
    BK_ASSERT(code != SPECIAL);
    if (code < BK_VIM_KEY_FIRST) bk_vim_build_letter(build, code);
}

/// The key of U+0080 and two letters, or BK_VIM_NOWHERE if it is only that letter.
static uint32_t notation_of_special(bk_vim_text text, uint32_t at) {
    BK_ASSERT(at < text.size);
    BK_ASSERT(bk_utf8_point_bytes(SPECIAL) == SPECIAL_BYTES);
    if (text.size - at < SPECIAL_BYTES + 2U) return BK_VIM_NOWHERE;
    uint32_t point = 0;
    if (!notation_letter(text, at, &point) || point != SPECIAL) return BK_VIM_NOWHERE;
    const uint8_t *letters = text.bytes + at + SPECIAL_BYTES;
    for (uint32_t index = 0; index < CODES; index += 1) {
        const uint8_t *code = notation_codes[index].bytes;
        if (code[0] == letters[0] && code[1] == letters[1]) return notation_codes[index].key;
    }
    return BK_VIM_NOWHERE;
}

bk_vim_text bk_vim_raw_unmarked(bk_vim_scratch *scratch, bk_vim_text text) {
    uint32_t at = bk_vim_text_find(text, 0, SPECIAL);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (at == text.size) return text;
    bk_vim_build build = bk_vim_build_open(scratch);
    uint32_t first = 0;
    // `at` is the second byte of U+0080, and the last one of some other letters.
    while (at < text.size) {
        const uint32_t start = at > 0 ? at - 1U : 0U;
        if (bk_vim_key_is_paste(notation_of_special(text, start))) {
            bk_vim_build_add(&build, bk_vim_text_part(text, first, start));
            first = start + SPECIAL_BYTES + 2U;
        }
        at = bk_vim_text_find(text, at + 1U, SPECIAL);
    }
    BK_ASSERT(first <= text.size);
    bk_vim_build_add(&build, bk_vim_text_part(text, first, text.size));
    return bk_vim_build_text(&build);
}

bk_vim_text bk_vim_raw_letters(bk_vim_scratch *scratch, bk_vim_text raw) {
    const bk_vim_text text = bk_vim_raw_unmarked(scratch, raw);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (bk_vim_text_count(text, 0x16U) == 0) return bk_vim_text_keep(scratch, text);
    uint8_t *bytes = bk_vim_scratch_take(scratch, text.size);
    if (bytes == NULL) return (bk_vim_text){0};
    uint32_t size = 0;
    for (uint32_t at = 0; at < text.size; at += 1) {
        const bool is_literal = text.bytes[at] == 0x16U && at + 1U < text.size;
        if (is_literal) at += 1;
        bytes[size] = is_literal && text.bytes[at] == '\r' ? (uint8_t)'\n' : text.bytes[at];
        size += 1;
    }
    BK_ASSERT(size > 0);
    return (bk_vim_text){.bytes = bytes, .size = size};
}

void bk_vim_raw_read(bk_vim_text text, bk_vim_keys *keys) {
    uint32_t at = 0;
    bool is_literal = false; // After a CTRL-V.
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    while (at < text.size) {
        const uint8_t byte = text.bytes[at];
        const bool was_literal = is_literal;
        is_literal = byte == 0x16U && !was_literal;
        const uint32_t special = notation_of_special(text, at);
        if (special != BK_VIM_NOWHERE) {
            bk_vim_keys_add(keys, special);
            at += SPECIAL_BYTES + 2U;
            continue;
        }
        if (byte < ' ' || byte == 0x7FU) {
            // Backspace after CTRL-V would write another letter.
            const bool is_letter = byte == 0x7FU && was_literal;
            bk_vim_keys_add(keys, is_letter ? byte : notation_of_control(byte));
            at += 1;
            continue;
        }
        uint32_t point = byte;
        const bool is_letter = notation_letter(text, at, &point);
        bk_vim_keys_add(keys, point);
        at += is_letter ? bk_utf8_point_bytes(point) : 1U;
    }
    BK_ASSERT(at == text.size);
}
