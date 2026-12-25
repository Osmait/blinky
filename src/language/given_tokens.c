#include "language/given_tokens.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/tokens.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TOKENS BK_GIVEN_BLOCK_TOKENS
// Two blocks in a row never fit in one, so there are at most twice as many as full ones would be.
// An answer in the middle of a block cuts it, and has a block that is not full.
#define BLOCKS_MORE 4U

_Static_assert(sizeof(bk_given_item) == 12, "what the sketch says");
_Static_assert(sizeof(bk_given_change) == 24, "what the sketch says");

// Blocks -----------------------------------------------------------------------------------------

static bk_given_item *block_items(const bk_given *given, const bk_given_list *list, uint32_t at) {
    BK_ASSERT(at < list->count);
    BK_ASSERT(list->blocks[at] < given->blocks_max);
    return given->blocks[list->blocks[at]].items;
}

// Starts are from the one of the block, and they may wrap: only the sum is a place of the text.
static bk_given_token block_token(
    const bk_given *given, const bk_given_list *list, uint32_t at, uint32_t item) {
    BK_ASSERT(item < list->counts[at]);
    const bk_given_item *found = &block_items(given, list, at)[item];
    const uint32_t start = list->starts[at] + found->start;
    BK_ASSERT(found->bytes > 0);
    return (bk_given_token){.start = start, .end = start + found->bytes, .value = found->value};
}

// Makes room for some blocks, which have nothing yet.
static void list_open(bk_given_list *list, uint32_t at, uint32_t count) {
    BK_ASSERT(at <= list->count);
    const uint64_t bytes = (uint64_t)(list->count - at) * sizeof(uint32_t);
    bk_memory_move(&list->starts[at + count], &list->starts[at], bytes);
    bk_memory_move(&list->counts[at + count], &list->counts[at], bytes);
    bk_memory_move(&list->blocks[at + count], &list->blocks[at], bytes);
    list->count += count;
    BK_ASSERT(at + count <= list->count);
}

static void list_close(bk_given_list *list, uint32_t at, uint32_t count) {
    BK_ASSERT(at + count <= list->count);
    const uint64_t bytes = (uint64_t)(list->count - at - count) * sizeof(uint32_t);
    bk_memory_move(&list->starts[at], &list->starts[at + count], bytes);
    bk_memory_move(&list->counts[at], &list->counts[at + count], bytes);
    bk_memory_move(&list->blocks[at], &list->blocks[at + count], bytes);
    BK_ASSERT(list->count >= count);
    list->count -= count;
}

static void block_put(bk_given *given, bk_given_list *list, uint32_t at, uint32_t start) {
    BK_ASSERT(list->count <= given->blocks_max);
    uint32_t block = given->blocks_top;
    if (given->free_count > 0) {
        given->free_count -= 1;
        block = given->free[given->free_count];
    } else {
        BK_ASSERT(block < given->blocks_max);
        given->blocks_top += 1;
    }
    bk_memory_allow(&given->blocks[block], sizeof(bk_given_block));
    bk_memory_undefined(&given->blocks[block], sizeof(bk_given_block));
    list->blocks[at] = block;
    list->starts[at] = start;
    list->counts[at] = 0;
}

static void block_give_back(bk_given *given, const bk_given_list *list, uint32_t at) {
    BK_ASSERT(list->counts[at] == 0);
    BK_ASSERT(given->free_count < given->blocks_top);
    given->free[given->free_count] = list->blocks[at];
    given->free_count += 1;
    bk_memory_forbid(&given->blocks[list->blocks[at]], sizeof(bk_given_block));
}

// The first block with a token that ends at a byte or after it.
static uint32_t list_find(const bk_given *given, const bk_given_list *list, uint32_t byte) {
    uint32_t low = 0;
    uint32_t high = list->count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        BK_ASSERT(list->counts[middle] > 0);
        if (block_token(given, list, middle, list->counts[middle] - 1U).end < byte) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= list->count);
    return low;
}

