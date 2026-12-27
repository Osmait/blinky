#include "edit/comments.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/lines.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/typing.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMMENT_NONE UINT32_MAX
#define COMMENT_CHUNK 64U
#define COMMENT_START_LINE 0U // Places in `editor->lines`.
#define COMMENT_END_LINE 1U

// What `LineCommentCommand` decided for its lines, from `first` to `last`.
typedef struct comment_plan {
    bk_comment_marks marks;
    bk_comment_way way;
    uint32_t first;
    uint32_t last;
    uint32_t indent_size;
    bool is_spaced;
    bool is_skipping_blank;
    uint32_t skipped;   // The first lines, which another selection comments: `ignoreFirstLine`.
    bool is_removing;   // `shouldRemoveComments`.
    bool is_only_blank; // `onlyWhitespaceLines`.
} comment_plan;

// `ILinePreflightData` of a line.
typedef struct comment_line {
    bool is_ignored;
    uint32_t offset;
    uint32_t length;
} comment_line;

// `getLanguageIdAtPosition`: the language of the token at a byte of a line, as one inside another
// has its own marks. The one of the text if its tokens say none, or if they are not ready: then the
// command asks for them, and changes nothing.
static uint32_t comment_language(bk_editor *editor, bk_spot spot) {
    if (editor->languages == NULL || editor->language == BK_INDEX_NONE) return BK_INDEX_NONE;
    const bk_token *first = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, spot.line.at, &first, &count)) return editor->language;
    const uint32_t language = first[bk_tokens_at(first, count, spot.column)].language;
    BK_ASSERT(language == BK_INDEX_NONE || language < editor->languages->count);
    return language == BK_INDEX_NONE ? editor->language : language;
}

static bk_comment_marks comment_marks_of(const bk_editor *editor, uint32_t language) {
    if (language == BK_INDEX_NONE) return (bk_comment_marks){.is_at_start = false};
    BK_ASSERT(language < editor->languages->count);
    const bk_own_rules *own = &editor->languages->languages[language].own;
    const bk_names *names = &editor->languages->names;
    BK_ASSERT(own->comment != BK_NAME_NONE);
    return (bk_comment_marks){
        .line = bk_names_at(names, own->comment),
        .open = bk_names_at(names, own->comment_open),
        .close = bk_names_at(names, own->comment_close),
        .is_at_start = (own->flags & BK_OWN_COMMENT_AT_START) != 0,
    };
}

bk_comment_marks bk_comments_marks(bk_editor *editor, bk_spot spot) {
    BK_ASSERT(bk_spot_is_same(bk_editor_spot_valid(editor, spot), spot));
    BK_ASSERT(editor->ask.document == editor->document);
    return comment_marks_of(editor, comment_language(editor, spot));
}

static bool comment_ends_with_space(bk_name mark) {
    BK_ASSERT(mark.text != NULL || mark.size == 0);
    BK_ASSERT(mark.size <= BK_MOVES_FAR);
    return mark.size > 0 && mark.text[mark.size - 1U] == ' ';
}

static bk_selection comment_range(bk_spot first, bk_spot last) {
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(first.line.at <= last.line.at);
    return (bk_selection){.anchor = first, .place = last};
}

static bk_spot comment_spot(uint32_t line, uint32_t column) {
    BK_ASSERT(line < BK_MOVES_FAR);
    BK_ASSERT(column <= BK_MOVES_FAR);
    return (bk_spot){.line = {line}, .column = column};
}

// A place of a range of Monaco before it goes into the text: its column may be before its line, or
// past its end.
typedef struct comment_place {
    uint32_t line;
    int64_t column;
} comment_place;

static comment_place comment_at(uint32_t line, int64_t column) {
    BK_ASSERT(line < BK_MOVES_FAR);
    BK_ASSERT(column > -(int64_t)BK_MOVES_FAR);
    return (comment_place){.line = line, .column = column};
}

static bool comment_is_before(comment_place a, comment_place b) {
    BK_ASSERT(a.line < BK_MOVES_FAR);
    BK_ASSERT(b.line < BK_MOVES_FAR);
    return a.line < b.line || (a.line == b.line && a.column < b.column);
}

// Brings a place into its line: -1 if it was before it, and 1 if it was past it.
static int32_t comment_side(const bk_moves *moves, comment_place *place) {
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){place->line});
    BK_ASSERT(bytes <= BK_MOVES_FAR);
    BK_ASSERT(place->column < (int64_t)BK_MOVES_FAR);
    if (place->column < 0) {
        place->column = 0;
        return -1;
    }
    if (place->column > bytes) {
        place->column = bytes;
        return 1;
    }
    return 0;
}

// `/* */` with the cursor inside gives its one space to both marks, and Monaco takes one unit of
// what is at each side too. Here that is a byte, maybe inside of a letter: the edit goes to its
// start, or to its end when it takes the whole letter. Half a letter is not a place.
static void comment_letter(const bk_moves *moves, comment_place *place, bool is_end) {
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){place->line});
    BK_ASSERT(place->column >= 0);
    BK_ASSERT(place->column <= bytes);
    if (place->column == bytes) return;
    const uint64_t start = bk_moves_base(moves, (bk_line){place->line});
    const uint64_t place_byte = start + (uint64_t)place->column;
    const bool is_near = moves->seen != NULL;
    if (is_near && bk_reader_is_place_near(moves->reader, place_byte, &moves->seen->near)) return;
    uint32_t back = 0;
    while (!bk_reader_is_place(moves->reader, start + (uint64_t)place->column - back)) back += 1U;
    if (back == 0) return;
    uint32_t size = back + 1U;
    while (!bk_reader_is_place(moves->reader, start + (uint64_t)place->column - back + size)) {
        size += 1U;
    }
    BK_ASSERT(size <= 4U);
    place->column += (is_end && size < 4U ? (int64_t)size : 0) - (int64_t)back;
}

