#include "features/ghost_text.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "features/letter_diff.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// After every letter: each parenthesis is only the same as the one of its pair.
#define GHOST_PARENTHESIS 0x110000U
#define GHOST_LEVELS 100U

// What is replaced and what is suggested, once the letters that are the same at the start are out.
typedef struct ghost_edit {
    uint32_t start; // In the document.
    uint32_t end;
    uint32_t from; // In the text of the suggestion.
} ghost_edit;

static bool ghost_is_blank(uint8_t byte) {
    return byte == ' ' || byte == '\t';
}

uint32_t bk_ghost_prefix(
    const bk_reader *reader, bk_byte start, bk_byte end, const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(start.at <= end.at);
    BK_ASSERT(text != NULL || text_bytes == 0);
    const uint32_t there = end.at - start.at;
    const uint32_t most = there < text_bytes ? there : text_bytes;
    uint32_t same = 0;
    bool is_same = true;
    while (is_same && same < most) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){start.at + same});
        BK_ASSERT(chunk.size_bytes > 0);
        for (uint32_t index = 0; index < chunk.size_bytes && same < most; index += 1) {
            is_same = chunk.text[index] == text[same];
            if (!is_same) break;
            same += 1;
        }
    }
    // Never half a letter: the first bytes of two may be the same.
    while (same > 0 && same < text_bytes && bk_utf8_is_tail(text[same])) same -= 1;
    return same;
}

