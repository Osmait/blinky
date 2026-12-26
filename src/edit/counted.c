#include "edit/counted.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/columns.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_columns_walk bk_counted_get(const bk_counted_lines *lines, bk_counted_kind kind, bk_line line,
    uint32_t bytes_max, uint32_t visible_max, bk_columns_walk start) {
    BK_ASSERT(kind < BK_COUNTED_KINDS);
    BK_ASSERT(start.bytes == 0);
    if (lines == NULL) return start;
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_counted_line *walk = &lines->of[kind][index];
        if (walk->line != line.at || walk->at.bytes == 0) continue;
        const bool is_before = walk->at.bytes <= bytes_max && walk->at.visible <= visible_max;
        return is_before ? walk->at : start;
    }
    return start;
}

void bk_counted_put(
    bk_counted_lines *lines, bk_counted_kind kind, bk_line line, bk_columns_walk at) {
    BK_ASSERT(kind < BK_COUNTED_KINDS);
    if (lines == NULL || at.bytes < BK_COUNTED_BYTES_MIN) return;
    BK_ASSERT(lines->last[kind] < 2);
    uint8_t index = (uint8_t)(1U - lines->last[kind]);
    const bk_counted_line *last = &lines->of[kind][lines->last[kind]];
    if (last->line == line.at && last->at.bytes > 0) index = lines->last[kind];
    lines->of[kind][index] = (bk_counted_line){.line = line.at, .at = at};
    lines->last[kind] = index;
}

bool bk_counted_text_get(
    const bk_counted_lines *lines, bk_counted_text_kind kind, bk_line line, uint32_t *column) {
    BK_ASSERT(kind < BK_COUNTED_TEXT_KINDS);
    BK_ASSERT(column != NULL);
    if (lines == NULL) return false;
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_counted_text *text = &lines->texts[kind][index];
        if (!text->is_set || text->line != line.at) continue;
        *column = text->column;
        return true;
    }
    return false;
}

void bk_counted_text_put(bk_counted_lines *lines, bk_counted_text_kind kind, bk_line line,
    uint32_t column, uint32_t bytes_read) {
    BK_ASSERT(kind < BK_COUNTED_TEXT_KINDS);
    if (lines == NULL || bytes_read < BK_COUNTED_BYTES_MIN) return;
    BK_ASSERT(lines->texts_last[kind] < 2);
    const uint8_t index = (uint8_t)(1U - lines->texts_last[kind]);
    lines->texts[kind][index] = (bk_counted_text){
        .line = line.at, .column = column, .is_set = true};
    lines->texts_last[kind] = index;
}
