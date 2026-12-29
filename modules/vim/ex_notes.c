// The commands of `:` about what the engine remembers: the registers, the marks and the options.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/memory.h"

#include "vim/changes.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/far_marks.h"
#include "vim/jumps.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/notation.h"
#include "vim/options.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"
#include "vim/values.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NOTES_FILE_BYTES 60U // Of a name in `:marks`, which has one line for each mark.

/// Whether a list is for all of them, or for this one too.
static bool ex_notes_lists(bk_vim_text argument, uint8_t name) {
    BK_ASSERT(name != 0);
    BK_ASSERT(argument.bytes != NULL || argument.size == 0);
    return argument.size == 0 || bk_vim_text_find(argument, 0, name) < argument.size;
}

static bool ex_notes_registers(bk_vim_window *window, bk_vim_text argument) {
    const struct blk_vim *vim = window->vim;
    const bk_vim_text names = BK_VIM_TEXT("\"0123456789abcdefghijklmnopqrstuvwxyz-.:/+*");
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, BK_VIM_TEXT("Type Name Content"));
    for (uint32_t index = 0; index < names.size && build.size < BK_VIM_LINE_BYTES; index += 1) {
        const uint8_t name = names.bytes[index];
        bk_vim_register_text text = bk_vim_value_register(vim, name);
        BK_ASSERT(text.kind <= BK_VIM_BLOCK);
        if (name == '.') text.text = bk_vim_raw_unmarked(&window->vim->scratch, text.text);
        if (text.text.size == 0 || !ex_notes_lists(argument, name)) continue;
        bk_vim_build_add(&build, BK_VIM_TEXT("\n  "));
        const uint8_t kind = text.kind == BK_VIM_CHARS   ? 'c'
                             : text.kind == BK_VIM_LINES ? 'l'
                                                         : 'b';
        bk_vim_build_fill(&build, kind, 1);
        bk_vim_build_add(&build, BK_VIM_TEXT("  \""));
        bk_vim_build_fill(&build, name, 1);
        bk_vim_build_fill(&build, ' ', 3);
        for (uint32_t at = 0; at < text.text.size && build.size < BK_VIM_LINE_BYTES; at += 1) {
            const uint8_t byte = text.text.bytes[at];
            if (byte < 0x20U) bk_vim_build_fill(&build, '^', 1);
            bk_vim_build_fill(&build, byte < 0x20U ? (uint8_t)(byte + '@') : byte, 1);
        }
    }
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
    BK_ASSERT(window->message_level == BK_VIM_SAYS);
    return true;
}

void bk_vim_ex_number(bk_vim_build *build, uint32_t number, uint32_t columns) {
    uint32_t digits = 1;
    for (uint32_t left = number; left >= 10U; left /= 10U) digits += 1;
    BK_ASSERT(columns > 0);
    BK_ASSERT(digits <= 10U);
    if (digits < columns) bk_vim_build_fill(build, ' ', columns - digits);
    bk_vim_build_number(build, number, 10);
}

/// The end of the name of a file, which says more than its start.
static void ex_notes_file(bk_vim_build *build, bk_vim_text name) {
    uint32_t from = name.size > NOTES_FILE_BYTES ? name.size - NOTES_FILE_BYTES : 0U;
    BK_ASSERT(name.size <= BK_VIM_FILE_BYTES);
    if (name.size == 0) bk_vim_build_add(build, BK_VIM_TEXT("[No Name]"));
    if (from > 0) bk_vim_build_fill(build, '<', 1);
    while (from < name.size && (name.bytes[from] & 0xC0U) == 0x80U) from += 1;
    bk_vim_build_add(build, bk_vim_text_part(name, from, name.size));
    BK_ASSERT(build->size > 0 || build->scratch->is_full);
}

/// Where a mark is: in this document, or in the file of `far`.
static bool ex_notes_find(const bk_vim_window *window, uint8_t name, bk_vim_far_place *far) {
    const uint32_t place = bk_vim_letter_mark(window, name);
    BK_ASSERT(name != 0);
    BK_ASSERT(far->file.bytes == NULL);
    if (place == BK_VIM_NOWHERE) return bk_vim_far_is(name) && bk_vim_far_find(window, name, far);
    const bk_vim_place at = bk_vim_place_of(window, place);
    far->row = at.row;
    far->column = at.column;
    return true;
}