// Whether what is replaced has more than one line.
static bool ghost_has_break(const bk_reader *reader, const ghost_edit *edit) {
    BK_ASSERT(edit->start <= edit->end);
    BK_ASSERT(edit->end <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const uint32_t first = bk_reader_place(reader, (bk_byte){edit->start}).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(reader, (bk_byte){edit->end}).of[BK_SUM_BREAKS];
    return first != last;
}

// Where the blanks at the start of the line of a place end.
static uint32_t ghost_indentation(const bk_reader *reader, uint32_t place, bk_ghost_line *last) {
    const uint32_t line = bk_reader_place(reader, (bk_byte){place}).of[BK_SUM_BREAKS];
    const bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
    BK_ASSERT(bytes.start <= place);
    BK_ASSERT(place <= bytes.end);
    if (last != NULL && last->is_known && last->start == bytes.start) return last->indentation;
    uint32_t end = bytes.start;
    bk_reader_near near = {.start = 0};
    while (end < bytes.end) {
        const bk_chunk chunk = bk_reader_chunk_near(reader, (bk_byte){end}, &near);
        if (!ghost_is_blank(chunk.text[0])) break;
        end += 1;
    }
    if (last != NULL) {
        *last = (bk_ghost_line){.start = bytes.start, .indentation = end, .is_known = true};
    }
    return end;
}

// Takes out the indentation: a suggestion that only moves its line is seen without that.
static void ghost_skip_indentation(
    const bk_reader *reader, const bk_ghost_question *question, ghost_edit *edit) {
    uint32_t indentation = ghost_indentation(reader, edit->start, question->line);
    BK_ASSERT(edit->start <= edit->end);
    BK_ASSERT(edit->from <= question->text_bytes);
    if (edit->start > indentation) return;
    // The blanks after what is replaced are of what comes after it. Monaco takes them for the
    // indentation of the suggestion, and then paints it without as many (`docs/DIVERGENCES.md`).
    if (indentation > edit->end) indentation = edit->end;
    const uint8_t *text = &question->text[edit->from];
    const uint32_t text_bytes = question->text_bytes - edit->from;
    const uint32_t replaced = indentation - edit->start;
    const bool is_more = replaced <= text_bytes &&
                         bk_ghost_prefix(reader, (bk_byte){edit->start}, (bk_byte){indentation},
                             text, text_bytes) == replaced;
    uint32_t skipped = replaced;
    if (!is_more) {
        skipped = 0;
        while (skipped < text_bytes && ghost_is_blank(text[skipped])) skipped += 1;
    }
    edit->from += skipped;
    edit->start = indentation;
}

// Letters in the list of a side of the difference, as `getElements` of `smartDiff`.
typedef struct ghost_letters {
    uint32_t *letters;
    uint32_t count;
    uint32_t level;
    uint32_t group;
    bool is_smart;
} ghost_letters;

static bool ghost_add(ghost_letters *to, uint32_t point) {
    BK_ASSERT(to->count <= BK_GHOST_LETTERS_MAX);
    BK_ASSERT(point < GHOST_PARENTHESIS);
    if (to->count == BK_GHOST_LETTERS_MAX) return false;
    uint32_t letter = point;
    if (to->is_smart && point == '(') {
        letter = GHOST_PARENTHESIS + 2U * (to->group * GHOST_LEVELS + to->level);
        to->level += 1;
    }
    if (to->is_smart && point == ')') {
        if (to->level > 0) to->level -= 1;
        letter = GHOST_PARENTHESIS + 2U * (to->group * GHOST_LEVELS + to->level) + 1U;
        if (to->level == 0) to->group += 1;
    }
    to->letters[to->count] = letter;
    to->count += 1;
    return true;
}

static bool ghost_compare(const bk_reader *reader, const bk_ghost_question *question,
    const ghost_edit *edit, bk_letter_diff *diff, bool is_smart) {
    ghost_letters before = {.letters = diff->letters[0], .is_smart = is_smart};
    ghost_letters after = {.letters = diff->letters[1], .is_smart = is_smart};
    BK_ASSERT(diff->limits.letters_max >= BK_GHOST_LETTERS_MAX);
    BK_ASSERT(edit->from <= question->text_bytes);
    bk_letters there = bk_letters_open(reader, (bk_byte){edit->start});
    while (there.place.at < edit->end) {
        uint32_t point = 0;
        const bool is_there = bk_letters_next(&there, &point);
        BK_ASSERT(is_there);
        if (!ghost_add(&before, point)) return false;
    }
    for (uint32_t at = edit->from; at < question->text_bytes;) {
        const uint8_t *letter = &question->text[at];
        if (!ghost_add(&after, bk_utf8_point(letter))) return false;
        at += bk_utf8_letter_bytes(letter, question->text_bytes - at);
    }
    diff->counts[0] = before.count;
    diff->counts[1] = after.count;
    return bk_letter_diff_run(diff, false, UINT64_MAX);
}

// Whether some letter of the text goes out.
static bool ghost_deletes(const bk_letter_diff *diff) {
    BK_ASSERT(diff->changes_count <= diff->changes_max);
    for (uint32_t index = 0; index < diff->changes_count; index += 1) {
        BK_ASSERT(diff->changes[index].start[0] <= diff->counts[0]);
        if (diff->changes[index].count[0] > 0) return true;
    }
    return false;
}

// Goes over some letters of the suggestion.
static uint32_t ghost_text_skip(const bk_ghost_question *question, uint32_t at, uint32_t letters) {
    BK_ASSERT(at <= question->text_bytes);
    for (uint32_t index = 0; index < letters; index += 1) {
        BK_ASSERT(at < question->text_bytes);
        at += bk_utf8_letter_bytes(&question->text[at], question->text_bytes - at);
    }
    return at;
}

static bool ghost_part_add(bk_ghost_parts *parts, bk_ghost_part part) {
    BK_ASSERT(part.start <= part.end);
    BK_ASSERT(parts->count <= parts->max);
    if (part.start == part.end) return true;
    if (parts->count == parts->max) return false;
    parts->parts[parts->count] = part;
    parts->count += 1;
    return true;
}

bool bk_ghost_text(const bk_reader *reader, const bk_ghost_question *question, bk_letter_diff *diff,
    bk_ghost_parts *parts) {
    BK_ASSERT(question->start.at <= question->end.at);
    BK_ASSERT(question->preview_bytes <= question->text_bytes);
    parts->count = 0;
    const uint32_t same = bk_ghost_prefix(
        reader, question->start, question->end, question->text, question->text_bytes);
    ghost_edit edit = {.start = question->start.at + same, .end = question->end.at, .from = same};
    if (ghost_has_break(reader, &edit)) return false;
    ghost_skip_indentation(reader, question, &edit);
    // First a parenthesis is only the same as the one of its pair, and then as any other.
    if (!ghost_compare(reader, question, &edit, diff, true)) return false;
    if (ghost_deletes(diff)) {
        if (!ghost_compare(reader, question, &edit, diff, false)) return false;
        if (ghost_deletes(diff)) return false;
    }
    const uint32_t preview = question->text_bytes - question->preview_bytes;
    const uint32_t line = bk_reader_place(reader, (bk_byte){edit.start}).of[BK_SUM_BREAKS];
    const bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
    // Without anything to take out, a letter of the text is one of the suggestion.
    uint32_t there = edit.start;
    uint32_t at = edit.from;
    uint32_t letter = 0;
    for (uint32_t index = 0; index < diff->changes_count; index += 1) {
        const bk_letter_change *change = &diff->changes[index];
        const uint32_t start = ghost_text_skip(question, at, change->start[0] - letter);
        there += start - at;
        letter = change->start[0];
        at = ghost_text_skip(question, start, change->count[1]);
        if (question->mode == BK_GHOST_PREFIX && there != edit.end) return false;
        if (question->mode == BK_GHOST_SUBWORD_SMART && question->cursor != BK_INDEX_NONE) {
            const bool is_line = question->cursor >= bytes.start && question->cursor <= bytes.end;
            if (is_line && there < question->cursor) return false;
        }
        const uint32_t cut = preview < start ? start : preview < at ? preview : at;
        const bk_ghost_part plain = {.place = {there}, .start = start, .end = cut};
        const bk_ghost_part shown = {.place = {there}, .start = cut, .end = at, .is_preview = true};
        if (!ghost_part_add(parts, plain) || !ghost_part_add(parts, shown)) return false;
    }
    return true;
}
