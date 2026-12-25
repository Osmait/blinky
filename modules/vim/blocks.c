#define BLK_UNSTABLE
#include "vim/blocks.h"

#include "base/assert.h"

#include "vim/lines.h"
#include "vim/scratch.h"

#include <stdbool.h>
#include <stdint.h>

static uint32_t blocks_columns(bk_vim_text line, uint32_t at, uint32_t column, uint32_t tab_size) {
    BK_ASSERT(at < line.size);
    const uint32_t columns = bk_vim_letter_columns(
        line, at, bk_vim_step_after(line, at), column, tab_size);
    BK_ASSERT(columns > 0);
    return columns;
}

static void blocks_part(bk_vim_build *build, bk_vim_text line, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= line.size);
    bk_vim_build_add(build, bk_vim_text_part(line, start, end));
}

/// The end of the block, from its first letter on. It answers where the last letter ends.
static uint32_t blocks_find_end(bk_vim_block *block, bk_vim_text line, bool removes) {
    BK_ASSERT(block->column_start <= block->right);
    uint32_t end = block->start;
    uint32_t last = end;
    uint32_t columns = 0;
    while (block->column_end <= block->right && end < line.size) {
        last = end;
        columns = blocks_columns(line, end, block->column_end, block->tab_size);
        block->column_end += columns;
        end = bk_vim_step_after(line, end);
    }
    if (block->column_end <= block->right) return end;
    block->spaces_after = block->column_end - block->right - 1U;
    if (!removes && block->spaces_after > 0) {
        BK_ASSERT(columns >= block->spaces_after);
        block->spaces_after = columns - block->spaces_after;
        if (end != block->start) end = last;
    }
    return end;
}

void bk_vim_block_find(bk_vim_block *block, bk_vim_text line, bk_vim_block_use use) {
    BK_ASSERT(block->left <= block->right);
    BK_ASSERT(block->tab_size > 0);
    const bool removes = use != BK_VIM_BLOCK_YANK;
    uint32_t column = 0;
    uint32_t at = 0;
    uint32_t before = 0;
    while (column < block->left && at < line.size) {
        block->first_columns = blocks_columns(line, at, column, block->tab_size);
        column += block->first_columns;
        const bool is_blank = bk_vim_is_blank_at(line, at);
        block->blank_columns = is_blank ? block->blank_columns + block->first_columns : 0;
        block->blanks = is_blank ? block->blanks + 1U : 0;
        before = at;
        at = bk_vim_step_after(line, at);
    }
    block->start = at;
    block->column_start = column;
    block->column_end = column;
    if (column < block->left) {
        block->is_short = true;
        if (!removes) block->spaces_after = block->right - block->left + 1U;
        return;
    }
    block->spaces_before = column - block->left;
    if (removes && block->spaces_before > 0) {
        block->spaces_before = block->first_columns - block->spaces_before;
    }
    if (column > block->right) { // All of it is inside of one letter.
        const uint32_t cut = column - block->left;
        block->spaces_before = block->right - block->left + 1U;
        if (removes && use != BK_VIM_BLOCK_LEFT) {
            block->spaces_before = block->first_columns - cut;
            block->spaces_after = column - block->right - 1U;
        }
    } else {
        at = blocks_find_end(block, line, removes);
        block->is_short = block->column_end <= block->right &&
                          (!removes || use == BK_VIM_BLOCK_REPLACE);
    }
    if (removes && block->spaces_before > 0) block->start = before;
    block->bytes = at - block->start;
}

void bk_vim_block_yank(bk_vim_build *build, bk_vim_text line, const bk_vim_block *block) {
    BK_ASSERT(block->start + block->bytes <= line.size);
    bk_vim_build_fill(build, ' ', block->spaces_before);
    blocks_part(build, line, block->start, block->start + block->bytes);
    bk_vim_build_fill(build, ' ', block->spaces_after);
    BK_ASSERT(build->size <= build->room);
}

bool bk_vim_block_delete(bk_vim_build *build, bk_vim_text line, const bk_vim_block *block) {
    BK_ASSERT(block->start + block->bytes <= line.size);
    if (block->bytes == 0) return false;
    blocks_part(build, line, 0, block->start);
    bk_vim_build_fill(build, ' ', block->spaces_before + block->spaces_after);
    blocks_part(build, line, block->start + block->bytes, line.size);
    BK_ASSERT(build->size <= build->room);
    return true;
}

