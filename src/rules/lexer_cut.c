#include "rules/lexer_cut.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/memory.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

#define MARK_BYTES_MIN 32U // From one mark to the next one, at least.
#define NEAR_BYTES 32U     // After the cut, where both lines may go on in the same way.

// What is read of a line on one side of the comparison, and how far it was compared.
typedef struct cut_side {
    bk_lexer_place *places;
    uint32_t places_count;
    blk_token *tokens;
    uint32_t tokens_count;
    uint32_t tokens_next;
    bk_code_kind kind; // Before the next token.
    uint32_t start;    // The bytes that go of this line. None in the one without them.
    uint32_t end;
} cut_side;

bool bk_lexer_marks_open(bk_lexer *lexer, const bk_lexer_line_cut *line, bk_lexer_marks *marks) {
    BK_ASSERT(line->size_bytes <= BK_LINE_BYTES_MAX);
    BK_ASSERT(line->tokens_max > 0);
    marks->count = 0;
    // A rule after the place where both lines meet could go back to the letters before it.
    const uint32_t stack = lexer->lines[line->state].stack;
    if (lexer->languages->languages[lexer->stacks[stack].language].goes_back) return false;
    // With so many bytes between them there is always room for one mark more, so the walk goes on
    // up to the end of the line.
    const uint32_t part = 1U + (line->size_bytes / (BK_LEXER_MARKS_MAX - 1U));
    bk_lexer_walk walk = {.places = marks->items,
        .places_max = BK_LEXER_MARKS_MAX,
        .first = 1,
        .every = part > MARK_BYTES_MIN ? part : MARK_BYTES_MIN,
        .until = UINT32_MAX};
    const bk_line_text text = {
        .text = line->text, .size_bytes = line->size_bytes, .has_newline = true};
    bk_line_colours colours = {.tokens = line->tokens, .tokens_max = line->tokens_max};
    bk_lexer_walk_line(lexer, line->state, &text, &walk, &colours);
    BK_ASSERT(walk.count < BK_LEXER_MARKS_MAX);
    marks->count = walk.count;
    marks->steps_spare = lexer->room.steps_left;
    return colours.outcome == BK_LINE_GOOD;
}

static bk_code_kind cut_kind(const bk_lexer *lexer, uint32_t type) {
    BK_ASSERT(lexer->languages != NULL);
    return type == BK_NAME_NONE ? BK_CODE_PLAIN : bk_code_kind_of(bk_lexer_name(lexer, type));
}

// Reads a line from a mark up to some place after `at`. False if it cannot be compared.
static bool cut_read(bk_lexer *lexer, const bk_lexer_line_cut *line, const bk_lexer_place *from,
    uint32_t at, cut_side *side) {
    BK_ASSERT(at <= line->size_bytes);
    BK_ASSERT(from->at <= at);
    const uint32_t tokens_max = line->tokens_max / 2U;
    if (tokens_max == 0) return false;
    bk_lexer_walk walk = {.from = *from,
        .places = side->places,
        .places_max = BK_LEXER_NEAR_MAX,
        .first = at > 0 ? at : 1U,
        .until = at + NEAR_BYTES};
    const bk_line_text text = {
        .text = line->text, .size_bytes = line->size_bytes, .has_newline = true};
    bk_line_colours colours = {.tokens = side->tokens, .tokens_max = tokens_max};
    bk_lexer_walk_line(lexer, line->state, &text, &walk, &colours);
    side->places_count = walk.count;
    side->tokens_count = colours.tokens_count;
    // Two tokens in a row with the same type are one, so the first one may have started before.
    side->kind = cut_kind(lexer, from->type);
    return colours.outcome == BK_LINE_GOOD && !colours.is_cut;
}

// The first two places, one of each line, from which both go on in the same way: the same text is
// left, and the rules are in the same state. False if there is none near the cut.
static bool cut_meet(const cut_side sides[2], uint32_t bytes, uint32_t meet[2]) {
    BK_ASSERT(bytes > 0);
    BK_ASSERT(sides[0].places_count <= BK_LEXER_NEAR_MAX);
    uint32_t old = 0;
    for (uint32_t now = 0; now < sides[1].places_count; now += 1) {
        const bk_lexer_place *place = &sides[1].places[now];
        while (old < sides[0].places_count && sides[0].places[old].at < place->at + bytes) old += 1;
        // There may be several in one byte, if a rule took nothing. The last one goes on.
        for (uint32_t each = old; each < sides[0].places_count; each += 1) {
            if (sides[0].places[each].at != place->at + bytes) break;
            if (sides[0].places[each].stack != place->stack) continue;
            meet[0] = each;
            meet[1] = now;
            return true;
        }
    }
    return false;
}

