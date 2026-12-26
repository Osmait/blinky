#include "view/row_pieces.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/sort.h"
#include "base/utf8.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_row_pieces bk_row_pieces_create(bk_arena *arena, const bk_row_pieces_limits *limits) {
    BK_ASSERT(limits->items_max > 0);
    BK_ASSERT(limits->marks_max <= limits->looks_max);
    return (bk_row_pieces){
        .items = bk_arena_take(
            arena, (uint64_t)limits->items_max * sizeof(bk_row_piece), alignof(bk_row_piece)),
        .looks = bk_arena_take(
            arena, (uint64_t)limits->looks_max * sizeof(uint32_t), alignof(uint32_t)),
        .marks = bk_arena_take(
            arena, (uint64_t)limits->marks_max * sizeof(bk_row_mark), alignof(bk_row_mark)),
        .active = bk_arena_take(
            arena, (uint64_t)limits->marks_max * sizeof(uint32_t), alignof(uint32_t)),
        .items_max = limits->items_max,
        .looks_max = limits->looks_max,
        .marks_max = limits->marks_max,
    };
}

void bk_row_pieces_clear(bk_row_pieces *pieces) {
    BK_ASSERT(pieces->items_count <= pieces->items_max);
    BK_ASSERT(pieces->looks_count <= pieces->looks_max);
    pieces->items_count = 0;
    pieces->looks_count = 0;
    pieces->marks_count = 0;
    pieces->left_out = 0;
    pieces->items_left_out = 0;
}

void bk_row_pieces_mark(bk_row_pieces *pieces, const bk_row_mark *mark) {
    const bool is_empty = mark->range.start == mark->range.end;
    BK_ASSERT(mark->range.start <= mark->range.end);
    BK_ASSERT(is_empty || mark->kind == BK_ROW_MARK_TEXT);
    // Nothing is painted in it.
    if (is_empty && mark->kind == BK_ROW_MARK_TEXT) return;
    if (pieces->marks_count == pieces->marks_max) {
        pieces->left_out += 1;
        return;
    }
    pieces->marks[pieces->marks_count] = *mark;
    pieces->marks_count += 1;
}

// Blanks and control characters
// ---------------------------------------------------------------------

typedef struct row_letters {
    const bk_row_text *row;
    uint32_t text_start; // Of the first letter that is no blank. The end if there is none.
    uint32_t text_end;   // After the last one.
    uint32_t selected;
    uint32_t token;
    bool was_blank;
} row_letters;

static bool byte_is_blank(uint8_t byte) {
    return byte == ' ' || byte == '\t';
}

static row_letters letters_open(const bk_row_text *row) {
    row_letters letters = {.row = row, .text_start = 0, .text_end = row->bytes};
    BK_ASSERT((row->bytes == 0) == (row->tokens_count == 0));
    if (row->blanks == BK_BLANKS_NONE) return letters;
    while (letters.text_start < row->bytes && byte_is_blank(row->text[letters.text_start])) {
        letters.text_start += 1;
    }
    // Without letters, all of it is what is before the text.
    while (letters.text_end > letters.text_start && byte_is_blank(row->text[letters.text_end - 1U]))
        letters.text_end -= 1;
    BK_ASSERT(letters.text_start <= letters.text_end);
    return letters;
}

static bool blank_is_selected(row_letters *letters, uint32_t at) {
    const bk_row_text *row = letters->row;
    BK_ASSERT(at < row->bytes);
    BK_ASSERT(letters->selected <= row->selected_count);
    while (letters->selected < row->selected_count && row->selected[letters->selected].end <= at) {
        letters->selected += 1;
    }
    return letters->selected < row->selected_count && row->selected[letters->selected].start <= at;
}

// A space between two words, where only the others are shown.
static bool blank_is_single(const row_letters *letters, uint32_t at) {
    const bk_row_text *row = letters->row;
    BK_ASSERT(byte_is_blank(row->text[at]));
    BK_ASSERT(at < row->bytes);
    if (row->text[at] == '\t' || letters->was_blank) return false;
    // The last one of a row whose line goes on in another.
    if (at + 1U == row->bytes) return row->has_more;
    if (at < letters->text_start) return false;
    return !byte_is_blank(row->text[at + 1U]);
}

