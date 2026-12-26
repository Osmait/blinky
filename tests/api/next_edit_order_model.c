#include "api/next_edit_order_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LETTERS_MAX 48U
#define WRITTEN_MAX 24U
#define LETTER_BYTES 4U
#define BYTES_MAX (((LETTERS_MAX + WRITTEN_MAX) * LETTER_BYTES) + 1U)
#define COLUMNS 320U // More than any line has.
#define SCREEN 1000U // All the lines.
#define BOXES_MAX 256U
#define PARTS_MAX 64U

typedef struct bytes_left {
    const uint8_t *data;
    uint32_t left;
} bytes_left;

static uint32_t take(bytes_left *self, uint32_t below) {
    TEST_CHECK(below > 0);
    if (self->left == 0) return 0;
    self->left -= 1U;
    const uint32_t value = self->data[0];
    self->data = &self->data[1];
    return value % below;
}

// Letters by their number, so that a text may be written in two alphabets.
typedef struct letters {
    uint8_t of[LETTERS_MAX];
    uint32_t count;
} letters;

typedef const char *const alphabet;

// The rules of words are other ones in ASCII, so these two are not.
static alphabet greek[] = {"\xCE\xB1", "\xCE\xB2", " ", ")", "\n", "\t", "(", "\xCE\xB3"};
static alphabet hebrew[] = {"\xD7\x90", "\xD7\x91", " ", ")", "\n", "\t", "(", "\xD7\x92"};
static alphabet both[] = {
    "a", "\xD7\x90", " ", "\xD7\x91", "\n", "\t", "(", ")", "1", "b", "\xD8\xA7", "+"};
#define MIRROR_LETTERS 8U
#define BOTH_LETTERS 12U

static letters letters_take(bytes_left *data, uint32_t most, uint32_t kinds) {
    letters made = {.count = take(data, most + 1U)};
    for (uint32_t at = 0; at < made.count; at += 1) made.of[at] = (uint8_t)take(data, kinds);
    return made;
}

// Where each letter starts, and the end of the last one.
typedef struct written {
    char text[BYTES_MAX];
    uint32_t starts[LETTERS_MAX + 1U];
    uint32_t bytes;
} written;

static void write_letters(written *to, const letters *what, alphabet *from) {
    to->bytes = 0;
    for (uint32_t at = 0; at < what->count; at += 1) {
        const uint32_t bytes = (uint32_t)strlen(from[what->of[at]]);
        to->starts[at] = to->bytes;
        TEST_CHECK(to->bytes + bytes < BYTES_MAX);
        (void)memcpy(&to->text[to->bytes], from[what->of[at]], bytes);
        to->bytes += bytes;
    }
    to->starts[what->count] = to->bytes;
    to->text[to->bytes] = '\0';
}

typedef struct scene {
    letters text;
    letters edit;
    uint32_t start; // Letters.
    uint32_t end;
    uint32_t cursor;
    uint32_t columns;
    uint32_t height;
    uint32_t flags;
    bool wraps;
    bool is_rename;
} scene;

static scene scene_take(bytes_left *data, uint32_t kinds) {
    scene made = {.text = letters_take(data, LETTERS_MAX, kinds)};
    made.edit = letters_take(data, WRITTEN_MAX, kinds);
    made.start = take(data, made.text.count + 1U);
    made.end = made.start + take(data, made.text.count - made.start + 1U);
    made.cursor = take(data, made.text.count + 1U);
    made.wraps = take(data, 4) == 0;
    made.columns = COLUMNS;
    if (made.wraps) made.columns = 12U + take(data, 24);
    made.flags = take(data, 8);
    made.height = SCREEN;
    if (take(data, 4) == 0) made.height = 20U + take(data, 30);
    if (take(data, 2) == 0) made.flags |= BLK_SHOW_NOT_FAR;
    if (take(data, 8) == 0) made.flags |= BLK_SHOW_MARKS;
    made.is_rename = take(data, 6) == 0;
    return made;
}

// Whether it writes what there is.
static bool scene_is_nothing(const scene *what) {
    const uint32_t count = what->end - what->start;
    return count == what->edit.count &&
           memcmp(&what->text.of[what->start], what->edit.of, count) == 0;
}

typedef struct painter {
    view_world world;
    written text;
    written edit;
    blk_next_edit *next_edit;
    blk_next_edit_shown shown;
} painter;

