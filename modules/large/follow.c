#include "large/follow.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/pieces.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/compare.h"
#include "large/count.h"
#include "large/history.h"
#include "large/pages.h"
#include "large/places.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"
#include "large/undo.h"
#include "large/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANY_SLOT UINT32_MAX
#define CHANGES_AT_ONCE 32U
#define JOINED_BYTES_MAX 16U // More than this is a paste.

// Parts -------------------------------------------------------------------------------------------

// What a change does to one page.
typedef struct follow_part {
    uint32_t slot;
    uint32_t at;        // In the page.
    uint32_t start_old; // In the document of before, and in the one of now.
    uint32_t start_new;
    uint32_t old_bytes;
    uint32_t new_bytes;
} follow_part;

typedef struct follow_walk {
    uint32_t piece; // The next one.
    uint32_t slot;  // Of the one that is not over.
    uint32_t start_old;
    uint32_t left; // Of its old text.
    uint32_t end_new;
} follow_walk;

static bool follow_is_invalid(const blk_large *large, uint32_t slot) {
    return bk_large_page_is(
        bk_large_pages_at(&large->pages, large->shown[slot].index), BK_LARGE_INVALID);
}

// The page that a change starts in. What is written between two of them is of the first one, unless
// that one cannot be edited.
static uint32_t follow_slot(const blk_large *large, const bk_piece *piece, uint32_t *slot_start) {
    const bool is_new = piece->start_old == piece->end_old;
    const uint32_t place = piece->start_old;
    uint32_t slot = 0;
    uint32_t start = 0;
    BK_ASSERT(large->shown_count > 0);
    while (slot + 1U < large->shown_count) {
        const uint32_t end = start + large->shown[slot].text_bytes;
        const bool is_here = place < end ||
                             (is_new && place == end && !follow_is_invalid(large, slot));
        if (is_here) break;
        start = end;
        slot += 1;
    }
    *slot_start = start;
    return slot;
}

// The next part of the pieces, or false. `first` is the page of the first one, if somebody knows.
static bool follow_next(
    const blk_large *large, uint32_t first, follow_walk *walk, follow_part *part) {
    while (walk->left > 0) {
        // The rest of a text that was of several pages.
        walk->slot += 1;
        BK_ASSERT(walk->slot < large->shown_count);
        const uint32_t text_bytes = large->shown[walk->slot].text_bytes;
        if (text_bytes == 0) continue;
        *part = (follow_part){
            .slot = walk->slot,
            .start_old = walk->start_old,
            .start_new = walk->end_new,
            .old_bytes = text_bytes < walk->left ? text_bytes : walk->left,
        };
        walk->start_old += part->old_bytes;
        walk->left -= part->old_bytes;
        return true;
    }
    if (walk->piece == large->pieces.count) return false;
    const bk_piece *piece = &large->pieces.list[walk->piece];
    uint32_t start = 0;
    uint32_t slot = first;
    if (first == ANY_SLOT) {
        slot = follow_slot(large, piece, &start);
    } else {
        start = bk_large_window_start(large, first);
    }
    BK_ASSERT(piece->start_old >= start);
    const uint32_t at = piece->start_old - start;
    const uint32_t old_bytes = piece->end_old - piece->start_old;
    const uint32_t here = large->shown[slot].text_bytes - at;
    *part = (follow_part){
        .slot = slot,
        .at = at,
        .start_old = piece->start_old,
        .start_new = piece->start_new,
        .old_bytes = old_bytes < here ? old_bytes : here,
        .new_bytes = piece->end_new - piece->start_new,
    };
    *walk = (follow_walk){
        .piece = walk->piece + 1U,
        .slot = slot,
        .start_old = piece->start_old + part->old_bytes,
        .left = old_bytes - part->old_bytes,
        .end_new = piece->end_new,
    };
    return true;
}

// Whether it can be -------------------------------------------------------------------------------

static uint32_t follow_pieces_of(const blk_large *large, uint32_t text_bytes) {
    const uint32_t page_bytes = large->limits.page_bytes;
    return text_bytes <= page_bytes ? 1U : 1U + ((text_bytes - 1U) / page_bytes);
}

