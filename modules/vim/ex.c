#define BLK_UNSTABLE
#include "vim/ex.h"

#include "base/assert.h"
#include "base/memory.h"

#include "blinky_vim.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex_parts.h"
#include "vim/insert.h"
#include "vim/jumps.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/line.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"
#include "vim/values.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TAKES_BAR 1U  // The rest of the line is its argument, also after a `|`.
#define TAKES_ALL 2U  // Without a range, it is for all the lines.
#define TAKES_RAW 4U  // Its argument keeps the blanks at its end.
#define TAKES_FOLD 8U // A line of a closed fold is all of it, also if it is the only one.
#define NO_ROWS 16U   // A range before it is an error, also the one that `:` writes from an area.
#define NO_BANG 32U   // And so is a `!`.
#define TAKES_NUMBER 64U // What is before it is no line, but a window, a text or a tab.
#define ALONE (NO_ROWS | NO_BANG)

#define USUAL ((uint8_t)BK_VIM_MAP_USUAL)
#define NORMAL ((uint8_t)BK_VIM_MAP_NORMAL)
#define VISUAL ((uint8_t)BK_VIM_MAP_VISUAL)
#define OPERATOR ((uint8_t)BK_VIM_MAP_OPERATOR)
#define INSERT ((uint8_t)BK_VIM_MAP_INSERT)
#define LINE ((uint8_t)BK_VIM_MAP_LINE)

typedef struct ex_known {
    char name[14];
    uint8_t least; // How many letters are enough.
    uint8_t id;
    uint8_t flags;
    uint8_t modes; // Of a mapping.
} ex_known;