static bool blank_is_shown(row_letters *letters, uint32_t at) {
    const bk_row_text *row = letters->row;
    const bool is_all_blank = letters->text_start == row->bytes;
    BK_ASSERT(at < row->bytes);
    if (!byte_is_blank(row->text[at])) return false;
    switch (row->blanks) {
    case BK_BLANKS_NONE:
        return false;
    case BK_BLANKS_ALL:
        return true;
    case BK_BLANKS_SELECTED:
        return blank_is_selected(letters, at);
    case BK_BLANKS_TRAILING:
        return !row->has_more && (is_all_blank || at >= letters->text_end);
    case BK_BLANKS_BOUNDARY:
        return !blank_is_single(letters, at);
    }
    BK_ASSERT(row->blanks <= BK_BLANKS_ALL);
    return false;
}

// `isControlCharacter`: also the ones that change the direction of the text, which can hide code.
static bool letter_is_control(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(!bk_utf8_is_tail(text[0]));
    if (text[0] < 0x20U) return text[0] != '\t';
    if (text[0] < 0x80U) return text[0] == 0x7FU;
    const uint32_t point = bk_utf8_point(text);
    if (point == 0x061CU || point == 0x200EU || point == 0x200FU) return true;
    return (point >= 0x202AU && point <= 0x202EU) || (point >= 0x2066U && point <= 0x2069U);
}

// How many bytes from `at` on have the colour that ends at `token_end`, and nothing in them that is
// shown in another way. It may be less than there are: the others are looked at one by one.
static uint32_t letters_plain(const bk_row_text *row, uint32_t at, uint32_t token_end) {
    BK_ASSERT(at < row->bytes);
    BK_ASSERT(token_end <= row->bytes);
    if (token_end <= at) return 0;
    const bool is_blank_shown = row->blanks != BK_BLANKS_NONE &&
                                (row->blanks != BK_BLANKS_SELECTED || row->selected_count > 0);
    const bool is_whole = token_end == row->bytes || !bk_utf8_is_tail(row->text[token_end]);
    if (!is_blank_shown && !row->is_control_shown && is_whole) return token_end - at;
    return bk_utf8_plain_bytes(&row->text[at], token_end - at, is_blank_shown ? '!' : ' ');
}

// The next piece from `at`, only by the colours, the blanks and the control characters.
static bk_row_piece piece_next(row_letters *letters, uint32_t at) {
    const bk_row_text *row = letters->row;
    BK_ASSERT(at < row->bytes);
    while (row->tokens[letters->token] <= at) letters->token += 1;
    BK_ASSERT(letters->token < row->tokens_count);
    bk_row_piece piece = {.range = {.start = at, .end = at}, .token = letters->token};
    const uint32_t token_end = row->tokens[letters->token];
    while (piece.range.end < row->bytes) {
        const uint32_t next = piece.range.end;
        const uint32_t plain = piece.flags == 0 ? letters_plain(row, next, token_end) : 0;
        if (plain > 0) {
            piece.range.end += plain;
            letters->was_blank = false;
            continue;
        }
        const bool is_first = next == at;
        const bool is_blank = blank_is_shown(letters, next);
        if (is_first && is_blank) piece.flags = BK_PIECE_BLANKS;
        const bool was_blank = piece.flags == BK_PIECE_BLANKS;
        if (is_blank != was_blank) break;
        // Blanks together are one piece, whatever their colours are.
        // A token of the app may end inside of a letter, which is not cut.
        if (!is_blank && next >= token_end) break;
        const bool is_control = row->is_control_shown && letter_is_control(&row->text[next]);
        if (is_control && !is_first) break;
        piece.range.end += bk_utf8_letter_bytes(&row->text[next], row->bytes - next);
        letters->was_blank = is_blank;
        if (is_control) {
            piece.flags = BK_PIECE_CONTROL;
            break;
        }
    }
    if (piece.flags == BK_PIECE_BLANKS) piece.token = BK_PIECE_NO_TOKEN;
    BK_ASSERT(piece.range.end > at);
    BK_ASSERT(piece.range.end <= row->bytes);
    return piece;
}

// Marks
// ----------------------------------------------------------------------------------------------

static bool mark_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_row_pieces *pieces = context;
    BK_ASSERT(a < pieces->marks_count);
    BK_ASSERT(b < pieces->marks_count);
    const bk_row_mark *left = &pieces->marks[a];
    const bk_row_mark *right = &pieces->marks[b];
    if (left->range.start != right->range.start) return left->range.start > right->range.start;
    if (left->kind != right->kind) return left->kind > right->kind;
    if (left->order != right->order) return left->order > right->order;
    return left->look > right->look;
}

static void marks_swap(void *context, uint32_t a, uint32_t b) {
    bk_row_pieces *pieces = context;
    BK_ASSERT(a < pieces->marks_count);
    BK_ASSERT(b < pieces->marks_count);
    const bk_row_mark kept = pieces->marks[a];
    pieces->marks[a] = pieces->marks[b];
    pieces->marks[b] = kept;
}

