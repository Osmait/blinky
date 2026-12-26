#include "features/edit_scene.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/edit_boxes.h"
#include "features/edit_lines.h"
#include "features/edit_look.h"
#include "features/edit_measure.h"
#include "features/edit_piece.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/vertical.h"

#include <stdalign.h>
#include <stdint.h>
#include <string.h>

#define NARROW 8U
#define ROW_BYTES 256U
#define MEMORY_BYTES (1U << 20U)

scene stage;

bk_edit_piece scene_piece(uint32_t start, uint32_t end, const char *text) {
    return (bk_edit_piece){.edit = {.start = {start},
                               .end = {end},
                               .text = {(const uint8_t *)text, (uint32_t)strlen(text)}}};
}

// `columns` is where rows wrap, or zero.
void scene_open(const char *text, uint32_t columns, const bk_edit_piece *pieces, uint32_t count) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    static uint8_t row_text[ROW_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_projection_limits limits = {
        .spans_max = 512, .zones_max = 4, .tall_max = 4, .hints_max = 4, .hint_text_max = 64};
    const bk_edit_lines_limits lines = {.pieces = 2, .lines = 320, .text_bytes = 4096};
    const bk_line_rules rules = {
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)columns * NARROW};
    stage = (scene){.projection = bk_projection_create(&arena, &limits),
        .lines = bk_edit_lines_create(&arena, &lines),
        .boxes = bk_edit_boxes_create(&arena, 32, 2),
        .screen = {.height = 200, .width = 400, .width_all = 410}};
    stage.document = app_document(&stage.app, text, 4096);
    stage.reader = bk_document_reader(stage.document);
    TEST_CHECK(bk_projection_attach(&stage.projection, stage.document, &rules) == BK_OK);
    bk_vertical_row_height_set(&stage.projection, 10);
    stage.measure = (bk_edit_measure){.projection = &stage.projection,
        .row_text = row_text,
        .row_bytes_max = ROW_BYTES,
        .units = 1,
        .space_top = 5};
    for (uint32_t index = 0; index < count; index += 1) stage.pieces[index] = pieces[index];
    TEST_CHECK(bk_edit_lines_set(&stage.lines, &stage.reader, stage.pieces, count));
    stage.edit = (bk_edit_look_question){
        .reader = &stage.reader, .pieces = stage.pieces, .lines = &stage.lines, .count = count};
    stage.question = (bk_edit_boxes_question){
        .edit = &stage.edit, .screen = &stage.screen, .narrow = NARROW, .tab = 4};
}

void scene_make(bk_edit_look look) {
    stage.question.look = bk_edit_look_of(&stage.edit);
    TEST_CHECK(stage.question.look == look);
    bk_edit_boxes_clear(&stage.boxes);
    bk_edit_boxes_make(&stage.boxes, &stage.measure, &stage.question);
    TEST_CHECK(!stage.measure.is_rough);
}

void scene_close(void) {
    bk_projection_detach(&stage.projection);
    TEST_CHECK(bk_document_destroy(stage.document) == BK_OK);
}

void scene_box_is(uint32_t index, bk_edit_box_kind kind, uint32_t left, uint32_t top,
    uint32_t width, uint32_t height) {
    TEST_CHECK(index < stage.boxes.count);
    const bk_edit_box *box = &stage.boxes.boxes[index];
    TEST_CHECK(box->kind == (uint32_t)kind);
    TEST_CHECK(box->left == left);
    TEST_CHECK(box->top == top);
    TEST_CHECK(box->width == width);
    TEST_CHECK(box->height == height);
}
