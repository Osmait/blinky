// The motions between things that open and close: brackets, comments and the conditions of C.
#define BLK_UNSTABLE
#include "vim/motions.h"

#include "base/assert.h"
#include "base/seen.h"

#include "vim/comments.h"
#include "vim/lines.h"
#include "vim/near.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// How far back the bracket is that a typed one closes. It takes a few milliseconds at most.
#define NEAR_ROWS 5000U
#define NEAR_BYTES (1U << 18U)

/// What `findmatchlimit` knows of the quotes around a place. A bracket in a string is not for one
/// that is out of it, if the line has an even number of quotes.
typedef struct brackets_quotes {
    bool skips; // Quotes count in this line.
    bool is_inside;
    bool has_started;
    bool starts_inside;
} brackets_quotes;

/// Whether the backslashes before a place are odd.
static bool brackets_is_escaped(bk_vim_text line, uint32_t at) {
    uint32_t first = at;
    BK_ASSERT(at <= line.size);
    while (first > 0 && line.bytes[first - 1U] == '\\') first -= 1;
    BK_ASSERT(first <= at);
    return (at - first) % 2U == 1U;
}

/// Looks at the quotes of a line, when the search gets to it.
static void brackets_quotes_line(
    const bk_vim_window *window, brackets_quotes *quotes, bk_vim_place at, bool is_forward) {
    const bk_vim_text line = bk_vim_line(window, at.row);
    const uint32_t from = at.column + (is_forward ? 0U : 1U);
    bool is_even = true;
    bool is_even_there = true;
    if (line.is_cut) return; // Who looks for the bracket leaves too.
    BK_ASSERT(at.column <= line.size);
    for (uint32_t next = 0; next < line.size; next += 1) {
        const uint8_t byte = line.bytes[next];
        const uint8_t after = next + 1U < line.size ? line.bytes[next + 1U] : 0;
        if (next == from) is_even_there = is_even;
        const bool is_letter = next > 0 && line.bytes[next - 1U] == '\'' && after == '\''; // '"'
        if (byte == '"' && !is_letter) is_even = !is_even;
        if (byte == '\\' && after != 0) next += 1;
    }
    quotes->skips = is_even;
    if (!is_even) {
        // A string may go on in the next line after a backslash.
        quotes->is_inside = false;
        if (line.bytes[line.size - 1U] == '\\') {
            quotes->skips = true;
            if (!quotes->has_started) quotes->starts_inside = true;
            if (!quotes->has_started || !is_forward) quotes->is_inside = true;
            quotes->has_started = true;
        }
        const bk_vim_text before = at.row > 0 ? bk_vim_line(window, at.row - 1U) : (bk_vim_text){0};
        if (before.size > 0 && before.bytes[before.size - 1U] == '\\') {
            quotes->skips = true;
            if (!quotes->has_started) {
                quotes->is_inside = is_even_there;
                quotes->starts_inside = is_even_there;
            } else if (is_forward) {
                quotes->is_inside = true;
            }
        }
    }
    quotes->has_started = true;
    BK_ASSERT(quotes->skips || !quotes->is_inside);
}

/// After the letter that is between single quotes, or the same place if there is none: `'x'`.
static uint32_t brackets_skip_letter(bk_vim_text line, uint32_t at, bool is_forward) {
    BK_ASSERT(at < line.size);
    BK_ASSERT(line.bytes[at] == '\'');
    for (uint32_t bytes = 2; bytes <= 3; bytes += 1) {
        if (is_forward ? at + bytes >= line.size : at < bytes) continue;
        const uint32_t other = is_forward ? at + bytes : at - bytes;
        const uint32_t first = is_forward ? at : other;
        const bool is_escaped = line.bytes[first + 1U] == '\\';
        if (line.bytes[other] == '\'' && is_escaped == (bytes == 3)) return other;
    }
    return at;
}

/// What `%` knows of the comments of C around a place: a bracket in one is not for one that is out
/// of it. The end of one that was not gone into says that the search started inside, and until then
/// its brackets count.
typedef struct brackets_comments {
    bool skips;     // The language has them, and the cursor was not after a `//`.
    bool is_inside; // Of a `/*` that the search went into.
    uint32_t line;  // Where the `//` of the line is, or its size.
    uint32_t from;  // Where another `/*` may be in the line: the `/` of a `*/` is not of both.
} brackets_comments;