// Puts a block and the next one together, if they fit in one.
static void block_join(bk_given *given, bk_given_list *list, uint32_t at) {
    if (at + 1U >= list->count) return;
    const uint32_t before = list->counts[at];
    const uint32_t after = list->counts[at + 1U];
    BK_ASSERT(before <= TOKENS);
    BK_ASSERT(after <= TOKENS);
    if (before + after > TOKENS) return;
    bk_given_item *to = &block_items(given, list, at)[before];
    const bk_given_item *from = block_items(given, list, at + 1U);
    const uint32_t shift = list->starts[at + 1U] - list->starts[at];
    for (uint32_t index = 0; index < after; index += 1) {
        to[index] = from[index];
        to[index].start += shift;
    }
    list->counts[at] = before + after;
    list->counts[at + 1U] = 0;
    block_give_back(given, list, at + 1U);
    list_close(list, at + 1U, 1);
}

// After some blocks lost tokens: the ones that have none go, and the ones around are joined.
static void list_tidy(bk_given *given, bk_given_list *list, uint32_t first, uint32_t count) {
    BK_ASSERT(first + count <= list->count);
    uint32_t kept = first;
    for (uint32_t at = first; at < first + count; at += 1) {
        if (list->counts[at] == 0) {
            block_give_back(given, list, at);
            continue;
        }
        list->starts[kept] = list->starts[at];
        list->counts[kept] = list->counts[at];
        list->blocks[kept] = list->blocks[at];
        kept += 1;
    }
    BK_ASSERT(kept <= first + count);
    list_close(list, kept, first + count - kept);
    // From the end, so that joining does not move the ones that are left.
    for (uint32_t at = kept; at > first; at -= 1) block_join(given, list, at - 1U);
    if (first > 0) block_join(given, list, first - 1U);
}

static void list_clear(bk_given *given, bk_given_list *list) {
    BK_ASSERT(list->count + given->free_count <= given->blocks_top);
    for (uint32_t at = 0; at < list->count; at += 1) {
        list->counts[at] = 0;
        block_give_back(given, list, at);
    }
    list->count = 0;
    list->tokens = 0;
    BK_ASSERT(given->free_count <= given->blocks_top);
}

// Edits ------------------------------------------------------------------------------------------

// `acceptDeleteRange`. False if nothing is left.
static bool token_delete(bk_given_token *token, const bk_given_change *change) {
    BK_ASSERT(token->start < token->end);
    BK_ASSERT(change->start <= change->end_old);
    const uint32_t removed = change->end_old - change->start;
    if (token->end <= change->start) return true;
    if (token->start >= change->end_old) {
        token->start -= removed;
        token->end -= removed;
        return true;
    }
    const bool has_rest = token->end > change->end_old;
    if (token->start < change->start) {
        token->end = has_rest ? token->end - removed : change->start;
        return true;
    }
    if (!has_rest) return false;
    token->start = change->start;
    token->end -= removed;
    return true;
}

// `acceptInsertText`. Whether it grew at its end.
static bool token_insert(
    bk_given_token *token, const bk_given_change *change, bool keeps_lines, bool is_taken) {
    const uint32_t added = change->end_new - change->start;
    BK_ASSERT(token->start < token->end);
    BK_ASSERT(!change->is_word || added == 1);
    if (token->end < change->start || added == 0) return false;
    if (token->end == change->start) {
        if (change->is_word) token->end += 1;
        return change->is_word;
    }
    if (token->start < change->start) {
        const bool is_cut = change->has_break && !keeps_lines;
        token->end = is_cut ? change->start : token->end + added;
        return false;
    }
    // A letter that the token before did not take belongs to this one.
    const bool grows = token->start == change->start && change->is_word && !is_taken;
    if (!grows) token->start += added;
    token->end += added;
    return false;
}

