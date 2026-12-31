#include "edit/compose.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "edit/typing.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Of a line, that is compared at once.
#define COMPOSE_CHUNK 64U

bk_compose bk_compose_create(bk_arena *arena, uint32_t count_max, uint32_t bytes_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(bytes_max > 0);
    return (bk_compose){
        .lines = bk_arena_take(
            arena, sizeof(bk_compose_line) * (uint64_t)count_max, alignof(bk_compose_line)),
        .bytes = bk_arena_take(arena, bytes_max, 1),
        .bytes_max = bytes_max,
        .count = 0,
        .is_on = false,
    };
}

// Units of UTF-16 --------------------------------------------------------------------------------

static uint32_t compose_units_of(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const uint32_t units = point >= 0x10000U ? 2U : 1U;
    BK_ASSERT(units <= 2U);
    return units;
}

static uint32_t compose_line_start(const bk_reader *reader, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(reader));
    const uint64_t start = bk_line_start(reader, line).of[BK_SUM_BYTES];
    BK_ASSERT(start <= UINT32_MAX);
    return (uint32_t)start;
}

// The column so many units of UTF-16 after a column of a line, or before it if `units` is
// negative, and not past the ends of the line. Inside a letter is before it, as
// `validatePosition` puts a place between two halves of a letter, but the end of a range takes
// it whole, as `validateRange` does.
static uint32_t compose_walk(
    const bk_moves *moves, bk_line line, uint32_t column, int64_t units, bool is_end) {
    BK_ASSERT(column <= bk_moves_line_bytes(moves, line));
    const uint32_t start = compose_line_start(moves->reader, line);
    const uint32_t end = start + bk_moves_line_bytes(moves, line);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){start + column});
    uint64_t left = units < 0 ? (uint64_t)(-units) : (uint64_t)units;
    while (left > 0) {
        const bk_letters kept = letters;
        uint32_t point = 0;
        if (units > 0 && (letters.place.at >= end || !bk_letters_next(&letters, &point))) break;
        if (units < 0 && (letters.place.at <= start || !bk_letters_back(&letters, &point))) break;
        const uint32_t taken = compose_units_of(point);
        if (taken > left) {
            if (units > 0 && !is_end) letters = kept;
            break;
        }
        left -= taken;
    }
    BK_ASSERT(letters.place.at >= start);
    BK_ASSERT(letters.place.at <= end);
    return letters.place.at - start;
}

// The bytes at the end of the last line of a text that are so many units of UTF-16, and how many
// units are left when the line has fewer. Inside a letter takes it whole.
static uint32_t compose_back_in(bk_name text, uint32_t units, uint32_t *left) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint32_t at = text.size;
    *left = units;
    while (*left > 0 && at > 0 && text.text[at - 1U] != '\n') {
        uint32_t start = at - 1U;
        while (start > 0 && at - start < 4U && bk_utf8_is_tail(text.text[start])) start -= 1U;
        const uint32_t bytes = bk_utf8_letter_bytes(&text.text[start], at - start);
        const uint32_t point = bytes == 0 ? 0xFFFDU : bk_utf8_point(&text.text[start]);
        const uint32_t taken = compose_units_of(point);
        *left = taken > *left ? 0 : *left - taken;
        at = start;
    }
    BK_ASSERT(at <= text.size);
    return text.size - at;
}

// Start ------------------------------------------------------------------------------------------

// `CompositionState._capture`: the line of each cursor, if every selection is on one line and the
// lines fit. Monaco does it at the start. Here it waits for the first letter, so what happens
// before it is not of the composition.
static void compose_capture(bk_editor *editor) {
    bk_compose *compose = &editor->compose;
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(!compose->is_read);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    compose->count = editor->cursors.count;
    compose->is_read = true;
    compose->has_lines = false;
    uint32_t used = 0;
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_spot first = bk_selection_first(&selection);
        const bk_spot last = bk_selection_last(&selection);
        const uint32_t size = bk_moves_line_bytes(&moves, first.line);
        if (first.line.at != last.line.at || size > compose->bytes_max - used) return;
        const bk_byte start = {compose_line_start(&reader, first.line)};
        const uint64_t copied = bk_reader_copy(&reader, start, &compose->bytes[used], size);
        BK_ASSERT(copied == size);
        compose->lines[index] = (bk_compose_line){.start = first.column,
            .end = last.column,
            .from = used,
            .size = size,
            .origin = first.line.at,
            .taken_from = first.column,
            .taken_to = last.column,
            .written = last.column - first.column,
            .column = selection.place.column,
            .before = (int32_t)(selection.place.column - first.column)};
        used += size;
    }
    BK_ASSERT(used <= compose->bytes_max);
    compose->has_lines = true;
}