/// Whether two letters are in a place.
static bool brackets_is_sign(bk_vim_text line, uint32_t at, char first, char second) {
    BK_ASSERT(at <= line.size);
    return at + 1U < line.size && line.bytes[at] == (uint8_t)first &&
           line.bytes[at + 1U] == (uint8_t)second;
}

/// Where the `//` of a line is, or its size. It is not one in a string, and as in Vim a quote after
/// a backslash opens or closes one too, and `'"'` does not. The one of `*//*` is of two comments.
static uint32_t brackets_comment_line(bk_vim_text line) {
    bool is_string = false;
    for (uint32_t at = 0; at + 1U < line.size; at += 1) {
        const uint8_t before = at > 0 ? line.bytes[at - 1U] : 0;
        const bool is_letter = before == '\'' && line.bytes[at + 1U] == '\'';
        if (line.bytes[at] == '"' && !is_letter) is_string = !is_string;
        if (is_string || !brackets_is_sign(line, at, '/', '/')) continue;
        if (before != '*' || !brackets_is_sign(line, at + 1U, '/', '*')) return at;
    }
    BK_ASSERT(line.bytes != NULL || line.size == 0);
    return line.size;
}

/// Whether a comment of several lines starts in a place. As in Vim, `*/*` is an end and a star.
static bool brackets_is_start(bk_vim_text line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    return brackets_is_sign(line, at, '/', '*') && (at == 0 || line.bytes[at - 1U] != '*');
}

/// A sign that the search goes over, at its first letter: the one of `at` going on, and the one
/// before it going back.
static void brackets_comments_sign(
    brackets_comments *comments, bk_vim_text line, uint32_t at, bool is_forward) {
    BK_ASSERT(comments->skips);
    BK_ASSERT(at < line.size);
    if (!is_forward && at == 0) return;
    const uint32_t first = is_forward ? at : at - 1U;
    const bool is_start = brackets_is_sign(line, first, '/', '*') && first >= comments->from;
    const bool is_end = brackets_is_sign(line, first, '*', '/');
    if (comments->is_inside) {
        if (!(is_forward ? is_end : is_start)) return;
        comments->is_inside = false;
        if (is_forward) comments->from = first + 2U;
    } else if (is_forward ? is_start : is_end) {
        comments->is_inside = at < comments->line; // The `/` of `*//` is of the other sign.
    }
}

/// What is looked for, and how deep the place is.
typedef struct brackets_way {
    uint32_t opens;
    uint32_t closes;
    bool is_forward;
    bool is_escaped; // The first one has a backslash before, and the other one has it too.
    bool is_near;    // It gives up after some lines, so that a key does not wait for it.
    bool is_plain;   // A quote is a letter as any other.
    uint32_t depth;
    uint32_t rows;  // That it went through, if it is near.
    uint32_t bytes; // The same, of the lines that it got to.
    brackets_quotes quotes;
    brackets_comments comments;
} brackets_way;

/// Whether a search that is near goes on in a line that it gets to.
static bool brackets_way_goes_on(brackets_way *scan, bk_vim_text line) {
    BK_ASSERT(scan->rows <= NEAR_ROWS);
    BK_ASSERT(scan->bytes <= NEAR_BYTES);
    if (!scan->is_near) return true;
    if (scan->rows == NEAR_ROWS || line.size > NEAR_BYTES - scan->bytes) return false;
    scan->rows += 1;
    scan->bytes += line.size;
    return true;
}