// The slots from the first one that is edited to the last one, which cannot leave the window.
typedef struct follow_span {
    uint32_t first;
    uint32_t last;
    uint64_t text_bytes; // Of all of them, after the edit.
} follow_span;

static follow_span follow_span_of(const blk_large *large) {
    follow_span span = {.first = 0};
    uint64_t text_bytes = 0;
    bool is_inside = false;
    BK_ASSERT(large->shown_count > 0);
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        const bk_large_plan *plan = &large->plan[slot];
        if (plan->is_edited && !is_inside) span.first = slot;
        is_inside = is_inside || plan->is_edited;
        text_bytes += is_inside ? plan->text_bytes : 0U;
        if (!plan->is_edited) continue;
        span.last = slot;
        span.text_bytes = text_bytes;
    }
    BK_ASSERT(is_inside);
    return span;
}

// Whether what is edited has where to go when the window leaves it, and the pages that grow have
// where to be. The other pages of the window may leave it, so they take no room.
static bool follow_has_room(const blk_large *large) {
    uint64_t blocks = 0;
    uint64_t more = 0;
    uint64_t now = 0;
    uint64_t before = 0;
    const follow_span span = follow_span_of(large);
    BK_ASSERT(large->shown_count > 0);
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        const uint32_t index = large->shown[slot].index;
        const bk_large_plan *plan = &large->plan[slot];
        now += plan->text_bytes;
        before += large->shown[slot].text_bytes;
        const bool was_edited = bk_large_page_is(
            bk_large_pages_at(&large->pages, index), BK_LARGE_EDITED);
        if (!plan->is_edited && !was_edited) continue;
        const uint32_t pieces = plan->is_edited ? follow_pieces_of(large, plan->text_bytes) : 1U;
        blocks += bk_large_store_blocks(plan->text_bytes) + (pieces - 1U);
        more += pieces - 1U;
    }
    const bool is_long = span.text_bytes > bk_large_window_most(&large->limits);
    if (now > before && is_long) return false;
    if (blocks > large->store.free_count) return false;
    if (more > large->pages.count_max - large->pages.count) return false;
    if (more > large->shown_room - large->shown_count) return false;
    return more == 0 || more + (span.last - span.first) + 1U <= large->shown_max;
}

// Says too if what goes on has to start another step.
static blk_result follow_check(blk_large *large, uint32_t first, uint32_t *flags) {
    if (large->shown_count == 0) return BLK_INVALID;
    for (uint32_t slot = 0; slot < large->shown_count; slot += 1) {
        large->plan[slot] = (bk_large_plan){.text_bytes = large->shown[slot].text_bytes};
    }
    follow_walk walk = {.piece = 0};
    follow_part part;
    uint32_t parts = 0;
    uint64_t text_bytes = 0;
    while (follow_next(large, first, &walk, &part)) {
        if (follow_is_invalid(large, part.slot)) return BLK_LARGE_NOT_UTF8;
        bk_large_plan *plan = &large->plan[part.slot];
        BK_ASSERT(plan->text_bytes >= part.old_bytes);
        plan->text_bytes = plan->text_bytes - part.old_bytes + part.new_bytes;
        plan->is_edited = true;
        text_bytes += (uint64_t)part.old_bytes + part.new_bytes;
        parts += 1;
    }
    if (!follow_has_room(large)) return BLK_LIMIT_REACHED;
    if ((*flags & BK_LARGE_FOLLOW_KEEPS_UNDO) == 0) return BLK_OK;
    bool goes_on = (*flags & BK_LARGE_FOLLOW_CONTINUES) != 0;
    if (!bk_large_history_takes(&large->history, parts, text_bytes, &goes_on)) {
        return BLK_LIMIT_REACHED;
    }
    if (!goes_on) *flags &= ~BK_LARGE_FOLLOW_CONTINUES;
    return BLK_OK;
}

// The undo ----------------------------------------------------------------------------------------

