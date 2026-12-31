// What a page paints, and what is under its mouse.
#include "module.h"

#include "web.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

const blk_frame *WEB_EXPORT(web_editor_frame)(web_editor *self) {
    uint32_t turns = 0;
    bool has_cleared = false;
    bool is_over = false;
    blk_result result = BLK_OK;
    while (!is_over) {
        self->frame = (blk_frame){.size = sizeof(self->frame)};
        result = blk_view_frame(self->view, &self->frame);
        if (web_widths_given(self, result, &turns)) continue;
        is_over = result != BLK_OK || self->frame.widths_left_out == 0 || has_cleared;
        // There was no room for more: the letters that are not on the screen any more leave theirs.
        if (!is_over) blk_view_widths_clear(self->view);
        has_cleared = true;
    }
    web.numbers[0] = result;
    return result == BLK_OK ? &self->frame : NULL;
}

uint32_t WEB_EXPORT(web_editor_guides)(web_editor *self, uint32_t row_first, uint32_t rows_count) {
    blk_guides guides = {.size = sizeof(guides),
        .flags = BLK_GUIDES_INDENTS | BLK_GUIDES_LIGHT_INDENT,
        .row_first = row_first,
        .rows_count = rows_count,
        .guides = (blk_guide *)(void *)web_buffer(),
        .guides_max = WEB_BUFFER_BYTES / sizeof(blk_guide)};
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_guides(self->view, &guides);
    } while (web_widths_given(self, result, &turns));
    return result == BLK_OK ? guides.guides_count : 0;
}

uint32_t WEB_EXPORT(web_editor_letters)(
    web_editor *self, uint32_t row, uint32_t first, blk_row_letter *letters, uint32_t letters_max) {
    uint32_t count = 0;
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_letters(self->view, row, first, letters, letters_max, &count);
    } while (web_widths_given(self, result, &turns));
    return result == BLK_OK ? count : 0;
}

uint32_t WEB_EXPORT(web_editor_runs)(
    web_editor *self, uint32_t row, uint32_t first, blk_row_run *runs, uint32_t runs_max) {
    uint32_t count = 0;
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_runs(self->view, row, first, runs, runs_max, &count);
    } while (web_widths_given(self, result, &turns));
    return result == BLK_OK ? count : 0;
}

uint32_t WEB_EXPORT(web_editor_boxes)(web_editor *self, uint32_t row, uint32_t start, uint32_t end,
    blk_row_box *boxes, uint32_t boxes_max) {
    const blk_row_range range = {.start = start, .end = end};
    uint32_t count = 0;
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_boxes(self->view, row, range, boxes, boxes_max, &count);
    } while (web_widths_given(self, result, &turns));
    return result == BLK_OK ? count : 0;
}

const uint8_t *WEB_EXPORT(web_editor_type)(const web_editor *self, uint32_t type) {
    const uint8_t *name = NULL;
    uint64_t name_bytes = 0;
    web.numbers[0] = 0;
    if (self->owner->colours == NULL) return NULL;
    if (blk_document_colours_type(self->owner->colours, type, &name, &name_bytes) != BLK_OK) {
        return NULL;
    }
    web.numbers[0] = (double)name_bytes;
    return name;
}

const blk_view_info *WEB_EXPORT(web_editor_view)(web_editor *self) {
    uint32_t turns = 0;
    blk_result result;
    do {
        self->view_info = (blk_view_info){.size = sizeof(self->view_info)};
        result = blk_view_info_get(self->view, &self->view_info);
    } while (web_widths_given(self, result, &turns));
    return &self->view_info;
}

blk_result WEB_EXPORT(web_editor_scroll)(web_editor *self, double top, double left) {
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_scroll_set(self->view, web_place_of(top), web_place_of(left));
    } while (web_widths_given(self, result, &turns));
    return result;
}

blk_result WEB_EXPORT(web_editor_reveal)(
    web_editor *self, double start, double end, uint32_t kind, uint32_t flags) {
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_reveal(self->view, web_place_of(start), web_place_of(end), kind, flags);
    } while (web_widths_given(self, result, &turns));
    return result;
}

const blk_view_hit *WEB_EXPORT(web_editor_hit)(web_editor *self, int32_t x, int32_t y) {
    uint32_t turns = 0;
    blk_result result;
    do {
        self->hit = (blk_view_hit){.size = sizeof(self->hit)};
        result = blk_view_hit_get(self->view, x, y, &self->hit);
    } while (web_widths_given(self, result, &turns));
    return result == BLK_OK ? &self->hit : NULL;
}

const blk_view_box *WEB_EXPORT(web_editor_box)(web_editor *self, double place, uint32_t aside) {
    uint32_t turns = 0;
    blk_result result;
    do {
        self->box = (blk_view_box){.size = sizeof(self->box)};
        result = blk_view_box_get(self->view, web_place_of(place), aside, &self->box);
    } while (web_widths_given(self, result, &turns));
    return result == BLK_OK ? &self->box : NULL;
}