// An edit of the range of Monaco between two places, which it puts in order. One that is empty in
// the text, but not before, still counts.
static void comment_edit(bk_editor *editor, const bk_moves *moves, comment_place a, comment_place b,
    const uint8_t *text, uint32_t bytes) {
    static const uint8_t nothing[1] = {0};
    BK_ASSERT(text != NULL || bytes == 0);
    comment_place first = comment_is_before(b, a) ? b : a;
    comment_place last = comment_is_before(b, a) ? a : b;
    BK_ASSERT(!comment_is_before(last, first));
    if (!comment_is_before(first, last) && bytes == 0) return;
    const int32_t start_side = comment_side(moves, &first);
    const int32_t end_side = comment_side(moves, &last);
    comment_letter(moves, &first, false);
    comment_letter(moves, &last, true);
    const uint32_t count = editor->executor.operations_count;
    const bk_selection range = comment_range(comment_spot(first.line, (uint32_t)first.column),
        comment_spot(last.line, (uint32_t)last.column));
    bk_executor_add_kept(
        &editor->executor, moves->reader, range, text == NULL ? nothing : text, bytes);
    if (editor->executor.operations_count > count) {
        bk_executor_raw(&editor->executor, start_side, end_side);
    }
}

// Reading lines ----------------------------------------------------------------------------------

// Up to `bytes` bytes of a line from `column`, as many as there are.
static uint32_t comment_read(
    const bk_moves *moves, uint32_t line, uint32_t column, uint8_t *to, uint32_t bytes) {
    const uint32_t line_bytes = bk_moves_line_bytes(moves, (bk_line){line});
    BK_ASSERT(to != NULL);
    if (column >= line_bytes) return 0;
    const uint32_t count = line_bytes - column < bytes ? line_bytes - column : bytes;
    const bk_byte start = {bk_moves_base(moves, (bk_line){line}) + column};
    const uint64_t copied = moves->seen == NULL ? bk_reader_copy(moves->reader, start, to, count)
                                                : bk_reader_copy_near(moves->reader, start, to,
                                                      count, &moves->seen->near);
    BK_ASSERT(copied == count);
    return count;
}

// `_haystackHasNeedleAtOffset`: the mark is at `offset` of the line, with letters of ASCII in any
// case.
static bool comment_has_mark(const bk_moves *moves, uint32_t line, uint32_t offset, bk_name mark) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(line < bk_line_count(moves->reader));
    uint8_t chunk[COMMENT_CHUNK];
    for (uint32_t done = 0; done < mark.size; done += COMMENT_CHUNK) {
        const uint32_t wanted = mark.size - done < COMMENT_CHUNK ? mark.size - done : COMMENT_CHUNK;
        if (comment_read(moves, line, offset + done, chunk, wanted) < wanted) return false;
        for (uint32_t at = 0; at < wanted; at += 1) {
            const uint8_t a = chunk[at];
            const uint8_t b = mark.text[done + at];
            const bool is_same = a == b || (a >= 'A' && a <= 'Z' && a + 32U == b) ||
                                 (b >= 'A' && b <= 'Z' && b + 32U == a);
            if (!is_same) return false;
        }
    }
    return true;
}

// The visible column after the first `offset` bytes of a line, which are spaces and tabs, with
// tabs of `indent_size`; it stops at `limit`. `count` is how many bytes it went over.
static uint32_t comment_visible(const bk_moves *moves, uint32_t line, uint32_t offset,
    uint32_t limit, uint32_t indent_size, uint32_t *count) {
    BK_ASSERT(indent_size > 0);
    BK_ASSERT(count != NULL);
    uint8_t chunk[COMMENT_CHUNK];
    uint32_t visible = 0;
    uint32_t at = 0;
    uint32_t read = 0;
    while (visible < limit && at < offset) {
        if (at % COMMENT_CHUNK == 0) {
            read = comment_read(moves, line, at, chunk, COMMENT_CHUNK);
            BK_ASSERT(read > 0);
        }
        BK_ASSERT(at % COMMENT_CHUNK < read);
        const bool is_tab = chunk[at % COMMENT_CHUNK] == '\t';
        visible = is_tab ? visible + (indent_size - (visible % indent_size)) : visible + 1U;
        at += 1;
    }
    *count = at;
    return visible;
}

// Line comments ----------------------------------------------------------------------------------