static void follow_copy(const blk_text *text, uint32_t start, uint32_t bytes, uint8_t *to) {
    if (bytes == 0) return;
    uint64_t copied = 0;
    const blk_result read = blk_text_read(text, start, to, bytes, &copied);
    BK_ASSERT(read == BLK_OK);
    BK_ASSERT(copied == bytes);
}

static bool follow_is_blank(uint8_t letter) {
    return letter == ' ' || letter == '\t';
}

// Whether what was typed goes with what was typed before it: it is just after it, in the same line,
// and no word starts with it. Or it was deleted just before what was deleted before. If that step
// has no room for it, it is one of its own: making room would forget the step, and with it the
// start of what goes on.
static bool follow_joins(
    const blk_large *large, const bk_large_record *record, const uint8_t *letters) {
    const uint32_t bytes = record->old_bytes + record->new_bytes;
    if (large->history.done == 0 || bytes == 0 || bytes > JOINED_BYTES_MAX) return false;
    if (record->old_bytes > 0 && record->new_bytes > 0) return false;
    for (uint32_t index = 0; index < bytes; index += 1) {
        if (letters[index] == '\n') return false;
    }
    const bk_large_record *last = bk_large_history_at(&large->history, large->history.done - 1U);
    const uint32_t last_bytes = last->old_bytes + last->new_bytes;
    if ((last->flags & BK_LARGE_RECORD_GONE) != 0 || last->number != record->number) return false;
    if (last_bytes == 0 || last_bytes > JOINED_BYTES_MAX) return false;
    if (record->old_bytes > 0) {
        return last->new_bytes == 0 && record->at + record->old_bytes == last->at &&
               bk_large_history_fits(&large->history, 1, bytes, true);
    }
    if (last->new_bytes == 0 || record->at != last->at + last->new_bytes) return false;
    const uint8_t before = large->history.text[last->text_at + last_bytes - 1U];
    if (before == '\n') return false;
    if (follow_is_blank(before) && !follow_is_blank(letters[0])) return false;
    return bk_large_history_fits(&large->history, 1, bytes, true);
}

// How much text there is before a page in the ones with its number.
static uint32_t follow_group_at(const blk_large *large, uint32_t index) {
    const uint32_t number = bk_large_page_number(bk_large_pages_at(&large->pages, index));
    uint32_t bytes = 0;
    for (uint32_t at = index; at > 0; at -= 1) {
        const bk_large_page *page = bk_large_pages_at(&large->pages, at - 1U);
        if (bk_large_page_number(page) != number) break;
        BK_ASSERT(page->bytes == 0 || bk_large_page_is(page, BK_LARGE_KNOWN));
        bytes += bk_large_page_edited_bytes(page);
    }
    return bytes;
}

// How the lines of a page end when it has a text of its own: as they did, or as the ones of the
// file if they were of several kinds, or if it had none. One with a text of its own knows it, also
// when nothing is left in it. After it is saved like that, only undo does.
static bool follow_has_pairs(const blk_large *large, const bk_large_page *page, uint32_t flags) {
    const bool is_edited = bk_large_page_is(page, BK_LARGE_EDITED);
    if (page->breaks == 0 && (flags & BK_LARGE_FOLLOW_IS_UNDO) != 0) {
        return (flags & BK_LARGE_FOLLOW_HAD_PAIRS) != 0;
    }
    if (bk_large_page_is(page, BK_LARGE_PAIRS)) return true;
    if (is_edited) return false;
    return large->has_pairs && (bk_large_page_is(page, BK_LARGE_MIXED) || page->breaks == 0);
}

// One record more. False if it does not fit, and then nothing can be undone.
static bool follow_record(blk_large *large, const bk_large_record *record, uint8_t **text) {
    const bool is_start = (record->flags & BK_LARGE_RECORD_STARTS) != 0;
    while (!bk_large_history_add(&large->history, record, text)) {
        if (bk_large_undo_drop(large)) continue;
        bk_large_undo_clear(large);
        return is_start && bk_large_history_add(&large->history, record, text);
    }
    return true;
}

