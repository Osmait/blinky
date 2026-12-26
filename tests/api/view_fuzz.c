// An app that does anything with a view, with small limits. Whatever it asks for may be refused,
// but a frame is always whole: its rows have their letters, its pieces cover them, and what is
// under a pixel is a place of the text. If some width is missing, giving the ones that it asks for
// is always enough.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CURSORS_MAX 6U
#define MARKS_MAX 8U
#define ROWS_MAX 24U
#define STEPS_MAX 150U
#define TURNS_MAX 4096U
#define LETTERS_MAX 64U

typedef struct world {
    const uint8_t *data;
    size_t left;
    blk_document *document;
    blk_editor *editor;
    blk_view *view;
    blk_decorations *decorations;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_echoes *echoes[2]; // Of the selection, and of the word.
    blk_document_indents *indents;
    blk_folds *folds;
    blk_growing *growing;
    blk_sticky *sticky;
    blk_view_settings settings;
    uint32_t bidi_bytes_max;
    blk_mark marks[MARKS_MAX]; // Of anything: most calls refuse the ones of others.
} world;

static uint32_t take(world *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static const char *const words[] = {"\n", "\n\n\n", "\t", "    ", "{", "}", "([", ")", "a", "word ",
    "const a = 1;\n", "\xE4\xBD\xA0\xE5\xA5\xBD", "\xF0\x9F\x98\x80", "e\xCC\x81", "\x01", "/* x",
    "\xD7\x90\xD7\x91", "a long line that has to wrap, with some words\n", "\xC2\xA0", ","};

static blk_piece take_word(world *self) {
    const char *word = words[take(self) % (sizeof(words) / sizeof(words[0]))];
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

// Mostly a place of the text, and sometimes the middle of a letter or anywhere.
static uint64_t take_place(world *self) {
    const uint64_t any = ((uint64_t)take(self) << 8U) | take(self);
    if (any >= 0xFFF0) return UINT64_MAX - (any & 15U);
    const uint64_t end = blk_text_end(blk_document_text(self->document)).byte;
    uint64_t place = any % (end + 1U);
    blk_place found;
    if (any >= 0xFF00) return place;
    while (blk_text_place(blk_document_text(self->document), place, &found) != BLK_OK) place -= 1;
    return place;
}

static void place_check(const world *self, uint64_t place) {
    blk_place found;
    TEST_CHECK(blk_text_place(blk_document_text(self->document), place, &found) == BLK_OK);
}

// Gives some of the widths that are missing: a letter has always the same one.
static void widths_give(world *self) {
    blk_letter_width letters[4];
    const uint32_t missing = blk_view_widths_missing(self->view, letters, 4);
    if (missing == 0) {
        blk_view_widths_clear(self->view);
        return;
    }
    const uint32_t count = missing < 4 ? missing : 4;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(letters[index].text_bytes > 0);
        letters[index].width = 1U + (letters[index].text[letters[index].text_bytes - 1U] % 30U);
    }
    TEST_CHECK(blk_view_widths_set(self->view, letters, count) == BLK_OK);
}

static void row_check(const blk_frame *frame, uint32_t index) {
    const blk_frame_row *row = &frame->rows[index];
    TEST_CHECK(row->text <= frame->text_bytes && row->bytes <= frame->text_bytes - row->text);
    TEST_CHECK(row->height > 0);
    if (index > 0) {
        TEST_CHECK(row->row == row[-1].row + 1U);
        TEST_CHECK(row->top >= row[-1].top + row[-1].height);
    }
    TEST_CHECK(row->pieces + row->pieces_count <= frame->pieces_count);
    const uint32_t without = BLK_PIECE_BEFORE | BLK_PIECE_AFTER | BLK_PIECE_WIDTH;
    uint32_t at = 0;
    for (uint32_t each = 0; each < row->pieces_count; each += 1) {
        const blk_row_piece *piece = &frame->pieces[row->pieces + each];
        TEST_CHECK(piece->range.start == at);
        TEST_CHECK(piece->range.end >= at);
        TEST_CHECK((piece->range.end == at) == ((piece->flags & without) != 0));
        TEST_CHECK(piece->looks + piece->looks_count <= frame->looks_count);
        at = piece->range.end;
    }
    if (frame->left_out == 0) TEST_CHECK(at == row->bytes);
    TEST_CHECK(row->decorations + row->decorations_count <= frame->decorations_count);
}

static void frame_check(const blk_frame *frame) {
    TEST_CHECK(frame->rows_count <= ROWS_MAX);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) row_check(frame, index);
    for (uint32_t index = 0; index < frame->cursors_count; index += 1) {
        const blk_frame_cursor *cursor = &frame->cursors[index];
        TEST_CHECK(cursor->selection < CURSORS_MAX && cursor->row < frame->rows_count);
    }
    for (uint32_t index = 0; index < frame->selections_count; index += 1) {
        const blk_frame_selection *part = &frame->selections[index];
        TEST_CHECK(part->selection < CURSORS_MAX && part->row < frame->rows_count);
        TEST_CHECK(part->range.start <= part->range.end);
    }
    for (uint32_t index = 0; index < frame->zones_count; index += 1) {
        TEST_CHECK(frame->zones[index].height > 0);
    }
}