bool bk_vim_block_replace(
    bk_vim_build *build, bk_vim_text line, bk_vim_block *block, uint32_t letter, uint32_t columns) {
    BK_ASSERT(columns > 0);
    BK_ASSERT(block->start + block->bytes <= line.size);
    if (block->bytes == 0) return false;
    uint32_t count = block->right - block->left + 1U;
    if (block->is_short) {
        const uint32_t missing = block->right - block->column_end + 1U;
        count = count > missing ? count - missing : 0;
    }
    if (columns > 1) {
        if (count % 2U == 1U && !block->is_short) block->spaces_after += 1;
        count /= 2U;
    }
    blocks_part(build, line, 0, block->start);
    bk_vim_build_fill(build, ' ', block->spaces_before);
    const bool cuts = letter == '\r'; // The line, and once: what is after starts another one.
    if (cuts && count > 0) count = 1;
    for (uint32_t index = 0; index < count; index += 1) bk_vim_build_letter(build, letter);
    if (!block->is_short) {
        if (!cuts) bk_vim_build_fill(build, ' ', block->spaces_after);
        blocks_part(build, line, block->start + block->bytes, line.size);
    }
    return true;
}

static void blocks_move_right(bk_vim_build *build, bk_vim_text line, const bk_vim_block *block,
    const bk_vim_block_shift *shift) {
    const uint32_t tab_size = block->tab_size;
    uint32_t total = shift->columns + block->blank_columns;
    uint32_t from = block->column_start - block->blank_columns;
    uint32_t start = block->start;
    bool cuts_letter = block->spaces_before > 0;
    BK_ASSERT(block->column_start >= block->blank_columns);
    if (cuts_letter) {
        if (bk_vim_step_after(line, start) - start == 1U) {
            start += 1;
        } else {
            from = 0;
            cuts_letter = false;
        }
    }
    uint32_t column = block->column_start;
    while (bk_vim_is_blank_at(line, start)) {
        const uint32_t columns = blocks_columns(line, start, column, tab_size);
        start += 1;
        total += columns;
        column += columns;
    }
    uint32_t tabs = 0;
    uint32_t spaces = total;
    const uint32_t stop = ((from / tab_size) + 1U) * tab_size;
    if (!shift->expands_tab && stop <= from + total) {
        tabs = 1U + ((from + total - stop) / tab_size);
        spaces = (from + total - stop) % tab_size;
    }
    const uint32_t blanks = block->blanks - (cuts_letter && block->blanks > 0 ? 1U : 0U);
    BK_ASSERT(blanks <= block->start);
    blocks_part(build, line, 0, block->start - blanks);
    bk_vim_build_fill(build, '\t', tabs);
    bk_vim_build_fill(build, ' ', spaces);
    blocks_part(build, line, start, line.size);
}

static void blocks_move_left(bk_vim_build *build, bk_vim_text line, const bk_vim_block *block,
    const bk_vim_block_shift *shift) {
    BK_ASSERT(shift->is_left);
    const uint32_t tab_size = block->tab_size;
    uint32_t text = block->start; // The first letter that is not blank, and its column.
    uint32_t text_column = block->column_start;
    if (block->spaces_before > 0) text = bk_vim_step_after(line, text);
    while (bk_vim_is_blank_at(line, text)) {
        text_column += blocks_columns(line, text, text_column, tab_size);
        text += 1;
    }
    const uint32_t room = text_column > block->left ? text_column - block->left : 0;
    const uint32_t wanted = text_column - (room < shift->columns ? room : shift->columns);
    uint32_t kept = block->start;
    uint32_t kept_column = block->column_start;
    if (block->spaces_before > 0) kept_column -= block->first_columns;
    while (kept_column < wanted && kept < line.size) {
        const uint32_t columns = blocks_columns(line, kept, kept_column, tab_size);
        if (kept_column + columns > wanted) break;
        kept_column += columns;
        kept = bk_vim_step_after(line, kept);
    }
    BK_ASSERT(kept_column <= wanted);
    blocks_part(build, line, 0, kept);
    bk_vim_build_fill(build, ' ', wanted - kept_column);
    blocks_part(build, line, text, line.size);
}

bool bk_vim_block_move(
    bk_vim_build *build, bk_vim_text line, bk_vim_block *block, const bk_vim_block_shift *shift) {
    BK_ASSERT(shift->columns > 0);
    bk_vim_block_find(block, line, shift->is_left ? BK_VIM_BLOCK_LEFT : BK_VIM_BLOCK_RIGHT);
    BK_ASSERT(block->start <= line.size);
    if (block->is_short) return false;
    if (shift->is_left) {
        blocks_move_left(build, line, block, shift);
    } else {
        blocks_move_right(build, line, block, shift);
    }
    return true;
}