// Goes over the tokens that start at a place or before it, in the line without the bytes. Where the
// next one starts there.
static uint32_t cut_go_on(const bk_lexer *lexer, cut_side *side, uint32_t at) {
    BK_ASSERT(side->start <= side->end);
    BK_ASSERT(side->tokens_next <= side->tokens_count);
    for (; side->tokens_next < side->tokens_count; side->tokens_next += 1) {
        const blk_token *token = &side->tokens[side->tokens_next];
        uint32_t place = token->start;
        if (place > side->start) {
            place = place < side->end ? side->start : place - (side->end - side->start);
        }
        if (place > at) return place;
        side->kind = cut_kind(lexer, token->type);
    }
    return UINT32_MAX;
}

// Whether each letter from the mark up to where the lines meet has the same kind in both.
static bool cut_has_same_kinds(const bk_lexer *lexer, cut_side sides[2], uint32_t meet) {
    BK_ASSERT(sides[0].tokens_next == 0);
    BK_ASSERT(sides[1].tokens_next == 0);
    uint32_t at = 0;
    while (at < meet) {
        const uint32_t next = cut_go_on(lexer, &sides[0], at);
        const uint32_t other = cut_go_on(lexer, &sides[1], at);
        if (sides[0].kind != sides[1].kind) return false;
        at = next < other ? next : other;
    }
    return true;
}

// The marks after the cut go to their new places, and the ones that nobody knows any more go.
static void cut_move_marks(
    bk_lexer_marks *marks, uint32_t first, const bk_lexer_place *met, uint32_t bytes) {
    BK_ASSERT(first <= marks->count);
    BK_ASSERT(met->at > 0);
    uint32_t from = first;
    while (from < marks->count && marks->items[from].at < met->at + bytes) from += 1;
    uint32_t to = first;
    if (from > first) {
        marks->items[to] = *met;
        to += 1;
    }
    for (; from < marks->count; from += 1) {
        bk_lexer_place mark = marks->items[from];
        mark.at -= bytes;
        mark.reach = mark.reach - bytes > met->reach ? mark.reach - bytes : met->reach;
        marks->items[to] = mark;
        to += 1;
    }
    marks->count = to;
}

bool bk_lexer_line_keeps(
    bk_lexer *lexer, bk_lexer_line_cut *line, bk_lexer_marks *marks, uint32_t start, uint32_t end) {
    BK_ASSERT(start < end);
    BK_ASSERT(end <= line->size_bytes);
    uint32_t first = 0;
    uint32_t last = marks->count;
    while (first < last) {
        const uint32_t middle = first + ((last - first) / 2U);
        if (marks->items[middle].reach < start) {
            first = middle + 1U;
        } else {
            last = middle;
        }
    }
    const bk_lexer_place from = first > 0 ? marks->items[first - 1U]
                                          : (bk_lexer_place){.at = 0, .type = BK_NAME_NONE};
    cut_side sides[2] = {
        {.places = marks->near[0], .tokens = line->tokens, .start = start, .end = end},
        {.places = marks->near[1], .tokens = &line->tokens[line->tokens_max / 2U]}};
    if (!cut_read(lexer, line, &from, end, &sides[0])) return false;
    bk_memory_move(&line->text[start], &line->text[end], line->size_bytes - end);
    line->size_bytes -= end - start;
    if (!cut_read(lexer, line, &from, start, &sides[1])) return false;
    uint32_t meet[2];
    if (!cut_meet(sides, end - start, meet)) return false;
    const bk_lexer_place *before = &sides[0].places[meet[0]];
    const bk_lexer_place *after = &sides[1].places[meet[1]];
    // Without it, some rules of the rest of the line may have no steps to match.
    const uint64_t spent = before->steps_left > after->steps_left
                               ? before->steps_left - after->steps_left
                               : 0;
    if (marks->steps_spare < spent + (lexer->limits.steps_per_line / 2U)) return false;
    if (!cut_has_same_kinds(lexer, sides, after->at)) return false;
    marks->steps_spare -= spent;
    cut_move_marks(marks, first, after, end - start);
    return true;
}