/// Whether the bracket is the one, once its letter is known.
static bool brackets_way_letter(brackets_way *scan, bk_vim_text line, uint32_t at) {
    const uint32_t letter = bk_vim_letter_in(line, at);
    BK_ASSERT(at < line.size);
    if (letter == '"' && !scan->is_plain) {
        if (scan->quotes.skips && !brackets_is_escaped(line, at)) {
            scan->quotes.is_inside = !scan->quotes.is_inside;
            scan->quotes.starts_inside = false;
        }
        return false;
    }
    if (letter != scan->opens && letter != scan->closes) return false;
    if (scan->comments.skips && (scan->comments.is_inside || at >= scan->comments.line)) {
        BK_SEEN(VIM_MATCH_COMMENT);
        return false;
    }
    if (scan->quotes.is_inside && !scan->quotes.starts_inside) return false;
    if (brackets_is_escaped(line, at) != scan->is_escaped) return false;
    if (letter == scan->closes && scan->depth == 0) return true;
    scan->depth = letter == scan->opens ? scan->depth + 1U : scan->depth - 1U;
    BK_ASSERT(scan->opens != scan->closes);
    return false;
}

/// `findmatchlimit`, from the letter after a place on, or from the one before it back.
static bool brackets_find(const bk_vim_window *window, bk_vim_place *place, brackets_way *scan) {
    const uint32_t last = bk_vim_row_last(window);
    bk_vim_place at = *place;
    bk_vim_text line = bk_vim_line(window, at.row);
    BK_ASSERT(at.row <= last);
    BK_ASSERT(scan->depth == 0);
    if (scan->comments.skips) scan->comments.line = brackets_comment_line(line);
    while (!line.is_cut) {
        const bool is_edge = scan->is_forward ? at.column >= line.size : at.column == 0;
        if (is_edge) {
            if (at.row == (scan->is_forward ? last : 0U)) return false;
            at.row = scan->is_forward ? at.row + 1U : at.row - 1U;
            line = bk_vim_line(window, at.row);
            at.column = scan->is_forward ? 0U : line.size;
            if (line.is_cut || !brackets_way_goes_on(scan, line)) break;
            scan->comments.from = 0;
            if (scan->comments.skips) scan->comments.line = brackets_comment_line(line);
        } else {
            at.column = scan->is_forward ? bk_vim_step_after(line, at.column)
                                         : bk_vim_step_back(line, at.column);
        }
        if (!scan->is_plain && (is_edge || !scan->quotes.has_started)) {
            brackets_quotes_line(window, &scan->quotes, at, scan->is_forward);
        }
        if (at.column == line.size) { // A string ends with its line, but for a backslash.
            if (line.size == 0 || line.bytes[line.size - 1U] != '\\') {
                scan->quotes.is_inside = false;
                scan->quotes.starts_inside = false;
            }
            continue;
        }
        if (scan->comments.skips && !scan->quotes.is_inside) {
            brackets_comments_sign(&scan->comments, line, at.column, scan->is_forward);
        }
        if (line.bytes[at.column] == '\'' && !scan->is_plain) {
            at.column = brackets_skip_letter(line, at.column, scan->is_forward);
        } else if (brackets_way_letter(scan, line, at.column)) {
            *place = at;
            return true;
        }
    }
    return false;
}

bool bk_vim_find_bracket(const bk_vim_window *window, bk_vim_place *place, uint32_t opens,
    uint32_t closes, bool is_forward) {
    BK_ASSERT(opens != closes);
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    brackets_way scan = {.opens = opens, .closes = closes, .is_forward = is_forward};
    return brackets_find(window, place, &scan);
}

bool bk_vim_find_bracket_plain(const bk_vim_window *window, bk_vim_place *place, uint32_t opens,
    uint32_t closes, bool is_forward) {
    BK_ASSERT(opens != closes);
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    brackets_way scan = {
        .opens = opens, .closes = closes, .is_forward = is_forward, .is_plain = true};
    return brackets_find(window, place, &scan);
}

bool bk_vim_find_bracket_near(
    const bk_vim_window *window, bk_vim_place *place, uint32_t opens, uint32_t closes) {
    BK_ASSERT(opens != closes);
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    brackets_way scan = {.opens = closes, .closes = opens, .is_near = true};
    return brackets_find(window, place, &scan);
}

typedef struct brackets_pair {
    uint32_t other;
    bool is_forward;
} brackets_pair;