static void painter_open(painter *self, const char *text, const scene *what, uint32_t direction) {
    blk_view_settings settings = view_world_settings();
    settings.width = what->columns * (uint32_t)WORLD_COLUMN;
    settings.height = what->height;
    if (what->wraps) {
        settings.wrap = BLK_WRAP_ON;
        settings.wrap_indent = BLK_WRAP_INDENT_NONE;
    }
    view_world_open(&self->world, text, &settings);
    blk_view_destroy(self->world.view);
    blk_view_options options = view_world_options(&self->world);
    self->world.settings = settings;
    self->world.settings.direction = direction;
    options.bidi_bytes_max = 1000;
    TEST_CHECK(blk_view_create(&options, &self->world.view) == BLK_OK);
}

static void painter_show(painter *self, const scene *what) {
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor,
        .pieces_max = 32,
        .text_bytes_max = 1024,
        .lines_max = 64,
        .boxes_max = BOXES_MAX,
        .lines_bytes_max = 2048};
    TEST_CHECK(blk_next_edit_create(&options, &self->next_edit) == BLK_OK);
    view_world_cursor(&self->world, self->text.starts[what->cursor]);
    const blk_offer one = {.size = sizeof(one),
        .flags = what->is_rename ? BLK_OFFER_RENAME : 0,
        .edit = {.start = self->text.starts[what->start],
            .end = self->text.starts[what->end],
            .text = {.text = (const uint8_t *)self->edit.text, .text_bytes = self->edit.bytes},
            .id = 1}};
    TEST_CHECK(blk_next_edit_offer(self->next_edit, &one) == BLK_OK);
    self->shown = (blk_next_edit_shown){.size = sizeof(self->shown)};
    TEST_CHECK(blk_next_edit_show(self->next_edit, what->flags, &self->shown) == BLK_OK);
    TEST_CHECK(self->shown.left_out == 0);
}

static void painter_close(painter *self) {
    if (self->next_edit != NULL) blk_next_edit_destroy(self->next_edit);
    self->next_edit = NULL;
    view_world_close(&self->world);
}

// In a mirror ------------------------------------------------------------------------------------

static bool box_has_text(const blk_next_edit_box *box) {
    return box->kind == BLK_BOX_TEXT || box->kind == BLK_BOX_TEXT_FROM_RIGHT;
}

static uint32_t kind_in_mirror(uint32_t kind) {
    if (kind == BLK_BOX_TEXT) return BLK_BOX_TEXT_FROM_RIGHT;
    if (kind == BLK_BOX_TEXT_OLD) return BLK_BOX_TEXT_OLD_FROM_RIGHT;
    return kind == BLK_BOX_ARROW ? BLK_BOX_ARROW_FROM_RIGHT : kind;
}

// Whether a text starts with a letter. It may end before the letter does.
static bool letter_is(const uint8_t *text, uint32_t text_bytes, const char *letter) {
    const uint32_t bytes = (uint32_t)strlen(letter);
    return bytes <= text_bytes && memcmp(text, letter, bytes) == 0;
}

// The letters of a box, by their number in the alphabet.
static bool letters_are_same(const painter *left, const painter *right,
    const blk_next_edit_box *one, const blk_next_edit_box *other) {
    if (one->text != other->text || one->text_bytes != other->text_bytes) return false;
    uint32_t at = 0;
    while (at < one->text_bytes) {
        const uint8_t *letter = &left->shown.text[one->text + at];
        const uint32_t rest = one->text_bytes - at;
        uint32_t kind = 0;
        while (kind < MIRROR_LETTERS && !letter_is(letter, rest, greek[kind])) kind += 1U;
        TEST_CHECK(kind < MIRROR_LETTERS);
        if (!letter_is(&right->shown.text[other->text + at], rest, hebrew[kind])) return false;
        at += (uint32_t)strlen(hebrew[kind]);
    }
    return true;
}

static bool box_is_mirror(const painter *left, const painter *right, uint64_t width,
    const blk_next_edit_box *one, const blk_next_edit_box *other) {
    if (kind_in_mirror(one->kind) != other->kind) return false;
    if (one->top != other->top || one->height != other->height) return false;
    if (one->width != other->width) return false;
    // The middle of a mark is under its place, but nothing is painted before the left side.
    if (one->kind == BLK_BOX_MARK && (one->left == 0 || other->left == 0)) {
        const uint64_t sum = (uint64_t)one->left + one->width + other->left;
        return sum >= width && sum <= width + (one->width / 2U);
    }
    if ((uint64_t)one->left + one->width + other->left != width) return false;
    return one->kind != BLK_BOX_TEXT || letters_are_same(left, right, one, other);
}