// `_analyzeLines`, first pass: whether the lines lose their comments, and whether all are blank.
static void comment_analyze(const bk_moves *moves, comment_plan *plan) {
    BK_ASSERT(plan->first <= plan->last);
    BK_ASSERT(plan->marks.line.size > 0);
    plan->is_removing = plan->way != BK_COMMENT_ADD;
    plan->is_only_blank = true;
    for (uint32_t line = plan->first + plan->skipped; line <= plan->last; line += 1) {
        const uint32_t text = bk_moves_first_text(moves, (bk_line){line});
        if (text == UINT32_MAX) continue;
        plan->is_only_blank = false;
        const uint32_t offset = plan->marks.is_at_start ? 0U : text;
        if (plan->is_removing && plan->way == BK_COMMENT_TOGGLE &&
            !comment_has_mark(moves, line, offset, plan->marks.line)) {
            plan->is_removing = false;
        }
    }
    if (plan->way == BK_COMMENT_TOGGLE && plan->is_only_blank) plan->is_removing = false;
}

// `_analyzeLines` for one line, once the plan knows what the lines do.
static comment_line comment_line_of(
    const bk_moves *moves, const comment_plan *plan, uint32_t line) {
    BK_ASSERT(line >= plan->first);
    BK_ASSERT(line <= plan->last);
    const bk_name mark = plan->marks.line;
    // Only blank lines take comments, all of them.
    const bool is_all_taken = plan->way == BK_COMMENT_TOGGLE && plan->is_only_blank;
    comment_line result = {.is_ignored = false, .offset = 0, .length = mark.size};
    // Monaco takes the first one too when all of them are blank, and it gets two marks.
    if (line - plan->first < plan->skipped) {
        result.is_ignored = true;
        return result;
    }
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){line});
    const uint32_t text = bk_moves_first_text(moves, (bk_line){line});
    if (text == UINT32_MAX) {
        result.is_ignored = plan->is_skipping_blank && !is_all_taken;
        result.offset = plan->marks.is_at_start ? 0U : bytes;
        return result;
    }
    result.offset = plan->marks.is_at_start ? 0U : text;
    if (!plan->is_removing) return result;
    if (plan->way == BK_COMMENT_REMOVE && !comment_has_mark(moves, line, result.offset, mark)) {
        result.is_ignored = true;
    }
    // A space after the mark goes with it, from where the text starts, as Monaco counts it.
    if (plan->is_spaced && !comment_ends_with_space(mark)) {
        uint8_t after = 0;
        const bool has_after = comment_read(moves, line, text + mark.size, &after, 1) == 1;
        if (has_after && after == ' ') result.length += 1U;
    }
    return result;
}

// `_normalizeInsertionPoint`, first pass: the visible column where every mark goes, a multiple of
// the indentation.
static uint32_t comment_column(const bk_moves *moves, const comment_plan *plan) {
    BK_ASSERT(plan->indent_size > 0);
    BK_ASSERT(!plan->is_removing);
    uint32_t column = BK_MOVES_FAR;
    for (uint32_t line = plan->first; line <= plan->last; line += 1) {
        const comment_line facts = comment_line_of(moves, plan, line);
        if (facts.is_ignored) continue;
        uint32_t count = 0;
        const uint32_t visible = comment_visible(
            moves, line, facts.offset, column, plan->indent_size, &count);
        if (visible < column) column = visible;
    }
    return column / plan->indent_size * plan->indent_size;
}

// The edits of the lines, and the units that the cursor goes right when a mark goes where it is,
// at the end of its line.
static uint32_t comment_line_edits(bk_editor *editor, const bk_moves *moves,
    const comment_plan *plan, bk_spot place, const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL || plan->is_removing);
    const uint32_t column = plan->is_removing ? 0U : comment_column(moves, plan);
    uint32_t units = 0;
    for (uint32_t line = plan->first; line <= plan->last; line += 1) {
        const comment_line facts = comment_line_of(moves, plan, line);
        if (facts.is_ignored) continue;
        const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){line});
        if (plan->is_removing) {
            comment_edit(editor, moves, comment_at(line, facts.offset),
                comment_at(line, (int64_t)facts.offset + facts.length), NULL, 0);
            continue;
        }
        uint32_t count = 0;
        const uint32_t visible = comment_visible(
            moves, line, facts.offset, column, plan->indent_size, &count);
        const uint32_t offset = visible > column ? count - 1U : count;
        BK_ASSERT(offset <= bytes);
        const bk_spot spot = comment_spot(line, offset);
        comment_edit(
            editor, moves, comment_at(line, offset), comment_at(line, offset), text, text_bytes);
        if (bk_spot_is_same(spot, place) && place.column == bytes) {
            units = bk_name_units((bk_name){.text = text, .size = text_bytes});
        }
    }
    return units;
}

// Block comments ---------------------------------------------------------------------------------

typedef struct comment_text {
    bk_name line;
    uint32_t at;
} comment_text;

// What a search of a mark says for more than one byte: from any of them, the same.
typedef struct comment_known {
    uint32_t from;
    uint32_t to;
    uint32_t at; // Where the mark is, or COMMENT_NONE.
    bool is_set;
} comment_known;

// A line that the cursors of a command share, in `editor->lines`, and what they found in it. The
// next one goes on from there, and does not read the line again.
typedef struct comment_shared {
    bk_name line;
    uint32_t number;
    bool has_line;
    const uint8_t *open_mark; // The marks that they looked for: another language has others.
    const uint8_t *close_mark;
    comment_known open;   // The last one up to a byte.
    comment_known close;  // The first one from a byte.
    comment_known inside; // The same, from the end of the mark that opens.
} comment_shared;

