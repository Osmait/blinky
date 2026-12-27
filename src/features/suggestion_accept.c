#include "features/suggestion_accept.h"

#include "base/assert.h"
#include "base/sort.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/spots.h"
#include "features/ghost_text.h"
#include "features/letter_diff.h"
#include "features/suggestions.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Where the first run of blanks ends, or the end of the text.
static uint32_t blanks_end(bk_name text) {
    bool has_blank = false;
    BK_ASSERT(text.size > 0);
    BK_ASSERT(text.text != NULL);
    for (uint32_t at = 0; at < text.size;) {
        const bool is_blank = bk_letter_is_space(bk_utf8_point(&text.text[at]));
        if (has_blank && !is_blank) return at;
        has_blank = has_blank || is_blank;
        at += bk_utf8_letter_bytes(&text.text[at], text.size - at);
    }
    return text.size;
}

// How much of the letters that are painted first goes in.
static uint32_t part_bytes(const bk_accept_question *question, bk_name text) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(question->part != BK_ACCEPT_ALL);
    if (question->part == BK_ACCEPT_LINE) {
        const uint64_t at = bk_utf8_find_byte(text.text, text.size, '\n');
        return at < text.size ? (uint32_t)at + 1U : text.size;
    }
    bk_word word = {.start = 0};
    uint32_t end = text.size;
    if (bk_language_word_next(question->language, question->patterns, text, 0, &word)) {
        end = word.start == 0 ? word.end : word.start;
    }
    const uint32_t blanks = blanks_end(text);
    return blanks < end ? blanks : end;
}

// How much of what is left of an edit, without what the text has at its ends, is of the preview.
static uint32_t preview_left(const bk_accept_question *question, const bk_suggestion_edit *own) {
    const bk_name text = question->edit->text;
    BK_ASSERT(question->preview_bytes <= text.size);
    if (own->text.size == 0) return 0;
    const uint32_t start = (uint32_t)(own->text.text - text.text);
    BK_ASSERT(start + own->text.size <= text.size);
    const uint32_t preview = text.size - question->preview_bytes;
    if (preview <= start) return own->text.size;
    const uint32_t plain = preview - start;
    return plain < own->text.size ? own->text.size - plain : 0;
}

bool bk_suggestion_paint(const bk_reader *reader, const bk_accept_question *question,
    uint32_t cursor, bk_letter_diff *diff, bk_ghost_parts *parts, bk_suggestion_edit *painted) {
    BK_ASSERT(question->edit->start.at <= question->edit->end.at);
    BK_ASSERT(cursor < question->cursors_count);
    const bk_byte place = question->cursors[cursor];
    const bk_suggestion_edit *edit = question->trimmed != NULL ? question->trimmed : question->edit;
    *painted = *question->edit;
    if (cursor > 0 && !bk_suggestion_repeat(reader, edit, question->cursors[0], place, painted)) {
        return false;
    }
    const bk_ghost_question ghost = {.start = painted->start,
        .end = painted->end,
        .text = painted->text.text,
        .text_bytes = painted->text.size,
        .preview_bytes = preview_left(question, painted),
        .cursor = place.at,
        .mode = question->mode,
        .line = question->lines != NULL ? &question->lines[cursor > 0 ? 1 : 0] : NULL};
    return bk_ghost_text(reader, &ghost, diff, parts) && parts->count > 0;
}

// As the executor puts them: what is written at the start of a range goes before it, and two that
// are written at the same place go as they were given.
static bool order_is_after(const void *context, uint32_t first, uint32_t second) {
    const bk_accept_edits *accepted = context;
    BK_ASSERT(first < accepted->count);
    BK_ASSERT(second < accepted->count);
    const bk_suggestion_edit *one = &accepted->edits[accepted->order[first]];
    const bk_suggestion_edit *two = &accepted->edits[accepted->order[second]];
    if (one->end.at != two->end.at) return one->end.at > two->end.at;
    if (one->start.at != two->start.at) return one->start.at > two->start.at;
    return accepted->order[first] > accepted->order[second];
}

static void order_swap(void *context, uint32_t first, uint32_t second) {
    const bk_accept_edits *accepted = context;
    BK_ASSERT(first < accepted->count);
    BK_ASSERT(second < accepted->count);
    const uint32_t kept = accepted->order[first];
    accepted->order[first] = accepted->order[second];
    accepted->order[second] = kept;
}

// The spot after some text that is written at a spot. The other edits of an app may have the line
// breaks of Windows.
static bk_spot spot_past(bk_spot spot, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    BK_ASSERT(spot.column <= UINT32_MAX - bytes);
    for (uint32_t at = 0; at < bytes; at += 1) {
        if (text[at] != '\n' && text[at] != '\r') {
            spot.column += 1;
            continue;
        }
        spot = (bk_spot){.line = {spot.line.at + 1U}, .column = 0};
        if (text[at] == '\r' && at + 1U < bytes && text[at + 1U] == '\n') at += 1;
    }
    return spot;
}