static brackets_pair brackets_other(uint32_t letter) {
    static const char opens[] = "([{";
    static const char closes[] = ")]}";
    for (uint32_t at = 0; at < 3; at += 1) {
        if (letter == (uint32_t)opens[at]) {
            return (brackets_pair){.other = (uint32_t)closes[at], .is_forward = true};
        }
        if (letter == (uint32_t)closes[at]) return (brackets_pair){.other = (uint32_t)opens[at]};
    }
    BK_ASSERT(letter != '(');
    BK_ASSERT(letter != ')');
    return (brackets_pair){0};
}

/// The end of a comment from a place on, at its last letter.
static bool brackets_comment_end(const bk_vim_window *window, bk_vim_place *place) {
    BK_SEEN(VIM_COMMENT_JUMP);
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(place->row <= last);
    uint32_t from = place->column;
    for (uint32_t row = place->row; row <= last; row += 1) {
        const bk_vim_text line = bk_vim_line(window, row);
        if (line.is_cut) return false;
        for (uint32_t at = from; at + 1U < line.size; at += 1) {
            if (line.bytes[at] == '*' && line.bytes[at + 1U] == '/') {
                *place = (bk_vim_place){.row = row, .column = at + 1U};
                BK_ASSERT(place->column < line.size);
                return true;
            }
        }
        from = 0;
    }
    return false;
}

/// The start of the comment that ends in a place, or of one that ended before it too. As in Vim, it
/// is the first `/*` after the end of another one: a comment has none inside.
static bool brackets_comment_start(
    const bk_vim_window *window, bk_vim_place *place, bool may_be_ended) {
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    uint32_t end = place->column;
    bool is_found = false;
    for (uint32_t left = place->row + 1U; left > 0; left -= 1) {
        const bk_vim_text line = bk_vim_line(window, left - 1U);
        if (line.is_cut) return false;
        const uint32_t comment = brackets_comment_line(line);
        for (uint32_t at = end < line.size ? end : line.size; at >= 2; at -= 1) {
            const bool is_end = brackets_is_sign(line, at - 2U, '*', '/');
            // Without a start yet, the one of `/*/` is it, also in `*/*/`.
            if (is_end && !is_found && at > 2 && line.bytes[at - 3U] == '/' && at - 3U < comment) {
                *place = (bk_vim_place){.row = left - 1U, .column = at - 3U};
                return true;
            }
            if (is_end) {
                if (is_found || !may_be_ended) return is_found;
                continue;
            }
            if (at - 2U >= comment || !brackets_is_start(line, at - 2U)) continue;
            *place = (bk_vim_place){.row = left - 1U, .column = at - 2U};
            is_found = true;
        }
        end = BK_VIM_COLUMN_MAX;
    }
    return is_found;
}

typedef enum brackets_condition {
    CONDITION_NONE,
    CONDITION_IF,
    CONDITION_ELSE,
    CONDITION_END,
} brackets_condition;

/// Whether a line has these letters in a place.
static bool brackets_has(bk_vim_near *line, uint32_t from, const char *letters) {
    uint32_t same = 0;
    BK_ASSERT(from <= line->size);
    while (letters[same] != 0 && from + same < line->size &&
           bk_vim_near_byte(line, from + same) == (uint8_t)letters[same]) {
        same += 1;
    }
    BK_ASSERT(from + same <= line->size);
    return letters[same] == 0;
}

static brackets_condition brackets_condition_of(const bk_vim_window *window, uint32_t row) {
    bk_vim_near line = bk_vim_near_open(window, row);
    uint32_t at = bk_vim_near_blanks(&line);
    BK_ASSERT(at <= line.size);
    if (!brackets_has(&line, at, "#")) return CONDITION_NONE;
    at += 1;
    while (bk_vim_near_is_blank(&line, at)) at += 1;
    BK_ASSERT(at <= line.size);
    if (brackets_has(&line, at, "if")) return CONDITION_IF;
    if (brackets_has(&line, at, "el")) return CONDITION_ELSE;
    return brackets_has(&line, at, "endif") ? CONDITION_END : CONDITION_NONE;
}