// One letter of a row. The frame asked for the widths of what it shows: only what it left out may
// lack them.
static void letter_get(world *self, const blk_frame *frame, uint32_t row, uint32_t first,
    blk_row_letter *one, uint32_t *count) {
    for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const blk_result result = blk_view_letters(self->view, row, first, one, 1, count);
        if (result == BLK_OK) return;
        TEST_CHECK(result == BLK_NEEDS_WIDTHS);
        TEST_CHECK(frame->left_out > 0);
        widths_give(self);
    }
    TEST_CHECK(false);
}

#define RUNS_MAX 160U

// The view may keep the order of a line. With other settings it cannot.
static void runs_fresh_check(
    world *self, uint32_t row, const blk_row_run *runs, uint32_t runs_count) {
    static blk_row_run fresh[RUNS_MAX];
    blk_view_settings other = self->settings;
    other.direction = (other.direction + 1U) % 3U;
    TEST_CHECK(blk_view_settings_set(self->view, &other) == BLK_OK);
    TEST_CHECK(blk_view_settings_set(self->view, &self->settings) == BLK_OK);
    uint32_t count = 0;
    TEST_CHECK(blk_view_runs(self->view, row, 0, fresh, RUNS_MAX, &count) == BLK_OK);
    TEST_CHECK(count == runs_count);
    TEST_CHECK(memcmp(fresh, runs, sizeof(fresh[0]) * count) == 0);
}

// The runs of a row go from its left side to the right one and have each byte once, and the boxes
// of a part of it are inside, apart from each other.
static void runs_check(world *self, const blk_frame *frame) {
    const blk_frame_row *row = &frame->rows[frame->rows_count / 2U];
    static blk_row_run runs[RUNS_MAX];
    uint32_t count = 0;
    // Without the widths there is nothing to say, and `letters_check` waits for them.
    if (blk_view_runs(self->view, row->row, 0, runs, RUNS_MAX, &count) != BLK_OK) return;
    TEST_CHECK(count <= RUNS_MAX);
    const bool is_ordered = (row->flags & BLK_FRAME_ROW_IS_ORDERED) != 0;
    TEST_CHECK(!is_ordered || self->bidi_bytes_max > 0);
    if (!is_ordered) TEST_CHECK(count == 1 && runs[0].level == 0);
    if (self->bidi_bytes_max > 0) runs_fresh_check(self, row->row, runs, count);
    uint64_t left = runs[0].left;
    uint32_t bytes = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(runs[index].left == left && runs[index].right >= left);
        left = runs[index].right;
        bytes += runs[index].range.end - runs[index].range.start;
        for (uint32_t other = 0; other < index; other += 1) {
            TEST_CHECK(runs[other].range.end <= runs[index].range.start ||
                       runs[index].range.end <= runs[other].range.start);
        }
    }
    if (frame->left_out != 0) return;
    TEST_CHECK(bytes == row->bytes && left == row->width);
    TEST_CHECK(count == 0 || runs[0].left == row->start_width);
    static blk_row_box boxes[RUNS_MAX];
    const blk_row_range all = {.end = row->bytes};
    TEST_CHECK(blk_view_boxes(self->view, row->row, all, boxes, RUNS_MAX, &count) == BLK_OK);
    TEST_CHECK(count == (row->width > row->start_width ? 1U : 0U));
    if (count > 0) TEST_CHECK(boxes[0].left == row->start_width && boxes[0].right == row->width);
    const blk_row_range some = {.start = row->bytes / 3U, .end = row->bytes - (row->bytes / 3U)};
    TEST_CHECK(blk_view_boxes(self->view, row->row, some, boxes, RUNS_MAX, &count) == BLK_OK);
    TEST_CHECK(count <= RUNS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(boxes[index].left < boxes[index].right && boxes[index].right <= row->width);
        TEST_CHECK(
            boxes[index].left >= (index > 0 ? boxes[index - 1U].right + 1U : row->start_width));
    }
}

