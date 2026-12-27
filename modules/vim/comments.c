#define BLK_UNSTABLE
#include "vim/comments.h"

#include "base/assert.h"

#include "vim/edits.h"
#include "vim/events.h"
#include "vim/folds.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/normal.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// What goes before the text of a comment, and after it.
typedef struct comments_parts {
    bk_vim_text left;
    bk_vim_text right;
} comments_parts;

/// False if `'commentstring'` has no `%s`.
static bool comments_read(const bk_vim_window *window, comments_parts *parts) {
    const uint8_t *comment = window->buffer->options.comment;
    BK_ASSERT(comment[BK_VIM_NAME_BYTES - 1U] == 0);
    uint32_t size = 0;
    while (comment[size] != 0) size += 1;
    const bk_vim_text whole = {.bytes = comment, .size = size};
    for (uint32_t at = 0; at + 2U <= size; at += 1) {
        if (comment[at] != '%' || comment[at + 1U] != 's') continue;
        parts->left = bk_vim_text_part(whole, 0, at);
        parts->right = bk_vim_text_part(whole, at + 2U, size);
        return true;
    }
    BK_ASSERT(size < BK_VIM_NAME_BYTES);
    return false;
}

static bool comments_ends(bk_vim_text text, bk_vim_text end) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(end.bytes != NULL || end.size == 0);
    if (end.size > text.size) return false;
    return bk_vim_text_is(bk_vim_text_part(text, text.size - end.size, text.size), end);
}

static bool comments_has(bk_vim_text line, const comments_parts *trimmed) {
    const bk_vim_text body = bk_vim_text_trim(line);
    BK_ASSERT(body.size <= line.size);
    if (!bk_vim_text_starts(body, trimmed->left)) return false;
    const bk_vim_text rest = bk_vim_text_part(body, trimmed->left.size, body.size);
    BK_ASSERT(rest.size <= body.size);
    return comments_ends(rest, trimmed->right);
}

/// The line without its comment, if it has one with these parts.
static bool comments_take(bk_vim_build *build, bk_vim_text line, const comments_parts *parts) {
    const uint32_t blanks = bk_vim_blanks(line);
    const bk_vim_text body = bk_vim_text_part(line, blanks, line.size);
    if (!bk_vim_text_starts(body, parts->left)) return false;
    bk_vim_text inside = bk_vim_text_part(body, parts->left.size, body.size);
    const bk_vim_text after = inside;
    while (inside.size > 0 && bk_vim_is_blank_at(inside, inside.size - 1U)) inside.size -= 1;
    const uint32_t end = inside.size;
    if (!comments_ends(inside, parts->right)) return false;
    inside.size -= parts->right.size;
    BK_ASSERT(end <= after.size);
    BK_ASSERT(inside.size <= end);
    if (bk_vim_blanks(inside) == inside.size) return true; // Nothing is left of the line.
    bk_vim_build_add(build, bk_vim_text_part(line, 0, blanks));
    bk_vim_build_add(build, inside);
    bk_vim_build_add(build, bk_vim_text_part(after, end, after.size));
    return true;
}

/// What a line is with a comment after an indentation, or without it if that is NULL.
static bk_vim_text comments_line(bk_vim_window *window, bk_vim_text line,
    const comments_parts *parts, const bk_vim_text *indent) {
    const comments_parts trimmed = {
        .left = bk_vim_text_trim(parts->left), .right = bk_vim_text_trim(parts->right)};
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(parts->left.size >= trimmed.left.size);
    if (indent == NULL) {
        if (comments_take(&build, line, parts)) return bk_vim_build_text(&build);
        if (comments_take(&build, line, &trimmed)) return bk_vim_build_text(&build);
        return line;
    }
    const bool is_blank = bk_vim_blanks(line) == line.size;
    BK_ASSERT(is_blank || indent->size <= line.size);
    // All of them get the same one, also where tabs and spaces are mixed.
    bk_vim_build_add(&build, *indent);
    bk_vim_build_add(&build, is_blank ? trimmed.left : parts->left);
    if (!is_blank) bk_vim_build_add(&build, bk_vim_text_part(line, indent->size, line.size));
    bk_vim_build_add(&build, is_blank ? trimmed.right : parts->right);
    return bk_vim_build_text(&build);
}