/// The next condition of the same level, or the one before. Going back from an `#endif`, `%` does
/// not stop at an `#else`.
static bool brackets_condition_step(
    const bk_vim_window *window, uint32_t *row, bool is_forward, bool stops_at_else) {
    const uint32_t last = bk_vim_row_last(window);
    BK_ASSERT(*row <= last);
    const brackets_condition deeper = is_forward ? CONDITION_IF : CONDITION_END;
    const brackets_condition ends = is_forward ? CONDITION_END : CONDITION_IF;
    uint32_t depth = 0;
    uint32_t at = *row;
    while (at != (is_forward ? last : 0U)) {
        at = is_forward ? at + 1U : at - 1U;
        const brackets_condition found = brackets_condition_of(window, at);
        const bool stops = found == ends || (found == CONDITION_ELSE && stops_at_else);
        if (stops && depth == 0) {
            *row = at;
            return true;
        }
        if (found == deeper) depth += 1;
        if (found == ends) depth -= 1;
    }
    BK_ASSERT(at <= last);
    return false;
}

static bool brackets_match_condition(const bk_vim_window *window, bk_vim_place *place) {
    const brackets_condition here = brackets_condition_of(window, place->row);
    if (here == CONDITION_NONE) return false;
    uint32_t row = place->row;
    if (!brackets_condition_step(window, &row, here != CONDITION_END, here != CONDITION_END)) {
        return false;
    }
    BK_ASSERT(row != place->row);
    const bool is_else = brackets_condition_of(window, row) == CONDITION_ELSE;
    *place = (bk_vim_place){.row = row, .column = is_else ? 0 : bk_vim_first_letter(window, row)};
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    return true;
}

bool bk_vim_find_match(const bk_vim_window *window, bk_vim_place *place, bool *is_condition) {
    const bk_vim_text line = bk_vim_line(window, place->row);
    *is_condition = false;
    if (line.is_cut) return false;
    const uint32_t at = place->column;
    BK_ASSERT(at <= line.size);
    if (at < line.size) {
        const uint8_t here = line.bytes[at];
        const uint8_t after = at + 1U < line.size ? line.bytes[at + 1U] : 0;
        const uint8_t before = at > 0 ? line.bytes[at - 1U] : 0;
        const bool is_star = here == '*' && before == '/' && after != '/';
        if ((here == '/' && after == '*') || is_star) {
            place->column += is_star ? 1U : 2U;
            return brackets_comment_end(window, place);
        }
        if (here == '/' && before == '*') place->column -= 1U;
        if ((here == '/' && before == '*') || (here == '*' && after == '/')) {
            return brackets_comment_start(window, place, false);
        }
    }
    const uint32_t blanks = bk_vim_blanks(line);
    const bool is_hash = blanks < line.size && line.bytes[blanks] == '#';
    const bool is_directive = brackets_condition_of(window, place->row) != CONDITION_NONE;
    if (is_directive && at <= blanks) { // In `#define X(a)` it is a letter as any other.
        *is_condition = true;
        return brackets_match_condition(window, place);
    }
    // With the cursor after a `//`, what is in a comment is text as any other. The bracket may be
    // in the one of the line, and the cursor before it.
    const bool skips = bk_vim_comment_is_c(window) && at < brackets_comment_line(line);
    // After `$` in Visual mode the cursor is past the last letter, which may be a bracket. The end
    // of a comment is not looked at from there.
    const uint32_t first = at < line.size ? at : bk_vim_step_before(line, line.size);
    for (uint32_t next = first; next < line.size; next = bk_vim_step_after(line, next)) {
        const uint32_t letter = bk_vim_letter_in(line, next);
        const brackets_pair pair = brackets_other(letter);
        if (pair.other == 0) continue;
        place->column = next;
        brackets_way scan = {.opens = letter,
            .closes = pair.other,
            .is_forward = pair.is_forward,
            .is_escaped = brackets_is_escaped(line, next),
            .comments = {.skips = skips}};
        return brackets_find(window, place, &scan);
    }
    BK_ASSERT(place->column == at);
    *is_condition = is_hash; // After the sign, only if no bracket is in what is left of the line.
    return is_hash && brackets_match_condition(window, place);
}

/// The `{` that is open around a place, or the `}` that closes it.
static bool brackets_around(const bk_vim_window *window, bk_vim_place *place, bool is_forward) {
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    BK_ASSERT(window->buffer != NULL);
    return bk_vim_find_bracket(
        window, place, is_forward ? '{' : '}', is_forward ? '}' : '{', is_forward);
}