// The letters of one of the rows cover it.
static void letters_check(world *self, const blk_frame *frame) {
    const blk_frame_row *row = &frame->rows[frame->rows_count / 2U];
    const bool is_ordered = (row->flags & BLK_FRAME_ROW_IS_ORDERED) != 0;
    uint64_t sum = row->start_width;
    uint64_t left = row->start_width;
    uint32_t at = 0;
    uint32_t count = 1;
    for (uint32_t first = 0; first < count; first += 1) {
        blk_row_letter one;
        letter_get(self, frame, row->row, first, &one, &count);
        if (first == count) break;
        TEST_CHECK(one.range.start == at && one.range.end >= at);
        TEST_CHECK(is_ordered || one.left == left);
        TEST_CHECK(one.right >= one.left);
        if (is_ordered && frame->left_out == 0) {
            TEST_CHECK(one.left >= row->start_width && one.right <= row->width);
        }
        sum += one.right - one.left;
        at = one.range.end;
        left = one.right;
    }
    if (frame->left_out == 0) TEST_CHECK(at == row->bytes && sum == row->width);
    TEST_CHECK(is_ordered || sum == left);
}

// Asks for a frame until there is one.
static blk_frame frame_get(world *self) {
    blk_frame frame = {.size = sizeof(frame)};
    for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const blk_result result = blk_view_frame(self->view, &frame);
        if (result == BLK_OK) return frame;
        TEST_CHECK(result == BLK_NEEDS_WIDTHS);
        TEST_CHECK((self->settings.flags & BLK_VIEW_MEASURES_LETTERS) != 0);
        widths_give(self);
    }
    TEST_CHECK(false);
    return frame;
}

static void look(world *self) {
    static uint64_t stamps[ROWS_MAX];
    blk_frame frame = frame_get(self);
    frame_check(&frame);
    if (frame.rows_count > 0) {
        letters_check(self, &frame);
        runs_check(self, &frame);
    }
    const uint32_t count = frame.rows_count;
    for (uint32_t index = 0; index < count; index += 1) stamps[index] = frame.rows[index].stamp;
    const bool is_whole = frame.left_out == 0 && frame.is_late == 0;
    const uint64_t top = frame.scroll_top;
    // Nothing happened, so nothing has to be painted again.
    frame = frame_get(self);
    TEST_CHECK(frame.scroll_top == top);
    TEST_CHECK(frame.rows_count == count);
    for (uint32_t index = 0; index < count && is_whole; index += 1) {
        TEST_CHECK(frame.rows[index].stamp == stamps[index]);
    }
    blk_view_info info = {.size = sizeof(info)};
    if (blk_view_info_get(self->view, &info) != BLK_OK) return;
    TEST_CHECK(info.scroll_top == top);
    TEST_CHECK(info.height >= info.scroll_top + self->settings.height);
    TEST_CHECK(info.width >= info.scroll_left + self->settings.width);
}