// The byte of a line with so many units before it: inside a letter, its start, or the next one
// with `is_up`. Past the end, the end.
static uint32_t comment_byte(bk_name line, int64_t units, bool is_up) {
    BK_ASSERT(line.text != NULL || line.size == 0);
    uint32_t at = 0;
    int64_t counted = 0;
    while (at < line.size && counted < units) {
        uint32_t bytes = bk_utf8_letter_bytes(&line.text[at], line.size - at);
        if (bytes == 0) bytes = 1;
        const int64_t next = counted + (bytes == BK_UTF8_LETTER_BYTES_MAX ? 2 : 1);
        if (next > units && !is_up) break;
        counted = next;
        at += bytes;
    }
    BK_ASSERT(at <= line.size);
    return at;
}

static bool comment_is_at(bk_name line, uint32_t at, bk_name mark) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(at <= line.size);
    if (mark.size > line.size - at) return false;
    for (uint32_t index = 0; index < mark.size; index += 1) {
        if (line.text[at + index] != mark.text[index]) return false;
    }
    return true;
}

// The first byte from `from` where the mark is, or COMMENT_NONE.
static uint32_t comment_next(bk_name line, bk_name mark, uint32_t from, comment_known *known) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(from <= line.size);
    if (known->is_set && known->from <= from && from <= known->to) return known->at;
    comment_known found = {.from = from, .to = line.size, .at = COMMENT_NONE, .is_set = true};
    for (uint32_t at = from; at < line.size; at += 1) {
        if (known->is_set && at == known->from) {
            found.to = known->to;
            found.at = known->at;
            break;
        }
        if (!comment_is_at(line, at, mark)) continue;
        found.to = at;
        found.at = at;
        break;
    }
    *known = found;
    return found.at;
}

// The last byte up to `to` where the mark is, or COMMENT_NONE.
static uint32_t comment_last(bk_name line, bk_name mark, uint32_t to, comment_known *known) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(to <= line.size);
    if (mark.size > line.size) return COMMENT_NONE;
    if (to > line.size - mark.size) to = line.size - mark.size;
    if (known->is_set && known->from <= to && to <= known->to) return known->at;
    comment_known found = {.from = 0, .to = to, .at = COMMENT_NONE, .is_set = true};
    for (uint32_t back = to + 1U; back > 0; back -= 1) {
        if (known->is_set && back - 1U == known->to) {
            found.from = known->from;
            found.at = known->at;
            break;
        }
        if (!comment_is_at(line, back - 1U, mark)) continue;
        found.from = back - 1U;
        found.at = back - 1U;
        break;
    }
    *known = found;
    return found.at;
}

// `indexOf` from so many units: the first byte where the mark is, or COMMENT_NONE.
static uint32_t comment_find(bk_name line, bk_name mark, int64_t units) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(line.text != NULL || line.size == 0);
    comment_known known = {.is_set = false};
    return comment_next(line, mark, comment_byte(line, units, true), &known);
}

// `lastIndexOf` up to so many units.
static uint32_t comment_find_last(bk_name line, bk_name mark, int64_t units) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(line.text != NULL || line.size == 0);
    comment_known known = {.is_set = false};
    return comment_last(line, mark, comment_byte(line, units < 0 ? 0 : units, false), &known);
}

// The byte that is so many units after a place of a line, or before it: the end of the line, or its
// start, if there are not so many, and the last letter that fits if it is inside of one.
static uint32_t comment_byte_from(bk_name line, uint32_t at, uint32_t units, bool is_back) {
    BK_ASSERT(at <= line.size);
    BK_ASSERT(at == line.size || !bk_utf8_is_tail(line.text[at]));
    for (uint32_t left = units; left > 0;) {
        if (is_back ? at == 0 : at == line.size) break;
        uint32_t other = at;
        if (is_back) {
            other -= 1U;
            while (other > 0 && bk_utf8_is_tail(line.text[other])) other -= 1U;
        } else {
            other += bk_utf8_letter_bytes(&line.text[at], line.size - at);
        }
        const uint32_t bytes = is_back ? at - other : other - at;
        BK_ASSERT(bytes > 0);
        const uint32_t letter_units = bytes == BK_UTF8_LETTER_BYTES_MAX ? 2U : 1U;
        if (letter_units > left) break;
        left -= letter_units;
        at = other;
    }
    return at;
}

// Whether the mark that closes is anywhere between two bytes, in any order, as `substring` takes
// them.
static bool comment_closes_between(
    comment_shared *shared, uint32_t from, uint32_t to, bk_name mark) {
    BK_ASSERT(from <= shared->line.size);
    BK_ASSERT(to <= shared->line.size);
    const uint32_t low = from < to ? from : to;
    const uint32_t high = from < to ? to : from;
    const uint32_t at = comment_next(shared->line, mark, low, &shared->inside);
    return at != COMMENT_NONE && at + mark.size <= high;
}

static uint32_t comment_units_at(bk_name line, uint32_t at) {
    BK_ASSERT(at <= line.size);
    BK_ASSERT(line.text != NULL || at == 0);
    return bk_name_units((bk_name){.text = line.text, .size = at});
}