static void compose_start(bk_editor *editor) {
    bk_compose *compose = &editor->compose;
    BK_ASSERT(compose->lines != NULL);
    BK_ASSERT(compose->bytes != NULL);
    *compose = (bk_compose){.lines = compose->lines,
        .bytes = compose->bytes,
        .bytes_max = compose->bytes_max,
        .is_on = true};
}

// What each cursor writes ------------------------------------------------------------------------

void bk_compose_before(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->compose.lines != NULL);
    if (editor->compose.is_on && !editor->compose.is_read) compose_capture(editor);
}

// The place of a cursor joins what it had written before, all of it counted from where the cursor
// was. False if it cannot be told.
static bool compose_join(
    bk_compose *compose, uint32_t index, const bk_operation *operation, bk_spot now) {
    bk_compose_line *line = &compose->lines[index];
    if (operation->first.line.at != operation->last.line.at) return false;
    if (operation->new_start.line.at != operation->new_end.line.at) return false;
    if (now.line.at != operation->new_end.line.at) return false;
    BK_ASSERT(operation->new_start.column <= operation->new_end.column);
    int64_t from = -(int64_t)line->before;
    int64_t to = from + line->written;
    const int64_t first = (int64_t)operation->first.column - line->column;
    const int64_t last = (int64_t)operation->last.column - line->column;
    int64_t taken_from = line->taken_from;
    int64_t taken_to = line->taken_to;
    if (line->written == 0 && taken_from == taken_to) {
        // Nothing was written yet, so it starts here.
        taken_from += first - from;
        taken_to = taken_from;
        from = first;
        to = first;
    }
    compose->has_gap = compose->has_gap || first > to || last < from;
    const int64_t low = first < from ? first : from;
    const int64_t high = last > to ? last : to;
    taken_from -= from - low;
    taken_to += high - to;
    if (taken_from < 0 || taken_to > line->size) return false;
    const int64_t text = (int64_t)operation->new_end.column - operation->new_start.column;
    const int64_t before = (first - low) + text + now.column - operation->new_end.column;
    BK_ASSERT(before <= INT32_MAX);
    BK_ASSERT(before >= INT32_MIN);
    line->taken_from = (uint32_t)taken_from;
    line->taken_to = (uint32_t)taken_to;
    line->written = (uint32_t)((first - low) + text + (high - last));
    line->before = (int32_t)before;
    line->has_written = true;
    return true;
}

void bk_compose_after(bk_editor *editor) {
    bk_compose *compose = &editor->compose;
    if (!compose->is_on || !compose->has_lines || compose->is_lost) return;
    BK_ASSERT(compose->is_read);
    const bk_executor *executor = &editor->executor;
    BK_ASSERT(executor->commands_count > 0);
    compose->is_lost = executor->commands_count != compose->count ||
                       editor->cursors.count != compose->count;
    for (uint32_t index = 0; !compose->is_lost && index < compose->count; index += 1) {
        const bk_command *command = &executor->commands[index];
        const bk_spot now = bk_cursor_selection(&editor->cursors.cursors[index]).place;
        bk_compose_line *line = &compose->lines[index];
        // The cursor is where the last step left it, or somebody else moved it.
        bool is_known = !command->is_loser && command->count <= 1U &&
                        command->before.place.column == line->column;
        if (is_known && command->count == 1U) {
            is_known = compose_join(compose, index, &executor->operations[command->first], now);
        }
        line->column = now.column;
        compose->is_lost = !is_known;
    }
}

// Type -------------------------------------------------------------------------------------------