// Goes over the marks of a row, and says which ones are over each part of it.
typedef struct marks_walk {
    bk_row_pieces *pieces;
    uint32_t next; // The first mark that did not start.
    uint32_t active_count;
    uint32_t at;
    uint32_t first;       // The first piece of the row.
    uint32_t join_before; // Of its bytes. Zero if nothing is joined.
} marks_walk;

// A part of the row that is under the same marks.
typedef struct marks_part {
    bk_row_range range;
    uint32_t flags;
    uint32_t looks;
    uint32_t looks_count;
} marks_part;

static uint32_t active_end(const marks_walk *walk, uint32_t index) {
    BK_ASSERT(index < walk->active_count);
    BK_ASSERT(walk->pieces->active[index] < walk->pieces->marks_count);
    return walk->pieces->marks[walk->pieces->active[index]].range.end;
}

static void active_add(marks_walk *walk, uint32_t mark) {
    bk_row_pieces *pieces = walk->pieces;
    BK_ASSERT(walk->active_count < pieces->marks_max);
    BK_ASSERT(mark < pieces->marks_count);
    uint32_t place = walk->active_count;
    walk->active_count += 1;
    for (; place > 0; place -= 1) {
        const uint32_t before = pieces->active[place - 1U];
        if (pieces->marks[before].range.end <= pieces->marks[mark].range.end) break;
        pieces->active[place] = before;
    }
    pieces->active[place] = mark;
}

typedef struct looks_order {
    bk_row_pieces *pieces;
    uint32_t first;
} looks_order;

static bool look_is_after(const void *context, uint32_t a, uint32_t b) {
    const looks_order *looks = context;
    const uint32_t left = looks->pieces->looks[looks->first + a];
    const uint32_t right = looks->pieces->looks[looks->first + b];
    BK_ASSERT(left < looks->pieces->marks_count);
    BK_ASSERT(right < looks->pieces->marks_count);
    const int32_t left_order = looks->pieces->marks[left].order;
    const int32_t right_order = looks->pieces->marks[right].order;
    return left_order != right_order ? left_order > right_order : left > right;
}

static void looks_swap(void *context, uint32_t a, uint32_t b) {
    const looks_order *looks = context;
    uint32_t *items = &looks->pieces->looks[looks->first];
    BK_ASSERT(looks->first + a < looks->pieces->looks_count);
    BK_ASSERT(looks->first + b < looks->pieces->looks_count);
    const uint32_t kept = items[a];
    items[a] = items[b];
    items[b] = kept;
}

// The looks of the marks over a place, by their order.
static void looks_add(const marks_walk *walk, marks_part *part) {
    bk_row_pieces *pieces = walk->pieces;
    part->looks = pieces->looks_count;
    // Its letters are joined with others.
    if (part->range.start < part->range.end && part->range.end <= walk->join_before) return;
    for (uint32_t index = 0; index < walk->active_count; index += 1) {
        const bk_row_mark *mark = &pieces->marks[pieces->active[index]];
        const bool is_here = mark->range.start == mark->range.end;
        BK_ASSERT(mark->range.start <= part->range.start);
        BK_ASSERT(mark->range.end >= part->range.end);
        if (is_here && mark->kind == BK_ROW_MARK_WIDTH) part->flags |= BK_PIECE_WIDTH;
        if (is_here && mark->kind == BK_ROW_MARK_BEFORE) part->flags |= BK_PIECE_BEFORE;
        if (is_here && mark->kind == BK_ROW_MARK_AFTER) part->flags |= BK_PIECE_AFTER;
        if (pieces->looks_count == pieces->looks_max) {
            pieces->left_out += 1;
            continue;
        }
        pieces->looks[pieces->looks_count] = pieces->active[index];
        pieces->looks_count += 1;
    }
    part->looks_count = pieces->looks_count - part->looks;
    looks_order looks = {.pieces = pieces, .first = part->looks};
    const bk_sort_by by = {.is_after = look_is_after, .swap = looks_swap, .context = &looks};
    bk_sort(&by, part->looks_count);
    for (uint32_t index = part->looks; index < pieces->looks_count; index += 1) {
        pieces->looks[index] = pieces->marks[pieces->looks[index]].look;
    }
}