// A copy of a line in `editor->lines`. False if it is longer than `line_bytes_max`.
static bool comment_copy(
    bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t place, bk_name *copy) {
    BK_ASSERT(place <= COMMENT_END_LINE);
    BK_ASSERT(line < bk_line_count(moves->reader));
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){line});
    if (bytes > editor->line_bytes_max) return false;
    uint8_t *to = &editor->lines[(uint64_t)place * editor->line_bytes_max];
    const uint32_t read = comment_read(moves, line, 0, to, bytes);
    BK_ASSERT(read == bytes);
    *copy = (bk_name){.text = to, .size = bytes};
    return true;
}

// A line for a cursor, which also needs line `other`. NULL if it is longer than `line_bytes_max`.
static comment_shared *comment_share(bk_editor *editor, const bk_moves *moves,
    const bk_comment_marks *marks, comment_shared shared[2], uint32_t line, uint32_t other) {
    uint32_t place = shared[0].has_line && shared[0].number == other ? 1U : 0U;
    for (uint32_t index = 0; index < 2U; index += 1) {
        if (shared[index].has_line && shared[index].number == line) place = index;
    }
    comment_shared *self = &shared[place];
    if (!self->has_line || self->number != line) {
        *self = (comment_shared){.number = line};
        self->has_line = comment_copy(editor, moves, line, place, &self->line);
        if (!self->has_line) return NULL;
    }
    if (self->open_mark != marks->open.text || self->close_mark != marks->close.text) {
        self->open.is_set = false;
        self->close.is_set = false;
        self->inside.is_set = false;
        self->open_mark = marks->open.text;
        self->close_mark = marks->close.text;
    }
    BK_ASSERT(self->number == line);
    BK_ASSERT(self->line.size <= editor->line_bytes_max);
    return self;
}

// Text in room of the executor: a space if `is_space_before`, the mark, and a space if
// `is_space_after`. NULL without room.
static uint8_t *comment_join(
    bk_editor *editor, bool is_space_before, bk_name mark, bool is_space_after, uint32_t *bytes) {
    BK_ASSERT(mark.size > 0);
    BK_ASSERT(bytes != NULL);
    const uint32_t before = is_space_before ? 1U : 0U;
    *bytes = before + mark.size + (is_space_after ? 1U : 0U);
    uint8_t *text = bk_executor_text(&editor->executor, *bytes);
    if (text == NULL) return NULL;
    if (is_space_before) text[0] = ' ';
    for (uint32_t at = 0; at < mark.size; at += 1) text[before + at] = mark.text[at];
    if (is_space_after) text[before + mark.size] = ' ';
    return text;
}

// The marks of both kinds, the line ones last.
static uint32_t comment_remove_block(bk_editor *editor, const bk_moves *moves, comment_place start,
    comment_place end, uint32_t open_bytes, uint32_t close_bytes) {
    BK_ASSERT(open_bytes > 0);
    BK_ASSERT(close_bytes > 0);
    const comment_place first = comment_is_before(end, start) ? end : start;
    const comment_place last = comment_is_before(end, start) ? start : end;
    const comment_place before = comment_at(first.line, first.column - open_bytes);
    const comment_place after = comment_at(last.line, last.column + close_bytes);
    if (comment_is_before(first, last)) {
        comment_edit(editor, moves, before, first, NULL, 0);
        comment_edit(editor, moves, last, after, NULL, 0);
        return 2;
    }
    comment_edit(editor, moves, before, after, NULL, 0);
    return 1;
}

// `_createAddBlockCommentOperations` on a range of Monaco: the marks go around it, or both where it
// is empty, with two spaces between them.
static uint32_t comment_add_block(bk_editor *editor, const bk_moves *moves, comment_place first,
    comment_place last, const bk_comment_marks *marks) {
    BK_ASSERT(!comment_is_before(last, first));
    BK_ASSERT(marks->open.size > 0);
    const bool is_spaced = editor->settings.is_comment_spaced;
    uint32_t bytes = 0;
    if (!comment_is_before(first, last)) {
        const uint32_t open = marks->open.size;
        bytes = open + 2U + marks->close.size;
        uint8_t *text = bk_executor_text(&editor->executor, bytes);
        if (text == NULL) return 0;
        for (uint32_t at = 0; at < open; at += 1) text[at] = marks->open.text[at];
        text[open] = ' ';
        text[open + 1U] = ' ';
        for (uint32_t at = 0; at < marks->close.size; at += 1) {
            text[open + 2U + at] = marks->close.text[at];
        }
        comment_edit(editor, moves, first, last, text, bytes);
        return 1;
    }
    const uint8_t *open = comment_join(editor, false, marks->open, is_spaced, &bytes);
    if (open == NULL) return 0;
    comment_edit(editor, moves, first, first, open, bytes);
    const uint8_t *close = comment_join(editor, is_spaced, marks->close, false, &bytes);
    if (close == NULL) return 0;
    comment_edit(editor, moves, last, last, close, bytes);
    return 2;
}