// With more rows, a row in two directions is painted again from its start, and the other ones only
// from the place on. That row, which is over the new ones, is not compared here.
static bool box_is_again(const blk_next_edit_shown *shown, const blk_next_edit_box *box) {
    if (shown->way != BLK_WAY_ROWS) return false;
    uint32_t second = 0; // The second line, which this way always has.
    while (shown->text[second] != '\n') second += 1U;
    for (uint32_t at = 0; at < shown->boxes_count; at += 1) {
        const blk_next_edit_box *below = &shown->boxes[at];
        const bool is_below = below->kind == BLK_BOX_NEW ||
                              (box_has_text(below) && below->text > second);
        if (is_below && box->top >= below->top) return false;
    }
    return true;
}

static void mirror_check(const painter *left, const painter *right, uint64_t width) {
    const blk_next_edit_shown *one = &left->shown;
    const blk_next_edit_shown *other = &right->shown;
    bool is_taken[BOXES_MAX] = {false};
    uint32_t again = 0;
    bool is_out = false;
    for (uint32_t at = 0; at < one->boxes_count; at += 1) {
        is_out = is_out || (uint64_t)one->boxes[at].left + one->boxes[at].width > width;
    }
    for (uint32_t at = 0; at < other->boxes_count; at += 1) {
        const blk_next_edit_box *box = &other->boxes[at];
        if (box->kind == BLK_BOX_MARK) continue; // Half of it may be after its place.
        TEST_CHECK((uint64_t)box->left + box->width <= width);
    }
    // Something goes on after the right side, but nothing is before the left one.
    if (is_out) return;
    for (uint32_t at = 0; at < other->boxes_count; at += 1) {
        is_taken[at] = box_is_again(other, &other->boxes[at]);
        if (is_taken[at]) again += 1U;
    }
    for (uint32_t at = 0; at < one->boxes_count; at += 1) {
        if (box_is_again(one, &one->boxes[at])) continue;
        // The letters of a line come from the left, so their order is another one.
        uint32_t found = 0;
        while (found < other->boxes_count &&
               (is_taken[found] ||
                   !box_is_mirror(left, right, width, &one->boxes[at], &other->boxes[found]))) {
            found += 1U;
        }
        TEST_CHECK(found < other->boxes_count);
        is_taken[found] = true;
        again += 1U;
    }
    TEST_CHECK(again == other->boxes_count);
}

void next_edit_mirror_run(const uint8_t *actions, uint32_t action_count) {
    static painter left;
    static painter right;
    bytes_left data = {.data = actions, .left = action_count};
    const scene what = scene_take(&data, MIRROR_LETTERS);
    if (scene_is_nothing(&what)) return;
    write_letters(&left.text, &what.text, greek);
    write_letters(&left.edit, &what.edit, greek);
    write_letters(&right.text, &what.text, hebrew);
    write_letters(&right.edit, &what.edit, hebrew);
    painter_open(&left, left.text.text, &what, BLK_DIRECTION_FROM_LEFT);
    painter_open(&right, right.text.text, &what, BLK_DIRECTION_FROM_RIGHT);
    painter_show(&left, &what);
    painter_show(&right, &what);
    const blk_next_edit_shown *one = &left.shown;
    const blk_next_edit_shown *other = &right.shown;
    TEST_CHECK(one->way == other->way && one->side == other->side && one->line == other->line);
    TEST_CHECK(one->room_line == other->room_line && one->room_height == other->room_height);
    TEST_CHECK(one->room_width == other->room_width);
    mirror_check(&left, &right, (uint64_t)what.columns * WORLD_COLUMN);
    painter_close(&left);
    painter_close(&right);
}

// As it is when it is accepted --------------------------------------------------------------------

static void accepted_write(painter *self, const painter *before, const scene *what) {
    const uint32_t start = before->text.starts[what->start];
    const uint32_t end = before->text.starts[what->end];
    char *text = self->text.text;
    TEST_CHECK(before->text.bytes + before->edit.bytes < BYTES_MAX);
    (void)memcpy(text, before->text.text, start);
    (void)memcpy(&text[start], before->edit.text, before->edit.bytes);
    (void)memcpy(
        &text[start + before->edit.bytes], &before->text.text[end], before->text.bytes - end + 1U);
}