static void list_edit(bk_given *given, bk_given_list *list, const bk_given_change *change) {
    BK_ASSERT(change->start <= change->end_new);
    const uint32_t first = list_find(given, list, change->start);
    bool is_taken = false;
    uint32_t at = first;
    for (; at < list->count; at += 1) {
        if (block_token(given, list, at, 0).start > change->end_old) break;
        bk_given_item *items = block_items(given, list, at);
        const uint32_t count = list->counts[at];
        uint32_t kept = 0;
        for (uint32_t index = 0; index < count; index += 1) {
            bk_given_token token = block_token(given, list, at, index);
            if (!token_delete(&token, change)) continue;
            // The lines after a cut lose their part of it, and nobody looks at them again.
            const bool is_inside = token.start < change->start && token.end > change->start;
            if (is_inside && change->has_break) given->version += 1;
            if (token_insert(&token, change, given->keeps_lines, is_taken)) is_taken = true;
            items[kept] = (bk_given_item){.start = token.start - list->starts[at],
                .bytes = token.end - token.start,
                .value = token.value};
            kept += 1;
        }
        list->counts[at] = kept;
        list->tokens -= count - kept;
    }
    const uint32_t shift = change->end_new - change->end_old;
    for (uint32_t index = at; index < list->count; index += 1) list->starts[index] += shift;
    BK_ASSERT(first <= at);
    list_tidy(given, list, first, at - first);
}

static void given_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_given *given = context;
    BK_ASSERT(given->document != NULL);
    BK_ASSERT(given->next.count == 0);
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    bk_given_change made = {
        .version = given->document->version,
        .start = start,
        .end_old = change->end_old.of[BK_SUM_BYTES],
        .end_new = change->end_new.of[BK_SUM_BYTES],
        .has_break = change->end_new.of[BK_SUM_BREAKS] > change->start.of[BK_SUM_BREAKS],
    };
    if (made.end_new - start == 1U) {
        uint8_t letter = 0;
        const uint64_t copied = bk_reader_copy(reader, (bk_byte){start}, &letter, 1);
        BK_ASSERT(copied == 1);
        const uint32_t lower = letter | 0x20U;
        made.is_word = (letter >= '0' && letter <= '9') || (lower >= 'a' && lower <= 'z');
    }
    const bool is_full = given->changes_count == BK_GIVEN_CHANGES_MAX;
    const uint32_t place = (given->changes_first + given->changes_count) % BK_GIVEN_CHANGES_MAX;
    if (is_full) {
        // An answer without this change does not know what it missed.
        given->version_first = given->changes[place].version;
        given->changes_first = (place + 1U) % BK_GIVEN_CHANGES_MAX;
    } else {
        given->changes_count += 1;
    }
    given->changes[place] = made;
    list_edit(given, &given->shown, &made);
}

static void given_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const bk_given *given = context;
    (void)moves_all;
    BK_ASSERT(given->document != NULL);
    BK_ASSERT(change->end_old.of[BK_SUM_BYTES] <= bk_reader_end(reader).of[BK_SUM_BYTES]);
}

// Answers ----------------------------------------------------------------------------------------

static void list_append(bk_given *given, bk_given_list *list, const bk_given_token *token) {
    BK_ASSERT(token->start < token->end);
    BK_ASSERT(token->value != BK_GIVEN_NONE);
    if (list->count == 0 || list->counts[list->count - 1U] == TOKENS) {
        list->count += 1;
        block_put(given, list, list->count - 1U, token->start);
    }
    const uint32_t at = list->count - 1U;
    const uint32_t item = list->counts[at];
    list->counts[at] += 1;
    list->tokens += 1;
    block_items(given, list, at)[item] = (bk_given_item){
        .start = token->start - list->starts[at],
        .bytes = token->end - token->start,
        .value = token->value,
    };
}

// Before all the others. If it goes on in the first one, they are one again.
static void list_prepend(bk_given *given, bk_given_list *list, const bk_given_token *token) {
    BK_ASSERT(token->start < token->end);
    BK_ASSERT(token->value != BK_GIVEN_NONE);
    if (list->count > 0) {
        const bk_given_token first = block_token(given, list, 0, 0);
        BK_ASSERT(first.start >= token->end);
        if (first.start == token->end && first.value == token->value) {
            bk_given_item *items = block_items(given, list, 0);
            const uint32_t shift = list->starts[0] - token->start;
            for (uint32_t index = 1; index < list->counts[0]; index += 1) {
                items[index].start += shift;
            }
            items[0] = (bk_given_item){.bytes = first.end - token->start, .value = token->value};
            list->starts[0] = token->start;
            return;
        }
    }
    list_open(list, 0, 1);
    block_put(given, list, 0, token->start);
    block_items(given, list, 0)[0] = (bk_given_item){
        .bytes = token->end - token->start, .value = token->value};
    list->counts[0] = 1;
    list->tokens += 1;
}

