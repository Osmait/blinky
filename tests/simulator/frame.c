// What a view paints, compared with the text that the app knows.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WIDTHS_MAX 32U
#define TURNS_MAX 4096U

void sim_widths_give(sim *self, sim_editor *editor) {
    (void)self;
    blk_letter_width letters[WIDTHS_MAX];
    const uint32_t missing = blk_view_widths_missing(editor->view, letters, WIDTHS_MAX);
    if (missing == 0) return;
    const uint32_t count = missing < WIDTHS_MAX ? missing : WIDTHS_MAX;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(letters[index].text_bytes > 0);
        letters[index].width = 4U + (letters[index].text[0] % 13U);
    }
    TEST_CHECK(blk_view_widths_set(editor->view, letters, count) == BLK_OK);
}

/// A row that says that nothing of it changed is painted as before.
static uint64_t frame_row_hash(const blk_frame *frame, const blk_frame_row *row) {
    uint64_t hash = sim_hash(&frame->text[row->text], row->bytes);
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        const blk_row_piece *piece = &frame->pieces[row->pieces + index];
        const uint32_t numbers[] = {piece->range.start, piece->range.end, piece->token,
            piece->flags, piece->given[0], piece->given[1]};
        hash = (hash * 31U) ^ sim_hash((const uint8_t *)numbers, sizeof(numbers));
        hash = (hash * 31U) ^ sim_hash((const uint8_t *)&frame->looks[piece->looks],
                                  sizeof(frame->looks[0]) * piece->looks_count);
    }
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        const blk_row_decoration *part = &frame->decorations[row->decorations + index];
        const uint32_t numbers[] = {part->range.start, part->range.end, part->decoration.look,
            part->decoration.paint, part->row_flags};
        hash = (hash * 31U) ^ sim_hash((const uint8_t *)numbers, sizeof(numbers));
    }
    return hash;
}

static void frame_row_check(const blk_frame *frame, uint32_t index, uint64_t lines) {
    const blk_frame_row *row = &frame->rows[index];
    TEST_CHECK(row->text <= frame->text_bytes && row->bytes <= frame->text_bytes - row->text);
    TEST_CHECK(row->height > 0 && row->line < lines);
    if (index > 0) {
        TEST_CHECK(row->row == row[-1].row + 1U);
        TEST_CHECK(row->top >= row[-1].top + row[-1].height);
        const bool is_same_line = row->line == row[-1].line;
        TEST_CHECK(is_same_line ? row->row_in_line == row[-1].row_in_line + 1U
                                : row->line > row[-1].line && row->row_in_line == 0);
        TEST_CHECK(is_same_line == ((row[-1].flags & BLK_FRAME_ROW_IS_LAST) == 0));
    }
    TEST_CHECK(row->pieces + row->pieces_count <= frame->pieces_count);
    uint32_t at = 0;
    for (uint32_t each = 0; each < row->pieces_count; each += 1) {
        const blk_row_piece *piece = &frame->pieces[row->pieces + each];
        TEST_CHECK(piece->range.start == at && piece->range.end >= at);
        TEST_CHECK(piece->looks + piece->looks_count <= frame->looks_count);
        at = piece->range.end;
    }
    if (frame->left_out == 0) TEST_CHECK(at == row->bytes);
    TEST_CHECK(row->decorations + row->decorations_count <= frame->decorations_count);
    for (uint32_t each = 0; each < row->decorations_count; each += 1) {
        const blk_row_range range = frame->decorations[row->decorations + each].range;
        TEST_CHECK(range.start <= range.end && range.end <= row->bytes);
    }
}

/// Where a line of the text that the app knows starts and ends.
static blk_range frame_line(const sim_model *model, uint32_t line) {
    uint32_t start = 0;
    for (uint32_t left = line; left > 0; left -= 1) {
        const uint8_t *found = memchr(&model->text[start], '\n', model->text_bytes - start);
        TEST_CHECK(found != NULL);
        start = (uint32_t)(found - model->text) + 1U;
    }
    const uint8_t *found = memchr(&model->text[start], '\n', model->text_bytes - start);
    const uint32_t end = found == NULL ? model->text_bytes : (uint32_t)(found - model->text);
    return (blk_range){.start = start, .end = end};
}