static void follow_write(blk_large *large, uint32_t first, uint32_t flags) {
    const blk_text *before = blk_snapshot_text(large->before);
    const blk_text *now = blk_document_text(large->document);
    bk_large_history_cut(&large->history);
    follow_walk walk = {.piece = 0};
    follow_part part;
    bool goes_on = (flags & BK_LARGE_FOLLOW_CONTINUES) != 0;
    uint32_t number = UINT32_MAX;
    uint32_t added = 0; // By the parts before in the same page, and taken out.
    uint32_t taken = 0;
    while (follow_next(large, first, &walk, &part)) {
        const uint32_t index = large->shown[part.slot].index;
        const bk_large_page *page = bk_large_pages_at(&large->pages, index);
        const uint32_t own = bk_large_page_number(page);
        if (own != number) {
            added = 0;
            taken = 0;
        }
        number = own;
        bk_large_record record = {
            .number = number,
            .at = follow_group_at(large, index) + part.at + added - taken,
            .old_bytes = part.old_bytes,
            .new_bytes = part.new_bytes,
            .flags = follow_has_pairs(large, page, 0) ? BK_LARGE_RECORD_PAIRS : 0U,
        };
        uint8_t letters[JOINED_BYTES_MAX];
        if (!goes_on && part.old_bytes + part.new_bytes <= JOINED_BYTES_MAX) {
            follow_copy(before, part.start_old, part.old_bytes, letters);
            follow_copy(now, part.start_new, part.new_bytes, &letters[part.old_bytes]);
            goes_on = large->pieces.count == 1 && walk.left == 0 &&
                      follow_joins(large, &record, letters);
        }
        if (!goes_on) record.flags |= BK_LARGE_RECORD_STARTS;
        uint8_t *text = NULL;
        if (!follow_record(large, &record, &text)) return;
        follow_copy(before, part.start_old, part.old_bytes, text);
        follow_copy(now, part.start_new, part.new_bytes, &text[part.old_bytes]);
        added += part.new_bytes;
        taken += part.old_bytes;
        goes_on = true;
    }
}

// The pages ---------------------------------------------------------------------------------------

static uint32_t follow_breaks(const blk_large *large, uint32_t start, uint32_t bytes) {
    const blk_text *text = blk_document_text(large->document);
    return bk_large_place_line(text, start + bytes) - bk_large_place_line(text, start);
}

// The pages at both sides stop looking at the bytes that this one had in the file.
static void follow_sides(blk_large *large, uint32_t index) {
    bk_large_pages *pages = &large->pages;
    bk_large_pages_break_keep(pages, index);
    if (index + 1U == pages->count) return;
    bk_large_page after = *bk_large_pages_at(pages, index + 1U);
    bk_large_page_flags_set(&after, bk_large_page_flags(&after) & ~BK_LARGE_AFTER_CR);
    bk_large_pages_set(pages, index + 1U, &after);
}

// A page that has a text of its own now.
static void follow_edited(blk_large *large, uint32_t slot, uint32_t flags) {
    const bk_large_shown *shown = &large->shown[slot];
    bk_large_page page = *bk_large_pages_at(&large->pages, shown->index);
    follow_sides(large, shown->index);
    const bool has_pairs = follow_has_pairs(large, &page, flags);
    const uint32_t start = bk_large_window_start(large, slot);
    page.where = BK_LARGE_NOWHERE;
    page.sum = 0;
    page.breaks = follow_breaks(large, start, shown->text_bytes);
    page.bytes = shown->text_bytes + (has_pairs ? page.breaks : 0U);
    bk_large_page_flags_set(&page,
        BK_LARGE_KNOWN | BK_LARGE_SETTLED | BK_LARGE_EDITED | (has_pairs ? BK_LARGE_PAIRS : 0U));
    bk_large_pages_set(&large->pages, shown->index, &page);
}