// After all the others. If the last one goes on in it, they are one again.
static void list_append_rest(bk_given *given, bk_given_list *list, const bk_given_token *token) {
    BK_ASSERT(token->start < token->end);
    BK_ASSERT(list == &given->next);
    if (list->count > 0) {
        const uint32_t at = list->count - 1U;
        const uint32_t item = list->counts[at] - 1U;
        const bk_given_token last = block_token(given, list, at, item);
        BK_ASSERT(last.end <= token->start);
        if (last.end == token->start && last.value == token->value) {
            block_items(given, list, at)[item].bytes += token->end - token->start;
            return;
        }
    }
    list_append(given, list, token);
}

// The first one that ends at a byte or after it, or one without letters.
static bk_given_token list_first(const bk_given *given, const bk_given_list *list, uint32_t byte) {
    const uint32_t at = list_find(given, list, byte);
    BK_ASSERT(at <= list->count);
    if (at == list->count) return (bk_given_token){.start = 0};
    uint32_t item = 0;
    while (block_token(given, list, at, item).end < byte) item += 1;
    BK_ASSERT(item < list->counts[at]);
    return block_token(given, list, at, item);
}

// What an answer leaves of the tokens that go over its ends, if it only speaks of its letters.
typedef struct given_rests {
    bk_given_token before; // They have no letters if there is none.
    bk_given_token after;
} given_rests;

static given_rests rests_find(const bk_given *given, bk_mark_range range) {
    given_rests rests = {.before = {.start = 0}};
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(range.end < UINT32_MAX);
    if (!given->keeps_lines) return rests;
    const bk_given_token first = list_first(given, &given->shown, range.start);
    if (first.start < range.start) {
        rests.before = first;
        if (first.end > range.start) rests.before.end = range.start;
    }
    const bk_given_token last = list_first(given, &given->shown, range.end + 1U);
    if (last.start <= range.end) {
        rests.after = last;
        if (last.start < range.end) rests.after.start = range.end;
    }
    return rests;
}

// Forgets the ones that touch a range, also with an end, as `removeTokens`.
static void list_remove(bk_given *given, bk_given_list *list, bk_mark_range range) {
    BK_ASSERT(range.start <= range.end);
    const uint32_t first = list_find(given, list, range.start);
    uint32_t at = first;
    for (; at < list->count; at += 1) {
        if (block_token(given, list, at, 0).start > range.end) break;
        bk_given_item *items = block_items(given, list, at);
        const uint32_t count = list->counts[at];
        uint32_t kept = 0;
        for (uint32_t index = 0; index < count; index += 1) {
            const bk_given_token token = block_token(given, list, at, index);
            if (token.end >= range.start && token.start <= range.end) continue;
            items[kept] = items[index];
            kept += 1;
        }
        list->counts[at] = kept;
        list->tokens -= count - kept;
    }
    BK_ASSERT(first <= at);
    list_tidy(given, list, first, at - first);
}

// Puts all the blocks of `next` where the tokens of a range were.
static void given_splice(bk_given *given, uint32_t byte) {
    bk_given_list *shown = &given->shown;
    bk_given_list *next = &given->next;
    uint32_t at = list_find(given, shown, byte);
    uint32_t item = 0;
    uint32_t cut = 0; // The block that was cut has a part at each side.
    if (at < shown->count) {
        while (item < shown->counts[at] && block_token(given, shown, at, item).end < byte) {
            item += 1;
        }
    }
    if (item > 0) {
        const uint32_t moved = shown->counts[at] - item;
        list_open(shown, at + 1U, 1);
        block_put(given, shown, at + 1U, shown->starts[at]);
        bk_memory_copy(block_items(given, shown, at + 1U), &block_items(given, shown, at)[item],
            (uint64_t)moved * sizeof(bk_given_item));
        shown->counts[at + 1U] = moved;
        shown->counts[at] = item;
        at += 1;
        cut = 1;
    }
    const uint32_t count = next->count;
    list_open(shown, at, count);
    for (uint32_t index = 0; index < count; index += 1) {
        shown->starts[at + index] = next->starts[index];
        shown->counts[at + index] = next->counts[index];
        shown->blocks[at + index] = next->blocks[index];
    }
    shown->tokens += next->tokens;
    next->count = 0;
    next->tokens = 0;
    BK_ASSERT(shown->tokens <= given->count_max);
    list_tidy(given, shown, at - cut, count + (2U * cut));
    BK_ASSERT(shown->count <= given->blocks_max);
}