static bool ex_notes_marks(bk_vim_window *window, bk_vim_text argument) {
    const bk_vim_text names = BK_VIM_TEXT(
        "'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ\"[]^.<>");
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, BK_VIM_TEXT("mark line  col file/text"));
    for (uint32_t index = 0; index < names.size && build.size < BK_VIM_LINE_BYTES; index += 1) {
        const uint8_t name = names.bytes[index];
        bk_vim_far_place at = {0};
        if (!ex_notes_lists(argument, name) || !ex_notes_find(window, name, &at)) continue;
        bk_vim_build_add(&build, BK_VIM_TEXT("\n "));
        bk_vim_build_fill(&build, name, 1);
        bk_vim_build_fill(&build, ' ', 1);
        bk_vim_ex_number(&build, at.row + 1U, 6);
        bk_vim_build_fill(&build, ' ', 1);
        bk_vim_ex_number(&build, at.column, 4);
        bk_vim_build_fill(&build, ' ', 1);
        const bool is_here = bk_vim_letter_mark(window, name) != BK_VIM_NOWHERE;
        if (is_here) {
            bk_vim_build_add(&build, bk_vim_text_trim_start(bk_vim_line_head(window, at.row)));
        }
        if (!is_here) ex_notes_file(&build, at.file);
    }
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
    BK_ASSERT(window->message_level == BK_VIM_SAYS);
    return true;
}

static void ex_notes_forget(bk_vim_window *window, uint8_t name) {
    bk_vim_buffer *buffer = window->buffer;
    const bk_vim_text specials = BK_VIM_TEXT("[].^\"");
    BK_ASSERT(buffer != NULL);
    if (bk_vim_far_is(name)) {
        bk_vim_far_forget(window->vim, name);
        return;
    }
    if (name >= 'a' && name <= 'z') {
        bk_vim_mark_clear(window, &buffer->marks[name - 'a']);
        return;
    }
    if (name == '<' || name == '>') buffer->visual.is_set = false;
    const uint32_t place = bk_vim_text_find(specials, 0, name);
    if (place == specials.size) return;
    // They are in the order of `bk_vim_special`.
    BK_ASSERT(place <= (uint32_t)BK_VIM_MARK_QUOTE);
    bk_vim_mark_clear(window, &buffer->specials[place]);
}

/// How many letters of `names` are of the next mark, or of some in a row as `a-c`, whose last one
/// goes to `last`. Zero if they are none that can be deleted.
static uint32_t ex_notes_run(bk_vim_text names, uint32_t at, uint8_t *last) {
    const bk_vim_text others = BK_VIM_TEXT(" \"^.[]<>:");
    BK_ASSERT(at < names.size);
    const uint8_t first = names.bytes[at];
    *last = first;
    const bool is_small = first >= 'a' && first <= 'z';
    const bool is_digit = bk_vim_is_digit(first);
    if (!bk_vim_is_alpha(first) && !is_digit) {
        return bk_vim_text_find(others, 0, first) < others.size ? 1U : 0U;
    }
    if (at + 1U == names.size || names.bytes[at + 1U] != '-') return 1;
    if (at + 2U == names.size) return 0;
    *last = names.bytes[at + 2U];
    const uint8_t most = is_small ? 'z' : is_digit ? '9' : 'Z';
    BK_ASSERT(first <= most);
    return *last >= first && *last <= most ? 3U : 0U;
}

