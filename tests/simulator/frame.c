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

/// Of any letter that starts with a byte, in every kind of font.
static uint32_t letter_width(uint8_t first) {
    return 4U + (first % 13U);
}

void sim_widths_give(sim *self, sim_editor *editor) {
    (void)self;
    blk_letter_width letters[WIDTHS_MAX];
    const uint32_t missing = blk_view_widths_missing(editor->view, letters, WIDTHS_MAX);
    if (missing == 0) return;
    const uint32_t count = missing < WIDTHS_MAX ? missing : WIDTHS_MAX;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(letters[index].text_bytes > 0);
        letters[index].width = letter_width(letters[index].text[0]);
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

/// What the last answer says of a letter of the text.
static uint32_t frame_given_at(const sim_document *of, uint64_t place) {
    for (uint32_t index = 0; index < of->tokens_count; index += 1) {
        const blk_given_token *token = &of->tokens[index];
        if (place >= token->start && place < token->end) return token->value;
    }
    return BLK_PIECE_NO_TYPE;
}

static bool frame_is_plain(const sim_model *model, uint64_t place) {
    return place >= model->text_bytes || model->text[place] < 0x80U;
}

/// The type of each piece has a name. While the text is the one that they are for, each letter has
/// the token that the app gave for it. `start` is where the text of the row starts. A token may end
/// in the middle of a letter of several bytes, so only the ones of one byte between others of one
/// byte are looked at.
static void frame_given_check(
    const sim_document *of, const blk_frame *frame, const blk_frame_row *row, uint64_t start) {
    for (uint32_t each = 0; each < row->pieces_count; each += 1) {
        const uint32_t type = frame->pieces[row->pieces + each].token;
        const uint8_t *name = NULL;
        uint64_t bytes = 0;
        if (type == BLK_PIECE_NO_TYPE) continue;
        TEST_CHECK(blk_document_colours_type(of->colours, type, &name, &bytes) == BLK_OK);
        TEST_CHECK(name != NULL || bytes == 0); // The one of plain text is empty.
    }
    if (of->tokens_version != of->model.version) return;
    for (uint32_t each = 0; each < row->pieces_count; each += 1) {
        const blk_row_piece *piece = &frame->pieces[row->pieces + each];
        if ((piece->flags & BLK_PIECE_BLANKS) != 0) continue; // Painted as marks, without colours.
        for (uint32_t at = piece->range.start; at < piece->range.end; at += 1) {
            const uint64_t place = start + at;
            const bool is_alone = (place == 0 || frame_is_plain(&of->model, place - 1U)) &&
                                  frame_is_plain(&of->model, place) &&
                                  frame_is_plain(&of->model, place + 1U);
            TEST_CHECK(!is_alone || piece->given[0] == frame_given_at(of, place));
        }
    }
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
        uint64_t start = range.start;
        for (uint32_t row = first; row < index && start < range.start + bytes; row += 1) {
            frame_given_check(editor->of, frame, &frame->rows[row], start);
            start += frame->rows[row].bytes;
        }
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

/// A line that stays at the top is as high as its row is where it is.
static void frame_height_check(const sim_editor *editor, const blk_frame_row *row) {
    const blk_text *text = blk_document_text(editor->of->document);
    uint64_t start = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_text_line(text, row->line, &start, &end) == BLK_OK);
    blk_view_box box = {.size = sizeof(box)};
    if (blk_view_box_get(editor->view, start, 0, &box) != BLK_OK) return; // It lacks a width.
    TEST_CHECK(row->height == box.height);
}

/// Each letter of a row is as wide as the app said. The app says nothing of a space, of a tab nor
/// of any other control character.
static void frame_widths_check(
    const sim_editor *editor, const blk_frame *frame, const blk_frame_row *row) {
    static blk_row_letter letters[SIM_TEXT_MAX];
    uint32_t count = 0;
    const blk_result done = blk_view_letters(
        editor->view, row->row, 0, letters, SIM_TEXT_MAX, &count);
    TEST_CHECK(done == BLK_OK || (done == BLK_NEEDS_WIDTHS && frame->left_out > 0));
    if (done != BLK_OK) return; // Of what comes after the part of the row that is there.
    TEST_CHECK(count <= SIM_TEXT_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_row_letter *letter = &letters[index];
        if (letter->range.end > row->bytes) return;
        const uint8_t *text = &frame->text[row->text + letter->range.start];
        const uint32_t bytes = letter->range.end - letter->range.start;
        TEST_CHECK(bytes > 0);
        if (text[0] < ' ' || text[0] == 0x7FU || (text[0] == ' ' && bytes == 1)) continue;
        TEST_CHECK(letter->right - letter->left == letter_width(text[0]));
    }
}

/// Asks for a frame as `docs/guide/frame.md` does, or for the one of the lines that stay at the
/// top.
static void frame_ask(sim *self, sim_editor *editor, blk_frame *frame, uint32_t *ends) {
    bool has_cleared = false;
    for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const blk_result done = ends == NULL ? blk_view_frame(editor->view, frame)
                                             : blk_sticky_frame(editor->sticky, frame, ends);
        if (done == BLK_NEEDS_WIDTHS) {
            sim_widths_give(self, editor);
            continue;
        }
        TEST_CHECK(done == BLK_OK);
        TEST_CHECK(frame->widths_left_out <= frame->left_out);
        if (frame->widths_left_out == 0 || has_cleared) return;
        blk_view_widths_clear(editor->view);
        has_cleared = true;
    }
    TEST_CHECK(false);
}

void sim_frame_look(sim *self, sim_editor *editor) {
    blk_frame frame = {.size = sizeof(frame)};
    frame_ask(self, editor, &frame, NULL);
    TEST_CHECK(frame.rows_count <= SIM_ROWS_MAX);
    const bool is_measured = (editor->settings.flags & BLK_VIEW_MEASURES_LETTERS) != 0 &&
                             frame.widths_left_out == 0 && !editor->has_hints;
    for (uint32_t index = 0; is_measured && index < frame.rows_count; index += 1) {
        frame_widths_check(editor, &frame, &frame.rows[index]);
    }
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
    frame_ask(self, editor, &frame, ends);
    TEST_CHECK(frame.rows_count <= BLK_STICKY_MAX);
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        TEST_CHECK(frame.rows[index].line <= ends[index] && ends[index] < lines);
        frame_height_check(editor, &frame.rows[index]);
    }
}
