#define BLK_UNSTABLE
#include "vim/registers.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/letters.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTERS_FIRST 10U
#define OTHERS_FIRST 36U
static const char registers_others[] = "-.:/+*";

static uint32_t registers_place(uint32_t name) {
    if (bk_vim_is_digit(name)) return name - '0';
    if (bk_vim_is_alpha(name)) return LETTERS_FIRST + ((name | 0x20U) - 'a');
    for (uint32_t at = 0; at + 1U < sizeof(registers_others); at += 1) {
        if ((uint32_t)registers_others[at] == name) return OTHERS_FIRST + at;
    }
    BK_ASSERT(name != 'a');
    BK_ASSERT(name != '0');
    return BK_VIM_NOWHERE;
}

bool bk_vim_register_is_name(uint32_t name) {
    return name == '"' || name == '_' || registers_place(name) != BK_VIM_NOWHERE;
}

bool bk_vim_register_is_writable(uint32_t name) {
    return bk_vim_register_is_name(name) && name != '.' && name != ':' && name != '/';
}

bool bk_vim_register_read(
    const bk_vim_registers *registers, uint32_t name, bk_vim_register_text *read) {
    BK_ASSERT(read != NULL);
    const uint32_t own = name == '"' ? registers->unnamed : name;
    const uint32_t place = own == 0 ? BK_VIM_NOWHERE : registers_place(own);
    *read = (bk_vim_register_text){0};
    if (place == BK_VIM_NOWHERE) return false;
    const bk_vim_register *found = &registers->all[place];
    BK_ASSERT(found->first + found->size <= registers->used);
    read->text = (bk_vim_text){.bytes = registers->bytes + found->first, .size = found->size};
    read->kind = found->kind;
    read->width = found->width;
    return true;
}

/// Takes the text of a register out, and moves the ones after it.
static void registers_empty(bk_vim_registers *registers, uint32_t place) {
    BK_ASSERT(place < BK_VIM_REGISTERS);
    const uint32_t first = registers->all[place].first;
    const uint32_t size = registers->all[place].size;
    registers->all[place] = (bk_vim_register){0};
    if (size == 0) return;
    const uint32_t after = registers->used - first - size;
    bk_memory_move(registers->bytes + first, registers->bytes + first + size, after);
    registers->used -= size;
    for (uint32_t index = 0; index < BK_VIM_REGISTERS; index += 1) {
        if (registers->all[index].first > first) registers->all[index].first -= size;
    }
    BK_ASSERT(registers->used <= registers->room);
}

/// Room for a text in the place of another one. The oldest deletes go first.
static bool registers_make_room(bk_vim_registers *registers, uint32_t place, uint32_t size) {
    BK_ASSERT(place < BK_VIM_REGISTERS);
    BK_ASSERT(registers->used <= registers->room);
    uint32_t free_bytes = registers->room - registers->used + registers->all[place].size;
    uint32_t oldest = 10;
    while (free_bytes < size && oldest > 2) {
        oldest -= 1;
        if (oldest != place) free_bytes += registers->all[oldest].size;
    }
    if (free_bytes < size) return false;
    for (uint32_t index = oldest; index < 10; index += 1) {
        if (index != place) registers_empty(registers, index);
    }
    return true;
}

static bool registers_put(
    bk_vim_registers *registers, uint32_t place, const bk_vim_register_text *text) {
    BK_ASSERT(text->text.bytes != NULL || text->text.size == 0);
    if (!registers_make_room(registers, place, text->text.size)) return false;
    registers_empty(registers, place);
    bk_memory_copy(registers->bytes + registers->used, text->text.bytes, text->text.size);
    registers->all[place] = (bk_vim_register){.first = registers->used,
        .size = text->text.size,
        .kind = text->kind,
        .width = text->width};
    registers->used += text->text.size;
    BK_ASSERT(registers->used <= registers->room);
    return true;
}