/// In the order in which Vim looks for a name that is not complete.
static const ex_known ex_table[] = {
    {"substitute", 1, BK_VIM_EX_SUBSTITUTE, TAKES_RAW | TAKES_FOLD, 0},
    {"&", 1, BK_VIM_EX_SAME, TAKES_FOLD | NO_BANG, 0},
    {"&&", 2, BK_VIM_EX_SAME_FLAGS, TAKES_FOLD, 0},
    {"~", 1, BK_VIM_EX_SAME_TEXT, TAKES_FOLD | NO_BANG, 0},
    {"global", 1, BK_VIM_EX_GLOBAL, TAKES_BAR | TAKES_ALL | TAKES_RAW | TAKES_FOLD, 0},
    {"vglobal", 1, BK_VIM_EX_GLOBAL, TAKES_BAR | TAKES_ALL | TAKES_RAW | TAKES_FOLD | NO_BANG, 0},
    {"sort", 3, BK_VIM_EX_SORT, TAKES_ALL | TAKES_FOLD, 0},
    {"retab", 3, BK_VIM_EX_RETAB, TAKES_ALL | TAKES_FOLD, 0},
    {"put", 2, BK_VIM_EX_PUT, TAKES_FOLD, 0}, {"iput", 2, BK_VIM_EX_PUT_INDENTED, TAKES_FOLD, 0},
    {"delete", 1, BK_VIM_EX_DELETE, TAKES_FOLD | NO_BANG, 0},
    {"yank", 1, BK_VIM_EX_YANK, TAKES_FOLD | NO_BANG, 0},
    {"join", 1, BK_VIM_EX_JOIN, TAKES_FOLD, 0},
    {"move", 1, BK_VIM_EX_MOVE, TAKES_FOLD | NO_BANG, 0},
    {"copy", 2, BK_VIM_EX_COPY, TAKES_FOLD | NO_BANG, 0},
    {"t", 1, BK_VIM_EX_COPY, TAKES_FOLD | NO_BANG, 0},
    {">", 1, BK_VIM_EX_RIGHT, TAKES_FOLD | NO_BANG, 0},
    {"<", 1, BK_VIM_EX_LEFT, TAKES_FOLD | NO_BANG, 0}, {"undo", 1, BK_VIM_EX_UNDO, TAKES_NUMBER, 0},
    {"redo", 3, BK_VIM_EX_REDO, ALONE, 0}, {"earlier", 2, BK_VIM_EX_EARLIER, ALONE, 0},
    {"later", 3, BK_VIM_EX_LATER, ALONE, 0}, {"nohlsearch", 3, BK_VIM_EX_NO_HIGHLIGHT, ALONE, 0},
    {"set", 2, BK_VIM_EX_SET, NO_ROWS, 0}, {"setlocal", 4, BK_VIM_EX_SET_LOCAL, NO_ROWS, 0},
    {"setglobal", 4, BK_VIM_EX_SET_GLOBAL, NO_ROWS, 0},
    {"registers", 3, BK_VIM_EX_REGISTERS, ALONE, 0}, {"display", 2, BK_VIM_EX_REGISTERS, ALONE, 0},
    {"changes", 7, BK_VIM_EX_CHANGES, ALONE, 0}, {"marks", 5, BK_VIM_EX_MARKS, ALONE, 0},
    {"delmarks", 4, BK_VIM_EX_FORGET_MARKS, NO_ROWS, 0}, {"mark", 2, BK_VIM_EX_MARK, NO_BANG, 0},
    {"k", 1, BK_VIM_EX_MARK, NO_BANG, 0}, {"normal", 4, BK_VIM_EX_NORMAL, TAKES_BAR | TAKES_RAW, 0},
    {"let", 3, BK_VIM_EX_LET, ALONE, 0}, {"print", 1, BK_VIM_EX_PRINT, TAKES_FOLD | NO_BANG, 0},
    {"number", 2, BK_VIM_EX_NUMBER, TAKES_FOLD | NO_BANG, 0},
    {"#", 1, BK_VIM_EX_NUMBER, TAKES_FOLD | NO_BANG, 0}, {"=", 1, BK_VIM_EX_LINES, NO_BANG, 0},
    {"map", 3, BK_VIM_EX_MAP, NO_ROWS, USUAL}, {"nmap", 2, BK_VIM_EX_MAP, ALONE, NORMAL},
    {"vmap", 2, BK_VIM_EX_MAP, ALONE, VISUAL}, {"xmap", 2, BK_VIM_EX_MAP, ALONE, VISUAL},
    {"omap", 2, BK_VIM_EX_MAP, ALONE, OPERATOR}, {"imap", 2, BK_VIM_EX_MAP, ALONE, INSERT},
    {"cmap", 2, BK_VIM_EX_MAP, ALONE, LINE}, {"noremap", 2, BK_VIM_EX_MAP_ONCE, NO_ROWS, USUAL},
    {"nnoremap", 2, BK_VIM_EX_MAP_ONCE, ALONE, NORMAL},
    {"vnoremap", 2, BK_VIM_EX_MAP_ONCE, ALONE, VISUAL},
    {"xnoremap", 2, BK_VIM_EX_MAP_ONCE, ALONE, VISUAL},
    {"onoremap", 3, BK_VIM_EX_MAP_ONCE, ALONE, OPERATOR},
    {"inoremap", 3, BK_VIM_EX_MAP_ONCE, ALONE, INSERT},
    {"cnoremap", 3, BK_VIM_EX_MAP_ONCE, ALONE, LINE}, {"unmap", 3, BK_VIM_EX_UNMAP, NO_ROWS, USUAL},
    {"nunmap", 3, BK_VIM_EX_UNMAP, ALONE, NORMAL}, {"vunmap", 2, BK_VIM_EX_UNMAP, ALONE, VISUAL},
    {"xunmap", 2, BK_VIM_EX_UNMAP, ALONE, VISUAL}, {"ounmap", 2, BK_VIM_EX_UNMAP, ALONE, OPERATOR},
    {"iunmap", 2, BK_VIM_EX_UNMAP, ALONE, INSERT}, {"cunmap", 2, BK_VIM_EX_UNMAP, ALONE, LINE},
    {"mapclear", 4, BK_VIM_EX_MAP_CLEAR, NO_ROWS, USUAL},
    {"nmapclear", 5, BK_VIM_EX_MAP_CLEAR, ALONE, NORMAL},
    {"vmapclear", 5, BK_VIM_EX_MAP_CLEAR, ALONE, VISUAL},
    {"xmapclear", 5, BK_VIM_EX_MAP_CLEAR, ALONE, VISUAL},
    {"omapclear", 5, BK_VIM_EX_MAP_CLEAR, ALONE, OPERATOR},
    {"imapclear", 5, BK_VIM_EX_MAP_CLEAR, ALONE, INSERT},
    {"cmapclear", 5, BK_VIM_EX_MAP_CLEAR, ALONE, LINE},
    // The ones that only the app can do.
    {"write", 1, BK_VIM_EX_APP, TAKES_ALL | TAKES_FOLD, 0}, {"wall", 2, BK_VIM_EX_APP, NO_ROWS, 0},
    {"update", 2, BK_VIM_EX_APP, TAKES_FOLD, 0}, {"quit", 1, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"wq", 2, BK_VIM_EX_APP, TAKES_FOLD, 0}, {"xit", 1, BK_VIM_EX_APP, TAKES_FOLD, 0},
    {"exit", 3, BK_VIM_EX_APP, TAKES_FOLD, 0}, {"qall", 2, BK_VIM_EX_APP, NO_ROWS, 0},
    {"quitall", 5, BK_VIM_EX_APP, NO_ROWS, 0}, {"wqall", 3, BK_VIM_EX_APP, NO_ROWS, 0},
    {"xall", 2, BK_VIM_EX_APP, NO_ROWS, 0}, {"edit", 1, BK_VIM_EX_APP, NO_ROWS, 0},
    {"enew", 3, BK_VIM_EX_APP, NO_ROWS, 0}, {"buffer", 1, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"bnext", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0}, {"bprevious", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"bNext", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0}, {"bdelete", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"only", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0}, {"split", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"vsplit", 2, BK_VIM_EX_APP, TAKES_NUMBER, 0}, {"new", 3, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"vnew", 3, BK_VIM_EX_APP, TAKES_NUMBER, 0}, {"tabedit", 4, BK_VIM_EX_APP, TAKES_NUMBER, 0},
    {"tabnew", 6, BK_VIM_EX_APP, TAKES_NUMBER, 0}, {"colorscheme", 4, BK_VIM_EX_APP, ALONE, 0},
    {"help", 1, BK_VIM_EX_APP, NO_ROWS, 0}, {"Open", 1, BK_VIM_EX_APP, ALONE, 0}};

#define TABLE_COUNT ((uint32_t)(sizeof(ex_table) / sizeof(ex_table[0])))

static bk_vim_text ex_name(const ex_known *known) {
    uint32_t size = 0;
    BK_ASSERT(known->name[0] != 0);
    while (known->name[size] != 0) size += 1;
    BK_ASSERT(size < sizeof(known->name));
    return (bk_vim_text){.bytes = (const uint8_t *)known->name, .size = size};
}

/// The command of a name, which may lack its end. The ones of the app are first, so it may have
/// its own `:w`.
static bool ex_find(const struct blk_vim *vim, bk_vim_text name, bk_vim_ex_command *command) {
    BK_ASSERT(name.size > 0);
    for (uint32_t index = 0; index < vim->commands_count; index += 1) {
        const bk_vim_command *own = &vim->commands[index];
        const bk_vim_text all = {.bytes = own->name, .size = own->name_bytes};
        if (name.size < own->name_min || !bk_vim_text_starts(all, name)) continue;
        command->id = BK_VIM_EX_APP;
        command->name = all;
        command->modes = own->flags;
        command->is_defined = true;
        return true;
    }
    const ex_known *found = NULL;
    for (uint32_t index = 0; index < TABLE_COUNT; index += 1) {
        const ex_known *known = &ex_table[index];
        // Most of them, and this goes for each line of a `:g`.
        if ((uint8_t)known->name[0] != name.bytes[0]) continue;
        const bk_vim_text all = ex_name(known);
        const bool is_exact = bk_vim_text_is(all, name);
        const bool may_be = found == NULL && name.size >= known->least &&
                            bk_vim_text_starts(all, name);
        if (is_exact || may_be) found = known;
        if (is_exact) break;
    }
    if (found == NULL) return false;
    command->id = (bk_vim_ex_id)found->id;
    command->name = ex_name(found);
    command->flags = found->flags;
    command->modes = found->modes;
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    return true;
}