// What is written at its ends is inside: an answer about the whole text is about all of it.
static bk_mark_range given_range_follow(bk_mark_range range, const bk_given_change *change) {
    BK_ASSERT(range.start <= range.end);
    const uint32_t shift = change->end_new - change->end_old;
    if (range.start > change->end_old) {
        range.start += shift;
    } else if (range.start > change->start) {
        range.start = change->start;
    }
    if (range.end >= change->end_old) {
        range.end += shift;
    } else if (range.end >= change->start) {
        range.end = change->end_new;
    }
    BK_ASSERT(range.start <= range.end);
    return range;
}

static const bk_given_change *given_change_at(const bk_given *given, uint32_t index) {
    BK_ASSERT(index < given->changes_count);
    BK_ASSERT(given->changes_first < BK_GIVEN_CHANGES_MAX);
    return &given->changes[(given->changes_first + index) % BK_GIVEN_CHANGES_MAX];
}

// The tokens of the answer that are right, one after another, into `next`.
static void answer_read(
    bk_given *given, const bk_given_answer *answer, uint32_t size, uint32_t room, uint32_t *out) {
    uint32_t end = 0;
    BK_ASSERT(given->next.count == 0);
    BK_ASSERT(room <= given->count_max);
    for (uint32_t index = 0; index < answer->count; index += 1) {
        bk_given_token token = answer->tokens[index];
        if (token.start < end) token.start = end;
        if (token.end > size) token.end = size;
        if (token.start >= token.end || token.value == BK_GIVEN_NONE) continue;
        end = token.end;
        if (given->next.tokens == room) {
            *out += 1;
        } else {
            list_append(given, &given->next, &token);
        }
    }
}

bk_result bk_given_set(bk_given *given, const bk_given_answer *answer, uint32_t *left_out) {
    BK_ASSERT(given->document != NULL);
    BK_ASSERT(answer->tokens != NULL || answer->count == 0);
    const uint64_t version = given->document->version;
    if (answer->version < given->version_first || answer->version > version) return BK_INVALID;
    if (answer->range.start > answer->range.end) return BK_INVALID;
    const bk_reader reader = bk_document_reader(given->document);
    uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    uint32_t missed = given->changes_count;
    while (missed > 0 && given_change_at(given, missed - 1U)->version > answer->version) {
        missed -= 1;
        const bk_given_change *change = given_change_at(given, missed);
        size -= change->end_new - change->end_old;
    }
    bk_mark_range range = answer->range;
    for (uint32_t index = 0; index < answer->count; index += 1) {
        const bk_given_token *token = &answer->tokens[index];
        if (token->start < range.start) range.start = token->start;
        if (token->end > range.end) range.end = token->end;
    }
    if (range.end > size) range.end = size;
    if (range.start > range.end) range.start = range.end;
    for (uint32_t index = missed; index < given->changes_count; index += 1) {
        range = given_range_follow(range, given_change_at(given, index));
    }
    *left_out = 0;
    // Nothing is left of its letters.
    if (given->keeps_lines && range.start == range.end) return BK_OK;
    given_rests rests = rests_find(given, range);
    list_remove(given, &given->shown, range);
    const bool has_before = rests.before.start < rests.before.end;
    uint32_t room = given->count_max - given->shown.tokens - (has_before ? 1U : 0U);
    if (rests.after.start < rests.after.end) {
        if (room == 0) { // One token became two, and it was the last one that fits.
            rests.after.end = rests.after.start;
            *left_out = 1;
        } else {
            room -= 1;
        }
    }
    answer_read(given, answer, size, room, left_out);
    for (uint32_t index = missed; index < given->changes_count; index += 1) {
        list_edit(given, &given->next, given_change_at(given, index));
    }
    if (rests.after.start < rests.after.end) {
        list_append_rest(given, &given->next, &rests.after);
    }
    if (has_before) list_prepend(given, &given->next, &rests.before);
    // The one before that rest may end where it starts.
    given_splice(given, has_before ? rests.before.start + 1U : range.start);
    given->version += 1;
    return BK_OK;
}