// The line of a letter of the answer, from the first one that changes, and its place in it.
typedef struct line_place {
    uint32_t line;
    uint32_t start;
} line_place;

static line_place line_place_of(const blk_next_edit_shown *shown, uint32_t at) {
    line_place found = {.start = 0};
    for (uint32_t byte = 0; byte < at; byte += 1) {
        if (shown->text[byte] != '\n') continue;
        found.line += 1U;
        found.start = byte + 1U;
    }
    return found;
}

static bool letter_is_from_right(const view_world *world, uint32_t row, uint32_t at) {
    blk_row_run runs[PARTS_MAX];
    uint32_t count = 0;
    TEST_CHECK(blk_view_runs(world->view, row, 0, runs, PARTS_MAX, &count) == BLK_OK);
    TEST_CHECK(count <= PARTS_MAX);
    for (uint32_t run = 0; run < count; run += 1) {
        if (at >= runs[run].range.start && at < runs[run].range.end)
            return runs[run].level % 2 == 1;
    }
    return false;
}

static bool line_has(const painter *after, uint32_t line, const uint8_t *text, uint32_t bytes) {
    const char *at = after->text.text;
    for (uint32_t skipped = 0; skipped < line; skipped += 1) {
        at = strchr(at, '\n');
        if (at == NULL) return false;
        at = &at[1];
    }
    return strncmp(at, (const char *)text, bytes) == 0;
}

// Where the lines of the answer start in the text after it. The first one that changes is the one
// after a place if all that goes in at the place is more lines.
static uint32_t lines_first(const painter *before, const painter *after) {
    const blk_next_edit_shown *shown = &before->shown;
    for (uint32_t first = shown->line; first <= shown->line + 1U; first += 1) {
        bool is_right = true;
        for (uint32_t at = 0; at < shown->boxes_count; at += 1) {
            const blk_next_edit_box *box = &shown->boxes[at];
            if (!box_has_text(box)) continue;
            const line_place place = line_place_of(shown, box->text);
            const uint32_t bytes = box->text + box->text_bytes - place.start;
            is_right = is_right &&
                       line_has(after, first + place.line, &shown->text[place.start], bytes);
        }
        if (is_right) return first;
    }
    TEST_CHECK(false);
    return 0;
}

// The letters of each line are as far one from another as they will be. In whole rows they are also
// where they will be.
static void text_check(const painter *before, const painter *after, bool is_in_place) {
    const blk_next_edit_shown *shown = &before->shown;
    int64_t moved[LETTERS_MAX + WRITTEN_MAX] = {0};
    bool is_known[LETTERS_MAX + WRITTEN_MAX] = {false};
    const uint32_t first = lines_first(before, after);
    for (uint32_t at = 0; at < shown->boxes_count; at += 1) {
        const blk_next_edit_box *box = &shown->boxes[at];
        if (!box_has_text(box)) continue;
        const line_place place = line_place_of(shown, box->text);
        const uint32_t line = first + place.line;
        const uint32_t start = box->text - place.start;
        blk_row_box seen[PARTS_MAX];
        uint32_t count = 0;
        const blk_row_range range = {.start = start, .end = start + box->text_bytes};
        TEST_CHECK(
            blk_view_boxes(after->world.view, line, range, seen, PARTS_MAX, &count) == BLK_OK);
        TEST_CHECK(count == 1);
        TEST_CHECK((seen[0].right - seen[0].left) / 4U == box->width);
        TEST_CHECK(letter_is_from_right(&after->world, line, start) ==
                   (box->kind == BLK_BOX_TEXT_FROM_RIGHT));
        const int64_t own = (int64_t)box->left - (int64_t)(seen[0].left / 4U);
        TEST_CHECK(!is_in_place || own == 0);
        TEST_CHECK(!is_known[place.line] || moved[place.line] == own);
        is_known[place.line] = true;
        moved[place.line] = own;
    }
}