// The next part that has some mark, or false if there are none.
static bool marks_next(marks_walk *walk, marks_part *part) {
    const bk_row_pieces *pieces = walk->pieces;
    if (walk->active_count == 0) {
        if (walk->next == pieces->marks_count) return false;
        walk->at = pieces->marks[walk->next].range.start;
    }
    // Something without letters is a part of its own, before what starts in the same place.
    while (walk->next < pieces->marks_count) {
        if (pieces->marks[walk->next].range.start > walk->at) break;
        if (walk->active_count > 0 && active_end(walk, 0) == walk->at) break;
        active_add(walk, walk->next);
        walk->next += 1;
    }
    BK_ASSERT(walk->active_count > 0);
    uint32_t end = active_end(walk, 0);
    if (walk->next < pieces->marks_count && pieces->marks[walk->next].range.start < end) {
        end = pieces->marks[walk->next].range.start;
    }
    *part = (marks_part){.range = {.start = walk->at, .end = end}};
    looks_add(walk, part);
    uint32_t ended = 0;
    while (ended < walk->active_count && active_end(walk, ended) == end) ended += 1;
    for (uint32_t index = ended; index < walk->active_count; index += 1) {
        walk->pieces->active[index - ended] = pieces->active[index];
    }
    walk->active_count -= ended;
    walk->at = end;
    BK_ASSERT(part->range.start <= part->range.end);
    return true;
}

// Both together
// --------------------------------------------------------------------------------------

// Whether a piece of letters can be a part of one without colours. The letters of the others are as
// wide as before only if they stay alone.
static bool piece_is_joined(const marks_walk *walk, const bk_row_piece *piece) {
    BK_ASSERT(piece->range.start <= piece->range.end);
    BK_ASSERT(walk->first <= walk->pieces->items_count);
    if (piece->range.end > walk->join_before) return false;
    return (piece->flags & ~BK_PIECE_BLANKS) == 0;
}

static void piece_add(marks_walk *walk, const bk_row_piece *piece) {
    bk_row_pieces *pieces = walk->pieces;
    BK_ASSERT(pieces->items != NULL);
    BK_ASSERT(pieces->items_count <= pieces->items_max);
    bk_row_piece *last = pieces->items_count > walk->first
                             ? &pieces->items[pieces->items_count - 1U]
                             : NULL;
    const bool is_joined = piece_is_joined(walk, piece);
    const bool goes_on = is_joined && last != NULL && piece_is_joined(walk, last);
    const bk_row_piece plain = {.range = piece->range, .token = BK_PIECE_NO_TOKEN};
    const bk_row_piece *added = is_joined ? &plain : piece;
    if (!goes_on && pieces->items_count < pieces->items_max) {
        pieces->items[pieces->items_count] = *added;
        pieces->items_count += 1;
        return;
    }
    pieces->left_out += 1;
    pieces->items_left_out += 1;
    if (last == NULL || piece->range.start == piece->range.end) return;
    // Its letters are not lost: they look as the ones before them. What has no letters cannot have
    // them, so it is the one that is left out.
    if (last->range.start == last->range.end) *last = *added;
    last->range.end = piece->range.end;
}

// Cuts a piece by the marks over it. `part` is the next one with marks, which may go on after it.
static bool piece_cut(
    marks_walk *walk, const bk_row_piece *piece, marks_part *part, bool has_part) {
    bk_row_piece rest = *piece;
    BK_ASSERT(piece->range.start < piece->range.end);
    while (has_part && part->range.start < piece->range.end) {
        BK_ASSERT(part->range.start >= rest.range.start);
        if (part->range.start > rest.range.start) {
            bk_row_piece before = rest;
            before.range.end = part->range.start;
            piece_add(walk, &before);
        }
        const bool is_over = part->range.end > piece->range.end;
        const bk_row_piece marked = {
            .range = {.start = part->range.start,
                .end = is_over ? piece->range.end : part->range.end},
            .token = piece->token,
            .flags = piece->flags | part->flags,
            .looks = part->looks,
            .looks_count = part->looks_count,
        };
        piece_add(walk, &marked);
        rest.range.start = marked.range.end;
        if (is_over) {
            part->range.start = piece->range.end;
            return true;
        }
        has_part = marks_next(walk, part);
    }
    if (rest.range.start < rest.range.end) piece_add(walk, &rest);
    return has_part;
}

