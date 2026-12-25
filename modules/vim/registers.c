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
#define DELETES_OLD_FIRST 2U // `"2` to `"9` go away if there is no room.
#define BREAKS_ADDED 2U      // At most, before and after what is added to a register.
#define TARGETS_MAX 4U       // `"1`, `"-` and the two of the clipboard.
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

/// Where a text goes. Each place is another one.
typedef struct registers_targets {
    uint32_t places[TARGETS_MAX];
    uint32_t count;
    bool shifts; // `"1` to `"8` go first to the next one, and `"9` goes away.
    bool adds;   // To what the first one has.
} registers_targets;

static void registers_target(registers_targets *targets, uint32_t place) {
    BK_ASSERT(targets->count < TARGETS_MAX);
    BK_ASSERT(place < BK_VIM_REGISTERS);
    targets->places[targets->count] = place;
    targets->count += 1;
}

/// The ones of the clipboard, for a command without a name.
static void registers_target_clipboards(registers_targets *targets, uint32_t clipboards) {
    BK_ASSERT(clipboards <= (BK_VIM_CLIPBOARD_STAR | BK_VIM_CLIPBOARD_PLUS));
    BK_ASSERT(targets->count > 0);
    if ((clipboards & BK_VIM_CLIPBOARD_PLUS) != 0) registers_target(targets, registers_place('+'));
    if ((clipboards & BK_VIM_CLIPBOARD_STAR) != 0) registers_target(targets, registers_place('*'));
}

/// Whether what a place has goes away, to write there.
static bool registers_is_written(const registers_targets *targets, uint32_t place) {
    BK_ASSERT(targets->count <= TARGETS_MAX);
    BK_ASSERT(place < BK_VIM_REGISTERS);
    for (uint32_t index = targets->adds ? 1U : 0U; index < targets->count; index += 1) {
        if (targets->places[index] == place) return true;
    }
    return false;
}

/// Whether a place is one of the old deletes, which go away if there is no room.
static bool registers_may_go(const registers_targets *targets, uint32_t place) {
    BK_ASSERT(targets->count > 0);
    BK_ASSERT(place < BK_VIM_REGISTERS);
    return place >= DELETES_OLD_FIRST && place < LETTERS_FIRST && targets->places[0] != place;
}