// `_attemptRemoveBlockComment`, until it knows where the marks are, on copies of the first line
// and the last one of the selection, and on which lines they are.
static void comment_find_block(const bk_moves *moves, const bk_comment_marks *marks,
    bk_selection selection, comment_text *start, comment_text *end, uint32_t lines[2]) {
    uint32_t *start_line = &lines[0];
    uint32_t *end_line = &lines[1];
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    const uint32_t open_units = bk_name_units(marks->open);
    const uint32_t text = bk_moves_first_text(moves, first.line);
    const int64_t text_column = text == UINT32_MAX ? 0 : (int64_t)text + 1;
    const int64_t start_column = (int64_t)bk_moves_units(moves, first) + 1;
    const int64_t allowed = bk_name_units(marks->close) +
                            (text_column > start_column ? text_column : start_column);
    start->at = comment_find_last(start->line, marks->open, allowed - 1);
    end->at = comment_find(
        end->line, marks->close, (int64_t)bk_moves_units(moves, last) - open_units);
    BK_ASSERT(start->at == COMMENT_NONE || start->at + marks->open.size <= start->line.size);
    BK_ASSERT(end->at == COMMENT_NONE || end->at + marks->close.size <= end->line.size);
    *start_line = first.line.at;
    *end_line = last.line.at;
    if (start->at != COMMENT_NONE && end->at == COMMENT_NONE) {
        end->line = start->line;
        end->at = comment_find(end->line, marks->close,
            (int64_t)comment_units_at(start->line, start->at) + open_units);
        *end_line = *start_line;
    }
    if (start->at == COMMENT_NONE && end->at != COMMENT_NONE) {
        start->line = end->line;
        start->at = comment_find_last(
            start->line, marks->open, comment_units_at(end->line, end->at));
        *start_line = *end_line;
    }
    const bool is_empty = bk_selection_is_empty(&selection);
    if (is_empty && (start->at == COMMENT_NONE || end->at == COMMENT_NONE)) {
        start->at = comment_find(start->line, marks->open, 0);
        if (start->at != COMMENT_NONE) {
            end->at = comment_find(start->line, marks->close,
                (int64_t)comment_units_at(start->line, start->at) + open_units);
        }
    }
}

// `_attemptRemoveBlockComment` and `_executeBlockComment` of `LineCommentCommand`, for a language
// without line comments: the units that the cursor goes right.
static uint32_t comment_line_block(bk_editor *editor, const bk_moves *moves,
    const bk_comment_marks *marks, bk_selection selection) {
    if (marks->open.size == 0 || marks->close.size == 0) return 0;
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    comment_text start = {.at = COMMENT_NONE};
    comment_text end = {.at = COMMENT_NONE};
    if (!comment_copy(editor, moves, first.line.at, COMMENT_START_LINE, &start.line) ||
        !comment_copy(editor, moves, last.line.at, COMMENT_END_LINE, &end.line)) {
        bk_executor_fail(&editor->executor, BK_LIMIT_LINE);
        return 0;
    }
    const uint32_t open_units = bk_name_units(marks->open);
    const uint32_t text = bk_moves_first_text(moves, first.line);
    const bool is_empty = bk_selection_is_empty(&selection);
    uint32_t lines[2] = {first.line.at, last.line.at};
    comment_find_block(moves, marks, selection, &start, &end, lines);
    const uint32_t start_line = lines[0];
    const uint32_t end_line = lines[1];
    uint32_t open_bytes = marks->open.size;
    uint32_t close_bytes = marks->close.size;
    if (start.at != COMMENT_NONE && start.at + open_bytes < start.line.size &&
        start.line.text[start.at + open_bytes] == ' ') {
        open_bytes += 1U;
    }
    if (end.at != COMMENT_NONE && end.at > 0 && end.line.text[end.at - 1U] == ' ') {
        close_bytes += 1U;
        end.at -= 1U;
    }
    BK_ASSERT(open_bytes <= marks->open.size + 1U);
    BK_ASSERT(close_bytes <= marks->close.size + 1U);
    if (start.at != COMMENT_NONE && end.at != COMMENT_NONE) {
        (void)comment_remove_block(editor, moves,
            comment_at(start_line, (int64_t)start.at + open_bytes), comment_at(end_line, end.at),
            open_bytes, close_bytes);
        return 0;
    }
    // `getLineFirstNonWhitespaceColumn` is 0 for a blank line: before its first column.
    const uint32_t last_bytes = bk_moves_line_bytes(moves, last.line);
    comment_place from = comment_at(first.line.at, text == UINT32_MAX ? -1 : (int64_t)text);
    comment_place to = comment_at(last.line.at, last_bytes);
    if (is_empty) {
        from = comment_at(first.line.at, text == UINT32_MAX ? last_bytes : text);
        to = comment_at(first.line.at, last_bytes);
    }
    const uint32_t edits = comment_add_block(editor, moves, from, to, marks);
    return edits == 1 ? open_units + 1U : 0U;
}

// The edit of a line whose first line is ignored: from its end to the start of the next one, with
// the same break.
static void comment_break(bk_editor *editor, const bk_moves *moves, uint32_t line) {
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){line});
    const comment_place end = comment_at(line, bytes);
    if (line + 1U == bk_line_count(moves->reader)) {
        comment_edit(editor, moves, end, comment_at(line, (int64_t)bytes + 1), NULL, 0);
        return;
    }
    const uint64_t from = bk_spot_byte(moves->reader, comment_spot(line, bytes));
    const uint64_t to = bk_spot_byte(moves->reader, comment_spot(line + 1U, 0));
    BK_ASSERT(to > from);
    BK_ASSERT(to - from <= 2U);
    BK_ASSERT(to <= UINT32_MAX);
    uint8_t *text = bk_executor_text(&editor->executor, (uint32_t)(to - from));
    if (text == NULL) return;
    const uint64_t copied = bk_reader_copy(
        moves->reader, (bk_byte){(uint32_t)from}, text, (uint32_t)(to - from));
    BK_ASSERT(copied == to - from);
    comment_edit(editor, moves, end, comment_at(line + 1U, 0), text, (uint32_t)(to - from));
}