// Goes over the row once. Its marks are in order.
static void row_cut(bk_row_pieces *pieces, const bk_row_text *row, uint32_t join_before) {
    marks_walk walk = {.pieces = pieces, .first = pieces->items_count, .join_before = join_before};
    marks_part part = {.flags = 0};
    BK_ASSERT(join_before <= row->bytes);
    bool has_part = marks_next(&walk, &part);
    row_letters letters = letters_open(row);
    uint32_t at = 0;
    while (at < row->bytes) {
        const bk_row_piece piece = piece_next(&letters, at);
        at = piece.range.end;
        has_part = piece_cut(&walk, &piece, &part, has_part);
    }
    // What goes after the last letter.
    while (has_part) {
        BK_ASSERT(part.range.start == row->bytes);
        BK_ASSERT(part.range.end == row->bytes);
        const bk_row_piece piece = {.range = part.range,
            .token = BK_PIECE_NO_TOKEN,
            .flags = part.flags,
            .looks = part.looks,
            .looks_count = part.looks_count};
        piece_add(&walk, &piece);
        has_part = marks_next(&walk, &part);
    }
}

uint32_t bk_row_pieces_add(bk_row_pieces *pieces, const bk_row_text *row) {
    const uint32_t first = pieces->items_count;
    BK_ASSERT(row->bytes == 0 || row->tokens[row->tokens_count - 1U] == row->bytes);
    const bk_sort_by by = {.is_after = mark_is_after, .swap = marks_swap, .context = pieces};
    bk_sort(&by, pieces->marks_count);
    const bk_row_pieces before = *pieces;
    row_cut(pieces, row, 0);
    if (pieces->items_left_out > before.items_left_out && row->join_before > 0) {
        // Again, without what nobody is looking at.
        *pieces = before;
        row_cut(pieces, row, row->join_before);
    }
    pieces->marks_count = 0;
    BK_ASSERT(pieces->items_count >= first);
    return pieces->items_count - first;
}

// Of a frame to the next one
// -------------------------------------------------------------------------

// How many looks of a piece are its own. A mark over two pieces is written once for both, and they
// are one after the other.
static uint32_t looks_own(const bk_row_pieces *from, uint32_t first, uint32_t index) {
    const bk_row_piece *piece = &from->items[index];
    BK_ASSERT(first <= index);
    BK_ASSERT(index < from->items_count);
    if (index == first) return piece->looks_count;
    const bk_row_piece *before = &from->items[index - 1U];
    const bool is_shared = piece->looks_count > 0 && before->looks_count > 0 &&
                           before->looks == piece->looks;
    BK_ASSERT(!is_shared || before->looks_count == piece->looks_count);
    return is_shared ? 0 : piece->looks_count;
}

bool bk_row_pieces_has_room(
    const bk_row_pieces *pieces, const bk_row_pieces *from, uint32_t first, uint32_t count) {
    BK_ASSERT(pieces != from);
    BK_ASSERT(first + count <= from->items_count);
    if (count == 0) return true;
    if (count > pieces->items_max - pieces->items_count) return false;
    uint32_t looks = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        looks += looks_own(from, first, first + index);
    }
    return looks <= pieces->looks_max - pieces->looks_count;
}

void bk_row_pieces_copy(
    bk_row_pieces *pieces, const bk_row_pieces *from, uint32_t first, uint32_t count) {
    BK_ASSERT(bk_row_pieces_has_room(pieces, from, first, count));
    for (uint32_t index = 0; index < count; index += 1) {
        bk_row_piece piece = from->items[first + index];
        const uint32_t *looks = &from->looks[piece.looks];
        const uint32_t own = looks_own(from, first, first + index);
        for (uint32_t look = 0; look < own; look += 1) {
            pieces->looks[pieces->looks_count + look] = looks[look];
        }
        pieces->looks_count += own;
        piece.looks = pieces->looks_count - piece.looks_count;
        pieces->items[pieces->items_count] = piece;
        pieces->items_count += 1;
    }
    BK_ASSERT(pieces->looks_count <= pieces->looks_max);
}

bool bk_row_pieces_are_same(
    const bk_row_pieces *pieces, const bk_row_pieces *other, uint32_t first, uint32_t count) {
    BK_ASSERT(count <= pieces->items_count);
    BK_ASSERT(first + count <= other->items_count);
    const uint32_t own_first = pieces->items_count - count;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_row_piece *left = &pieces->items[own_first + index];
        const bk_row_piece *right = &other->items[first + index];
        if (left->range.start != right->range.start) return false;
        if (left->range.end != right->range.end) return false;
        if (left->token != right->token || left->flags != right->flags) return false;
        if (left->given[0] != right->given[0] || left->given[1] != right->given[1]) return false;
        if (left->looks_count != right->looks_count) return false;
        for (uint32_t look = 0; look < left->looks_count; look += 1) {
            if (pieces->looks[left->looks + look] != other->looks[right->looks + look]) {
                return false;
            }
        }
    }
    return true;
}