// The lines that stay at the top, which are painted as any other.
static void look_at_top(world *self) {
    uint32_t ends[BLK_STICKY_MAX];
    blk_frame frame = {.size = sizeof(frame)};
    blk_result result = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && result == BLK_NEEDS_WIDTHS; turn += 1) {
        result = blk_sticky_frame(self->sticky, &frame, ends);
        if (result == BLK_NEEDS_WIDTHS) widths_give(self);
    }
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(frame.rows_count <= 4U);
    TEST_CHECK(frame.selections_count == 0 && frame.cursors_count == 0);
    const uint64_t lines = blk_text_end(blk_document_text(self->document)).line + 1U;
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        TEST_CHECK(ends[index] < lines);
        if (index > 0) TEST_CHECK(ends[index] <= ends[index - 1U]);
    }
}

static void act_command(world *self) {
    static const uint32_t common[] = {BLK_DO_TYPE, BLK_DO_DOWN, BLK_DO_DOWN + 1U, BLK_DO_END,
        BLK_DO_BOTTOM, BLK_DO_TOP, BLK_DO_UNDO, BLK_DO_REDO};
    const uint32_t which = take(self);
    const uint32_t kind = which < 160 ? common[which % 8U] : which % (BK_API_DO_LAST + 1U);
    const blk_piece text = take_word(self);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = take(self) % 16U,
        .count = take(self) % 8U,
        .place = take_place(self),
        .aside = take(self) % 6U,
        .text = text.text,
        .text_bytes = text.text_bytes};
    const blk_document_info before = {.size = sizeof(before)};
    blk_document_info now = before;
    TEST_CHECK(blk_document_info_get(self->document, &now) == BLK_OK);
    const uint64_t version = now.version;
    const blk_result result = blk_editor_do(self->editor, &command, NULL);
    if (result != BLK_NEEDS_WIDTHS) return;
    TEST_CHECK(blk_document_info_get(self->document, &now) == BLK_OK);
    TEST_CHECK(now.version == version);
}

// Two folds may start in one line until their next steps, and the top is asked for before (#154).
static void act_join(world *self) {
    static const uint32_t kinds[] = {BLK_DO_DELETE_RIGHT, BLK_DO_DELETE_LINES, BLK_DO_JOIN_LINES};
    const uint64_t place = take_place(self);
    const blk_selection there = {.anchor = place, .cursor = place};
    (void)blk_editor_select(self->editor, &there, 1, NULL);
    (void)blk_editor_do(self->editor,
        &(blk_editor_command){.size = sizeof(blk_editor_command), .kind = BLK_DO_END}, NULL);
    const blk_editor_command join = {.size = sizeof(join), .kind = kinds[take(self) % 3U]};
    (void)blk_editor_do(self->editor, &join, NULL);
    look_at_top(self);
}

static void act_select(world *self) {
    blk_selection selections[CURSORS_MAX];
    const uint32_t count = 1U + (take(self) % CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        selections[index] = (blk_selection){.anchor = take_place(self), .cursor = take_place(self)};
    }
    (void)blk_editor_select(self->editor, selections, count, NULL);
}

// The app changes the document without the editor.
static void act_beside(world *self) {
    const uint64_t one = take_place(self);
    const uint64_t other = (take(self) & 1U) == 0 ? one : take_place(self);
    const blk_piece text = take_word(self);
    const blk_edit edit = {.start = one < other ? one : other,
        .end = one < other ? other : one,
        .text = text.text,
        .text_bytes = text.text_bytes,
        .flags = take(self) % 2U == 0 ? 0 : BLK_EDIT_MOVES_ANCHORS};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const uint32_t kind = take(self) % 3U;
    if (kind == 0) (void)blk_document_undo(self->document, NULL);
    if (kind == 1) (void)blk_document_redo(self->document, NULL);
    if (kind == 2) (void)blk_document_edit(self->document, &command, NULL);
}