// One that grew too much becomes several.
static void follow_split(blk_large *large, uint32_t slot) {
    const bk_large_shown whole = large->shown[slot];
    bk_large_page page = *bk_large_pages_at(&large->pages, whole.index);
    if (page.bytes <= 2U * large->limits.page_bytes) return;
    const uint32_t pieces = follow_pieces_of(large, whole.text_bytes);
    BK_ASSERT(pieces > 1);
    BK_ASSERT(large->shown_count + pieces - 1U <= large->shown_room);
    bk_large_pages_split(&large->pages, whole.index, pieces - 1U);
    bk_memory_move(&large->shown[slot + pieces], &large->shown[slot + 1U],
        (uint64_t)(large->shown_count - slot - 1U) * sizeof(large->shown[0]));
    large->shown_count += pieces - 1U;
    for (uint32_t at = slot + pieces; at < large->shown_count; at += 1) {
        large->shown[at].index += pieces - 1U;
    }
    const uint32_t start = bk_large_window_start(large, slot);
    const bool has_pairs = bk_large_page_is(&page, BK_LARGE_PAIRS);
    const blk_text *text = blk_document_text(large->document);
    uint32_t done = 0;
    for (uint32_t piece = 0; piece < pieces; piece += 1) {
        const uint64_t end = (uint64_t)whole.text_bytes * (piece + 1U) / pieces;
        const uint32_t cut = (uint32_t)bk_large_place_letter(text, start + (uint32_t)end).byte;
        const uint32_t bytes = cut - start - done;
        page.breaks = follow_breaks(large, start + done, bytes);
        page.bytes = bytes + (has_pairs ? page.breaks : 0U);
        bk_large_pages_set(&large->pages, whole.index + piece, &page);
        large->shown[slot + piece] = (bk_large_shown){
            .index = whole.index + piece, .text_bytes = bytes};
        done += bytes;
    }
    BK_ASSERT(done == whole.text_bytes);
}

static void follow_commit(blk_large *large, uint32_t flags) {
    const uint32_t count = large->shown_count;
    BK_ASSERT(count > 0);
    for (uint32_t slot = 0; slot < count; slot += 1) {
        large->shown[slot].text_bytes = large->plan[slot].text_bytes;
    }
    for (uint32_t slot = count; slot > 0; slot -= 1) {
        if (!large->plan[slot - 1U].is_edited) continue;
        follow_edited(large, slot - 1U, flags);
        follow_split(large, slot - 1U);
    }
    bk_large_window_purge(large);
    large->edits += 1U;
    bk_large_window_seen(large);
}

// All together ------------------------------------------------------------------------------------

static bk_piece follow_difference(const blk_large *large) {
    return bk_large_compare(blk_snapshot_text(large->before), blk_document_text(large->document));
}

// The text of before, instead of the one that cannot be.
static blk_result follow_rewrite(blk_large *large) {
    const bk_piece piece = follow_difference(large);
    const blk_text *before = blk_snapshot_text(large->before);
    const uint32_t room = bk_large_text_max(large->limits.page_bytes);
    uint32_t end = piece.end_new;
    uint32_t place = piece.start_new;
    uint32_t done = piece.start_old;
    while (done < piece.end_old || place < end) {
        const uint32_t left = piece.end_old - done;
        uint32_t bytes = left < room ? left : room;
        blk_place letter = {.byte = 0};
        while (blk_text_place(before, done + bytes, &letter) != BLK_OK) bytes -= 1U;
        follow_copy(before, done, bytes, large->text);
        const blk_piece text = {.text = large->text, .text_bytes = bytes};
        const blk_result result = bk_large_window_edit(large, place, end, text);
        if (result != BLK_OK) return result;
        done += bytes;
        place += bytes;
        end = place;
    }
    bk_large_window_seen(large);
    return BLK_OK;
}

// If both texts do not fit at the same time, the document has none for a moment, and then the pages
// that it had. They may have to be read, and then the app waits as with any other page.
static blk_result follow_put_back(blk_large *large) {
    if (!large->is_emptied) {
        const blk_result written = follow_rewrite(large);
        if (written == BLK_OK || large->shown_count == 0) return written;
        large->emptied_first = large->shown[0].index;
        large->emptied_last = large->shown[large->shown_count - 1U].index;
    }
    // The first time, or if the app wrote something in the middle.
    if (!large->is_emptied || !bk_large_window_is_seen(large)) {
        const blk_result result = bk_large_window_empty(large);
        if (result != BLK_OK) return result;
        large->is_emptied = true;
    }
    const blk_result shown = bk_large_window_again(
        large, large->emptied_first, large->emptied_last);
    large->is_emptied = shown != BLK_OK;
    return shown;
}