/// The rows of a line that are on the screen, one after another, are a part of that line: from its
/// start if the first one is there, and up to its end if the last one is.
static uint32_t frame_line_check(const sim_editor *editor, const blk_frame *frame, uint32_t first) {
    static uint8_t shown[SIM_TEXT_MAX];
    const uint32_t line = frame->rows[first].line;
    uint32_t bytes = 0;
    uint32_t index = first;
    bool is_cut = false;
    for (; index < frame->rows_count && frame->rows[index].line == line; index += 1) {
        const blk_frame_row *row = &frame->rows[index];
        TEST_CHECK(bytes + row->bytes <= sizeof(shown));
        (void)memcpy(&shown[bytes], &frame->text[row->text], row->bytes);
        bytes += row->bytes;
        is_cut = is_cut || (row->flags & BLK_FRAME_ROW_IS_CUT) != 0;
        if (is_cut) break;
    }
    const bool has_end = !is_cut && (frame->rows[index - 1U].flags & BLK_FRAME_ROW_IS_LAST) != 0;
    while (index < frame->rows_count && frame->rows[index].line == line) index += 1;
    if (editor->has_hints || bytes == 0) return index;
    const sim_model *model = &editor->of->model;
    const blk_range range = frame_line(model, line);
    const uint64_t line_bytes = range.end - range.start;
    const uint8_t *text = &model->text[range.start];
    TEST_CHECK(bytes <= line_bytes);
    if (frame->rows[first].row_in_line == 0) {
        TEST_CHECK(memcmp(text, shown, bytes) == 0);
        TEST_CHECK(!has_end || bytes == line_bytes);
    } else if (has_end) {
        TEST_CHECK(memcmp(&text[line_bytes - bytes], shown, bytes) == 0);
    }
    return index;
}

static void frame_cursors_check(const blk_frame *frame) {
    for (uint32_t index = 0; index < frame->cursors_count; index += 1) {
        const blk_frame_cursor *cursor = &frame->cursors[index];
        TEST_CHECK(cursor->selection < SIM_CURSORS_MAX && cursor->row < frame->rows_count);
        const blk_frame_row *row = &frame->rows[cursor->row];
        TEST_CHECK(cursor->at <= row->bytes);
        TEST_CHECK(
            cursor->at == row->bytes || (frame->text[row->text + cursor->at] & 0xC0U) != 0x80U);
    }
    for (uint32_t index = 0; index < frame->selections_count; index += 1) {
        const blk_frame_selection *part = &frame->selections[index];
        TEST_CHECK(part->selection < SIM_CURSORS_MAX && part->row < frame->rows_count);
        TEST_CHECK(part->range.start <= part->range.end);
        TEST_CHECK(part->range.end <= frame->rows[part->row].bytes);
    }
}

static void frame_stamps_check(sim_editor *editor, const blk_frame *frame) {
    sim_row now[SIM_ROWS_MAX];
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        now[index] = (sim_row){
            .stamp = frame->rows[index].stamp, .hash = frame_row_hash(frame, &frame->rows[index])};
        for (uint32_t old = 0; old < editor->rows_count; old += 1) {
            TEST_CHECK(editor->rows[old].stamp != now[index].stamp ||
                       editor->rows[old].hash == now[index].hash);
        }
    }
    editor->rows_count = frame->rows_count;
    (void)memcpy(editor->rows, now, sizeof(now[0]) * frame->rows_count);
}

void sim_frame_look(sim *self, sim_editor *editor) {
    blk_frame frame = {.size = sizeof(frame)};
    blk_result done = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && done == BLK_NEEDS_WIDTHS; turn += 1) {
        done = blk_view_frame(editor->view, &frame);
        if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    }
    TEST_CHECK(done == BLK_OK);
    TEST_CHECK(frame.rows_count <= SIM_ROWS_MAX);
    const uint64_t lines = blk_text_end(blk_document_text(editor->of->document)).line + 1U;
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        frame_row_check(&frame, index, lines);
    }
    for (uint32_t index = 0; index < frame.rows_count;) {
        index = frame_line_check(editor, &frame, index);
    }
    frame_cursors_check(&frame);
    frame_stamps_check(editor, &frame);
    if (editor->sticky == NULL) return;
    uint32_t ends[BLK_STICKY_MAX];
    done = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && done == BLK_NEEDS_WIDTHS; turn += 1) {
        done = blk_sticky_frame(editor->sticky, &frame, ends);
        if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    }
    TEST_CHECK(done == BLK_OK && frame.rows_count <= BLK_STICKY_MAX);
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        TEST_CHECK(frame.rows[index].line <= ends[index] && ends[index] < lines);
    }
}