/// Whether the text fits with all that stays. Nothing has changed yet.
static bool registers_fits(
    const bk_vim_registers *registers, const registers_targets *targets, uint64_t more) {
    uint64_t stays = 0;
    BK_ASSERT(registers->used <= registers->room);
    BK_ASSERT(targets->count > 0);
    for (uint32_t index = 0; index < BK_VIM_REGISTERS; index += 1) {
        const bool goes_on = targets->shifts && index >= 1 && index < LETTERS_FIRST;
        const uint32_t place = goes_on ? index + 1U : index; // Where it is after the shift.
        if (goes_on && place == LETTERS_FIRST) continue;
        if (registers_may_go(targets, place) || registers_is_written(targets, place)) continue;
        stays += registers->all[index].size;
    }
    return stays + more <= registers->room;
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

static void registers_put(
    bk_vim_registers *registers, uint32_t place, const bk_vim_register_text *text) {
    BK_ASSERT(registers->all[place].size == 0);
    BK_ASSERT(text->text.size <= registers->room - registers->used);
    bk_memory_copy(registers->bytes + registers->used, text->text.bytes, text->text.size);
    // An empty one is at the start, where nothing that moves counts it.
    registers->all[place] = (bk_vim_register){.first = text->text.size > 0 ? registers->used : 0U,
        .size = text->text.size,
        .kind = text->kind,
        .width = text->width};
    registers->used += text->text.size;
}

static void registers_reverse(uint8_t *bytes, uint32_t size) {
    BK_ASSERT(bytes != NULL);
    for (uint32_t index = 0; index < size / 2U; index += 1) {
        const uint8_t byte = bytes[index];
        bytes[index] = bytes[size - 1U - index];
        bytes[size - 1U - index] = byte;
    }
    BK_ASSERT(size == 0 || size - 1U < UINT32_MAX);
}

/// The text of a register goes after all the others, where it may grow. It takes no more room.
static void registers_to_end(bk_vim_registers *registers, uint32_t place) {
    const uint32_t first = registers->all[place].first;
    const uint32_t size = registers->all[place].size;
    const uint32_t after = registers->used - first - size;
    BK_ASSERT(first + size <= registers->used);
    if (size > 0 && after > 0) {
        registers_reverse(registers->bytes + first, size);
        registers_reverse(registers->bytes + first + size, after);
        registers_reverse(registers->bytes + first, size + after);
        for (uint32_t index = 0; index < BK_VIM_REGISTERS; index += 1) {
            if (registers->all[index].first > first) registers->all[index].first -= size;
        }
    }
    registers->all[place].first = registers->used - size;
    BK_ASSERT(registers->all[place].first >= first || size == 0);
}

/// Lines and letters together are lines.
static void registers_append(
    bk_vim_registers *registers, uint32_t place, const bk_vim_register_text *text) {
    registers_to_end(registers, place);
    bk_vim_register *own = &registers->all[place];
    const bool is_lines = own->kind == BK_VIM_LINES || text->kind == BK_VIM_LINES;
    uint8_t *to = registers->bytes + own->first;
    uint32_t size = own->size;
    BK_ASSERT(registers->room - registers->used >= text->text.size + BREAKS_ADDED);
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
    if (is_lines) {
        own->kind = BK_VIM_LINES;
    } else if (text->kind == BK_VIM_BLOCK) {
        own->kind = BK_VIM_BLOCK;
    }
    if (text->width > own->width) own->width = text->width;
    own->size = size;
    registers->used = own->first + size;
    if (size == 0) own->first = 0;
    BK_ASSERT(registers->used <= registers->room);
}

/// Writes all of them, or none if there is no room.
static bool registers_write(bk_vim_registers *registers, const registers_targets *targets,
    const bk_vim_register_text *text) {
    const uint64_t more = ((uint64_t)text->text.size * targets->count) +
                          (targets->adds ? BREAKS_ADDED : 0U);
    BK_ASSERT(text->text.bytes != NULL || text->text.size == 0);
    if (!registers_fits(registers, targets, more)) return false;
    if (targets->shifts) registers_shift(registers);
    for (uint32_t index = targets->adds ? 1U : 0U; index < targets->count; index += 1) {
        registers_empty(registers, targets->places[index]);
    }
    for (uint32_t oldest = LETTERS_FIRST; oldest > DELETES_OLD_FIRST; oldest -= 1) {
        if (more <= registers->room - registers->used) break;
        if (registers_may_go(targets, oldest - 1U)) registers_empty(registers, oldest - 1U);
    }
    // The one that grows is the last, so that it is at the end the next time too.
    for (uint32_t index = targets->count; index > 0; index -= 1) {
        const uint32_t place = targets->places[index - 1U];
        if (index == 1 && targets->adds) {
            registers_append(registers, place, text);
        } else {
            registers_put(registers, place, text);
        }
    }
    BK_ASSERT(registers->used <= registers->room);
    return true;
}

static uint32_t registers_small(uint32_t name) {
    BK_ASSERT(name != 0);
    BK_ASSERT(name != '"');
    return name >= 'A' && name <= 'Z' ? name | 0x20U : name;
}

bool bk_vim_register_write(
    bk_vim_registers *registers, uint32_t name, const bk_vim_register_text *text) {
    const uint32_t place = registers_place(name == '"' ? '0' : name);
    BK_ASSERT(registers->bytes != NULL);
    if (place == BK_VIM_NOWHERE) return true;
    registers_targets targets = {.adds = name >= 'A' && name <= 'Z'};
    registers_target(&targets, place);
    if (!registers_write(registers, &targets, text)) return false;
    if (name == '"') registers->unnamed = '0';
    BK_ASSERT(targets.count == 1);
    return true;
}

bool bk_vim_register_yank(bk_vim_registers *registers, uint32_t name, uint32_t clipboards,
    const bk_vim_register_text *text) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(registers->bytes != NULL);
    if (name == '_') return true;
    const uint32_t own = name == 0 || name == '"' ? '0' : name;
    registers_targets targets = {.adds = own >= 'A' && own <= 'Z'};
    if (registers_place(own) == BK_VIM_NOWHERE) return true;
    registers_target(&targets, registers_place(own));
    if (name == 0) registers_target_clipboards(&targets, clipboards);
    if (!registers_write(registers, &targets, text)) return false;
    registers->unnamed = registers_small(own);
    return true;
}

bool bk_vim_register_delete(bk_vim_registers *registers, uint32_t name, uint32_t clipboards,
    const bk_vim_register_text *text, bool has_lines, bool is_big) {
    BK_ASSERT(registers->bytes != NULL);
    if (name == '_') return true;
    const bool is_named = name != 0 && name != '"' && registers_place(name) != BK_VIM_NOWHERE;
    const bool is_long = text->kind == BK_VIM_LINES || has_lines;
    registers_targets targets = {.shifts = is_long || is_big, .adds = name >= 'A' && name <= 'Z'};
    if (is_named) {
        uint32_t place = registers_place(name);
        // A digit is written first, and then it goes to the next one with the others.
        if (targets.shifts && place >= 1 && place < LETTERS_FIRST) place += 1;
        if (place != LETTERS_FIRST || bk_vim_is_alpha(name)) registers_target(&targets, place);
    }
    if (targets.shifts) registers_target(&targets, 1);
    if (!is_named && !is_long) registers_target(&targets, registers_place('-'));
    if (name == 0) registers_target_clipboards(&targets, clipboards);
    BK_ASSERT(targets.count > 0);
    if (!registers_write(registers, &targets, text)) return false;
    if (is_named) registers->unnamed = registers_small(name);
    if (targets.shifts) registers->unnamed = '1';
    if (!is_named && !is_long) registers->unnamed = '-';
    return true;
}