void bk_given_clear(bk_given *given) {
    BK_ASSERT(given->next.count == 0);
    BK_ASSERT(given->shown.tokens <= given->count_max);
    if (given->shown.count == 0) return;
    list_clear(given, &given->shown);
    given->version += 1;
}

// Reading ----------------------------------------------------------------------------------------

bk_given_walk bk_given_search(const bk_given *given, bk_mark_range range) {
    const bk_given_list *list = &given->shown;
    BK_ASSERT(range.start <= range.end);
    if (range.start == range.end) return (bk_given_walk){.block = list->count, .end = range.end};
    // One that ends at the start of the range is not in it.
    const uint32_t at = list_find(given, list, range.start);
    uint32_t low = 0;
    uint32_t high = at < list->count ? list->counts[at] : 0;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (block_token(given, list, at, middle).end <= range.start) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= TOKENS);
    return (bk_given_walk){.block = at, .item = low, .end = range.end};
}

bool bk_given_next(const bk_given *given, bk_given_walk *walk, bk_given_token *found) {
    const bk_given_list *list = &given->shown;
    BK_ASSERT(walk->block <= list->count);
    if (walk->block == list->count) return false;
    if (walk->item == list->counts[walk->block]) {
        walk->block += 1;
        walk->item = 0;
        if (walk->block == list->count) return false;
    }
    BK_ASSERT(walk->item < list->counts[walk->block]);
    const bk_given_token token = block_token(given, list, walk->block, walk->item);
    if (token.start >= walk->end) return false;
    walk->item += 1;
    *found = token;
    return true;
}

typedef struct given_merging {
    const bk_given_line *line;
    bk_given_merged *to;
    uint32_t layer;
    uint32_t end; // Of the last one.
} given_merging;

static uint32_t merging_end(const given_merging *merging, uint32_t index) {
    const bk_given_line *line = merging->line;
    BK_ASSERT(index < line->count);
    BK_ASSERT(line->first <= line->end);
    if (index + 1U == line->count) return line->end;
    const uint32_t end = line->tokens[index + 1U].start;
    return end < line->end ? end : line->end;
}

// `emitToken`: from where the last one ends. Without a value, the layer says nothing.
static void merging_emit(given_merging *merging, uint32_t end, uint32_t index, uint32_t value) {
    const bk_given_line *line = merging->line;
    bk_given_merged *to = merging->to;
    BK_ASSERT(index < line->count);
    BK_ASSERT(to->count <= to->max);
    if (end <= merging->end) return;
    const uint32_t start = merging->end;
    merging->end = end;
    if (to->count == to->max) {
        to->left_out += 1;
        return;
    }
    static const bk_given_values none = {.of = {BK_GIVEN_NONE, BK_GIVEN_NONE}};
    to->tokens[to->count] = line->tokens[index];
    to->tokens[to->count].start = to->count == 0 ? 0 : start;
    to->values[to->count] = line->values == NULL ? none : line->values[index];
    to->values[to->count].of[merging->layer] = value;
    to->count += 1;
}

// One given token, and the ones of the line before it. Gives the next one of the line.
static uint32_t merging_step(given_merging *merging, uint32_t index, const bk_given_token *token) {
    const bk_given_line *line = merging->line;
    const uint32_t first = line->start + line->first;
    BK_ASSERT(token->end > first);
    BK_ASSERT(token->start < line->start + line->end);
    const uint32_t start = token->start > first ? token->start - line->start : line->first;
    const uint32_t end_whole = token->end - line->start;
    const uint32_t end = end_whole < line->end ? end_whole : line->end;
    for (; merging_end(merging, index) <= start; index += 1) {
        merging_emit(merging, merging_end(merging, index), index, BK_GIVEN_NONE);
    }
    if (line->tokens[index].start < start) merging_emit(merging, start, index, BK_GIVEN_NONE);
    for (; merging_end(merging, index) < end; index += 1) {
        merging_emit(merging, merging_end(merging, index), index, token->value);
    }
    merging_emit(merging, end, index, token->value);
    return merging_end(merging, index) == end && end < line->end ? index + 1U : index;
}