/// `:delmarks a-c x`.
static bool ex_notes_forget_all(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_text names = command->has_bang ? BK_VIM_TEXT("a-z") : command->argument;
    BK_ASSERT(command->id == BK_VIM_EX_FORGET_MARKS);
    if (command->has_bang && command->argument.size > 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E474: Invalid argument"), (bk_vim_text){0});
        return false;
    }
    if (names.size == 0) {
        bk_vim_fail(window, BK_VIM_TEXT("E471: Argument required"), (bk_vim_text){0});
        return false;
    }
    uint32_t at = 0;
    while (at < names.size) {
        uint8_t last = 0;
        const uint32_t size = ex_notes_run(names, at, &last);
        if (size == 0) {
            bk_vim_fail(window, BK_VIM_TEXT("E475: Invalid argument: "),
                bk_vim_text_part(names, at, names.size));
            return false;
        }
        for (uint32_t name = names.bytes[at]; name <= last; name += 1) {
            ex_notes_forget(window, (uint8_t)name);
        }
        at += size;
    }
    BK_ASSERT(at == names.size);
    return true;
}

static bool ex_notes_mark(bk_vim_window *window, const bk_vim_ex_command *command) {
    BK_ASSERT(command->id == BK_VIM_EX_MARK);
    if (command->argument.size != 1U) {
        bk_vim_fail(window, BK_VIM_TEXT("E471: Argument required"), (bk_vim_text){0});
        return false;
    }
    const uint32_t row = command->range.last;
    const uint32_t place = bk_vim_line_start(window, row) + bk_vim_first_column(window, row);
    BK_ASSERT(place <= bk_vim_size(window));
    window->wants_again = true; // As in Vim, which goes to the line and comes back.
    if (bk_vim_letter_mark_set(window, command->argument.bytes[0], place)) return true;
    bk_vim_fail(window, BK_VIM_TEXT("E191: Argument must be a letter or forward/backward quote"),
        (bk_vim_text){0});
    return false;
}

static bool ex_notes_not_expression(bk_vim_window *window, bk_vim_text text) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    bk_vim_fail(window, BK_VIM_TEXT("E15: Invalid expression: "), text);
    return false;
}

/// Where a `:let` keeps the leader of the mappings that come later, or NULL if it is of something
/// else. `*size` is what the name takes.
static uint8_t *ex_notes_leader(struct blk_vim *vim, bk_vim_text argument, uint32_t *size) {
    const uint32_t from = bk_vim_text_starts(argument, BK_VIM_TEXT("g:")) ? 2U : 0U;
    uint32_t end = from;
    while (end < argument.size && bk_vim_is_alpha(argument.bytes[end])) end += 1;
    const bk_vim_text name = bk_vim_text_part(argument, from, end);
    BK_ASSERT(end <= argument.size);
    *size = end;
    if (bk_vim_text_is(name, BK_VIM_TEXT("mapleader"))) return vim->options.leader;
    if (bk_vim_text_is(name, BK_VIM_TEXT("maplocalleader"))) return vim->options.local_leader;
    return NULL;
}

/// `:let mapleader = " "`. `rest` is what comes after the name.
static bool ex_notes_let_leader(
    bk_vim_window *window, uint8_t *leader, bk_vim_text argument, bk_vim_text rest) {
    bk_vim_text value = {0};
    BK_ASSERT(leader != NULL);
    BK_ASSERT(rest.size <= argument.size);
    if (!bk_vim_text_starts(rest, BK_VIM_TEXT("="))) {
        return ex_notes_not_expression(window, argument);
    }
    rest = bk_vim_text_trim(bk_vim_text_part(rest, 1, rest.size));
    if (!bk_vim_value_read(window, rest, NULL, &value)) return false;
    if (window->vim->scratch.is_full) return false;
    if (value.size >= BK_VIM_NAME_BYTES) {
        bk_vim_fail(window, BK_VIM_TEXT("E474: Invalid argument: "), argument);
        return false;
    }
    bk_memory_zero(leader, BK_VIM_NAME_BYTES);
    if (value.size > 0) bk_memory_copy(leader, value.bytes, value.size);
    return true;
}