// `positionDelta` after a text written at `range`, in bytes from its end, read before it is
// written.
static int32_t compose_moved(
    const bk_moves *moves, bk_selection range, bk_name text, int32_t units) {
    BK_ASSERT(range.anchor.line.at == range.place.line.at);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (units >= 0) {
        const uint32_t after = compose_walk(
            moves, range.place.line, range.place.column, units, false);
        BK_ASSERT(after >= range.place.column);
        return (int32_t)(after - range.place.column);
    }
    uint32_t left = 0;
    uint32_t back = compose_back_in(text, (uint32_t)(-(int64_t)units), &left);
    bool has_break = false;
    for (uint32_t at = 0; at < text.size; at += 1) has_break = has_break || text.text[at] == '\n';
    if (left > 0 && !has_break) {
        const uint32_t start = range.anchor.column;
        back += start - compose_walk(moves, range.anchor.line, start, -(int64_t)left, false);
    }
    BK_ASSERT(back <= INT32_MAX);
    return -(int32_t)back;
}

// The cursors go so many units, without an edit.
static bk_done compose_move(bk_editor *editor, int32_t units) {
    BK_SEEN(COMPOSE_MOVES);
    BK_ASSERT(units != 0);
    bk_compose_before(editor);
    bk_cursors *cursors = &editor->cursors;
    bk_compose *compose = &editor->compose;
    const bool has_lines = compose->is_on && compose->has_lines;
    if (compose->count != cursors->count) compose->is_lost = true;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_spot place = bk_cursor_selection(&cursors->cursors[index]).place;
        const uint32_t column = compose_walk(&moves, place.line, place.column, units, false);
        const bk_spot moved = {place.line, column};
        if (has_lines && !compose->is_lost) {
            bk_compose_line *line = &compose->lines[index];
            compose->is_lost = line->column != place.column;
            line->before += (int32_t)((int64_t)column - place.column);
            line->column = column;
        }
        bk_cursors_next_add(cursors, bk_cursor_of((bk_selection){.anchor = moved, .place = moved}));
    }
    return bk_editor_take(editor);
}

// `CompositionOperation`: the text in place of units before and after each empty cursor, which
// ends `units_moved` from its end.
static bk_done compose_type(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_COMPOSE);
    BK_ASSERT(command->text != NULL || command->text_bytes == 0);
    const bool is_nothing = command->text_bytes == 0 && command->units_before == 0 &&
                            command->units_after == 0;
    if (is_nothing) {
        if (command->units_moved == 0) return (bk_done){.result = BK_NOTHING_TO_DO};
        return compose_move(editor, command->units_moved);
    }
    if (bk_typing_ends_group(editor->last_edit, BK_EDIT_TYPING_OTHER)) {
        bk_document_group_close(editor->document);
    }
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bk_name text = {.text = command->text, .size = command->text_bytes};
    bk_compose_before(editor);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(&editor->executor, selection, BK_AFTER_MOVED);
        // A cursor that selects is left alone: a move came before a composition that ended.
        if (!bk_selection_is_empty(&selection)) continue;
        const bk_spot at = selection.place;
        const int64_t before = -(int64_t)command->units_before;
        const bk_selection range = {
            .anchor = {at.line, compose_walk(&moves, at.line, at.column, before, true)},
            .place = {at.line,
                compose_walk(&moves, at.line, at.column, command->units_after, true)},
        };
        bk_executor_offset(
            &editor->executor, 0, compose_moved(&moves, range, text, command->units_moved));
        bk_executor_add(&editor->executor, &reader, range, text.text, text.size, false);
    }
    const bk_done done = bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
    if (done.result == BK_OK) bk_compose_after(editor);
    return done;
}

// End --------------------------------------------------------------------------------------------

