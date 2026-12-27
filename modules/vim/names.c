#define BLK_UNSTABLE
#include "vim/names.h"

#include "base/assert.h"

#include "vim/blocks.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/normal.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool names_has(bk_vim_text line, uint32_t at, bk_vim_text what) {
    BK_ASSERT(what.size > 0);
    BK_ASSERT(at <= line.size);
    return bk_vim_text_starts(bk_vim_text_part(line, at, line.size), what);
}

/// `://`, or as Windows has it.
static bool names_is_url(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    return names_has(line, at, BK_VIM_TEXT("://")) || names_has(line, at, BK_VIM_TEXT(":\\\\"));
}

static bool names_is_blank(uint8_t byte) {
    return byte == ' ' || byte == '\t';
}

static bool names_is_of_one(uint8_t byte, bool is_address) {
    const bk_vim_text signs = BK_VIM_TEXT("/.-_+,#$%~=");
    BK_ASSERT(signs.size > 0);
    BK_ASSERT(signs.bytes != NULL);
    return bk_vim_is_alpha(byte) || bk_vim_is_digit(byte) || byte >= 0x80U ||
           (byte == '@' && is_address) || bk_vim_text_find(signs, 0, byte) < signs.size;
}

/// Where the name that starts at a column ends. After `type://` there are more signs of it.
static uint32_t names_end(bk_vim_text line, uint32_t start, bool is_address) {
    const bk_vim_text of_url = BK_VIM_TEXT(":?&=");
    const bk_vim_text of_sentence = BK_VIM_TEXT(".,:;!");
    bool is_type = true;
    bool is_url = false;
    uint32_t end = start;
    BK_ASSERT(start <= line.size);
    while (end < line.size) {
        const uint8_t byte = line.bytes[end];
        const bool is_blank = names_has(line, end, BK_VIM_TEXT("\\ "));
        const bool is_more = is_url && bk_vim_text_find(of_url, 0, byte) < of_url.size;
        if (!names_is_of_one(byte, is_address) && !is_blank && !is_more &&
            !names_is_url(line, end)) {
            break;
        }
        is_type = is_type && bk_vim_is_alpha(byte);
        end += is_blank ? 2U : 1U;
        if (is_type && names_is_url(line, end)) is_url = true;
    }
    // The sign of the sentence. `..` may be the name of a folder.
    if (end - start > 2U && line.bytes[end - 2U] != '.' &&
        bk_vim_text_find(of_sentence, 0, line.bytes[end - 1U]) < of_sentence.size) {
        end -= 1U;
    }
    BK_ASSERT(end <= line.size);
    return end;
}

static bool names_none(bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    bk_vim_fail(window, BK_VIM_TEXT("E446: No file name under cursor"), (bk_vim_text){0});
    BK_ASSERT(window->message.size > 0);
    return false;
}

/// `a\ b` in the text is the name `a b`.
static bk_vim_text names_plain(bk_vim_window *window, bk_vim_text name) {
    const bk_vim_text blank = BK_VIM_TEXT("\\ ");
    BK_ASSERT(name.size > 0);
    if (bk_vim_text_find(name, 0, '\\') == name.size) return name;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    for (uint32_t at = 0; at < name.size; at += 1) {
        if (names_has(name, at, blank)) at += 1;
        bk_vim_build_fill(&build, name.bytes[at], 1);
    }
    BK_ASSERT(build.size <= name.size);
    return bk_vim_build_text(&build);
}

bool bk_vim_name_under(
    bk_vim_window *window, bk_vim_place at, bool is_address, bk_vim_text *name, uint32_t *after) {
    const bk_vim_text line = bk_vim_line(window, at.row);
    uint32_t start = at.column;
    BK_ASSERT(at.column <= line.size || window->vim->scratch.is_full);
    if (window->vim->scratch.is_full) return false;
    while (start < line.size && !names_is_of_one(line.bytes[start], is_address)) start += 1;
    if (start == line.size) return names_none(window);
    while (start > 0 && (names_is_of_one(line.bytes[start - 1U], is_address) ||
                            names_is_url(line, start - 1U))) {
        start -= 1;
    }
    *after = names_end(line, start, is_address);
    BK_ASSERT(*after > start);
    *name = names_plain(window, bk_vim_text_part(line, start, *after));
    return !window->vim->scratch.is_full;
}

/// What an area has of a row, without its line break.
static bk_vim_text names_area_row(
    const bk_vim_window *window, const bk_vim_region *region, uint32_t row) {
    const bk_vim_text line = bk_vim_line(window, row);
    const uint32_t start = bk_vim_line_start(window, row);
    uint32_t from = 0;
    uint32_t to = line.size;
    BK_ASSERT(row >= region->start.row);
    BK_ASSERT(row <= region->end.row);
    if (region->kind == BK_VIM_CHARS) {
        bk_vim_region_bytes(window, region, &from, &to);
        from = from > start ? from - start : 0U;
        to = to > start ? to - start : 0U;
    } else if (region->kind == BK_VIM_BLOCK) {
        uint32_t left = 0;
        uint32_t right = 0;
        bk_vim_region_columns(window, region, &left, &right);
        bk_vim_block block = bk_vim_region_block(window, left, right);
        bk_vim_block_find(&block, line, BK_VIM_BLOCK_YANK);
        from = block.start;
        to = block.start + block.bytes;
    }
    if (to > line.size) to = line.size;
    return bk_vim_text_part(line, from < to ? from : to, to);
}