// The document is not looked at again: with other flags it could be good now, and who asked for it
// goes on as if nothing had changed.
static blk_result follow_refuse(blk_large *large, blk_result refused) {
    BK_ASSERT(refused != BLK_OK);
    const blk_result back = follow_put_back(large);
    large->refused = back == BLK_OK ? BLK_OK : refused;
    return back == BLK_OK ? refused : back;
}

static blk_result follow_apply(blk_large *large, uint32_t first, uint32_t flags) {
    BK_ASSERT(large->refused == BLK_OK);
    const blk_result result = follow_check(large, first, &flags);
    if (result != BLK_OK) return follow_refuse(large, result);
    if ((flags & BK_LARGE_FOLLOW_IS_UNDO) == 0) follow_write(large, first, flags);
    const follow_span span = follow_span_of(large);
    const uint32_t start = large->shown[span.first].index;
    const uint32_t end = large->shown[span.last].index;
    const uint32_t count = large->pages.count;
    follow_commit(large, flags);
    // What the module does by itself goes on with places of the document, so there nothing that is
    // before the edit leaves.
    const bool is_own = (flags & (BK_LARGE_FOLLOW_KEEPS_UNDO | BK_LARGE_FOLLOW_IS_UNDO)) != 0;
    bk_large_window_trim(large, start, end + (large->pages.count - count), !is_own);
    return BLK_OK;
}

// What the last command says that it did, if there was only one. False if it is not known.
static bool follow_changes(blk_large *large) {
    if (blk_document_changes_since(large->document) != large->version) return false;
    const uint32_t count = blk_document_changes(large->document, NULL, 0);
    uint32_t done = 0;
    while (done < count) {
        blk_change changes[CHANGES_AT_ONCE];
        (void)blk_document_changes_from(large->document, done, changes, CHANGES_AT_ONCE);
        for (uint32_t index = 0; index < CHANGES_AT_ONCE && done < count; index += 1) {
            const blk_change *change = &changes[index];
            done += 1;
            if (!bk_pieces_add(&large->pieces, (uint32_t)change->start.byte,
                    (uint32_t)change->end_old.byte, (uint32_t)change->end_new.byte)) {
                return false;
            }
        }
    }
    BK_ASSERT(done == count);
    return true;
}

blk_result bk_large_follow(blk_large *large, uint32_t flags) {
    if (large->refused != BLK_OK) return follow_refuse(large, large->refused);
    if (bk_large_window_is_seen(large)) {
        if (!large->has_room) bk_large_window_seen(large);
        return BLK_NOTHING_TO_DO;
    }
    large->pieces.count = 0;
    if (!follow_changes(large)) {
        large->pieces.list[0] = follow_difference(large);
        large->pieces.count = 1;
    }
    bool is_same = true;
    for (uint32_t index = 0; index < large->pieces.count; index += 1) {
        const bk_piece *piece = &large->pieces.list[index];
        if (piece->start_old != piece->end_old || piece->start_new != piece->end_new) {
            is_same = false;
        }
    }
    if (is_same) {
        bk_large_window_seen(large);
        return BLK_NOTHING_TO_DO;
    }
    return follow_apply(large, ANY_SLOT, flags);
}

blk_result bk_large_follow_piece(
    blk_large *large, uint32_t slot, const bk_piece *piece, uint32_t flags) {
    BK_ASSERT(slot < large->shown_count);
    BK_ASSERT(piece != NULL);
    large->pieces.list[0] = *piece;
    large->pieces.count = 1;
    return follow_apply(large, slot, flags);
}

blk_result bk_large_follow_ready(blk_large *large) {
    const blk_result result = bk_large_follow(large, 0);
    return result == BLK_NOTHING_TO_DO ? BLK_OK : result;
}