// How many bytes two texts have the same at their start, a letter at a time: a piece of the copy of
// a line, and `size` bytes of the document.
static uint32_t compose_prefix(
    bk_name copy, const bk_reader *reader, bk_byte start, uint32_t size) {
    BK_ASSERT(copy.text != NULL || copy.size == 0);
    bk_letters letters = bk_letters_open(reader, start);
    const uint32_t end = letters.place.at + size;
    uint32_t at = 0;
    while (at < copy.size && letters.place.at < end) {
        const uint32_t bytes = bk_utf8_letter_bytes(&copy.text[at], copy.size - at);
        const uint32_t point = bytes == 0 ? 0xFFFDU : bk_utf8_point(&copy.text[at]);
        uint32_t other = 0;
        const bool has_point = bk_letters_next(&letters, &other);
        BK_ASSERT(has_point);
        if (bytes == 0 || point != other) break;
        at += bytes;
    }
    BK_ASSERT(at <= copy.size);
    return at;
}

// The same, at their end.
static uint32_t compose_suffix(
    bk_name copy, const bk_reader *reader, bk_byte start, uint32_t size) {
    BK_ASSERT(copy.text != NULL || copy.size == 0);
    bk_letters letters = bk_letters_open(reader, (bk_byte){start.at + size});
    uint32_t at = copy.size;
    while (at > 0 && letters.place.at > start.at) {
        uint32_t first = at - 1U;
        while (first > 0 && at - first < 4U && bk_utf8_is_tail(copy.text[first])) first -= 1U;
        const uint32_t bytes = bk_utf8_letter_bytes(&copy.text[first], at - first);
        uint32_t other = 0;
        const bool has_point = bk_letters_back(&letters, &other);
        BK_ASSERT(has_point);
        if (bytes != at - first || bk_utf8_point(&copy.text[first]) != other) break;
        at = first;
    }
    BK_ASSERT(at <= copy.size);
    return copy.size - at;
}

// Whether a piece of a copy is what the document has at a place.
static bool compose_is_there(bk_name copy, const bk_reader *reader, bk_byte place) {
    BK_ASSERT(copy.text != NULL || copy.size == 0);
    uint8_t bytes[COMPOSE_CHUNK];
    bool is_same = true;
    for (uint32_t at = 0; is_same && at < copy.size; at += COMPOSE_CHUNK) {
        const uint32_t left = copy.size - at;
        const uint32_t size = left < COMPOSE_CHUNK ? left : COMPOSE_CHUNK;
        const uint64_t copied = bk_reader_copy(reader, (bk_byte){place.at + at}, bytes, size);
        BK_ASSERT(copied <= size);
        is_same = copied == size;
        for (uint32_t of = 0; is_same && of < size; of += 1) {
            is_same = bytes[of] == copy.text[at + of];
        }
    }
    return is_same;
}

static uint32_t compose_least(uint32_t a, uint32_t b) {
    const uint32_t least = a < b ? a : b;
    BK_ASSERT(least <= a);
    BK_ASSERT(least <= b);
    return least;
}

// After the last cursor of a line: the rest of it is as it was, `moved` bytes from there.
static bool compose_ends_well(
    const bk_compose *compose, const bk_compose_line *line, const bk_moves *moves, int64_t moved) {
    BK_ASSERT(line->taken_to <= line->size);
    BK_ASSERT(moves->reader != NULL);
    if ((int64_t)line->size + moved != bk_moves_line_bytes(moves, line->line)) return false;
    const bk_name rest = {
        .text = &compose->bytes[line->from + line->taken_to], .size = line->size - line->taken_to};
    const uint32_t start = compose_line_start(moves->reader, line->line);
    return compose_is_there(
        rest, moves->reader, (bk_byte){(uint32_t)(start + line->taken_to + moved)});
}