static void act_item(world *self) {
    blk_mark *mark = &self->marks[take(self) % MARKS_MAX];
    const uint64_t start = take_place(self);
    const uint64_t end = (take(self) & 1U) == 0 ? start : take_place(self);
    const uint32_t kind = take(self) % 9U;
    if (kind == 0) (void)blk_view_hint_remove(self->view, *mark);
    if (kind == 1) (void)blk_view_zone_remove(self->view, *mark);
    if (kind == 2) (void)blk_view_tall_remove(self->view, *mark);
    if (kind == 3) (void)blk_decorations_remove(self->decorations, *mark);
    if (kind == 4) (void)blk_view_zone_change(self->view, *mark, take(self));
    if (kind == 5) {
        const blk_hint hint = {.size = sizeof(hint),
            .marks = take(self) % 8U,
            .start = start,
            .end = end,
            .is_after = take(self) % 2U,
            .stops = take(self) % 4U,
            .width = take(self) % 40U,
            .text = take_word(self)};
        (void)blk_view_hint_add(self->view, &hint, mark);
    }
    if (kind == 6) {
        const blk_zone zone = {.size = sizeof(zone),
            .flags = take(self) % 16U,
            .place = start,
            .height = take(self) * 7U,
            .min_width = take(self),
            .ordinal = (int32_t)(take(self) % 4U) - 2};
        (void)blk_view_zone_add(self->view, &zone, mark);
    }
    if (kind == 7) {
        const uint32_t height = (1U + (take(self) % 4U)) * (BLK_ROW_PARTS / 2U);
        (void)blk_view_tall_add(self->view, start, end, height, mark);
    }
    if (kind == 8) {
        const blk_decoration_options options = {.size = sizeof(options),
            .marks = take(self) % 8U,
            .start = start,
            .end = end,
            .decoration = {.look = take(self),
                .owner = take(self) % 3U,
                .paint = (uint16_t)((take(self) << 4U) ^ take(self)),
                .flags = (uint8_t)take(self),
                .lane = (uint8_t)(take(self) % 9U)}};
        (void)blk_decorations_add(self->decorations, &options, mark);
    }
}

static void act_lines(world *self) {
    const uint32_t line = take(self) % 32U;
    const uint32_t lines = take(self) % 16U;
    const bool is_hiding = take(self) % 3U != 0;
    const blk_result result = is_hiding ? blk_view_lines_hide(self->view, line, lines)
                                        : blk_view_lines_show(self->view, line, lines);
    TEST_CHECK(result == BLK_OK || result == BLK_INVALID || result == BLK_LIMIT_REACHED);
}

static blk_view_settings take_settings(world *self) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.flags = ((take(self) << 8U) | take(self)) % 1024U;
    settings.width = take(self) * 2U;
    settings.height = take(self) % 200U;
    settings.row_height = 9U + (take(self) % 4U);
    settings.units = 1U + (take(self) % 8U);
    settings.narrow = 1U + (take(self) % 16U);
    settings.wide = settings.narrow * 2U;
    settings.control = settings.narrow;
    settings.wrap = take(self) % 4U;
    settings.wrap_override_first = take(self) % 5U;
    settings.wrap_override_last = BLK_WRAP_INHERIT;
    settings.wrap_column = take(self) % 40U;
    settings.wrap_indent = take(self) % 4U;
    settings.space_top = take(self) % 20U;
    settings.space_bottom = take(self) % 20U;
    settings.bar_width = take(self) % 12U;
    settings.bar_height = take(self) % 12U;
    settings.rows_around = take(self) % 6U;
    settings.whitespace = take(self) % 5U;
    settings.row_bytes_max = take(self) % 64U;
    settings.colour_lines = take(self) % 8U;
    settings.owner = take(self) % 3U;
    if (self->bidi_bytes_max > 0) settings.direction = take(self) % 3U;
    return settings;
}

static void look_near(world *self) {
    blk_range ranges[4];
    uint32_t count = 0;
    const uint32_t more = take(self) % 40U;
    blk_result result = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && result == BLK_NEEDS_WIDTHS; turn += 1) {
        result = blk_view_near(self->view, more, ranges, 4, &count);
        if (result != BLK_NEEDS_WIDTHS) break;
        TEST_CHECK((self->settings.flags & BLK_VIEW_MEASURES_LETTERS) != 0);
        widths_give(self);
    }
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(count > 0);
    for (uint32_t index = 0; index < count && index < 4U; index += 1) {
        place_check(self, ranges[index].start);
        place_check(self, ranges[index].end);
        if (index > 0) TEST_CHECK(ranges[index].start > ranges[index - 1U].end);
    }
}