/// Lines and letters together are lines. The register goes to the end of the room, where it grows.
static bool registers_append(
    bk_vim_registers *registers, uint32_t place, const bk_vim_register_text *text) {
    const bk_vim_register old = registers->all[place];
    const bool is_lines = old.kind == BK_VIM_LINES || text->kind == BK_VIM_LINES;
    const uint32_t more = text->text.size + 2U;
    BK_ASSERT(old.first + old.size <= registers->used);
    if (registers->room - registers->used < old.size + more) return false;
    uint8_t *to = registers->bytes + registers->used;
    uint32_t size = old.size;
    bk_memory_copy(to, registers->bytes + old.first, old.size);
    if (is_lines && size > 0 && to[size - 1U] != '\n') {
        to[size] = '\n';
        size += 1;
    }
    bk_memory_copy(to + size, text->text.bytes, text->text.size);
    size += text->text.size;
    if (is_lines && (size == 0 || to[size - 1U] != '\n')) {
        to[size] = '\n';
        size += 1;
    }
    const uint32_t first = registers->used;
    registers->used += size;
    registers_empty(registers, place);
    registers->all[place] = (bk_vim_register){.first = first - old.size,
        .size = size,
        .kind = is_lines ? BK_VIM_LINES : (text->kind == BK_VIM_BLOCK ? BK_VIM_BLOCK : old.kind),
        .width = text->width > old.width ? text->width : old.width};
    BK_ASSERT(first - old.size + size == registers->used);
    return true;
}

bool bk_vim_register_write(
    bk_vim_registers *registers, uint32_t name, const bk_vim_register_text *text) {
    const uint32_t place = registers_place(name);
    BK_ASSERT(registers->bytes != NULL);
    if (place == BK_VIM_NOWHERE) return true;
    BK_ASSERT(place < BK_VIM_REGISTERS);
    if (name >= 'A' && name <= 'Z') return registers_append(registers, place, text);
    return registers_put(registers, place, text);
}

static uint32_t registers_small(uint32_t name) {
    BK_ASSERT(name != 0);
    BK_ASSERT(name != '"');
    return name >= 'A' && name <= 'Z' ? name | 0x20U : name;
}

bool bk_vim_register_yank(
    bk_vim_registers *registers, uint32_t name, const bk_vim_register_text *text) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(registers->bytes != NULL);
    if (name == '_') return true;
    const uint32_t own = name == 0 || name == '"' ? '0' : name;
    if (!bk_vim_register_write(registers, own, text)) return false;
    registers->unnamed = registers_small(own);
    return true;
}

/// `"1` to `"8` go to the next one, and `"1` is free.
static void registers_shift(bk_vim_registers *registers) {
    registers_empty(registers, 9);
    for (uint32_t place = 9; place > 1; place -= 1) {
        registers->all[place] = registers->all[place - 1U];
    }
    registers->all[1] = (bk_vim_register){0};
    if (registers->unnamed >= '1' && registers->unnamed <= '8') {
        registers->unnamed += 1;
    } else if (registers->unnamed == '9') {
        registers->unnamed = 0;
    }
    BK_ASSERT(registers->all[1].size == 0);
    BK_ASSERT(registers->used <= registers->room);
}

bool bk_vim_register_delete(bk_vim_registers *registers, uint32_t name,
    const bk_vim_register_text *text, bool has_lines, bool is_big) {
    if (name == '_') return true;
    const bool is_named = name != 0 && name != '"';
    const bool is_long = text->kind == BK_VIM_LINES || has_lines;
    // It is refused before anything changes: at most it goes to three of them.
    if (text->text.size > registers->room / 3U) return false;
    if (is_named) {
        if (!bk_vim_register_write(registers, name, text)) return false;
        registers->unnamed = registers_small(name);
    }
    if (is_long || is_big) {
        if (!registers_make_room(registers, 1, text->text.size)) return false;
        registers_shift(registers);
        if (!registers_put(registers, 1, text)) return false;
        registers->unnamed = '1';
    }
    if (!is_named && !is_long) {
        if (!bk_vim_register_write(registers, '-', text)) return false;
        registers->unnamed = '-';
    }
    BK_ASSERT(registers->used <= registers->room);
    return true;
}