void bk_vim_ex_go(bk_vim_window *window, uint32_t row) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t there = row < last ? row : last;
    BK_ASSERT(there <= last);
    window->cursor = bk_vim_byte_on_letter(
        window, (bk_vim_place){.row = there, .column = bk_vim_first_column(window, there)});
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

uint32_t bk_vim_ex_want(bk_vim_window *window) {
    const bk_vim_command_line *line = &window->line;
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (line->has_area && window->cursor == line->origin) return window->want;
    return bk_vim_want(window);
}

/// Only some lines, without a command: the cursor goes to the last one. It is no jump, but with a
/// `|` after them it is `:p`, which is one.
static void ex_jump(bk_vim_window *window, uint32_t row, bool is_shown) {
    const uint32_t last = bk_vim_row_last(window);
    const uint32_t there = row < last ? row : last;
    BK_ASSERT(there <= last);
    const uint32_t want = bk_vim_ex_want(window);
    if (is_shown) bk_vim_jump_add(window, window->cursor);
    window->cursor = bk_vim_line_start(window, there) + bk_vim_line_column(window, there, want);
    if (window->vim->options.starts_line) window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
}

/// A mapping may have a `|` after a CTRL-V too.
static bool ex_is_mapping(const bk_vim_ex_command *command) {
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    BK_ASSERT(command->id <= BK_VIM_EX_MAP_CLEAR);
    return command->id >= BK_VIM_EX_MAP && command->id <= BK_VIM_EX_UNMAP;
}

/// Whether a `"` starts a comment after a command. In the others it is a part of what they take.
static bool ex_has_notes(const bk_vim_ex_command *command) {
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    BK_ASSERT(command->name.size > 0);
    if (command->is_defined || ex_is_mapping(command)) return false;
    if (command->id == BK_VIM_EX_REGISTERS || command->id == BK_VIM_EX_LET) return false;
    return !bk_vim_text_is(command->name, BK_VIM_TEXT("help"));
}

/// The place after what goes together from one of an argument on, and keeps all of its letters: a
/// pattern of `:sort`. The same place if nothing does.
static uint32_t ex_argument_whole(
    const bk_vim_window *window, const bk_vim_ex_command *command, bk_vim_text text, uint32_t at) {
    BK_ASSERT(at < text.size);
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    const uint8_t sign = text.bytes[at];
    uint32_t end = at;
    if (command->id == BK_VIM_EX_SORT && bk_vim_sort_is_sign(sign)) {
        (void)bk_vim_ex_pattern(window, text, &end);
    }
    return end;
}

/// The place after a letter of an argument, or after all of what goes together from it on, as a
/// sign that something before it makes a letter.
static uint32_t ex_argument_step(
    const bk_vim_ex_reader *reader, const bk_vim_ex_command *command, uint32_t at, uint8_t note) {
    const bk_vim_text text = reader->text;
    BK_ASSERT(at < text.size);
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    const uint32_t end = ex_argument_whole(reader->window, command, text, at);
    if (end > at) return end;
    const uint8_t sign = text.bytes[at];
    const uint8_t next = at + 1U < text.size ? text.bytes[at + 1U] : 0;
    if (sign == '\\' && (next == '|' || next == note)) return at + 2U;
    return at + (sign == 0x16U && next != 0 && ex_is_mapping(command) ? 2U : 1U);
}

/// Where the argument ends: at a `|` or at a comment, without a backslash before. The ones of the
/// patterns and of the text of `:s` and `:sort` are of them.
static uint32_t ex_argument_end(const bk_vim_ex_reader *reader, const bk_vim_ex_command *command) {
    const bk_vim_text text = reader->text;
    uint32_t at = reader->at;
    BK_ASSERT(at <= text.size);
    if (command->id != BK_VIM_EX_APP && (command->flags & TAKES_BAR) != 0) return text.size;
    if (command->id == BK_VIM_EX_LET) return bk_vim_value_end(text, at);
    if (command->id == BK_VIM_EX_SUBSTITUTE) {
        while (bk_vim_is_blank_at(text, at)) at += 1;
        uint8_t sign = at < text.size ? text.bytes[at] : '|';
        const bool is_last = sign == '\\' && at + 1U < text.size; // As `:s\\/x/`.
        const bool is_sign = !bk_vim_is_alpha(sign) && !bk_vim_is_digit(sign) && sign != '"' &&
                             sign != '|' && sign != '\\' && sign < 0x80U;
        if (is_last) sign = text.bytes[at + 1U];
        if (is_sign || (is_last && (sign == '/' || sign == '?' || sign == '&'))) {
            if (is_last) at += 2U;
            if (is_sign) (void)bk_vim_ex_pattern(reader->window, text, &at);
            // The second sign is also the first one of the text.
            if (at < text.size && at > 0 && text.bytes[at - 1U] == sign) {
                at -= 1;
                (void)bk_vim_ex_between(text, &at);
            }
        }
    }
    const uint8_t note = ex_has_notes(command) ? '"' : '|';
    while (at < text.size && text.bytes[at] != '|' && text.bytes[at] != note) {
        at = ex_argument_step(reader, command, at, note);
    }
    BK_ASSERT(at <= text.size);
    return at;
}