static void act_view(world *self) {
    const uint32_t kind = take(self) % 8U;
    if (kind == 7) look_near(self);
    if (kind == 0) {
        const blk_view_settings settings = take_settings(self);
        TEST_CHECK(blk_view_settings_set(self->view, &settings) == BLK_OK);
        self->settings = settings;
        blk_view_settings now = {.size = sizeof(now)};
        TEST_CHECK(blk_view_settings_get(self->view, &now) == BLK_OK);
        now.flags &= ~BLK_VIEW_KEEPS_BREAKS;
        now.break_before = settings.break_before;
        now.break_after = settings.break_after;
        TEST_CHECK(memcmp(&now, &settings, sizeof(now)) == 0);
    }
    if (kind == 1) (void)blk_view_scroll_set(self->view, (uint64_t)take(self) * 9U, take(self));
    if (kind == 2) {
        const uint64_t start = take_place(self);
        (void)blk_view_reveal(
            self->view, start, take_place(self), take(self) % 8U, take(self) % 9U);
    }
    if (kind == 3) (void)blk_view_step(self->view);
    if (kind == 4) blk_view_widest_add(self->view, take(self) * 5U);
    if (kind == 5) blk_view_widths_clear(self->view);
    if (kind == 6) {
        blk_decorations *decorations = take(self) % 4U == 0 ? NULL : self->decorations;
        TEST_CHECK(blk_view_decorations_set(self->view, decorations) == BLK_OK);
    }
}

static void act_brackets(world *self) {
    const uint32_t kind = take(self) % 4U;
    blk_bracket_pair pair;
    if (kind == 0) {
        const blk_bracket_looks looks = {.size = sizeof(looks),
            .shows = take(self) % 3U,
            .match = {.look = 9, .paint = BLK_PAINT_BACK | BLK_PAINT_RULER},
            .look_first = 20,
            .looks_count = take(self) % 4U,
            .look_unexpected = 30,
            .is_by_kind = take(self) % 2U};
        TEST_CHECK(blk_view_brackets_set(self->view, &looks) == BLK_OK);
    }
    if (kind == 1) (void)blk_document_brackets_run(self->brackets, take(self));
    if (kind == 2) {
        const uint64_t place = take_place(self);
        if (blk_document_brackets_pair(self->brackets, take(self) % 3U, place, &pair) != BLK_OK) {
            return;
        }
        place_check(self, pair.open.start);
        place_check(self, pair.end);
        TEST_CHECK(pair.open.end <= pair.close.start && pair.close.end == pair.end);
    }
    if (kind == 3) {
        blk_document_brackets *brackets = take(self) % 4U == 0 ? NULL : self->brackets;
        TEST_CHECK(blk_editor_brackets_set(self->editor, brackets) == BLK_OK);
    }
}

static void echoes_check(world *self, blk_echoes *echoes) {
    blk_echo found[8];
    const uint32_t count = blk_echoes_find(echoes, take_place(self), UINT64_MAX, found, 8);
    for (uint32_t index = 0; index < count && index < 8U; index += 1) {
        place_check(self, found[index].range.start);
        place_check(self, found[index].range.end);
        TEST_CHECK(found[index].range.start <= found[index].range.end);
        if (index == 0) continue;
        // The ones that the app gave may be one over another.
        TEST_CHECK(found[index].range.start >= found[index - 1U].range.start);
        TEST_CHECK(found[index].range.end >= found[index - 1U].range.end);
    }
}