void bk_given_merge(
    const bk_given *given, const bk_given_line *line, uint32_t layer, bk_given_merged *to) {
    BK_ASSERT(line->count > 0);
    BK_ASSERT(line->tokens[0].start == 0);
    BK_ASSERT(layer < BK_GIVEN_LAYERS);
    BK_ASSERT(to->max > 0);
    given_merging merging = {.line = line, .to = to, .layer = layer, .end = line->first};
    to->count = 0;
    uint32_t index = bk_tokens_at(line->tokens, line->count, line->first);
    const bk_mark_range range = {
        .start = line->start + line->first, .end = line->start + line->end};
    bk_given_walk walk = bk_given_search(given, range);
    bk_given_token token;
    while (bk_given_next(given, &walk, &token)) index = merging_step(&merging, index, &token);
    for (; index < line->count && merging.end < line->end; index += 1) {
        merging_emit(&merging, merging_end(&merging, index), index, BK_GIVEN_NONE);
    }
    if (to->count > 0) return;
    // An empty part still has a token.
    merging.end = line->first;
    to->count = 1;
    to->tokens[0] = line->tokens[index < line->count ? index : line->count - 1U];
    to->tokens[0].start = 0;
    to->values[0] = (bk_given_values){.of = {BK_GIVEN_NONE, BK_GIVEN_NONE}};
}

// The object -------------------------------------------------------------------------------------

static bk_given_list list_create(bk_arena *arena, uint32_t blocks_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(blocks_max > 0);
    const uint64_t bytes = (uint64_t)blocks_max * sizeof(uint32_t);
    return (bk_given_list){
        .starts = bk_arena_take(arena, bytes, alignof(uint32_t)),
        .counts = bk_arena_take(arena, bytes, alignof(uint32_t)),
        .blocks = bk_arena_take(arena, bytes, alignof(uint32_t)),
    };
}

bk_given bk_given_create(bk_arena *arena, uint32_t count_max, bool keeps_lines) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= BK_GIVEN_MAX);
    const uint32_t blocks_max = (2U * ((count_max + TOKENS - 1U) / TOKENS)) + BLOCKS_MORE;
    bk_given given = {
        .blocks = bk_arena_take(
            arena, (uint64_t)blocks_max * sizeof(bk_given_block), alignof(bk_given_block)),
        .free = bk_arena_take(arena, (uint64_t)blocks_max * sizeof(uint32_t), alignof(uint32_t)),
        .blocks_max = blocks_max,
        .count_max = count_max,
        .shown = list_create(arena, blocks_max),
        .next = list_create(arena, blocks_max),
        .changes = bk_arena_take(
            arena, BK_GIVEN_CHANGES_MAX * sizeof(bk_given_change), alignof(bk_given_change)),
        .version = 1,
        .keeps_lines = keeps_lines,
    };
    if (!bk_arena_is_measuring(arena)) {
        bk_memory_forbid(given.blocks, (uint64_t)blocks_max * sizeof(bk_given_block));
    }
    return given;
}

bk_result bk_given_attach(bk_given *given, bk_document *document) {
    BK_ASSERT(given->document == NULL);
    BK_ASSERT(given->shown.count == 0);
    const bk_follower follower = {.context = given, .leave = given_leave, .follow = given_follow};
    const bk_result result = bk_followers_add(document, &follower);
    if (result != BK_OK) return result;
    given->document = document;
    given->changes_first = 0;
    given->changes_count = 0;
    given->version_first = document->version;
    return BK_OK;
}

void bk_given_detach(bk_given *given) {
    BK_ASSERT(given->document != NULL);
    BK_ASSERT(given->next.count == 0);
    bk_followers_remove(given->document, given);
    bk_given_clear(given);
    given->document = NULL;
}
