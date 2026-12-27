#include "edit/brackets_kept.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "edit/brackets.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void kept_forget(bk_brackets_kept *kept) {
    BK_ASSERT(kept->count <= BK_BRACKETS_KEPT_MAX);
    kept->count = 0;
    kept->next = 0;
    kept->changes = 0;
    kept->fresh = (bk_kept_range){.start = 0, .end = 0};
}

// How deep the brackets of a part of the text go, or `BK_INDEX_NONE` if one of them is closed or
// opened outside of it, or if each one does not close the last one that is open.
static uint32_t kept_depth(
    const bk_brackets_kept *kept, const bk_reader *reader, bk_kept_range range) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(range.end - range.start <= BK_BRACKETS_KEPT_BYTES);
    uint8_t text[BK_BRACKETS_KEPT_BYTES];
    uint32_t opens[BK_BRACKETS_DEPTH_MAX];
    const uint32_t size = (uint32_t)(range.end - range.start);
    if (size == 0) return 0;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){(uint32_t)range.start}, text, size);
    BK_ASSERT(copied == size);
    bk_bracket_part part = {.line = text, .from = 0, .end = size};
    uint32_t depth = 0;
    uint32_t deepest = 0;
    while (part.from < part.end) {
        uint32_t at = 0;
        const uint32_t found = bk_bracket_next(kept->languages, kept->language, &part, &at);
        if (found == BK_BRACKET_NONE) break;
        const bk_bracket_kind *kind = bk_bracket_kind_at(kept->languages, found);
        if (!kind->is_close) {
            if (depth == BK_BRACKETS_DEPTH_MAX) return BK_INDEX_NONE;
            opens[depth] = found;
            depth += 1;
            if (depth > deepest) deepest = depth;
            continue;
        }
        if (depth == 0) return BK_INDEX_NONE;
        const bk_bracket_kind *open = bk_bracket_kind_at(kept->languages, opens[depth - 1U]);
        if (!bk_bracket_closes(kind, open)) return BK_INDEX_NONE;
        depth -= 1U;
    }
    return depth == 0 ? deepest : BK_INDEX_NONE;
}

// Looks at what was written since the last time. The answers stay if it closes what it opens, and
// if no bracket is too deep for the stack with it: one there would be text.
static void kept_look(bk_brackets_kept *kept, const bk_reader *reader) {
    BK_ASSERT(kept->count > 0);
    const bk_kept_range fresh = kept->fresh;
    kept->fresh = (bk_kept_range){.start = 0, .end = 0};
    if (fresh.start == fresh.end) return;
    const uint32_t depth = kept_depth(kept, reader, fresh);
    if (depth == BK_INDEX_NONE) {
        kept_forget(kept);
        return;
    }
    if (depth == 0) return;
    bk_kept_range *written = &kept->written;
    // Beside what was written before, it is inside of none of it.
    if (written->start == written->end) {
        *written = fresh;
        kept->depth_more = depth;
    } else {
        const bool is_beside = fresh.end <= written->start || fresh.start >= written->end;
        if (!is_beside) kept->depth_more += depth;
        if (is_beside && depth > kept->depth_more) kept->depth_more = depth;
        if (fresh.start < written->start) written->start = fresh.start;
        if (fresh.end > written->end) written->end = fresh.end;
    }
    if (kept->depth + kept->depth_more > BK_BRACKETS_DEPTH_MAX) kept_forget(kept);
}

// Whether the lines of a part of the text are short enough for their brackets to be brackets. All
// of them at once: a few lines that are long together only read the text again.
static bool kept_is_short(
    const bk_brackets_kept *kept, const bk_reader *reader, const bk_tree_sums sums[2]) {
    const bk_line first = {sums[0].of[BK_SUM_BREAKS]};
    const bk_line last = {sums[1].of[BK_SUM_BREAKS]};
    BK_ASSERT(first.at <= last.at);
    const uint64_t start = bk_line_start(reader, first).of[BK_SUM_BYTES];
    const uint64_t end = bk_line_end(reader, last).of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    return end - start <= kept->line_bytes_max;
}

// Whether the part of a change that was there before the last question has no brackets.
static bool kept_goes_plain(
    const bk_brackets_kept *kept, const bk_reader *reader, bk_kept_range gone) {
    BK_ASSERT(gone.start <= gone.end);
    const bk_kept_range fresh = kept->fresh;
    bk_kept_range parts[2] = {gone, {.start = gone.end, .end = gone.end}};
    if (fresh.start < fresh.end && gone.start <= fresh.end && gone.end >= fresh.start) {
        const uint64_t before = gone.end < fresh.start ? gone.end : fresh.start;
        const uint64_t after = gone.start > fresh.end ? gone.start : fresh.end;
        parts[0].end = before > gone.start ? before : gone.start;
        parts[1].start = after < gone.end ? after : gone.end;
    }
    BK_ASSERT(parts[0].end <= parts[1].start);
    return kept_depth(kept, reader, parts[0]) == 0 && kept_depth(kept, reader, parts[1]) == 0;
}