/// Without the blanks around it, but for the ones at its end that are of it: they are keys of a
/// mapping, and one with a backslash is of the value of an option.
static bk_vim_text ex_argument_trim(const bk_vim_ex_command *command, bk_vim_text written) {
    const bool is_mapping = command->id == BK_VIM_EX_MAP || command->id == BK_VIM_EX_MAP_ONCE;
    const bool is_option = command->id == BK_VIM_EX_SET || command->id == BK_VIM_EX_SET_LOCAL ||
                           command->id == BK_VIM_EX_SET_GLOBAL;
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    if (is_mapping) return bk_vim_text_trim_start(written);
    const bk_vim_text text = bk_vim_text_trim(written);
    uint32_t slashes = 0;
    while (is_option && slashes < text.size && text.bytes[text.size - 1U - slashes] == '\\') {
        slashes += 1;
    }
    BK_ASSERT(text.size <= written.size);
    return bk_vim_text_part(bk_vim_text_trim_start(written), 0, text.size + (slashes % 2U));
}

/// The argument without the backslashes, or the CTRL-V of a mapping, that a `|` and a `"` need.
static bk_vim_text ex_argument(
    bk_vim_window *window, const bk_vim_ex_command *command, bk_vim_text written) {
    BK_ASSERT(written.bytes != NULL || written.size == 0);
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    if (command->id != BK_VIM_EX_APP && (command->flags & TAKES_RAW) != 0) {
        return bk_vim_text_trim_start(written);
    }
    if (command->id == BK_VIM_EX_LET) return bk_vim_text_trim(written);
    const bool has_bar = command->id == BK_VIM_EX_APP || (command->flags & TAKES_BAR) == 0;
    const uint8_t note = ex_has_notes(command) ? '"' : '|';
    const bool has_sign = bk_vim_text_find(written, 0, '|') < written.size ||
                          bk_vim_text_find(written, 0, note) < written.size;
    if (!has_bar || !has_sign) return ex_argument_trim(command, written);
    const bk_vim_text text = ex_argument_trim(command, written);
    const bool is_mapping = ex_is_mapping(command);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint32_t whole = ex_argument_whole(window, command, text, at);
        if (whole > at) {
            bk_vim_build_add(&build, bk_vim_text_part(text, at, whole));
            at = whole - 1U;
            continue;
        }
        const uint8_t letter = text.bytes[at];
        const bool has_next = at + 1U < text.size;
        const uint8_t next = has_next ? text.bytes[at + 1U] : 0;
        const bool is_next = is_mapping && letter == 0x16U && has_next;
        const bool is_bar = (next == '|' && (letter == '\\' || is_next)) ||
                            (next == note && letter == '\\');
        if (!is_bar) bk_vim_build_fill(&build, letter, 1);
        if (!is_next) continue;
        at += 1; // It is of the CTRL-V, whatever it is.
        bk_vim_build_fill(&build, text.bytes[at], 1);
    }
    return bk_vim_build_text(&build);
}

/// Whether the number before a command is of a window, a text, a tab or a step, and not of a line.
static bool ex_takes_number(const bk_vim_ex_command *command) {
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    BK_ASSERT(command->name.size > 0);
    if (!command->is_defined) return (command->flags & TAKES_NUMBER) != 0;
    for (uint32_t index = 0; index < TABLE_COUNT; index += 1) {
        const ex_known *known = &ex_table[index];
        if (!bk_vim_text_is(ex_name(known), command->name)) continue;
        return (known->flags & TAKES_NUMBER) != 0;
    }
    return false;
}

/// Whether a command may have the range and the `!` that go before its argument. If not, it says
/// so.
static bool ex_may_have(bk_vim_window *window, const bk_vim_ex_command *command) {
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    BK_ASSERT(!command->is_defined || command->id == BK_VIM_EX_APP);
    const bool is_defined = command->is_defined;
    const bool no_rows = is_defined ? (command->modes & BLK_VIM_COMMAND_RANGE) == 0
                                    : (command->flags & NO_ROWS) != 0;
    const bool no_bang = is_defined ? (command->modes & BLK_VIM_COMMAND_BANG) == 0
                                    : (command->flags & NO_BANG) != 0;
    // `'<,'>`, which `:` writes over an area. Also if the app has its own of that name, but for one
    // that says that it takes lines.
    if (command->range.has_place && (no_rows || !is_defined) && ex_takes_number(command)) {
        bk_vim_fail(window, BK_VIM_TEXT("E16: Invalid range"), (bk_vim_text){0});
        return false;
    }
    if (command->range.given > 0 && no_rows) {
        bk_vim_fail(window, BK_VIM_TEXT("E481: No range allowed"), (bk_vim_text){0});
        return false;
    }
    // A number is the step to go to, as in `:undo 3`, and that is not here.
    const uint32_t given = command->range.given;
    if (command->id == BK_VIM_EX_UNDO && given > 0) {
        const bk_vim_text says = given > 1 ? BK_VIM_TEXT("E16: Invalid range")
                                           : BK_VIM_TEXT("E488: Trailing characters");
        bk_vim_fail(window, says, (bk_vim_text){0});
        return false;
    }
    if (command->has_bang && no_bang) {
        bk_vim_fail(window, BK_VIM_TEXT("E477: No ! allowed"), (bk_vim_text){0});
        return false;
    }
    return true;
}

/// Whether something comes after a command: the rest of its line, another line of a `:g`, or keys.
/// The app may show another file, and it is done there.
static bool ex_has_more(const struct blk_vim *vim, const bk_vim_ex_command *command) {
    uint32_t around = vim->frames_count;
    BK_ASSERT(command->id == BK_VIM_EX_APP);
    BK_ASSERT(around <= BK_VIM_FRAMES_MAX);
    if (around > 0 && vim->frames[around - 1U].kind == BK_VIM_FRAME_LINE) around -= 1; // Its own.
    return command->has_rest || around > 0 || vim->typeahead.count > 0;
}