/// The number after a name: `a.c:12`, `a.c(12)`, `a.c @ 12`, `a.c line 12`. Zero if there is none.
static uint32_t names_line(bk_vim_text line, uint32_t after, bool is_area) {
    const bk_vim_text word = BK_VIM_TEXT(" line ");
    uint32_t at = after;
    uint32_t number = 0;
    BK_ASSERT(after <= line.size);
    if (is_area) {
        if (at == line.size || line.bytes[at] != ':') return 0;
        at += 1;
    } else {
        at += names_has(line, at, word) ? word.size : 0U;
        while (at < line.size && names_is_blank(line.bytes[at])) at += 1;
        if (at < line.size && !bk_vim_is_digit(line.bytes[at])) at += 1;
        while (at < line.size && names_is_blank(line.bytes[at])) at += 1;
    }
    for (; at < line.size && bk_vim_is_digit(line.bytes[at]); at += 1) {
        const uint32_t digit = line.bytes[at] - (uint32_t)'0';
        number = number > (INT32_MAX - digit) / 10U ? (uint32_t)INT32_MAX : (number * 10U) + digit;
    }
    BK_ASSERT(number <= INT32_MAX);
    return number;
}

/// The one of the area, which has to be in one line, or the one under the cursor.
static bool names_read(bk_vim_window *window, bool has_line, bk_vim_text *name, uint32_t *line) {
    const bool is_area = bk_vim_is_visual(window->mode);
    bk_vim_place at = bk_vim_place_of(window, window->cursor);
    uint32_t after = 0;
    BK_ASSERT(name->size == 0);
    BK_ASSERT(*line == 0);
    if (is_area) {
        const bk_vim_region region = bk_vim_visual_region(window);
        if (region.start.row != region.end.row) return false;
        *name = names_area_row(window, &region, region.start.row);
        if (window->vim->scratch.is_full) return false;
        if (name->size == 0) return names_none(window);
        at.row = region.start.row;
    } else if (!bk_vim_name_under(window, at, false, name, &after)) {
        return false;
    }
    if (!has_line) return true;
    const bk_vim_text whole = bk_vim_line(window, at.row);
    if (window->vim->scratch.is_full) return false;
    if (is_area) {
        const bk_vim_region region = bk_vim_visual_region(window);
        uint32_t start = 0;
        uint32_t end = 0;
        bk_vim_region_bytes(window, &region, &start, &end);
        after = end - bk_vim_line_start(window, at.row);
        if (after > whole.size) after = whole.size;
    }
    *line = names_line(whole, after, is_area);
    return true;
}

bool bk_vim_name_open(bk_vim_window *window, bk_vim_text command, bool has_line) {
    const uint32_t count = bk_vim_count(window);
    bk_vim_text name = {0};
    uint32_t line = 0;
    BK_ASSERT(command.size > 0);
    BK_ASSERT(count > 0);
    if (!names_read(window, has_line, &name, &line)) return false;
    if (count > 1) { // Another file with that name in the folders of `'path'`. Here there is one.
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_add(&build, BK_VIM_TEXT("E347: No more file \""));
        bk_vim_build_add(&build, name);
        bk_vim_build_add(&build, BK_VIM_TEXT("\" found in path"));
        bk_vim_fail(window, bk_vim_build_text(&build), (bk_vim_text){0});
        return false;
    }
    if (bk_vim_is_visual(window->mode)) bk_vim_visual_close(window);
    const bk_vim_ex_where open = {.file = name, .line = line};
    return bk_vim_ended(window, bk_vim_ex_ask_for(window, command, &open));
}

bool bk_vim_name_open_outside(bk_vim_window *window) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_text name = {0};
    uint32_t after = 0;
    BK_ASSERT(window->pending.op == BK_VIM_OP_NONE);
    BK_ASSERT(window->buffer != NULL);
    if (bk_vim_is_visual(window->mode)) {
        // An address may be cut in some lines, with their indentation.
        const bk_vim_region region = bk_vim_visual_region(window);
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        for (uint32_t row = region.start.row; row <= region.end.row; row += 1) {
            bk_vim_build_add(&build, bk_vim_text_trim(names_area_row(window, &region, row)));
            if (window->vim->scratch.is_full) return false;
        }
        name = bk_vim_build_text(&build);
        if (name.size == 0) return names_none(window);
    } else if (!bk_vim_name_under(window, at, true, &name, &after)) {
        return false;
    }
    const bk_vim_ex_where open = {.file = name};
    return bk_vim_ended(window, bk_vim_ex_ask_for(window, BK_VIM_TEXT("Open"), &open));
}