void bk_suggestion_ends(const bk_reader *reader, bk_accept_edits *accepted, bool is_trimmed) {
    BK_ASSERT(accepted->count > 0);
    BK_ASSERT(accepted->order != NULL);
    for (uint32_t index = 0; index < accepted->count; index += 1) accepted->order[index] = index;
    bk_sort(&(bk_sort_by){.is_after = order_is_after, .swap = order_swap, .context = accepted},
        accepted->count);
    bk_spot last_old = {.column = 0}; // The end of the edit before, in both texts.
    bk_spot last_new = {.column = 0};
    for (uint32_t index = 0; index < accepted->count; index += 1) {
        const bk_suggestion_edit *edit = &accepted->edits[accepted->order[index]];
        const bk_suggestion_edit own = bk_suggestion_trim(reader, edit);
        bk_spot start = bk_spot_at(reader, edit->start.at);
        // Two that overlap are refused later.
        const bool is_in_line = start.line.at == last_old.line.at &&
                                start.column >= last_old.column;
        start.column = is_in_line ? start.column - last_old.column + last_new.column : start.column;
        start.line.at = start.line.at - last_old.line.at + last_new.line.at;
        const uint32_t part = own.start.at - edit->start.at + own.text.size;
        const uint32_t cut = is_trimmed ? part : edit->text.size;
        accepted->ends[accepted->order[index]] = spot_past(start, edit->text.text, cut);
        last_new = spot_past(start, edit->text.text, edit->text.size);
        last_old = bk_spot_at(reader, edit->end.at);
    }
}

// The letters that are painted first, also if a preview gives them two looks. `count` is how many
// parts they are.
static bk_name first_letters(
    const bk_suggestion_edit *edit, const bk_ghost_parts *parts, uint32_t *count) {
    const bk_ghost_part *first = &parts->parts[0];
    BK_ASSERT(parts->count > 0);
    BK_ASSERT(first->end <= edit->text.size);
    const bool has_two = parts->count > 1U && parts->parts[1].start == first->end;
    *count = has_two ? 2U : 1U;
    const uint32_t end = has_two ? parts->parts[1].end : first->end;
    return (bk_name){.text = &edit->text.text[first->start], .size = end - first->start};
}

bool bk_suggestion_accept(const bk_reader *reader, const bk_accept_question *asked,
    bk_letter_diff *diff, bk_ghost_parts *parts, bk_accept_edits *accepted) {
    const bk_suggestion_edit trimmed = bk_suggestion_trim(reader, asked->edit);
    bk_accept_question own = *asked;
    own.trimmed = &trimmed;
    const bk_accept_question *question = &own;
    BK_ASSERT(question->cursors_count > 0);
    BK_ASSERT(accepted->edits != NULL);
    accepted->count = 0;
    bk_suggestion_edit edit;
    if (!bk_suggestion_paint(reader, question, 0, diff, parts, &edit)) return false;
    const bk_ghost_part first = parts->parts[0];
    uint32_t looks = 0;
    const bk_name shown = first_letters(&edit, parts, &looks);
    bool is_whole = question->part == BK_ACCEPT_ALL;
    if (!is_whole) {
        const uint32_t bytes = part_bytes(question, shown);
        is_whole = bytes == shown.size && parts->count == looks;
        if (!is_whole) {
            edit = (bk_suggestion_edit){.start = first.place,
                .end = first.place,
                .text = {.text = shown.text, .size = bytes}};
        }
    }
    accepted->is_whole = is_whole;
    accepted->edits[0] = edit;
    accepted->count = 1;
    bool is_shared = false;
    for (uint32_t index = 1; index < question->cursors_count; index += 1) {
        bk_suggestion_edit *next = &accepted->edits[accepted->count];
        const bk_byte place = question->cursors[index];
        // All of it says where it goes, as `state.edits`: a part has less text around it to
        // compare, or none, and it would be written where nothing is painted.
        if (!bk_suggestion_paint(reader, question, index, diff, parts, next)) continue;
        if (!is_whole && !bk_suggestion_repeat(reader, &edit, question->cursors[0], place, next)) {
            continue;
        }
        accepted->count += 1;
        is_shared = is_shared || (place.at >= edit.start.at && place.at <= edit.end.at);
    }
    // Two edits cannot go over the same text, so the main one has only what changes too.
    if (is_shared) accepted->edits[0] = bk_suggestion_trim(reader, &edit);
    bk_suggestion_ends(reader, accepted, true);
    return true;
}