/// A command of the app.
static bool ex_ask(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_ex_range *range = &command->range;
    const bool waits = command->is_defined ? (command->modes & BLK_VIM_COMMAND_WAITS) != 0
                                           : ex_has_more(window->vim, command);
    BK_ASSERT(command->id == BK_VIM_EX_APP);
    BK_ASSERT(range->last <= bk_vim_row_last(window));
    if (command->is_defined && (command->modes & BLK_VIM_COMMAND_ARGUMENTS) == 0 &&
        !bk_vim_ex_nothing(window, command->argument)) {
        return false;
    }
    const bk_vim_event event = {.request = BLK_VIM_REQUEST_COMMAND,
        .flags = (command->has_bang ? BLK_VIM_EVENT_BANG : 0U) |
                 (range->given > 0 ? BLK_VIM_EVENT_HAS_RANGE : 0U) |
                 (command->line > 0 ? BLK_VIM_EVENT_HAS_COUNT : 0U) |
                 (command->has_column ? BLK_VIM_EVENT_HAS_COLUMN : 0U) |
                 (command->is_of_keys ? BLK_VIM_EVENT_OF_KEYS : 0U),
        .count = command->line,
        .column = command->column,
        .text_kind = BK_VIM_LINES,
        .start = bk_vim_line_start(window, range->first),
        .end = bk_vim_line_next(window, range->last),
        .line_first = range->first,
        .line_last = range->last};
    return bk_vim_request(window, &event, command->name, command->argument, waits);
}

bool bk_vim_ex_ask_for(bk_vim_window *window, bk_vim_text name, const bk_vim_ex_where *open) {
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    bk_vim_ex_command command = {.argument = open->file,
        .range = {.first = row, .last = row},
        .line = open->line,
        .column = open->column,
        .has_column = open->has_column,
        .is_of_keys = true};
    const bool is_known = ex_find(window->vim, name, &command);
    BK_ASSERT(is_known);
    BK_ASSERT(command.id == BK_VIM_EX_APP);
    return is_known && ex_ask(window, &command);
}

/// Before a command that changes the text or moves, the mode is Normal. An app may ask for one in
/// any mode. The area that a `:normal` of a `:g` left open is there for the next line.
static void ex_to_normal(bk_vim_window *window, bool keeps_area) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    if (window->mode == BK_VIM_COMMAND_LINE) bk_vim_line_cancel(window);
    if (window->mode == BK_VIM_INSERT || window->mode == BK_VIM_REPLACE) {
        bk_vim_insert_leave(window);
        bk_vim_change_again(window); // The insert was another step.
    }
    if (!keeps_area) bk_vim_visual_close(window);
    bk_vim_pending_clear(window);
}

static bool ex_do(bk_vim_window *window, const bk_vim_ex_command *command) {
    const bk_vim_ex_id id = command->id;
    BK_ASSERT(id > BK_VIM_EX_APP);
    BK_ASSERT(id <= BK_VIM_EX_MAP_CLEAR);
    const bool is_put = id == BK_VIM_EX_PUT || id == BK_VIM_EX_PUT_INDENTED;
    uint32_t reg = 0;
    if (is_put && !bk_vim_ex_put_opens(window, command, &reg)) return false;
    if (id < BK_VIM_EX_NO_HIGHLIGHT) {
        ex_to_normal(window, id == BK_VIM_EX_NORMAL && bk_vim_ex_in_global(window));
    }
    if (is_put) return bk_vim_ex_put(window, command, reg);
    if (id <= BK_VIM_EX_SAME_TEXT) return bk_vim_ex_substitute(window, command);
    if (id == BK_VIM_EX_GLOBAL) return bk_vim_ex_global(window, command);
    if (id == BK_VIM_EX_SORT) return bk_vim_ex_sort(window, command);
    if (id == BK_VIM_EX_RETAB) return bk_vim_ex_retab(window, command);
    if (id == BK_VIM_EX_NORMAL) return bk_vim_ex_normal(window, command);
    if (id < BK_VIM_EX_NO_HIGHLIGHT) return bk_vim_ex_edit_lines(window, command);
    if (id >= BK_VIM_EX_MAP) return bk_vim_ex_map(window, command);
    return bk_vim_ex_state(window, command);
}

/// The letters of the name. A sign is a name by itself.
/// Whether a name is `:s` and its flags, by the rule of Vim: `:sr` is, and `:srewind` is not.
static bool ex_is_again(bk_vim_text name) {
    uint8_t letters[5] = {0};
    BK_ASSERT(name.size >= 2);
    for (uint32_t at = 0; at < name.size && at < sizeof(letters); at += 1) {
        letters[at] = name.bytes[at];
    }
    const uint8_t third = letters[2];
    if (letters[0] != 's') return false;
    switch (letters[1]) {
    case 'g':
    case 'I':
        return true;
    case 'i':
        return third != 'm' && third != 'l' && third != 'g';
    case 'r':
        return third != 'e';
    case 'c':
        return third != 's' && third != 'r' &&
               (letters[3] == 0 || (letters[3] != 'i' && letters[4] != 'p'));
    default:
        return false;
    }
}

static bk_vim_text ex_read_name(bk_vim_ex_reader *reader) {
    const bk_vim_text text = reader->text;
    const uint32_t first = reader->at;
    BK_ASSERT(first <= text.size);
    while (reader->at < text.size && bk_vim_is_alpha(text.bytes[reader->at])) reader->at += 1;
    const uint8_t sign = first < text.size ? text.bytes[first] : '|';
    if (reader->at == first && sign != '|' && sign != '"') {
        const bk_vim_text rest = bk_vim_text_part(text, first, text.size);
        reader->at += bk_vim_text_starts(rest, BK_VIM_TEXT("&&")) ? 2U : 1U;
    }
    const uint32_t size = reader->at - first;
    BK_ASSERT(reader->at <= text.size);
    if (size < 2) return bk_vim_text_part(text, first, reader->at);
    // `:ka` is `:k a`, and `:sg` is `:s g`.
    const bk_vim_text name = bk_vim_text_part(text, first, reader->at);
    if ((size == 2 && name.bytes[0] == 'k') || ex_is_again(name)) {
        bk_vim_ex_command command = {.id = BK_VIM_EX_NONE};
        if (!ex_find(reader->window->vim, name, &command)) reader->at = first + 1U;
    }
    return bk_vim_text_part(text, first, reader->at);
}