// What goes out of one line is where the view says.
static void old_check(const painter *before, const scene *what) {
    const char *text = before->text.text;
    const uint32_t start = before->text.starts[what->start];
    const uint32_t end = before->text.starts[what->end];
    const blk_next_edit_shown *shown = &before->shown;
    if (what->edit.count > 0 || shown->way != BLK_WAY_DELETION) return;
    if (memchr(&text[start], '\n', end - start) != NULL) return;
    uint32_t line = 0;
    uint32_t line_start = 0;
    for (uint32_t at = 0; at < start; at += 1) {
        if (text[at] != '\n') continue;
        line += 1U;
        line_start = at + 1U;
    }
    blk_row_box seen[PARTS_MAX];
    uint32_t count = 0;
    const blk_row_range range = {.start = start - line_start, .end = end - line_start};
    TEST_CHECK(blk_view_boxes(before->world.view, line, range, seen, PARTS_MAX, &count) == BLK_OK);
    uint32_t found = 0;
    for (uint32_t at = 0; at < shown->boxes_count; at += 1) {
        const blk_next_edit_box *box = &shown->boxes[at];
        if (box->kind != BLK_BOX_OLD_LETTERS) continue;
        TEST_CHECK(found < count);
        TEST_CHECK(box->left == seen[found].left / 4U);
        TEST_CHECK(box->left + box->width == seen[found].right / 4U);
        found += 1U;
    }
    TEST_CHECK(found == count);
}

// The app leaves the room that a row needs. The answer is the same, and it is in that room: no
// other letter of the row is under it.
static void room_check(painter *self, const scene *what) {
    if (self->shown.boxes_count == 0) return;
    blk_next_edit_box own[BOXES_MAX];
    const uint32_t own_count = self->shown.boxes_count;
    (void)memcpy(own, self->shown.boxes, own_count * sizeof(own[0]));
    const uint32_t place = (uint32_t)self->shown.room_place;
    const uint32_t width = self->shown.room_width;
    const blk_hint hint = {.size = sizeof(hint), .start = place, .end = place, .width = width * 4U};
    blk_mark added;
    TEST_CHECK(blk_view_hint_add(self->world.view, &hint, &added) == BLK_OK);
    TEST_CHECK(blk_next_edit_show(self->next_edit, what->flags, &self->shown) == BLK_OK);
    TEST_CHECK(self->shown.boxes_count == own_count);
    TEST_CHECK(memcmp(self->shown.boxes, own, own_count * sizeof(own[0])) == 0);
    uint32_t line = place;
    while (line > 0 && self->text.text[line - 1U] != '\n') line -= 1U;
    const bool is_at_end = place == self->text.bytes || self->text.text[place] == '\n';
    for (uint32_t at = 0; at < what->text.count; at += 1) {
        const uint32_t start = self->text.starts[at];
        if (start >= line && self->text.text[start] == '\n') break;
        // The room goes with the letter after it, or with the last one.
        const bool is_last = self->text.starts[at + 1U] == place;
        if (start < line || start == place || (is_last && is_at_end)) continue;
        const blk_row_range letter = {
            .start = start - line, .end = self->text.starts[at + 1U] - line};
        blk_row_box seen[1];
        uint32_t count = 0;
        const uint32_t row = self->shown.line;
        TEST_CHECK(blk_view_boxes(self->world.view, row, letter, seen, 1, &count) == BLK_OK);
        TEST_CHECK(count == 1);
        for (uint32_t box = 0; box < own_count; box += 1) {
            const bool is_before = seen[0].right / 4U <= own[box].left;
            TEST_CHECK(is_before || seen[0].left / 4U >= own[box].left + own[box].width);
        }
    }
}

void next_edit_accepted_run(const uint8_t *actions, uint32_t action_count) {
    static painter before;
    static painter after;
    bytes_left data = {.data = actions, .left = action_count};
    const uint32_t direction = take(&data, 3);
    scene what = scene_take(&data, BOTH_LETTERS);
    what.wraps = false;
    what.columns = COLUMNS;
    what.height = SCREEN;
    if (scene_is_nothing(&what)) return;
    write_letters(&before.text, &what.text, both);
    write_letters(&before.edit, &what.edit, both);
    accepted_write(&after, &before, &what);
    painter_open(&before, before.text.text, &what, direction);
    painter_open(&after, after.text.text, &what, direction);
    painter_show(&before, &what);
    const uint32_t way = before.shown.way;
    const bool is_whole = way == BLK_WAY_ROWS || way == BLK_WAY_LINES || way == BLK_WAY_BESIDE;
    if (is_whole)
        text_check(&before, &after, way == BLK_WAY_ROWS && direction != BLK_DIRECTION_BY_TEXT);
    old_check(&before, &what);
    if (way == BLK_WAY_INSERTION) room_check(&before, &what);
    painter_close(&before);
    painter_close(&after);
}