// Finds where what each cursor wrote is now. False if the rest of its line is not as it was, or if
// the cursor is not where it left it: then something else changed the text or moved the cursors.
static bool compose_layout(bk_editor *editor, const bk_moves *moves) {
    bk_compose *compose = &editor->compose;
    bk_cursors *cursors = &editor->cursors;
    if (!compose->has_lines || compose->is_lost || compose->count != cursors->count) return false;
    BK_ASSERT(compose->is_read);
    bk_cursors_order(cursors);
    compose->is_plain = true;
    bk_compose_line *last = NULL;
    int64_t moved = 0;
    for (uint32_t position = 0; position < compose->count; position += 1) {
        const uint32_t index = cursors->order[position];
        const bk_spot place = bk_cursor_selection(&cursors->cursors[index]).place;
        bk_compose_line *line = &compose->lines[index];
        const bool goes_on = last != NULL && last->origin == line->origin;
        if (last != NULL && goes_on != (last->line.at == place.line.at)) return false;
        if (last != NULL && !goes_on && !compose_ends_well(compose, last, moves, moved))
            return false;
        if (!goes_on) moved = 0;
        const uint32_t from = goes_on ? last->taken_to : 0U;
        if (line->taken_from < from) return false;
        if (line->taken_from + moved != (int64_t)place.column - line->before) return false;
        const bk_name gap = {
            .text = &compose->bytes[line->from + from], .size = line->taken_from - from};
        const uint32_t start = compose_line_start(moves->reader, place.line);
        if (bk_moves_line_bytes(moves, place.line) < line->taken_from + moved) return false;
        const bk_byte now = {(uint32_t)(start + from + moved)};
        if (!compose_is_there(gap, moves->reader, now)) return false;
        if (goes_on) last->after = gap.size;
        line->after = line->size - line->taken_to;
        line->line = place.line;
        line->inserted_from = (uint32_t)(line->taken_from + moved);
        moved += (int64_t)line->written - (line->taken_to - line->taken_from);
        compose->is_plain = compose->is_plain && !goes_on;
        last = line;
    }
    BK_ASSERT(last != NULL);
    return compose_ends_well(compose, last, moves, moved);
}

// Whether `CompositionState._deduceOutcome`, which compares the whole line, finds the same as what
// the cursor wrote. It does not when the cursor went away from it, or with two cursors in a line.
static bool compose_is_plain(const bk_compose *compose, const bk_compose_line *line,
    const bk_moves *moves, const bk_selection *selection) {
    BK_ASSERT(line->deleted_from <= line->deleted_to);
    BK_ASSERT(line->inserted_from <= line->inserted_to);
    const bk_name copy = {.text = &compose->bytes[line->from], .size = line->size};
    const bk_byte start = {compose_line_start(moves->reader, line->line)};
    const uint32_t size = bk_moves_line_bytes(moves, line->line);
    uint32_t prefix = compose_prefix(copy, moves->reader, start, size);
    prefix = compose_least(prefix, line->start);
    prefix = compose_least(prefix, bk_selection_first(selection).column);
    uint32_t suffix = compose_suffix(copy, moves->reader, start, size);
    suffix = compose_least(suffix, line->size - line->end);
    suffix = compose_least(suffix, size - bk_selection_last(selection).column);
    return line->deleted_from == prefix && line->deleted_to == line->size - suffix &&
           line->inserted_from == prefix && line->inserted_to == size - suffix;
}

// `CompositionState.deduceOutcome`: what went and what came at each cursor. Monaco compares the
// whole lines. Here only what the cursor wrote is compared with what was there, as something else
// may have changed the line, or another cursor. False if it cannot be told.
static bool compose_outcome(bk_editor *editor, const bk_moves *moves) {
    bk_compose *compose = &editor->compose;
    BK_ASSERT(!compose->is_on);
    if (!compose_layout(editor, moves)) return false;
    for (uint32_t index = 0; index < compose->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const uint32_t first = bk_selection_first(&selection).column;
        const uint32_t last = bk_selection_last(&selection).column;
        if (bk_selection_first(&selection).line.at != bk_selection_last(&selection).line.at) {
            return false;
        }
        bk_compose_line *line = &compose->lines[index];
        const uint32_t from = line->inserted_from;
        const uint32_t to = from + line->written;
        const bk_name copy = {.text = &compose->bytes[line->from + line->taken_from],
            .size = line->taken_to - line->taken_from};
        const bk_byte start = {compose_line_start(moves->reader, line->line) + from};
        uint32_t prefix = compose_prefix(copy, moves->reader, start, line->written);
        prefix = compose_least(
            prefix, line->start > line->taken_from ? line->start - line->taken_from : 0U);
        prefix = compose_least(prefix, first > from ? first - from : 0U);
        uint32_t suffix = line->has_written
                              ? compose_suffix(copy, moves->reader, start, line->written)
                              : 0U;
        suffix = compose_least(
            suffix, line->taken_to > line->end ? line->taken_to - line->end : 0U);
        suffix = compose_least(suffix, to > last ? to - last : 0U);
        if (!line->has_written) prefix = copy.size;
        line->deleted_from = line->taken_from + prefix;
        line->deleted_to = line->taken_to - suffix;
        line->inserted_from = from + prefix;
        line->inserted_to = to - suffix;
        BK_ASSERT(line->deleted_from <= line->deleted_to);
        BK_ASSERT(line->inserted_from <= line->inserted_to);
        line->after += suffix;
        compose->is_plain = compose->is_plain && compose_is_plain(compose, line, moves, &selection);
    }
    return true;
}