// `_executeLineComments`: the units that the cursor goes right.
static uint32_t comment_line_marks(
    bk_editor *editor, const bk_moves *moves, comment_plan *plan, bk_spot place) {
    BK_ASSERT(plan->marks.line.size > 0);
    BK_ASSERT(plan->first <= plan->last);
    comment_analyze(moves, plan);
    uint32_t bytes = 0;
    const uint8_t *text = NULL;
    if (!plan->is_removing) {
        const bool has_space = plan->is_spaced && !comment_ends_with_space(plan->marks.line);
        text = comment_join(editor, false, plan->marks.line, has_space, &bytes);
        if (text == NULL) return 0;
    }
    return comment_line_edits(editor, moves, plan, place, text, bytes);
}

// A selection with other ends, in the same direction.
static bk_selection comment_with_ends(bk_selection selection, bk_spot first, bk_spot last) {
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    BK_ASSERT(first.line.at <= last.line.at);
    const bool is_forward = bk_spot_compare(selection.anchor, selection.place) <= 0;
    return is_forward ? (bk_selection){.anchor = first, .place = last}
                      : (bk_selection){.anchor = last, .place = first};
}

// `LineCommentCommand` for `selection`, as the command of the cursor of `before`. Other selections
// comment the first lines, `skipped` of them.
static void comment_line_one(bk_editor *editor, const bk_moves *moves, bk_selection before,
    bk_selection selection, bk_comment_way way, uint32_t skipped) {
    BK_ASSERT(way <= BK_COMMENT_REMOVE);
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot start = {.line = first.line, .column = 0};
    const bk_comment_marks found = bk_comments_marks(editor, start);
    const bk_comment_marks *marks = &found;
    bk_spot last = bk_selection_last(&selection);
    bk_executor_command(&editor->executor, before, BK_AFTER_TRACKED);
    BK_ASSERT(editor->executor.commands_count <= editor->cursors.count);
    // Only lines that other selections comment: the break of the first one, or past the end of the
    // last line, takes the place of itself.
    const uint32_t last_taken = bk_lines_last_taken(selection);
    if (last_taken - first.line.at < skipped) {
        bk_executor_track(&editor->executor, selection);
        comment_break(editor, moves, first.line.at);
        return;
    }
    const bool is_end_down = last_taken < last.line.at;
    if (is_end_down) {
        const bk_line above = {last_taken};
        last = comment_spot(above.at, bk_moves_line_bytes(moves, above));
    }
    BK_ASSERT(first.line.at <= last.line.at);
    const bk_selection tracked = comment_with_ends(selection, first, last);
    bk_executor_track(&editor->executor, tracked);
    comment_plan plan = {
        .marks = *marks,
        .way = way,
        .first = first.line.at,
        .last = last.line.at,
        .indent_size = editor->settings.indent_size,
        .is_spaced = editor->settings.is_comment_spaced,
        .is_skipping_blank = editor->settings.is_comment_skipping_blank,
        .skipped = skipped,
    };
    const bk_spot own = skipped == 0 ? first : comment_spot(first.line.at + skipped, 0);
    const uint32_t units = marks->line.size > 0
                               ? comment_line_marks(editor, moves, &plan, tracked.place)
                               : comment_line_block(
                                     editor, moves, marks, comment_with_ends(selection, own, last));
    bk_executor_fix(&editor->executor, 0, is_end_down ? 1U : 0U, BK_EXECUTOR_NO_COLUMN);
    if (units > 0) bk_executor_units(&editor->executor, units);
}

// How many of the first lines of each selection, in `order`, are of another one. Each line is of
// the first selection that has it, or of the one added first if it is the only line of the other
// one. Monaco compares each selection only with the last one that shared a line, so with another
// one above them two in one line comment it twice.
static void comment_skips(const bk_editor *editor, const uint32_t *order, uint32_t *skipped) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(order != skipped);
    uint32_t owner = 0; // Of the last line that is taken.
    uint32_t owner_first = 0;
    uint32_t taken = 0;
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const bk_selection now = bk_cursor_selection(&editor->cursors.cursors[order[at]]);
        const uint32_t first = bk_selection_first(&now).line.at;
        const uint32_t last = bk_lines_last_taken(now);
        skipped[at] = 0;
        if (at > 0 && first <= taken) {
            if (owner_first == taken && order[at] < order[owner]) {
                skipped[owner] = 1;
            } else {
                skipped[at] = (last < taken ? last : taken) - first + 1U;
                if (last <= taken) continue;
            }
        }
        owner = at;
        owner_first = first;
        taken = last;
    }
}

// `CommentLineAction`: the selections in order, and each line once.
static void comment_lines(bk_editor *editor, const bk_moves *moves, bk_comment_way way) {
    const uint32_t count = editor->cursors.count;
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= editor->cursors.count_max);
    const uint32_t *order = bk_lines_cursors_in_order(editor);
    uint32_t *skipped = &editor->cursor_order[editor->cursors.count_max];
    comment_skips(editor, order, skipped);
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_selection before = bk_cursor_selection(&editor->cursors.cursors[at]);
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[order[at]]);
        comment_line_one(editor, moves, before, selection, way, skipped[at]);
    }
}