/// Where the command after `:silent` and the others that go before one starts, or `at`. They
/// change nothing here but `:silent!`, which sets `is_quiet`. An app may have a command with one of
/// their names.
static uint32_t ex_modifier_end(
    const struct blk_vim *vim, bk_vim_text line, uint32_t at, bool *is_quiet) {
    static const struct {
        char name[13];
        uint8_t least;
    } modifiers[] = {{"silent", 3}, {"keepjumps", 5}, {"keeppatterns", 5}, {"lockmarks", 3},
        {"noautocmd", 3}, {"keepmarks", 3}};
    bk_vim_ex_command command = {.id = BK_VIM_EX_NONE};
    uint32_t end = at;
    BK_ASSERT(at <= line.size);
    while (end < line.size && bk_vim_is_alpha(line.bytes[end])) end += 1;
    const bk_vim_text name = bk_vim_text_part(line, at, end);
    if (name.size == 0 || ex_find(vim, name, &command)) return at;
    for (uint32_t index = 0; index < sizeof(modifiers) / sizeof(modifiers[0]); index += 1) {
        uint32_t size = 0;
        while (modifiers[index].name[size] != 0) size += 1;
        const bk_vim_text all = {.bytes = (const uint8_t *)modifiers[index].name, .size = size};
        BK_ASSERT(size < sizeof(modifiers[0].name));
        if (name.size < modifiers[index].least || !bk_vim_text_starts(all, name)) continue;
        const bool has_bang = index == 0 && end < line.size && line.bytes[end] == '!';
        if (has_bang) *is_quiet = true;
        return has_bang ? end + 1U : end;
    }
    return at;
}

/// The place after the blanks, the `:` and the ones that go before a command.
static uint32_t ex_skip(
    const struct blk_vim *vim, bk_vim_text line, uint32_t from, bool *is_quiet) {
    uint32_t at = from;
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    for (uint32_t first = BK_VIM_NOWHERE; at != first;) {
        while (at < line.size && (bk_vim_is_blank_at(line, at) || line.bytes[at] == ':')) at += 1;
        first = at;
        at = ex_modifier_end(vim, line, at, is_quiet);
    }
    BK_ASSERT(at >= from);
    return at;
}

/// Without what goes before the command. Empty if it is only a comment. `is_quiet` is set if there
/// is a `:silent!`, and stays as it is if there is none.
static bk_vim_text ex_trim(const struct blk_vim *vim, bk_vim_text line, bool *is_quiet) {
    uint32_t at = ex_skip(vim, line, 0, is_quiet);
    if (at < line.size && line.bytes[at] == '"') at = line.size;
    BK_ASSERT(at <= line.size);
    return bk_vim_text_part(line, at, line.size);
}

/// What looks like a range after the one that was read says nothing, as in `:'<,'>%d`: `skip_range`
/// of Vim. Whether there is something.
static bool ex_skip_range(bk_vim_ex_reader *reader) {
    const bk_vim_text signs = BK_VIM_TEXT(" \t0123456789.$%'/?-+,;\\");
    const bk_vim_text text = reader->text;
    BK_ASSERT(reader->at <= text.size);
    bk_vim_ex_blanks(reader);
    const uint32_t first = reader->at;
    while (reader->at < text.size) {
        const uint8_t sign = text.bytes[reader->at];
        const uint8_t next = reader->at + 1U < text.size ? text.bytes[reader->at + 1U] : 0;
        if (bk_vim_text_find(signs, 0, sign) == signs.size) break;
        if (sign == '\\' && next != '?' && next != '/' && next != '&') break;
        if (sign == '/' || sign == '?') {
            (void)bk_vim_ex_pattern(reader->window, text, &reader->at);
        } else {
            const bool is_two = (sign == '\\' || sign == '\'') && next != 0;
            reader->at += is_two ? 2U : 1U;
        }
    }
    BK_ASSERT(reader->at >= first);
    return reader->at > first;
}

/// One command of a line. `rest` is what comes after its `|`.
static bool ex_run_one(bk_vim_window *window, bk_vim_text line, bk_vim_text *rest) {
    bk_vim_ex_reader reader = {.window = window, .text = line};
    bk_vim_ex_command command = {.id = BK_VIM_EX_NONE};
    BK_ASSERT(line.size > 0);
    BK_ASSERT(rest->size == 0);
    if (!bk_vim_ex_range_read(&reader, &command.range)) return false;
    command.has_skipped = command.range.given > 0 && ex_skip_range(&reader);
    while (bk_vim_is_blank_at(line, reader.at) || bk_vim_ex_letter(&reader) == ':') reader.at += 1;
    const bk_vim_text name = ex_read_name(&reader);
    if (name.size == 0 && !command.has_skipped) {
        const bool has_more = bk_vim_ex_letter(&reader) == '|';
        *rest = bk_vim_text_part(line, has_more ? reader.at + 1U : line.size, line.size + 1U);
        // To the last one that was written, also in `:5,2`.
        const uint32_t row = command.range.is_turned ? command.range.first : command.range.last;
        // Only a line that ends there may go past the last one, and that is to the last one.
        const uint32_t most = bk_vim_row_last(window);
        if (has_more && (command.range.first > most || command.range.last > most)) {
            bk_vim_fail(window, BK_VIM_TEXT("E16: Invalid range"), (bk_vim_text){0});
            return false;
        }
        if (command.range.given > 0) ex_jump(window, row, has_more);
        return true;
    }
    if (name.size == 0 || !ex_find(window->vim, name, &command)) {
        bk_vim_fail(window, BK_VIM_TEXT("E492: Not an editor command: "), line);
        return false;
    }
    // In `:s!a!b!` it is the sign.
    if (bk_vim_ex_letter(&reader) == '!' && command.id != BK_VIM_EX_SUBSTITUTE) {
        command.has_bang = true;
        reader.at += 1;
    }
    if (!ex_may_have(window, &command)) return false;
    if (command.range.last > bk_vim_row_last(window)) {
        bk_vim_fail(window, BK_VIM_TEXT("E16: Invalid range"), (bk_vim_text){0});
        return false;
    }
    if (command.range.given == 0 && (command.flags & TAKES_ALL) != 0) {
        // The app writes the text whole.
        const bool is_app = command.id == BK_VIM_EX_APP;
        command.range = (bk_vim_ex_range){
            .last = is_app ? bk_vim_row_last(window) : bk_vim_row_last_written(window)};
    }
    bk_vim_ex_range_folds(window, &command.range, (command.flags & TAKES_FOLD) != 0);
    const uint32_t end = ex_argument_end(&reader, &command);
    command.argument = ex_argument(window, &command, bk_vim_text_part(line, reader.at, end));
    const bool has_more = end < line.size && line.bytes[end] == '|';
    command.has_rest = end < line.size;
    *rest = bk_vim_text_part(line, has_more ? end + 1U : line.size, line.size + 1U);
    if (command.id == BK_VIM_EX_APP) return ex_ask(window, &command);
    return ex_do(window, &command);
}