static void act_echoes(world *self) {
    const uint32_t place = take(self) % 2U;
    blk_echoes *echoes = self->echoes[place];
    const uint32_t kind = take(self) % 8U;
    if (kind == 0) (void)blk_echoes_of_selection(echoes, take(self) % 2U, take(self) % 32U);
    if (kind == 1) (void)blk_echoes_of_word(echoes);
    if (kind == 2) (void)blk_echoes_step(echoes, take(self) * 16U);
    if (kind == 3) echoes_check(self, echoes);
    if (kind == 4) (void)blk_echoes_go(echoes, take(self) % 2U);
    if (kind == 5) blk_echoes_clear(echoes);
    if (kind == 6) {
        blk_echo given[2] = {{.kind = take(self) % 4U}, {.kind = take(self) % 3U}};
        for (uint32_t index = 0; index < 2U; index += 1) {
            given[index].range.start = take_place(self);
            given[index].range.end = take_place(self);
        }
        (void)blk_echoes_give(echoes, given, 1U + (take(self) % 2U));
    }
    if (kind == 7) {
        blk_echoes *shown = take(self) % 4U == 0 ? NULL : echoes;
        TEST_CHECK(blk_view_echoes_set(self->view, place, shown) == BLK_OK);
    }
}

static void act_folds(world *self) {
    uint32_t state = 0;
    if (take(self) % 2U == 0) {
        TEST_CHECK(blk_folds_step(self->folds, &state) == BLK_OK);
        return;
    }
    const blk_folds_command command = {
        .size = sizeof(command), .kind = take(self) % 19U, .levels = take(self) % 4U};
    (void)blk_folds_do(self->folds, &command);
}

// What is under a pixel is a place, and its box is on its row.
static void act_hit(world *self) {
    const int32_t x = (int32_t)(take(self) * 3U) - 60;
    const int32_t y = (int32_t)take(self) - 30;
    blk_view_hit hit = {.size = sizeof(hit)};
    if (blk_view_hit_get(self->view, x, y, &hit) != BLK_OK) return;
    place_check(self, hit.place);
    blk_view_box box = {.size = sizeof(box)};
    if (blk_view_box_get(self->view, hit.place, hit.aside, &box) != BLK_OK) return;
    TEST_CHECK(box.row == hit.row);
    blk_ruler_mark marks[4];
    (void)blk_view_ruler(self->view, take(self), take(self), marks, 4);
    uint32_t always = 0;
    TEST_CHECK(blk_view_lanes(self->view, &always) >= 1);
    (void)blk_view_lanes_at(self->view, take(self), always);
}

// They never change, so every run has the same ones.
static const blk_languages *languages_get(void) {
    static app_memory memory;
    static blk_languages *languages;
    if (languages == NULL) {
        const blk_allocator allocator = app_allocator(&memory);
        const blk_grammar *const grammars[] = {blk_grammar_typescript()};
        TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
    }
    return languages;
}

static void world_open(world *self, app_memory *memory) {
    const blk_allocator allocator = app_allocator(memory);
    static const char text[] = "one\n\ttwo three four\n\nif (a) {\n  b();\n}\nfive six\n";
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = take(self) % sizeof(text),
        .text_bytes_max = 8192};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS_MAX,
        .allocator = allocator,
        .document = self->document,
        .edits_max = 256,
        .text_bytes_max = 4096,
        .undo_groups_max = 16,
        .undo_selections_max = 64,
        .line_bytes_max = 1024,
        .closed_max = 8,
        .sort_lines_max = 64};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
    TEST_CHECK(blk_decorations_create(&allocator, self->document, MARKS_MAX, &self->decorations) ==
               BLK_OK);
    const uint32_t shape = take(self);
    const blk_languages *languages = (shape & 4U) != 0 ? NULL : languages_get();
    if ((shape & 1U) != 0) {
        const blk_document_colours_options colours = {.size = sizeof(colours),
            .command_lines = 4,
            .allocator = allocator,
            .languages = languages,
            .document = self->document};
        TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
        TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    }
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .brackets_max = 64,
        .allocator = allocator,
        .colours = self->colours,
        .languages = languages,
        .document = self->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    // As long as a row, or longer than most lines.
    if ((shape & 8U) != 0) self->bidi_bytes_max = (shape & 16U) != 0 ? 64U : 512U;
    self->settings = take_settings(self);
    const bool is_small = (shape & 2U) != 0;
    const blk_view_options view = {.size = sizeof(view),
        .spans_max = 256,
        .zones_max = 8,
        .tall_max = 4,
        .hints_max = 8,
        .hint_bytes_max = 256,
        .letters_max = LETTERS_MAX,
        .rows_max = is_small ? 6U : ROWS_MAX,
        .text_bytes_max = is_small ? 128U : 4096U,
        .row_bytes_max = 64,
        .pieces_max = is_small ? 16U : 1024U,
        .tokens_max = 64,
        .decorations_max = is_small ? 4U : 256U,
        .selections_max = 128,
        .allocator = allocator,
        .editor = self->editor,
        .settings = &self->settings,
        .bidi_bytes_max = self->bidi_bytes_max};
    TEST_CHECK(blk_view_create(&view, &self->view) == BLK_OK);
}