// The text that came on the line of a cursor.
static bk_name compose_inserted(const bk_editor *editor, const bk_reader *reader, uint32_t index,
    uint8_t *to, uint32_t to_bytes) {
    const bk_compose_line *line = &editor->compose.lines[index];
    BK_ASSERT(line->inserted_to - line->inserted_from <= to_bytes);
    const uint32_t start = compose_line_start(reader, line->line) + line->inserted_from;
    const uint32_t size = line->inserted_to - line->inserted_from;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){start}, to, size);
    BK_ASSERT(copied == size);
    return (bk_name){.text = to, .size = size};
}

// The letter that every cursor got, if it is one unit of UTF-16 and they all got the same one.
// Answers its size, and zero when they differ; `is_one` says whether it is one letter.
static bool compose_letter(const bk_editor *editor, const bk_reader *reader, uint8_t *letter,
    uint32_t *size, bool *is_same) {
    const bk_compose *compose = &editor->compose;
    BK_ASSERT(compose->count > 0);
    *is_same = true;
    const bk_compose_line *first = &compose->lines[0];
    *size = first->inserted_to - first->inserted_from;
    for (uint32_t index = 1; index < compose->count; index += 1) {
        const bk_compose_line *line = &compose->lines[index];
        if (line->inserted_to - line->inserted_from != *size) *is_same = false;
    }
    if (!*is_same || *size == 0 || *size > 3U) return false;
    (void)compose_inserted(editor, reader, 0, letter, 4);
    if (bk_utf8_letter_bytes(letter, *size) != *size) return false;
    uint8_t other[4];
    for (uint32_t index = 1; index < compose->count; index += 1) {
        (void)compose_inserted(editor, reader, index, other, 4);
        for (uint32_t at = 0; at < *size; at += 1) *is_same = *is_same && other[at] == letter[at];
    }
    return *is_same;
}

static bool compose_is_quote(bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (text.size != 1) return false;
    return text.text[0] == '\'' || text.text[0] == '"' || text.text[0] == '`';
}

// The interceptors may only surround: the text that went was each selection, no blank and no quote
// that a quote would take.
static bool compose_surrounds(const bk_editor *editor, bk_name letter) {
    const bk_compose *compose = &editor->compose;
    BK_ASSERT(letter.size > 0);
    for (uint32_t index = 0; index < compose->count; index += 1) {
        const bk_compose_line *line = &compose->lines[index];
        if (line->start != line->deleted_from || line->end != line->deleted_to) return false;
        const bk_name deleted = {.text = &compose->bytes[line->from + line->deleted_from],
            .size = line->deleted_to - line->deleted_from};
        bool is_blank = deleted.size > 0;
        for (uint32_t at = 0; at < deleted.size; at += 1) {
            is_blank = is_blank && (deleted.text[at] == ' ' || deleted.text[at] == '\t');
        }
        if (is_blank) return false;
        if (compose_is_quote(letter) && compose_is_quote(deleted)) return false;
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!bk_selection_is_empty(&selection)) return false;
    }
    return true;
}