/// Who types `:` over an area has its range before `:silent` and the others too, and what comes
/// after them goes on with it: `:'<,'>silent! 1d` is `:silent! '<,'>1d`, and that is one line more.
static bk_vim_text ex_join_area(struct blk_vim *vim, bk_vim_text line) {
    const bk_vim_text area = BK_VIM_TEXT("'<,'>");
    BK_ASSERT(line.size > 0);
    if (!bk_vim_text_starts(line, area)) return line;
    const uint32_t at = ex_skip(vim, line, area.size, &vim->is_quiet);
    BK_ASSERT(at >= area.size);
    if (at == area.size) return line;
    // Alone they do nothing, and a range alone goes to its line.
    const bool is_alone = at == line.size || line.bytes[at] == '"';
    if (is_alone) return bk_vim_text_part(line, line.size, line.size);
    bk_vim_build build = bk_vim_build_open(&vim->scratch);
    bk_vim_build_add(&build, area);
    bk_vim_build_add(&build, bk_vim_text_part(line, at, line.size));
    return bk_vim_build_text(&build);
}

/// The same, with what goes before the command. After `:silent!`, and inside of what one runs, a
/// command that fails ends alone, and nobody around it hears of it.
static bool ex_run_next(bk_vim_window *window, bk_vim_text line, bk_vim_text *rest) {
    struct blk_vim *vim = window->vim;
    const bool was_quiet = vim->is_quiet;
    BK_ASSERT(rest->size == 0);
    vim->is_quiet = bk_vim_type_is_quiet(vim);
    const bk_vim_text own = ex_trim(vim, line, &vim->is_quiet);
    bool is_done = true;
    if (own.size > 0) {
        const bk_vim_text joined = ex_join_area(vim, own);
        is_done = !vim->scratch.is_full && (joined.size == 0 || ex_run_one(window, joined, rest));
        // The one that goes on is a part of `line`, for the room of the other one is given back.
        *rest = bk_vim_text_part(own, own.size - rest->size, own.size);
    }
    const bool is_quiet = vim->is_quiet;
    vim->is_quiet = was_quiet;
    BK_ASSERT(vim->frames_count <= BK_VIM_FRAMES_MAX);
    if (is_done || !is_quiet) return is_done;
    return bk_vim_room_refused(window) || !vim->scratch.is_full;
}

bool bk_vim_ex_open(bk_vim_window *window, bk_vim_text line) {
    struct blk_vim *vim = window->vim;
    // Its commands may change the line that they are in.
    bk_vim_frame frame = {
        .kind = BK_VIM_FRAME_LINE, .command = bk_vim_text_keep(&vim->scratch, line)};
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (!bk_vim_frame_push(window, &frame)) return false;
    // All of it is one step of undo.
    bk_vim_change_begin(window);
    vim->frames[vim->frames_count - 1U].change_depth = window->change_depth;
    return true;
}

bool bk_vim_ex_run(bk_vim_window *window, bk_vim_text line) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    if (bk_vim_text_find(line, 0, '|') < line.size) return bk_vim_ex_open(window, line);
    const bk_vim_text own = bk_vim_text_keep(&window->vim->scratch, line);
    bk_vim_text rest = {0};
    if (window->vim->scratch.is_full) return false;
    return ex_run_next(window, own, &rest);
}

/// Finds the command of a line that has only a name and an argument, and no other command after it.
/// The reader is left after the name.
static bool ex_find_simple(bk_vim_ex_reader *reader, bk_vim_ex_command *command) {
    const bk_vim_text own = reader->text;
    BK_ASSERT(reader->at == 0);
    BK_ASSERT(command->id == BK_VIM_EX_NONE);
    if (own.size == 0 || bk_vim_text_find(own, 0, '|') < own.size) return false;
    if (!bk_vim_is_alpha(own.bytes[0])) return false; // It has a range.
    return ex_find(reader->window->vim, ex_read_name(reader), command);
}

/// Reads a command of only a name and an argument, which are the ones that go at once.
static bool ex_read_simple(bk_vim_window *window, bk_vim_text line, bk_vim_ex_command *command) {
    bool is_quiet = false; // These have no errors.
    const bk_vim_text own = ex_trim(window->vim, line, &is_quiet);
    bk_vim_ex_reader reader = {.window = window, .text = own};
    BK_ASSERT(command->id == BK_VIM_EX_NONE);
    if (!ex_find_simple(&reader, command)) return false;
    const bk_vim_text written = bk_vim_text_part(own, reader.at, own.size);
    command->argument = ex_argument(window, command, written);
    BK_ASSERT(command->id != BK_VIM_EX_NONE);
    return true;
}