/// The smallest indentation of the lines that are not blank, as a text of one of them.
/// `*has_all` says that all of those have a comment.
static bk_vim_text comments_indent(const bk_vim_window *window, uint32_t first, uint32_t last,
    const comments_parts *parts, bool *has_all) {
    const comments_parts trimmed = {
        .left = bk_vim_text_trim(parts->left), .right = bk_vim_text_trim(parts->right)};
    bk_vim_text indent = {.size = BK_VIM_NOWHERE};
    BK_ASSERT(first <= last);
    *has_all = true;
    for (uint32_t row = first; row <= last; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        const uint32_t blanks = bk_vim_blanks(line);
        if (blanks == line.size) continue;
        if (blanks < indent.size) indent = bk_vim_text_part(line, 0, blanks);
        *has_all = *has_all && comments_has(line, &trimmed);
    }
    BK_ASSERT(last <= bk_vim_row_last(window));
    return indent.size == BK_VIM_NOWHERE ? (bk_vim_text){0} : indent;
}

/// Puts comments in some lines, or takes them away if every one has it.
static bool comments_toggle(bk_vim_window *window, uint32_t first, uint32_t last) {
    comments_parts parts = {0};
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= bk_vim_row_last(window));
    if (!comments_read(window, &parts)) {
        bk_vim_say(window, BK_VIM_WARNS, BK_VIM_TEXT("Option 'commentstring' is empty."));
        return true;
    }
    bool has_all = false;
    const bk_vim_text indent = comments_indent(window, first, last, &parts, &has_all);
    bk_vim_edits edits = bk_vim_edits_open_rows(window, first, last);
    if (window->vim->scratch.is_full) return false; // A line was cut.
    for (uint32_t row = first; row <= last; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        if (line.is_cut) return false;
        const bk_vim_text wanted = comments_line(window, line, &parts, has_all ? NULL : &indent);
        if (bk_vim_text_is(wanted, line)) continue;
        const uint32_t start = bk_vim_line_start(window, row);
        bk_vim_edits_add(&edits, start, start + line.size, wanted);
    }
    return edits.count == 0 || bk_vim_edits_apply(window, &edits);
}

/// It changes the lines, and leaves the cursor in the byte that it says, of the line as it is then.
static bool comments_do(bk_vim_window *window, uint32_t first, uint32_t last, bk_vim_place cursor) {
    BK_ASSERT(first <= last);
    bk_vim_change_begin(window);
    const bool is_done = comments_toggle(window, first, last);
    bk_vim_change_end(window);
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return bk_vim_changed(window, is_done);
}

bool bk_vim_comment_lines(bk_vim_window *window, uint32_t count) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    bk_vim_fold lines = {0};
    BK_ASSERT(count > 0);
    if (!bk_vim_fold_lines(window, count, &lines)) return false;
    const uint32_t last = lines.last;
    const bk_vim_place target = {.row = last, .column = bk_vim_first_column(window, last)};
    const bk_vim_place start = {.row = lines.first};
    const bk_vim_place from = lines.first < at.row ? start : at;
    BK_ASSERT(last >= from.row);
    return comments_do(
        window, from.row, last, bk_vim_place_is_before(target, from) ? target : from);
}

bool bk_vim_comment_region(bk_vim_window *window, const bk_vim_region *region) {
    const bk_vim_place at = bk_vim_place_of(window, window->cursor);
    BK_ASSERT(region->start.row <= region->end.row);
    bk_vim_place cursor = region->start;
    if (!region->is_visual && bk_vim_place_is_before(at, cursor)) cursor = at;
    if (region->kind == BK_VIM_BLOCK) {
        cursor.column = bk_vim_column_byte(window, region->start.row, region->left, false);
    }
    BK_ASSERT(cursor.row <= bk_vim_row_last(window));
    return comments_do(window, region->start.row, region->end.row, cursor);
}

/// The parts of a comment that a line may start with, or end inside of.
typedef enum comments_sign {
    COMMENTS_NONE,
    COMMENTS_LINE,   // Up to the end of its line.
    COMMENTS_START,  // `/*`, of many lines.
    COMMENTS_MIDDLE, // `*`
    COMMENTS_END,
} comments_sign;