/// `:let @a = 'x'`, and `:let @a .= 'x'`.
static bool ex_notes_let(bk_vim_window *window, bk_vim_text argument) {
    struct blk_vim *vim = window->vim;
    uint32_t name_size = 0;
    BK_ASSERT(vim != NULL);
    uint8_t *leader = ex_notes_leader(vim, argument, &name_size);
    if (leader != NULL) {
        const bk_vim_text after = bk_vim_text_part(argument, name_size, argument.size);
        return ex_notes_let_leader(window, leader, argument, bk_vim_text_trim_start(after));
    }
    if (argument.size < 2 || argument.bytes[0] != '@') {
        return ex_notes_not_expression(window, argument);
    }
    const uint8_t name = argument.bytes[1];
    bk_vim_text rest = bk_vim_text_trim_start(bk_vim_text_part(argument, 2, argument.size));
    const bool adds = bk_vim_text_starts(rest, BK_VIM_TEXT(".="));
    if (!adds && !bk_vim_text_starts(rest, BK_VIM_TEXT("="))) {
        return ex_notes_not_expression(window, argument);
    }
    rest = bk_vim_text_trim(bk_vim_text_part(rest, adds ? 2U : 1U, rest.size));
    bk_vim_text value = {0};
    if (!bk_vim_value_read(window, rest, NULL, &value)) return false;
    if (name == '/') {
        vim->search.offset = (bk_vim_search_offset){0};
        return bk_vim_search_keep(window, value, vim->search.is_forward);
    }
    if (!bk_vim_register_is_writable(name)) return false;
    if (adds) {
        const bk_vim_register_text old = bk_vim_value_register(vim, name);
        bk_vim_build build = bk_vim_build_open(&vim->scratch);
        bk_vim_build_add(&build, old.text);
        bk_vim_build_add(&build, value);
        value = bk_vim_build_text(&build);
    }
    if (vim->scratch.is_full) return false;
    const bool has_break = value.size > 0 && value.bytes[value.size - 1U] == '\n';
    const bk_vim_register_text text = {
        .text = value, .kind = has_break ? BK_VIM_LINES : BK_VIM_CHARS};
    BK_ASSERT(name != 0);
    if (!bk_vim_register_write(&vim->registers, name, &text)) {
        vim->scratch.is_full = true;
        return false;
    }
    BK_ASSERT(vim->registers.used <= vim->registers.room);
    return true;
}

static bool ex_notes_lines(bk_vim_window *window, const bk_vim_ex_range *range) {
    const uint32_t rows = bk_vim_rows(window);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(range->last < rows);
    BK_ASSERT(range->given <= 2);
    bk_vim_build_number(&build, range->given == 0 ? rows : range->last + 1U, 10);
    bk_vim_ex_say(window, bk_vim_build_text(&build));
    return true;
}

bool bk_vim_ex_state(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_ex_id id = command->id;
    const bk_vim_text argument = command->argument;
    BK_ASSERT(id >= BK_VIM_EX_NO_HIGHLIGHT);
    BK_ASSERT(id <= BK_VIM_EX_LINES);
    if (id == BK_VIM_EX_NO_HIGHLIGHT) {
        if (!bk_vim_ex_nothing(window, argument)) return false;
        window->vim->search.is_shown = false;
        bk_vim_search_tell(window);
        return true;
    }
    if (id <= BK_VIM_EX_SET_GLOBAL) {
        const bk_vim_option_scope scope = id == BK_VIM_EX_SET         ? BK_VIM_SCOPE_BOTH
                                          : id == BK_VIM_EX_SET_LOCAL ? BK_VIM_SCOPE_LOCAL
                                                                      : BK_VIM_SCOPE_GLOBAL;
        return bk_vim_options_set(window, argument, scope);
    }
    if (id == BK_VIM_EX_REGISTERS) return ex_notes_registers(window, argument);
    if (id == BK_VIM_EX_MARKS) return ex_notes_marks(window, argument);
    if (id == BK_VIM_EX_FORGET_MARKS) return ex_notes_forget_all(window, command);
    if (id == BK_VIM_EX_MARK) return ex_notes_mark(window, command);
    if (id == BK_VIM_EX_CHANGES) {
        if (!bk_vim_ex_nothing(window, argument)) return false;
        bk_vim_changes_say(window);
        return true;
    }
    if (id == BK_VIM_EX_LET) return ex_notes_let(window, argument);
    return ex_notes_lines(window, &command->range);
}