bool bk_vim_ex_is_set_local(bk_vim_window *window, bk_vim_text line) {
    bk_vim_ex_command command = {.id = BK_VIM_EX_NONE};
    bool is_quiet = false;
    BK_ASSERT(window->buffer != NULL);
    bk_vim_ex_reader reader = {.window = window, .text = ex_trim(window->vim, line, &is_quiet)};
    BK_ASSERT(reader.text.size <= line.size);
    return ex_find_simple(&reader, &command) && command.id == BK_VIM_EX_SET_LOCAL;
}

bool bk_vim_ex_set_local(bk_vim_window *window, bk_vim_text line) {
    bool is_quiet = false;
    bk_vim_text rest = {0};
    const bk_vim_text own = ex_trim(window->vim, line, &is_quiet);
    BK_ASSERT(bk_vim_ex_is_set_local(window, line));
    const bool is_done = ex_run_one(window, own, &rest);
    BK_ASSERT(rest.size == 0);
    return is_done || is_quiet;
}

bool bk_vim_ex_goes_at_once(bk_vim_window *window, bk_vim_text line) {
    bk_vim_ex_command command = {.id = BK_VIM_EX_NONE};
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    if (!ex_read_simple(window, line, &command)) return false;
    BK_ASSERT(command.name.size > 0);
    if (command.id == BK_VIM_EX_DELETE) return command.argument.size == 0;
    if (command.id == BK_VIM_EX_COPY) return bk_vim_text_is(command.argument, BK_VIM_TEXT("."));
    return command.id == BK_VIM_EX_SUBSTITUTE &&
           bk_vim_ex_substitute_is_apart(window, command.argument);
}

bool bk_vim_ex_do_at_once(bk_vim_window *window, bk_vim_frame *frame) {
    bk_vim_ex_command command = {.id = BK_VIM_EX_NONE};
    BK_ASSERT(frame->goes_at_once);
    BK_ASSERT(frame->line_at < frame->lines_count);
    const bk_vim_text line = bk_vim_text_keep(&window->vim->scratch, frame->command);
    if (window->vim->scratch.is_full) return false;
    const bool is_read = ex_read_simple(window, line, &command);
    BK_ASSERT(is_read);
    command.global = frame;
    return ex_do(window, &command);
}

bk_vim_progress bk_vim_ex_next(bk_vim_window *window, bk_vim_frame *frame) {
    const bk_vim_text line = frame->command;
    bk_vim_text rest = {0};
    bool is_quiet = false;
    BK_ASSERT(frame->kind == BK_VIM_FRAME_LINE);
    BK_ASSERT(window->change_depth > 0);
    if (ex_trim(window->vim, line, &is_quiet).size == 0) return BK_VIM_STEP_ENDS;
    // Undo goes to where the first command that changes something starts, or the `:g` around it.
    const bool is_typed = window->has_typed_cursor; // Then it goes to where the line was typed.
    if (!window->change_has_edits && !is_typed && !bk_vim_ex_in_global(window)) {
        window->change_cursor = window->cursor;
    }
    const bool is_done = ex_run_next(window, line, &rest);
    frame->command = rest;
    return is_done ? BK_VIM_STEP_AGAIN : BK_VIM_STEP_FAILS;
}

void bk_vim_ex_ended(struct blk_vim *vim) {
    const bk_vim_text next = bk_vim_kept_text(&vim->command_next);
    BK_ASSERT(vim->command_last.size <= BK_VIM_LINE_BYTES);
    if (vim->room.is_lacking) return; // It is typed again when the app answers.
    // One that ran `@:` is not the last one: that would run itself.
    if (vim->has_command_next && !vim->is_command_again) {
        const bool is_set = bk_vim_kept_set(&vim->command_last, next);
        BK_ASSERT(is_set);
    }
    vim->has_command_next = false;
    vim->is_command_again = false;
}

bool bk_vim_ex_type(bk_vim_window *window, bk_vim_text line, bool is_typed) {
    struct blk_vim *vim = window->vim;
    const uint32_t frames = vim->frames_count;
    BK_ASSERT(window->mode != BK_VIM_COMMAND_LINE);
    BK_ASSERT(line.size <= BK_VIM_LINE_BYTES);
    if (is_typed && line.size > 0) {
        vim->has_command_next = bk_vim_kept_set(&vim->command_next, line);
    }
    const bool is_done = bk_vim_ex_run(window, line);
    if (vim->frames_count > frames) {
        vim->frames[frames].ends_command = true;
    } else {
        bk_vim_ex_ended(vim);
    }
    return is_done;
}

bool bk_vim_ex_repeat(bk_vim_window *window, uint32_t count) {
    struct blk_vim *vim = window->vim;
    const bk_vim_text last = bk_vim_text_keep(&vim->scratch, bk_vim_kept_text(&vim->command_last));
    const bk_vim_text rows = BK_VIM_TEXT("'<,'>");
    // From Visual mode, `:` writes them by itself.
    const bool has_rows = bk_vim_is_visual(window->mode) && last.size >= rows.size &&
                          bk_memory_is_equal(last.bytes, rows.bytes, rows.size);
    const bk_vim_text line = bk_vim_text_part(last, has_rows ? rows.size : 0U, last.size);
    const uint32_t enter = BK_VIM_KEY_ENTER;
    const uint32_t colon = ':';
    BK_ASSERT(count > 0);
    // They are typed again, so what a `:normal` types goes before the next time.
    const uint32_t first = vim->typeahead.count;
    if (!bk_vim_stuff(vim, &enter, 1, false) || !bk_vim_stuff_text(vim, line) ||
        !bk_vim_stuff(vim, &colon, 1, false)) {
        return false;
    }
    BK_ASSERT(vim->typeahead.count > first);
    vim->is_command_again = true;
    return bk_vim_type_times(vim, first, count);
}