// `_execute` of `BlockCommentCommand`, until it knows where the marks around a selection are, or
// COMMENT_NONE for both. `start` and `end` are the lines of its ends.
static void comment_around(comment_shared *start, comment_shared *end,
    const bk_comment_marks *marks, bk_selection selection, uint32_t found[2]) {
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    BK_ASSERT(start->number == first.line.at);
    BK_ASSERT(end->number == last.line.at);
    const uint32_t open = comment_last(start->line, marks->open,
        comment_byte_from(start->line, first.column, bk_name_units(marks->open), false),
        &start->open);
    const uint32_t close = comment_next(end->line, marks->close,
        comment_byte_from(end->line, last.column, bk_name_units(marks->close), true), &end->close);
    found[0] = COMMENT_NONE;
    found[1] = COMMENT_NONE;
    if (open == COMMENT_NONE || close == COMMENT_NONE) return;
    const uint32_t after_open = open + marks->open.size;
    const bool has_close = start == end
                               ? comment_closes_between(start, after_open, close, marks->close)
                               : comment_closes_between(
                                     start, after_open, start->line.size, marks->close) ||
                                     comment_closes_between(end, 0, close, marks->close);
    // A closing mark between them: they are not of the same comment.
    if (has_close) return;
    found[0] = open;
    found[1] = close;
}

// `BlockCommentCommand` for a cursor: the marks around its selection go, or come.
static void comment_block_one(bk_editor *editor, const bk_moves *moves,
    const bk_comment_marks *marks, bk_selection selection, comment_shared shared[2]) {
    if (marks->open.size == 0 || marks->close.size == 0) {
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        return;
    }
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    comment_shared *first_line = comment_share(
        editor, moves, marks, shared, first.line.at, last.line.at);
    comment_shared *last_line = comment_share(
        editor, moves, marks, shared, last.line.at, first.line.at);
    if (first_line == NULL || last_line == NULL) {
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        bk_executor_fail(&editor->executor, BK_LIMIT_LINE);
        return;
    }
    BK_ASSERT(editor->executor.commands_count < editor->cursors.count);
    uint32_t found[2];
    comment_around(first_line, last_line, marks, selection, found);
    const comment_text start = {.line = first_line->line, .at = found[0]};
    comment_text end = {.line = last_line->line, .at = found[1]};
    const bool is_spaced = editor->settings.is_comment_spaced;
    if (start.at == COMMENT_NONE || end.at == COMMENT_NONE) {
        const bool is_empty = bk_spot_is_same(first, last);
        bk_executor_command(
            &editor->executor, selection, is_empty ? BK_AFTER_END : BK_AFTER_BETWEEN);
        const uint32_t edits = comment_add_block(editor, moves,
            comment_at(first.line.at, first.column), comment_at(last.line.at, last.column), marks);
        // Between the two spaces.
        if (edits == 1)
            bk_executor_offset(&editor->executor, 0, -(int32_t)(marks->close.size + 1U));
        return;
    }
    uint32_t open_bytes = marks->open.size;
    uint32_t close_bytes = marks->close.size;
    if (is_spaced && start.at + open_bytes < start.line.size &&
        start.line.text[start.at + open_bytes] == ' ') {
        open_bytes += 1U;
    }
    if (is_spaced && end.at > 0 && end.line.text[end.at - 1U] == ' ') {
        close_bytes += 1U;
        end.at -= 1U;
    }
    BK_ASSERT(open_bytes <= marks->open.size + 1U);
    BK_ASSERT(end.at < end.line.size);
    const comment_place inside = comment_at(first.line.at, (int64_t)start.at + open_bytes);
    const comment_place before_close = comment_at(last.line.at, end.at);
    const bool is_empty = inside.line == before_close.line && inside.column == before_close.column;
    bk_executor_command(&editor->executor, selection, is_empty ? BK_AFTER_END : BK_AFTER_BETWEEN);
    (void)comment_remove_block(editor, moves, inside, before_close, open_bytes, close_bytes);
}

bk_done bk_comments_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_LINE_COMMENT || command->kind == BK_DO_BLOCK_COMMENT);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_reader_seen seen = {.has_line = false};
    bk_counted_lines counted = {.last = {0}};
    const bk_moves moves = {.reader = &reader,
        .tab_size = editor->settings.tab_size,
        .seen = &seen,
        .counted = &counted};
    const bool is_line = command->kind == BK_DO_LINE_COMMENT;
    // The tokens that each selection reads, before anything changes. A line with many of them is
    // coloured once if they come one after another.
    bk_cursors_order(&editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = editor->cursors.order[at];
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_spot start = bk_selection_first(&selection);
        if (is_line) start.column = 0;
        (void)comment_language(editor, start);
    }
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    if (is_line) {
        BK_ASSERT(command->comment_way <= BK_COMMENT_REMOVE);
        comment_lines(editor, &moves, command->comment_way);
    } else {
        comment_shared shared[2] = {{.has_line = false}, {.has_line = false}};
        const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
        for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
            const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[turns[at]]);
            const bk_spot start = bk_selection_first(&selection);
            const bk_comment_marks marks = bk_comments_marks(editor, start);
            comment_block_one(editor, &moves, &marks, selection, shared);
        }
    }
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}