/// `]m` and the others, as Vim does it: the last block around is the class, and the methods are the
/// blocks just inside of it. `is_plain` is `]M` and `[m`, which look for the edge that is found
/// first.
static bool brackets_methods(const bk_vim_window *window, bk_vim_place *place, bool is_forward,
    bool is_plain, uint32_t count) {
    bk_vim_place around = *place; // The last block around, and the one inside of it.
    bk_vim_place inside = *place;
    uint32_t blocks = 0;
    BK_ASSERT(count > 0);
    for (bk_vim_place next = *place; brackets_around(window, &next, is_forward); blocks += 1) {
        inside = around;
        around = next;
    }
    if (window->vim->scratch.is_full) return false; // A line was cut.
    const bool is_in_method = blocks > 1;
    bool has_class = blocks > 0;
    bk_vim_walk walk = bk_vim_walk_open(window, is_in_method ? inside : *place, false);
    bk_vim_place found = inside;
    bool is_found = is_in_method;
    uint32_t left = is_in_method && is_plain ? count - 1U : count;
    while (left > 0) {
        const bk_vim_step step = is_forward ? bk_vim_walk_on(&walk) : bk_vim_walk_back(&walk);
        if (step == BK_VIM_STEP_NONE) break;
        const uint32_t letter = bk_vim_walk_letter(&walk);
        if (letter != '{' && letter != '}') continue;
        const bool is_edge = letter == (is_forward ? (uint32_t)'}' : (uint32_t)'{');
        if (is_plain ? is_edge : left == 1) {
            found = walk.at;
            is_found = true;
            break;
        }
        left -= 1;
        if (!has_class) { // It started out of the class, and is in it now.
            has_class = true;
            found = walk.at;
            is_found = true;
            continue;
        }
        bk_vim_place other = walk.at;
        if (!brackets_around(window, &other, is_forward)) return false;
        found = other;
        is_found = true;
        walk = bk_vim_walk_open(window, other, false);
    }
    if (is_found) *place = found;
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    return is_found;
}

static bool brackets_jump_once(
    const bk_vim_window *window, bk_vim_place *place, bk_vim_jump jump, bool is_forward) {
    BK_ASSERT(place->row <= bk_vim_row_last(window));
    switch (jump) {
    case BK_VIM_JUMP_ROUND:
        return bk_vim_find_bracket(
            window, place, is_forward ? '(' : ')', is_forward ? ')' : '(', is_forward);
    case BK_VIM_JUMP_CURLY:
        return bk_vim_find_bracket(
            window, place, is_forward ? '{' : '}', is_forward ? '}' : '{', is_forward);
    case BK_VIM_JUMP_METHOD:
    case BK_VIM_JUMP_METHOD_END:
        break;
    case BK_VIM_JUMP_COMMENT:
        if (!is_forward) return brackets_comment_start(window, place, true);
        place->column += 1U;
        return brackets_comment_end(window, place);
    case BK_VIM_JUMP_CONDITION:
        if (!brackets_condition_step(window, &place->row, is_forward, true)) return false;
        place->column = bk_vim_first_letter(window, place->row);
        return true;
    }
    BK_ASSERT(false);
    return false;
}

bool bk_vim_find_jump(const bk_vim_window *window, bk_vim_place *place, bk_vim_jump jump,
    bool is_forward, uint32_t count) {
    BK_ASSERT(count > 0);
    if (jump == BK_VIM_JUMP_METHOD || jump == BK_VIM_JUMP_METHOD_END) {
        const bool is_plain = is_forward == (jump == BK_VIM_JUMP_METHOD_END);
        return brackets_methods(window, place, is_forward, is_plain, count);
    }
    bk_vim_place at = *place;
    bool has_moved = false;
    for (uint32_t left = count; left > 0; left -= 1) {
        bk_vim_place next = at;
        if (!brackets_jump_once(window, &next, jump, is_forward)) break;
        at = next;
        has_moved = true;
    }
    BK_ASSERT(at.row <= bk_vim_row_last(window));
    *place = at;
    return has_moved;
}