static void kept_on_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    bk_brackets_kept *kept = context;
    (void)moves_all;
    BK_ASSERT(kept->document != NULL);
    if (kept->count == 0) return;
    const bk_kept_range gone = {
        .start = change->start.of[BK_SUM_BYTES], .end = change->end_old.of[BK_SUM_BYTES]};
    const uint64_t added = change->end_new.of[BK_SUM_BYTES] - gone.start;
    kept->changes += 1;
    if (kept->changes > BK_BRACKETS_KEPT_CHANGES || added > BK_BRACKETS_KEPT_BYTES ||
        gone.end - gone.start > BK_BRACKETS_KEPT_BYTES) {
        kept_forget(kept);
        return;
    }
    const bk_kept_range fresh = kept->fresh;
    const bool is_joined = gone.start <= fresh.end && gone.end >= fresh.start &&
                           fresh.end - fresh.start + added <= BK_BRACKETS_KEPT_BYTES;
    if (!is_joined && fresh.start < fresh.end) kept_look(kept, reader);
    if (kept->count == 0) return;
    const bk_tree_sums sums[2] = {change->start, change->end_old};
    if (!kept_is_short(kept, reader, sums) || !kept_goes_plain(kept, reader, gone)) {
        kept_forget(kept);
    }
}

// Where a place of the text goes with a change that does not have it inside.
static uint64_t kept_moved(uint64_t place, bk_kept_range gone, uint64_t end_new) {
    BK_ASSERT(gone.start <= gone.end);
    BK_ASSERT(gone.start <= end_new);
    if (place >= gone.end) return place - gone.end + end_new;
    return place < gone.start ? place : gone.start;
}

static void kept_on_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_brackets_kept *kept = context;
    BK_ASSERT(kept->document != NULL);
    if (kept->count == 0) return;
    const bk_kept_range gone = {
        .start = change->start.of[BK_SUM_BYTES], .end = change->end_old.of[BK_SUM_BYTES]};
    const uint64_t end_new = change->end_new.of[BK_SUM_BYTES];
    const bk_tree_sums sums[2] = {change->start, change->end_new};
    if (!kept_is_short(kept, reader, sums)) {
        kept_forget(kept);
        return;
    }
    for (uint32_t index = 0; index < kept->count; index += 1) {
        bk_brackets_last *last = &kept->last[index];
        if (last->is_there) last->start = kept_moved(last->start, gone, end_new);
    }
    // What goes in at an end of what was written before is beside it.
    bk_kept_range *written = &kept->written;
    if (written->start < written->end) {
        const uint64_t end = written->end;
        written->start = kept_moved(written->start, gone, end_new);
        if (end > gone.start) written->end = end >= gone.end ? end - gone.end + end_new : end_new;
        BK_ASSERT(written->start <= written->end);
    }
    bk_kept_range *fresh = &kept->fresh;
    if (fresh->start == fresh->end) {
        *fresh = (bk_kept_range){.start = gone.start, .end = end_new};
        return;
    }
    BK_ASSERT(gone.start <= fresh->end);
    BK_ASSERT(gone.end >= fresh->start);
    if (gone.start < fresh->start) fresh->start = gone.start;
    fresh->end = fresh->end > gone.end ? fresh->end - gone.end + end_new : end_new;
}

void bk_brackets_kept_follow(bk_brackets_kept *kept, bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(kept->document == NULL || kept->document == document);
    if (kept->document != NULL) return;
    kept_forget(kept);
    kept->document = document;
    kept->own = (bk_follower_own){
        .follower = {.context = kept, .leave = kept_on_leave, .follow = kept_on_follow}};
    bk_followers_own_add(document, &kept->own);
}

void bk_brackets_kept_leave(bk_brackets_kept *kept) {
    BK_ASSERT(kept->count <= BK_BRACKETS_KEPT_MAX);
    if (kept->document == NULL) return;
    BK_ASSERT(kept->own.follower.context == kept);
    bk_followers_own_remove(kept->document, &kept->own);
    kept_forget(kept);
    kept->document = NULL;
}

void bk_brackets_kept_language(
    bk_brackets_kept *kept, const bk_languages *languages, uint32_t language) {
    BK_ASSERT(languages != NULL || language == BK_INDEX_NONE);
    BK_ASSERT(kept->line_bytes_max > 0);
    kept_forget(kept);
    kept->languages = languages;
    const bool are_signs = language != BK_INDEX_NONE &&
                           languages->bracket_kinds.lists[language].are_signs;
    kept->language = are_signs ? language : BK_INDEX_NONE;
}

bk_brackets_last bk_brackets_kept_find(
    bk_brackets_kept *kept, const bk_reader *reader, uint32_t kind) {
    BK_ASSERT(kind != BK_BRACKET_NONE);
    BK_ASSERT(kept->count == 0 || kept->document != NULL);
    if (kept->count > 0) kept_look(kept, reader);
    kept->changes = 0;
    for (uint32_t index = 0; index < kept->count; index += 1) {
        if (kept->last[index].kind == kind) return kept->last[index];
    }
    return (bk_brackets_last){.is_known = false};
}

void bk_brackets_kept_add(bk_brackets_kept *kept, const bk_brackets_last *last, uint32_t depth) {
    BK_ASSERT(last->is_known);
    BK_ASSERT(kept->fresh.start == kept->fresh.end);
    if (kept->document == NULL || kept->language == BK_INDEX_NONE) return;
    // The depth is the one of the text of now, so what was written before does not count.
    kept->depth = depth;
    kept->depth_more = 0;
    kept->written = (bk_kept_range){.start = 0, .end = 0};
    kept->last[kept->next] = *last;
    kept->next = (kept->next + 1U) % BK_BRACKETS_KEPT_MAX;
    if (kept->count < BK_BRACKETS_KEPT_MAX) kept->count += 1;
    BK_ASSERT(kept->next < BK_BRACKETS_KEPT_MAX);
}