static bool comments_is_at(bk_vim_near *line, uint32_t at, bk_vim_text text) {
    BK_ASSERT(at <= line->size);
    if (text.size == 0 || text.size > line->size - at) return false;
    for (uint32_t index = 0; index < text.size; index += 1) {
        if (bk_vim_near_byte(line, at + index) != text.bytes[index]) return false;
    }
    return true;
}

/// The sign at a place, as `'comments'` has them for the language, and how long it is. A `*` is one
/// only if nothing is before it, and it needs a blank after it, as `#` does.
static comments_sign comments_sign_at(
    bk_vim_near *line, uint32_t at, bk_vim_text left, uint32_t *size) {
    const bool is_c = bk_vim_text_is(left, BK_VIM_TEXT("//"));
    BK_ASSERT(left.size > 0);
    BK_ASSERT(at < line->size);
    *size = 2;
    if (is_c && comments_is_at(line, at, BK_VIM_TEXT("/*"))) return COMMENTS_START;
    if (is_c && comments_is_at(line, at, BK_VIM_TEXT("*/"))) return COMMENTS_END;
    *size = is_c && comments_is_at(line, at, BK_VIM_TEXT("///")) ? 3U : left.size;
    const bool is_star = is_c && bk_vim_near_byte(line, at) == '*';
    if (is_star) *size = 1;
    if (!is_star && !comments_is_at(line, at, left)) return COMMENTS_NONE;
    const bool needs_blank = is_star || bk_vim_text_is(left, BK_VIM_TEXT("#"));
    const bool has_blank = at + 1U >= line->size || bk_vim_near_is_blank(line, at + 1U);
    if (needs_blank && !has_blank) return COMMENTS_NONE;
    return is_star ? COMMENTS_MIDDLE : COMMENTS_LINE;
}

/// Whether a line ends inside of a comment: what its last sign says. As in Vim, one that is in a
/// string is a sign too. In `*//` the last one is `*/`: another that starts before, and has a part
/// of the one that was found, takes its place.
static bool comments_goes_on(const bk_vim_window *window, uint32_t row, bk_vim_text left) {
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t first = bk_vim_first_letter(window, row);
    const bool is_c = bk_vim_text_is(left, BK_VIM_TEXT("//"));
    comments_sign last = COMMENTS_NONE;
    uint32_t bound = first; // Where the last one that may be it starts.
    BK_ASSERT(left.size > 0);
    BK_ASSERT(first <= line.size);
    const uint8_t start = left.bytes[0]; // What a sign may start with. The rest is passed over.
    const uint8_t starts[3] = {start, is_c ? '*' : start, start};
    uint32_t place = line.size;
    while (place > bound) {
        place = bk_vim_near_pass(&line, place - 1U, starts, false);
        if (place < bound) break;
        uint32_t size = 0;
        const comments_sign sign = comments_sign_at(&line, place, left, &size);
        if (sign == COMMENTS_NONE || (sign == COMMENTS_MIDDLE && place > first)) continue;
        last = sign;
        uint32_t before = 0; // The most that another one has before what they share.
        if (is_c && sign != COMMENTS_MIDDLE) before = sign == COMMENTS_END || size == 3 ? 1U : 2U;
        bound = place - first > before ? place - before : first;
    }
    return last != COMMENTS_NONE && last != COMMENTS_END;
}

uint32_t bk_vim_comment_joined(const bk_vim_window *window, uint32_t row) {
    comments_parts parts = {0};
    BK_ASSERT(row > 0);
    BK_ASSERT(row <= bk_vim_row_last(window));
    if (!comments_read(window, &parts)) return 0;
    const bk_vim_text left = bk_vim_text_trim(parts.left);
    if (left.size == 0 || bk_vim_text_trim(parts.right).size > 0) return 0;
    bk_vim_near line = bk_vim_near_open(window, row);
    const uint32_t first = bk_vim_first_letter(window, row);
    if (first >= line.size) return 0;
    uint32_t size = 0;
    const comments_sign sign = comments_sign_at(&line, first, left, &size);
    if (sign == COMMENTS_NONE || sign == COMMENTS_END) return 0;
    return comments_goes_on(window, row - 1U, left) ? first + size : 0U;
}
