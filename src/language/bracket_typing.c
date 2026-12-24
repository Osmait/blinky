#include "language/bracket_typing.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/brackets.h"
#include "edit/tokens.h"
#include "language/bracket_pairs.h"
#include "language/bracket_walk.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Whether the brackets are the ones that the tokens of a command say, once the lines that wait are
// read.
static bool typing_is_same(bk_bracket_pairs *pairs, const bk_brackets_question *question) {
    BK_ASSERT(question->kind != BK_BRACKET_NONE);
    BK_ASSERT(pairs->document != NULL);
    const bk_tokens *own = pairs->tokens;
    const bk_tokens *asked = question->tokens;
    if (pairs->language == BK_INDEX_NONE || own->source != asked->source) return false;
    if (own->source == BK_TOKENS_COLOURS && own->colours != asked->colours) return false;
    const uint64_t version = pairs->document->version;
    if (own->source == BK_TOKENS_GIVEN) {
        // The app said which lines changed for the same tokens that the command has.
        if (own->tokens != asked->tokens || own->version != version) return false;
        if (pairs->version_told != version) return false;
    }
    bk_bracket_pairs_ready(pairs);
    return true;
}

// Whether the tokens of a line and of all before it are right. The lines after the room of the
// colours are always plain, but the ones before them may wait.
static bool typing_is_right(const bk_bracket_pairs *pairs, uint32_t line) {
    BK_ASSERT(line < pairs->lines);
    const bk_tokens *tokens = pairs->tokens;
    // The tree has a line without tokens as a plain one.
    if (tokens->source == BK_TOKENS_GIVEN) return tokens->is_complete || line < tokens->lines_ready;
    if (tokens->source == BK_TOKENS_NONE) return true;
    const bk_colours *colours = pairs->tokens->colours;
    BK_ASSERT(colours->limits.lines_max >= 2U);
    const uint32_t last = colours->limits.lines_max - 2U;
    return colours->known > (line < last ? line : last);
}

// The bracket of the stack that is open the last one of those that `close` closes, or 0.
static uint32_t typing_left(const bk_bracket_walk *walk, const bk_bracket_kind *close) {
    BK_ASSERT(close->is_close);
    BK_ASSERT(walk->depth <= BK_BRACKETS_DEPTH_MAX);
    for (uint32_t index = walk->depth; index > 0; index -= 1) {
        const uint32_t kind = walk->opens[index - 1U].kind;
        if (bk_bracket_closes(close, bk_bracket_kind_at(walk->tree->languages, kind))) {
            return bk_bracket_left_key(walk, index - 1U);
        }
    }
    return 0;
}

static bk_brackets_answer typing_open_of(
    void *context, const bk_brackets_question *question, uint64_t *open) {
    bk_bracket_pairs *pairs = context;
    if (!typing_is_same(pairs, question)) return BK_BRACKETS_UNKNOWN;
    const uint32_t place = (uint32_t)question->place;
    BK_ASSERT(place == question->place);
    const uint32_t line = bk_reader_place(question->reader, (bk_byte){place}).of[BK_SUM_BREAKS];
    if (line >= pairs->lines_known || !typing_is_right(pairs, line)) return BK_BRACKETS_UNKNOWN;
    const bk_bracket_kind *close = bk_bracket_kind_at(pairs->languages, question->kind);
    // A pair that ended before may still end at the place: only the last brackets before it.
    const uint32_t near = place + 1U > pairs->text_max ? place + 1U - pairs->text_max : 1U;
    bk_bracket_walk walk = bk_bracket_walk_start_near(&pairs->tree, near);
    uint32_t best = 0;
    while (!walk.is_end) {
        const bk_bracket_step step = bk_bracket_walk_step(&walk);
        if (step.key > place + 1U) break;
        const uint32_t start = step.key - 1U;
        if (step.role == BK_BRACKET_CLOSES) {
            const bk_bracket_kind *own = bk_bracket_kind_at(pairs->languages, step.kind);
            // The pairs that it leaves without closing end where it starts.
            for (uint32_t index = walk.depth; index > step.closed; index -= 1) {
                const bool is_closed = index - 1U == step.closed;
                if (start + (is_closed ? own->size : 0U) < place) continue;
                const uint32_t kind = walk.opens[index - 1U].kind;
                if (!bk_bracket_closes(close, bk_bracket_kind_at(pairs->languages, kind))) continue;
                const uint32_t key = bk_bracket_left_key(&walk, index - 1U);
                if (key > best) best = key;
            }
        }
        bk_bracket_walk_over(&walk, &step);
    }
    const uint32_t left = typing_left(&walk, close);
    if (left > best) best = left;
    if (best > 0) *open = best - 1U;
    return best > 0 ? BK_BRACKETS_YES : BK_BRACKETS_NO;
}

static bk_brackets_answer typing_unmatched_after(
    void *context, const bk_brackets_question *question) {
    bk_bracket_pairs *pairs = context;
    if (!typing_is_same(pairs, question)) return BK_BRACKETS_UNKNOWN;
    if (!bk_bracket_pairs_is_complete(pairs)) return BK_BRACKETS_UNKNOWN;
    BK_ASSERT(question->place < UINT32_MAX);
    BK_ASSERT(pairs->lines_known == pairs->lines);
    bk_bracket_walk walk = bk_bracket_walk_start_near(&pairs->tree, (uint32_t)question->place + 1U);
    if (walk.is_end) return BK_BRACKETS_NO;
    const bk_bracket_goal goal = {
        .key = UINT32_MAX, .unexpected = bk_bracket_kind_at(pairs->languages, question->kind)};
    BK_ASSERT(!goal.unexpected->is_close);
    return bk_bracket_walk_to(&walk, &goal) ? BK_BRACKETS_YES : BK_BRACKETS_NO;
}

bk_brackets_index bk_bracket_typing_index(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs != NULL);
    BK_ASSERT(pairs->document != NULL);
    return (bk_brackets_index){
        .context = pairs, .open_of = typing_open_of, .unmatched_after = typing_unmatched_after};
}