// What goes with the editor and its view.
static void parts_open(world *self, app_memory *memory) {
    const blk_allocator allocator = app_allocator(memory);
    for (uint32_t place = 0; place < 2U; place += 1) {
        const blk_echoes_options echoes = {.size = sizeof(echoes),
            .text_bytes_max = 256,
            .matches_max = 16,
            .allocator = allocator,
            .looks = {{.look = 50, .paint = BLK_PAINT_BACK | BLK_PAINT_RULER},
                {.look = 51, .paint = BLK_PAINT_BACK}, {.look = 52, .paint = BLK_PAINT_BACK}}};
        TEST_CHECK(blk_echoes_create(&echoes, &self->echoes[place]) == BLK_OK);
        TEST_CHECK(blk_echoes_open(self->echoes[place], self->editor) == BLK_OK);
    }
    TEST_CHECK(blk_growing_create(&allocator, CURSORS_MAX, &self->growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(self->editor, self->growing, take(self) % 4U) == BLK_OK);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = allocator,
        .document = self->document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {
        .size = sizeof(folds), .limit = 64, .allocator = allocator, .editor = self->editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
    const blk_sticky_options sticky = {
        .size = sizeof(sticky), .lines_max = 4, .allocator = allocator, .view = self->view};
    TEST_CHECK(blk_sticky_create(&sticky, &self->sticky) == BLK_OK);
}

static void parts_close(world *self) {
    blk_sticky_destroy(self->sticky);
    for (uint32_t place = 0; place < 2U; place += 1) {
        TEST_CHECK(blk_view_echoes_set(self->view, place, NULL) == BLK_OK);
        blk_echoes_destroy(self->echoes[place]);
    }
    blk_folds_destroy(self->folds);
    TEST_CHECK(blk_editor_indents_set(self->editor, NULL) == BLK_OK);
    blk_document_indents_destroy(self->indents);
    TEST_CHECK(blk_editor_growing_set(self->editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(self->growing);
}

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static world self;
    self = (world){.data = data, .left = size_bytes};
    app_memory memory = {.allocations = 0};
    world_open(&self, &memory);
    parts_open(&self, &memory);
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) {
        const uint32_t what = take(&self) % 23U;
        if (what < 5) act_command(&self);
        if (what == 5) act_select(&self);
        if (what == 6 || what == 7) act_beside(&self);
        if (what >= 8 && what < 11) act_item(&self);
        if (what == 11) act_lines(&self);
        if (what == 12) act_view(&self);
        if (what == 13) act_hit(&self);
        if (what == 14 || what == 15) act_brackets(&self);
        if (what == 16 || what == 17) look(&self);
        if (what == 18 || what == 19) act_echoes(&self);
        if (what == 20) look_at_top(&self);
        if (what == 21) act_folds(&self);
        if (what == 22) act_join(&self);
    }
    look(&self);
    look_at_top(&self);
    parts_close(&self);
    blk_view_destroy(self.view);
    blk_editor_destroy(self.editor);
    blk_document_brackets_destroy(self.brackets);
    if (self.colours != NULL) blk_document_colours_destroy(self.colours);
    blk_decorations_destroy(self.decorations);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
    return 0;
}