// `CompositionSurroundSelectionCommand`: what went comes back after the letter, with what closes
// it, and is selected.
static bk_done compose_surround(bk_editor *editor, bk_name close) {
    BK_SEEN(COMPOSE_SURROUNDS);
    const bk_compose *compose = &editor->compose;
    BK_ASSERT(close.text != NULL || close.size == 0);
    BK_ASSERT(compose->count == editor->cursors.count);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < compose->count; index += 1) {
        const bk_compose_line *line = &compose->lines[index];
        const uint32_t deleted = line->deleted_to - line->deleted_from;
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(&editor->executor, selection, BK_AFTER_SELECTS);
        bk_executor_select_less(&editor->executor, close.size);
        uint8_t *text = bk_executor_text(&editor->executor, deleted + close.size);
        if (text == NULL) continue;
        for (uint32_t at = 0; at < deleted; at += 1) {
            text[at] = compose->bytes[line->from + line->deleted_from + at];
        }
        for (uint32_t at = 0; at < close.size; at += 1) text[deleted + at] = close.text[at];
        bk_executor_add(&editor->executor, &reader, selection, text, deleted + close.size, false);
    }
    return bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
}

static bk_done compose_nothing(void) {
    return (bk_done){.result = BK_NOTHING_TO_DO};
}

// The closing character after each cursor goes, as the letter that came is the same.
static bk_done compose_go_over(bk_editor *editor, const bk_moves *moves, uint32_t bytes) {
    BK_SEEN(COMPOSE_GOES_OVER);
    BK_ASSERT(editor->compose.count == editor->cursors.count);
    BK_ASSERT(moves->reader != NULL);
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_spot start = selection.place;
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        const bk_selection range = {.anchor = start, .place = {start.line, start.column + bytes}};
        bk_executor_add(&editor->executor, moves->reader, range, NULL, 0, false);
    }
    return bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
}

// `ReplaceOvertypeCommandOnCompositionEnd`: where what goes ends, which is as many units as came,
// in that line, and not what another cursor wrote.
static bk_spot compose_overtype_end(const bk_moves *moves, const bk_compose_line *line) {
    BK_ASSERT(line->inserted_from <= line->inserted_to);
    const uint32_t start = compose_line_start(moves->reader, line->line);
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){start + line->inserted_from});
    uint32_t units = 0;
    while (letters.place.at < start + line->inserted_to) {
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        units += compose_units_of(point);
    }
    const uint32_t end = compose_walk(moves, line->line, line->inserted_to, units, true);
    return (bk_spot){line->line, compose_least(end, line->inserted_to + line->after)};
}

// `CompositionEndOvertypeOperation`: what came takes the place of what follows.
static bk_done compose_overtype(bk_editor *editor, const bk_moves *moves) {
    const bk_compose *compose = &editor->compose;
    BK_ASSERT(compose->count == editor->cursors.count);
    if (!editor->settings.is_overtyping) return compose_nothing();
    // Monaco takes the place of the text between two places too, which nobody wrote.
    if (compose->has_gap) return compose_nothing();
    bool has_text = false;
    for (uint32_t index = 0; index < compose->count; index += 1) {
        const bk_compose_line *line = &compose->lines[index];
        has_text = has_text || compose_overtype_end(moves, line).column > line->inserted_to;
    }
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    for (uint32_t index = 0; index < compose->count; index += 1) {
        const bk_compose_line *line = &compose->lines[index];
        const bk_selection range = {
            .anchor = {line->line, line->inserted_to}, .place = compose_overtype_end(moves, line)};
        bk_executor_command(
            &editor->executor, bk_cursor_selection(&editor->cursors.cursors[index]), BK_AFTER_END);
        if (compose->is_plain) {
            bk_executor_add(&editor->executor, moves->reader, range, NULL, 0, false);
        } else if (has_text) { // One that deletes nothing goes with the text of its line.
            bk_executor_add_kept(&editor->executor, moves->reader, range, NULL, 0);
        }
    }
    return bk_typing_run(editor, BK_EDIT_TYPING_OTHER);
}

// `compositionEndWithInterceptors`: a letter that came at every cursor may close a pair, go over
// the closing character after it, or surround what it took the place of. In overtype, what came
// takes the place of what follows.
static bk_done compose_intercept(bk_editor *editor, const bk_moves *moves) {
    BK_ASSERT(!editor->compose.is_on);
    BK_ASSERT(editor->compose.count == editor->cursors.count);
    uint8_t bytes[4] = {0};
    uint32_t size = 0;
    bool is_same = false;
    const bool is_letter = compose_letter(editor, moves->reader, bytes, &size, &is_same);
    if (!is_same) return compose_nothing();
    const bk_name letter = {.text = bytes, .size = size};
    const bool is_one_unit = is_letter && bk_utf8_point(bytes) < 0x10000U;
    if (!is_one_unit) return compose_overtype(editor, moves);
    bool has_deleted = false;
    for (uint32_t index = 0; index < editor->compose.count; index += 1) {
        const bk_compose_line *line = &editor->compose.lines[index];
        has_deleted = has_deleted || line->deleted_to > line->deleted_from;
    }
    if (has_deleted) {
        if (!editor->compose.is_plain) return compose_nothing();
        const uint32_t close = bk_closing_surround_close(editor, letter);
        if (close == BK_NAME_NONE || !compose_surrounds(editor, letter)) return compose_nothing();
        return compose_surround(editor, bk_names_at(&editor->languages->names, close));
    }
    // Monaco sees one letter only where it is all that changed in the line.
    if (!editor->compose.is_plain) return compose_overtype(editor, moves);
    const bool overtypes = editor->language != BK_INDEX_NONE &&
                           bk_closing_overtypes(editor, moves, letter);
    if (overtypes) return compose_go_over(editor, moves, size);
    bk_closing closing;
    if (bk_closing_pair(editor, moves, letter, true, &closing)) {
        const bk_name whole = bk_names_at(&editor->languages->names, closing.pair->close);
        bk_document_group_close(editor->document);
        bk_executor_start(&editor->executor);
        return bk_typing_close(
            editor, letter, (bk_name){.text = whole.text, .size = closing.close_bytes}, false);
    }
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    return compose_overtype(editor, moves);
}

static bk_done compose_end(bk_editor *editor, bool is_keyboard) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->compose.bytes != NULL);
    bk_compose *compose = &editor->compose;
    const uint64_t version = editor->document->version;
    const bool was_on = compose->is_on ||
                        (compose->is_refused && compose->refused_version == version);
    compose->is_on = false;
    compose->is_refused = false;
    // Nothing was written, so nothing changes. Monaco takes what is selected for what came.
    if (was_on && !compose->is_read) {
        const bk_selection first = bk_cursor_selection(&editor->cursors.cursors[0]);
        const bool is_overtyping = editor->settings.is_overtyping;
        if (is_overtyping) BK_SEEN(COMPOSE_NOTHING);
        if (is_overtyping && !bk_selection_is_empty(&first)) BK_SEEN(COMPOSE_NOTHING_SELECTED);
        return compose_nothing();
    }
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bool has_outcome = was_on && compose_outcome(editor, &moves);
    if (!is_keyboard || !has_outcome) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bk_done done = compose_intercept(editor, &moves);
    // Nothing changed, so it can end again.
    if (done.result == BK_NEEDS_TOKENS) compose->is_on = was_on;
    // The same, with more room. Who does not try again types as always.
    compose->is_refused = done.result != BK_OK && done.result != BK_NOTHING_TO_DO;
    compose->refused_version = version;
    return done;
}

bk_done bk_compose_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_COMPOSE_START);
    BK_ASSERT(command->kind <= BK_DO_COMPOSE_END);
    if (command->kind == BK_DO_COMPOSE_START) {
        compose_start(editor);
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    if (command->kind == BK_DO_COMPOSE) return compose_type(editor, command);
    return compose_end(editor, command->is_keyboard);
}

void bk_compose_read_only(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(editor->settings.is_read_only);
    BK_ASSERT(command->kind <= BK_DO_REPLACE_MATCHES);
    // Monaco leaves out both, so an end that comes now is never known, and what is typed when the
    // editor can write again is of a composition for ever.
    if (command->kind == BK_DO_COMPOSE_START) compose_start(editor);
    if (command->kind != BK_DO_COMPOSE_END) return;
    if (editor->compose.is_on) BK_SEEN(COMPOSE_READ_ONLY);
    editor->compose.is_on = false;
    editor->compose.is_refused = false;
}
