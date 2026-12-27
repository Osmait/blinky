#include "rules/lexer_line.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_text.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// HTML, a script inside, and what that one may have.
#define FRAMES_MAX 8U
// Monaco only limits `@push`, because a line cannot add more than its letters. A file can.
#define PUSH_DEPTH_MAX 100U
#define STACK_DEPTH_MAX 2000U
#define TYPE_BYTES_MAX 256U

// A piece of the line that one language colours.
typedef struct frame {
    uint32_t language;
    uint32_t state;
    uint32_t start; // In the line.
    uint32_t end;
    uint32_t pop; // Where the language inside ends, or `BK_LEXER_NONE` if it does not.
    bool has_newline;
    bool is_waiting; // For the language inside.
} frame;

#define RUNS_MAX 4U
#define REST_BYTES_MIN 256U // Of a line, before what one rule found out is kept for the next place.
#define RUN_STEPS_MIN 16U   // Of a rule that failed, before it is worth remembering it.
#define RUN_BYTES_MIN 64U   // Of a rule that is only a repetition, before the same.
#define RUN_OPS_MAX 5U      // Of such a rule: its start, the repetition and its end.

// A rule that starts with a long repetition and did not match, and where that repetition ended.
// The rule cannot match from any of the other letters of it.
typedef struct failed_run {
    uint32_t rule;
    uint32_t start;
    uint32_t end; // Zero is none.
} failed_run;

// What is being done in a piece, by the rules of its own language.
typedef struct scan {
    bk_lexer_match match;
    const bk_language *language;
    const uint8_t *text;
    uint32_t size;       // With its `\n`, if that language wants it.
    uint32_t size_plain; // Without it.
    uint32_t at;
    uint32_t stack;
    uint32_t embedded;
    uint32_t nested;
    const bk_action *groups; // The action with one for each group.
    uint32_t group_next;
    uint32_t groups_left;
    uint32_t reach; // The last place that somebody looked at.
    bool is_forced; // One more turn, also at the end.
    failed_run runs[RUNS_MAX];
    uint32_t runs_next; // The one that is forgotten first.
} scan;

// Where a rule that ends a language has its next match, so that it is looked for once. A line may
// enter a language thousands of times.
typedef struct pop_place {
    const bk_pattern *pattern; // NULL if there is nothing yet.
    uint32_t from;             // All of these are places of the line.
    uint32_t end;
    uint32_t place; // `BK_LEXER_NONE` if there is none.
} pop_place;

#define POP_PLACES 8U // By the number of the rule. Two in the same place only look again.

typedef struct painter {
    bk_lexer *lexer;
    const bk_line_text *line;
    bk_line_colours *colours;
    frame frames[FRAMES_MAX];
    uint32_t frames_count;
    pop_place pops[POP_PLACES];
    uint32_t result; // The state of the last piece that ended.
    uint32_t last_type;
    uint32_t last_language;
    // Only to know the type at a column.
    bk_lexer_places *places; // NULL for the colours of the whole line.
    uint32_t column;
    uint32_t type;
    bk_lexer_walk *walk; // NULL if nobody asked for its places.
    bool is_known;       // The token after the column started, or the walk ended.
    bool is_apart;       // Another language was in the line, so there are no more places.
} painter;

static bool paint_fail(painter *self, bk_line_outcome outcome) {
    BK_ASSERT(outcome != BK_LINE_GOOD);
    BK_ASSERT(self->frames_count > 0);
    const bool is_full = outcome == BK_LINE_WRONG && self->lexer->is_full;
    if (self->colours->outcome == BK_LINE_GOOD) {
        self->colours->outcome = is_full ? BK_LINE_FULL : outcome;
    }
    return false;
}

// Two tokens in a row with the same colour are one.
static void paint_token(painter *self, uint32_t at, uint32_t type, uint32_t language) {
    bk_line_colours *colours = self->colours;
    BK_ASSERT(at <= self->line->size_bytes);
    if (self->last_type == type && self->last_language == language) return;
    self->last_type = type;
    self->last_language = language;
    if (self->places != NULL) {
        if (at > self->column) self->is_known = true;
        if (!self->is_known) self->type = type;
        return;
    }
    if (colours->tokens_count == colours->tokens_max) {
        colours->is_cut = true;
        return;
    }
    BK_ASSERT(colours->tokens_count < colours->tokens_max);
    colours->tokens[colours->tokens_count] = (blk_token){
        .start = at, .type = type, .language = language};
    colours->tokens_count += 1;
}

// The languages inside
// -----------------------------------------------------------------------------

static bool frame_push(painter *self, frame piece) {
    BK_ASSERT(piece.start <= piece.end);
    BK_ASSERT(piece.end <= self->line->size_bytes);
    if (self->frames_count == FRAMES_MAX) return paint_fail(self, BK_LINE_WRONG);
    self->frames[self->frames_count] = piece;
    self->frames_count += 1;
    return true;
}

// Whether what is before a piece could change a match that starts inside of it.
static bool pattern_looks_behind(const bk_pattern *pattern) {
    bool is_back = false;
    BK_ASSERT(pattern->ops != NULL);
    BK_ASSERT(pattern->ops_count > 0);
    for (uint32_t index = 0; index < pattern->ops_count && !is_back; index += 1) {
        is_back = pattern->ops[index].is_back;
    }
    return is_back;
}

// The first place of a piece where a pattern matches. With `known`, what was found before in the
// same text from an earlier place still holds, but for a match just at the start: `^` and `\b` do
// not see what is before the piece.
static bk_match_result pop_find(
    painter *self, const bk_pattern *pattern, const frame *piece, pop_place *known, uint32_t *at) {
    const bool is_known = known != NULL && known->pattern == pattern && known->end == piece->end &&
                          known->from <= piece->start && known->place > piece->start;
    const bk_pattern_text text = {.text = &self->line->text[piece->start],
        .size_bytes = piece->end - piece->start,
        .is_anchored = is_known};
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    BK_ASSERT(piece->start <= piece->end);
    const bk_match_result result = bk_pattern_match(pattern, &self->lexer->room, &text, places);
    if (result == BK_MATCH_GAVE_UP) return result;
    *at = result == BK_MATCH_FOUND ? piece->start + places[0] : BK_LEXER_NONE;
    if (is_known) {
        if (result == BK_MATCH_NONE) *at = known->place;
    } else if (known != NULL && !pattern_looks_behind(pattern)) {
        *known = (pop_place){
            .pattern = pattern, .from = piece->start, .end = piece->end, .place = *at};
    }
    if (*at == BK_LEXER_NONE) return BK_MATCH_NONE;
    BK_ASSERT(*at >= piece->start);
    BK_ASSERT(*at <= piece->end);
    return BK_MATCH_FOUND;
}

// Looks for the first place where a rule ends the language inside. `BK_LEXER_NONE` if there is
// none.
static bool find_pop(painter *self, const frame *piece, uint32_t stack, uint32_t *pop) {
    bk_lexer *lexer = self->lexer;
    const bk_language *language = &lexer->languages->languages[piece->language];
    const bk_state *state = &language->states[lexer->stacks[stack].state];
    bool has_one = false;
    *pop = BK_LEXER_NONE;
    BK_ASSERT(lexer->stacks[stack].language == piece->language);
    for (uint32_t index = 0; index < state->rules_count; index += 1) {
        const uint32_t rule = state->rules_first + index;
        const uint32_t flags = language->rules[rule].flags;
        if ((flags & BK_RULE_ENDS) == 0) continue;
        has_one = true;
        const bk_pattern *pattern = &language->patterns_inside[rule];
        pop_place *known = &self->pops[rule % POP_PLACES];
        if ((flags & BK_RULE_LATE) != 0) {
            known = NULL; // The same memory may have another pattern later.
            pattern = bk_lexer_late_rule(
                lexer, piece->language, rule, true, lexer->stacks[stack].name);
            if (pattern == NULL) return paint_fail(self, BK_LINE_WRONG);
        }
        uint32_t at = BK_LEXER_NONE;
        const bk_match_result result = pop_find(self, pattern, piece, known, &at);
        if (result == BK_MATCH_GAVE_UP) return paint_fail(self, BK_LINE_SLOW);
        if (result == BK_MATCH_NONE) continue;
        if (at != piece->start && (flags & BK_RULE_AT_START) != 0) continue;
        if (at < *pop) *pop = at;
    }
    BK_ASSERT(*pop == BK_LEXER_NONE || *pop <= piece->end);
    return has_one || paint_fail(self, BK_LINE_WRONG);
}

// The piece ended in a state.
static bool frame_end(painter *self, const bk_line_state *state) {
    BK_ASSERT(self->frames_count > 0);
    BK_ASSERT(state->stack != BK_LEXER_NONE);
    self->result = bk_lexer_line(self->lexer, state);
    if (self->result == BK_LEXER_NONE) return paint_fail(self, BK_LINE_WRONG);
    self->frames_count -= 1;
    return true;
}

// What was inside of the piece ended.
static bool frame_go_on(painter *self, frame *piece) {
    bk_line_state state = self->lexer->lines[piece->state];
    BK_ASSERT(piece->is_waiting);
    BK_ASSERT(state.embedded != BK_LEXER_NONE);
    piece->is_waiting = false;
    self->last_type = BK_NAME_NONE;
    if (piece->pop == BK_LEXER_NONE) {
        state.nested = self->result;
        return frame_end(self, &state);
    }
    piece->start = piece->pop;
    return true;
}

// Gives the language inside its part of the piece. `is_own` if what is left is for the rules of the
// piece.
static bool frame_enter(painter *self, frame *piece, bool *is_own) {
    const bk_line_state state = self->lexer->lines[piece->state];
    *is_own = true;
    BK_ASSERT(!piece->is_waiting);
    if (state.embedded == BK_LEXER_NONE) return true;
    self->is_apart = true;
    if (!find_pop(self, piece, state.stack, &piece->pop)) return false;
    const bool has_pop = piece->pop != BK_LEXER_NONE;
    const uint32_t end = has_pop ? piece->pop : piece->end;
    *is_own = has_pop && end == piece->start;
    if (*is_own) return true;
    if (state.nested != BK_LEXER_NONE) {
        piece->is_waiting = true;
        self->last_type = BK_NAME_NONE;
        BK_ASSERT((state.embedded & BK_LANGUAGE_UNKNOWN) == 0);
        return frame_push(self, (frame){.language = state.embedded,
                                    .state = state.nested,
                                    .start = piece->start,
                                    .end = end,
                                    .has_newline = !has_pop && piece->has_newline});
    }
    // Nobody knows that language, so it has no colours.
    const bk_name nothing = {.text = NULL, .size = 0};
    paint_token(self, piece->start, bk_lexer_name_find(self->lexer, nothing), state.embedded);
    if (!has_pop) return frame_end(self, &state);
    piece->start = end;
    *is_own = true;
    return true;
}

// Choosing a rule --------------------------------------------------------------------------------

static void scan_note(scan *now, uint32_t at) {
    BK_ASSERT(at <= now->size);
    BK_ASSERT(now->reach <= now->size);
    if (at > now->reach) now->reach = at;
}

// What was found up to here holds for any line that is the same up to the column.
static void scan_leave_place(const painter *self, const scan *now) {
    bk_lexer_places *places = self->places;
    BK_ASSERT(places != NULL);
    BK_ASSERT(self->frames_count > 0);
    if (self->is_apart || now->groups_left > 0 || now->embedded != BK_LEXER_NONE) return;
    if (now->at == 0 || now->reach >= self->column) return;
    const uint32_t part = now->at / places->part_bytes;
    places->items[part < BK_LEXER_PLACES ? part : BK_LEXER_PLACES - 1U] = (bk_lexer_place){
        .at = now->at,
        .stack = now->stack,
        .type = self->last_type,
        .reach = now->reach,
        .steps_left = self->lexer->room.steps_left};
}

// Goes to the last place that holds for this line.
static void scan_take_place(painter *self, scan *now) {
    const bk_lexer_place *best = NULL;
    BK_ASSERT(self->places != NULL);
    BK_ASSERT(now->at == 0);
    for (uint32_t index = BK_LEXER_PLACES; index > 0 && best == NULL; index -= 1) {
        const bk_lexer_place *place = &self->places->items[index - 1U];
        if (place->at > 0 && place->reach < self->column) best = place;
    }
    if (best == NULL) return;
    now->at = best->at;
    now->stack = best->stack;
    now->reach = best->reach;
    now->is_forced = false;
    self->last_type = best->type;
    self->last_language = now->match.language;
    self->type = best->type;
    self->lexer->room.steps_left = best->steps_left;
}

static void scan_walk_start(painter *self, scan *now) {
    const bk_lexer_place *from = &self->walk->from;
    BK_ASSERT(now->at == 0);
    BK_ASSERT(from->at <= now->size);
    if (from->at == 0) return;
    now->at = from->at;
    now->stack = from->stack;
    now->reach = from->reach;
    now->is_forced = false;
    self->last_type = from->type;
    self->last_language = now->match.language;
    self->lexer->room.steps_left = from->steps_left;
}

// Leaves a place if it is one of the ones of the walk. Whether the walk ends there.
static bool scan_walk_leave(const painter *self, const scan *now) {
    bk_lexer_walk *walk = self->walk;
    BK_ASSERT(walk->count < walk->places_max);
    BK_ASSERT(now->at <= now->size);
    if (now->groups_left > 0 || now->embedded != BK_LEXER_NONE || now->at < walk->first)
        return false;
    const uint32_t last = walk->count > 0 ? walk->places[walk->count - 1U].at + walk->every : 0;
    if (now->at < last) return false;
    walk->places[walk->count] = (bk_lexer_place){.at = now->at,
        .stack = now->stack,
        .type = self->last_type,
        .reach = now->reach,
        .steps_left = self->lexer->room.steps_left};
    walk->count += 1;
    return now->at >= walk->until || walk->count == walk->places_max;
}

static scan scan_open(painter *self, const frame *piece) {
    const bk_line_state *state = &self->lexer->lines[piece->state];
    const bk_language *language = &self->lexer->languages->languages[piece->language];
    const uint32_t size = piece->end - piece->start;
    scan opened = {
        .match = {.language = piece->language},
        .language = language,
        .text = &self->line->text[piece->start],
        .size = size,
        .size_plain = size,
        .stack = state->stack,
        .embedded = state->embedded,
        .nested = state->nested,
        .is_forced = true, // An empty line is tried once.
    };
    BK_ASSERT(size <= BK_LINE_BYTES_MAX);
    if (size >= REST_BYTES_MIN) bk_pattern_room_forget(&self->lexer->room);
    if (piece->has_newline && (language->flags & BK_LANGUAGE_HAS_NEWLINE) != 0) {
        bk_memory_copy(self->lexer->line, opened.text, size);
        self->lexer->line[size] = '\n';
        opened.text = self->lexer->line;
        opened.size = size + 1U;
    }
    BK_ASSERT(opened.size - opened.size_plain <= 1);
    return opened;
}

// The set of the repetition that starts a pattern, if a place that fails says that the others
// inside of the repetition fail too. For that it has to take one letter at least, and nothing after
// it may look at where the match started: every match sees only the text from its start on.
static const bk_pattern_set *run_set(const bk_pattern *pattern) {
    uint32_t first = 0;
    BK_ASSERT(pattern->ops_count > 0);
    if (pattern->has_references) return NULL;
    // The start of the text is always there.
    while (pattern->ops[first].kind == BK_OP_SAVE || pattern->ops[first].kind == BK_OP_TEXT_START) {
        first += 1;
    }
    BK_ASSERT(first < pattern->ops_count);
    const bk_pattern_op *op = &pattern->ops[first];
    const bool is_run = op->kind == BK_OP_RUN || op->kind == BK_OP_RUN_ALL;
    if (!is_run || op->to >> 16U == 0 || (op->to & UINT16_MAX) != BK_PATTERN_NO_LIMIT) return NULL;
    for (uint32_t index = first; index < pattern->ops_count; index += 1) {
        if (pattern->ops[index].is_back) return NULL;
    }
    return &pattern->sets[op->value];
}

// A rule did not match, after much work.
static void scan_remember(scan *now, uint32_t rule, const bk_pattern *pattern) {
    const bk_pattern_set *set = run_set(pattern);
    BK_ASSERT(now->runs_next < RUNS_MAX);
    BK_ASSERT(now->at < now->size);
    if (set == NULL) return;
    const uint32_t index = (uint32_t)(set - pattern->sets);
    uint32_t end = now->at;
    while (end < now->size && bk_pattern_set_has(pattern, index, bk_utf8_point(&now->text[end]))) {
        end += bk_utf8_letter_bytes(&now->text[end], now->size - end);
    }
    now->runs[now->runs_next] = (failed_run){.rule = rule, .start = now->at, .end = end};
    now->runs_next = (now->runs_next + 1U) % RUNS_MAX;
}

// Whether a rule already failed in the repetition where this place is.
static bool scan_has_failed(const scan *now, uint32_t rule) {
    BK_ASSERT(now->runs_next < RUNS_MAX);
    BK_ASSERT(now->at <= now->size);
    for (uint32_t index = 0; index < RUNS_MAX; index += 1) {
        const failed_run *run = &now->runs[index];
        if (run->rule == rule && run->start <= now->at && now->at < run->end) return true;
    }
    return false;
}

// The set of a pattern that is one repetition of it and nothing else, or NULL.
static const bk_pattern_set *run_only_set(const bk_pattern *pattern) {
    const bk_pattern_set *set = NULL;
    BK_ASSERT(pattern->ops_count > 0);
    if (pattern->groups != 1U || pattern->ops_count > RUN_OPS_MAX) return NULL;
    for (uint32_t index = 0; index < pattern->ops_count; index += 1) {
        const uint32_t kind = pattern->ops[index].kind;
        if (kind == BK_OP_SAVE || kind == BK_OP_END) continue;
        if (kind == BK_OP_TEXT_START && set == NULL) continue;
        if (set != NULL) return NULL;
        set = run_set(pattern);
        if (set == NULL) return NULL;
    }
    BK_ASSERT(set == NULL || pattern->ops_count > 1U);
    return set;
}

// The match of a rule that is only a repetition, without going again over the letters before the
// column where it is known. A line of blanks with thousands of cursors is one token for each one.
// False if the rule is another thing, or if it does not match.
static bool scan_find_run(
    const painter *self, scan *now, uint32_t rule, const bk_pattern *pattern) {
    if (self->places == NULL || self->is_apart || now->size_plain < REST_BYTES_MIN) return false;
    const bk_pattern_set *set = run_only_set(pattern);
    if (set == NULL) return false;
    bk_lexer_run *known = &self->places->run;
    const uint32_t index = (uint32_t)(set - pattern->sets);
    const bool is_known = known->rule == rule && known->at == now->at && known->end > now->at &&
                          self->column > now->at;
    uint32_t end = now->at;
    if (is_known) end = known->end < self->column ? known->end : self->column;
    const uint32_t start = end;
    uint32_t end_before = end; // Up to the column, where any line with these places is the same.
    while (end < now->size && bk_pattern_set_has(pattern, index, bk_utf8_point(&now->text[end]))) {
        end += bk_utf8_letter_bytes(&now->text[end], now->size - end);
        if (end <= self->column) end_before = end;
    }
    bk_pattern_room *room = &self->lexer->room;
    const uint64_t steps = pattern->ops_count + ((uint64_t)(end - start) >> room->run_shift);
    if (end == now->at || steps >= room->steps_left) return false;
    room->steps_left -= steps;
    const bool is_more = !is_known || end_before > known->end;
    if (is_more && end_before - now->at >= RUN_BYTES_MIN) {
        *known = (bk_lexer_run){.rule = rule, .at = now->at, .end = end_before};
    }
    now->match.places[0] = 0;
    now->match.places[1] = end - now->at;
    return true;
}

// The first rule that matches. `*action` is NULL if none does.
static bool scan_find_rule(painter *self, scan *now, const bk_action **action) {
    bk_lexer *lexer = self->lexer;
    const bk_language *language = now->language;
    const bk_stack *stack = &lexer->stacks[now->stack];
    const bk_state *state = &language->states[stack->state];
    const bool is_end = now->at == now->size;
    const uint32_t byte = is_end ? BK_BYTES : now->text[now->at];
    bk_pattern_text text = {
        .text = &now->text[now->at], .size_bytes = now->size - now->at, .is_anchored = true};
    *action = NULL;
    BK_ASSERT(now->at <= now->size);
    BK_ASSERT(stack->state < language->states_count);
    scan_note(now, now->at);
    for (uint32_t place = language->choices[stack->state].lists[byte];
        language->choices_lists[place] != BK_CHOICE_END; place += 1) {
        const uint32_t index = state->rules_first + language->choices_lists[place];
        const bk_rule *rule = &language->rules[index];
        if (now->at > 0 && (rule->flags & BK_RULE_AT_START) != 0) continue;
        if (scan_has_failed(now, index)) continue;
        const bk_pattern *pattern = &language->patterns[index];
        const bool is_late = (rule->flags & BK_RULE_LATE) != 0;
        if (is_late) {
            pattern = bk_lexer_late_rule(lexer, now->match.language, index, false, stack->name);
            if (pattern == NULL) return paint_fail(self, BK_LINE_WRONG);
        }
        if (!is_late && scan_find_run(self, now, index, pattern)) {
            now->match.groups = pattern->groups;
            *action = &language->actions[rule->action];
            return true;
        }
        // The same memory may have another pattern later.
        text.is_rest = !is_late && now->size_plain >= REST_BYTES_MIN;
        const uint64_t steps = lexer->room.steps_left;
        const bk_match_result result = bk_pattern_match(
            pattern, &lexer->room, &text, now->match.places);
        scan_note(now, now->at + lexer->room.reach);
        if (result == BK_MATCH_GAVE_UP) return paint_fail(self, BK_LINE_SLOW);
        if (result == BK_MATCH_NONE) {
            // The pattern of a late rule is another one in another state.
            const bool is_long = steps - lexer->room.steps_left >= RUN_STEPS_MIN;
            if (is_long && !is_late && !is_end) scan_remember(now, index, pattern);
            continue;
        }
        now->match.groups = pattern->groups;
        *action = &language->actions[rule->action];
        return true;
    }
    return true;
}

// The next rule, or the next group of the one before.
static bool scan_next(painter *self, scan *now, const bk_action **action) {
    bk_lexer_match *match = &now->match;
    match->state_name = self->lexer->stacks[now->stack].name;
    if (now->groups_left > 0) {
        const uint32_t place = now->groups->token_kind + now->group_next;
        BK_ASSERT(place < now->language->lists_count);
        *action = &now->language->actions[now->language->lists[place]];
        match->whole = bk_lexer_group(match, now->group_next + 1U);
        now->group_next += 1;
        now->groups_left -= 1;
    } else {
        now->is_forced = false;
        match->text = &now->text[now->at];
        match->text_bytes = now->size - now->at;
        if (!scan_find_rule(self, now, action)) return false;
        if (*action == NULL) {
            // Nothing matches: one letter without a colour of its own.
            match->groups = 1;
            match->places[0] = 0;
            match->places[1] = now->at == now->size
                                   ? 0
                                   : bk_utf8_letter_bytes(match->text, match->text_bytes);
        }
        match->whole = bk_lexer_group(match, 0);
    }
    now->at += match->whole.size;
    BK_ASSERT(now->at <= now->size);
    match->is_end = now->at == now->size;
    scan_note(now, now->at);
    if (*action == NULL) return true;
    *action = bk_lexer_decide(self->lexer, match, *action);
    return *action != NULL || paint_fail(self, BK_LINE_SLOW);
}

// One action for each group. All of them together have to be all that matched.
static bool scan_open_groups(painter *self, scan *now, const bk_action *action) {
    uint32_t total = 0;
    BK_ASSERT(action->kind == BK_ACTION_GROUPS);
    if (now->groups_left > 0 || now->match.groups != action->token + 1U) {
        return paint_fail(self, BK_LINE_WRONG);
    }
    for (uint32_t group = 1; group < now->match.groups; group += 1) {
        const uint32_t place = 2U * group;
        // Monaco stops too at a group that did not take part.
        if (now->match.places[place] == BK_PLACE_NONE) return paint_fail(self, BK_LINE_WRONG);
        total += bk_lexer_group(&now->match, group).size;
    }
    if (total != now->match.whole.size) return paint_fail(self, BK_LINE_WRONG);
    BK_ASSERT(now->at >= total);
    now->at -= total;
    now->groups = action;
    now->group_next = 0;
    now->groups_left = action->token;
    return true;
}

// The colour -------------------------------------------------------------------------------------

typedef struct token_answer {
    uint32_t type;
    uint32_t kind; // A `bk_token_kind` without `BK_TOKEN_LATE`.
} token_answer;

static bool name_is(bk_name name, const char *text, uint32_t size) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(size > 0);
    return name.size >= size && bk_memory_is_equal(name.text, text, size);
}

// A name of a colour: two texts together, without what could not be in a class of CSS.
static uint32_t type_join(bk_lexer *lexer, bk_name first, bk_name second) {
    static const char refused[] = "&<>'\"_";
    uint8_t text[TYPE_BYTES_MAX];
    BK_ASSERT(first.text != NULL || first.size == 0);
    if (first.size > sizeof(text) || second.size > sizeof(text) - first.size) return BK_NAME_NONE;
    bk_memory_copy(text, first.text, first.size);
    bk_memory_copy(&text[first.size], second.text, second.size);
    const uint32_t size = first.size + second.size;
    BK_ASSERT(size <= sizeof(text));
    for (uint32_t index = 0; index < size; index += 1) {
        for (uint32_t each = 0; each + 1U < sizeof(refused); each += 1) {
            if (text[index] == (uint8_t)refused[each]) text[index] = '-';
        }
    }
    return bk_lexer_name_add(lexer, (bk_name){.text = text, .size = size});
}

// A token with `$` inside may turn out to be anything.
static bool token_replace(
    painter *self, const scan *now, const bk_action *action, token_answer *answer) {
    bk_name text;
    BK_ASSERT(action->token_kind == BK_TOKEN_LATE);
    if (!bk_lexer_replace(self->lexer, &now->match, action->token, &text)) {
        return paint_fail(self, BK_LINE_WRONG);
    }
    static const char rematch[] = "@rematch";
    static const char brackets[] = "@brackets";
    if (text.size == sizeof(rematch) - 1U && name_is(text, rematch, sizeof(rematch) - 1U)) {
        *answer = (token_answer){.kind = BK_TOKEN_REMATCH};
        return true;
    }
    bk_name postfix = bk_lexer_name(self->lexer, now->language->postfix);
    answer->kind = BK_TOKEN_NAME;
    if (name_is(text, brackets, sizeof(brackets) - 1U)) {
        answer->kind = BK_TOKEN_BRACKETS;
        text.text += sizeof(brackets) - 1U;
        text.size -= (uint32_t)sizeof(brackets) - 1U;
        postfix.size = 0;
    }
    if (text.size == 0) postfix.size = 0;
    answer->type = type_join(self->lexer, text, postfix);
    BK_ASSERT(answer->kind != BK_TOKEN_LATE);
    return answer->type != BK_NAME_NONE || paint_fail(self, BK_LINE_WRONG);
}

// The colour of the bracket that matched, with what the action adds.
static bool token_bracket(painter *self, const scan *now, uint32_t more, uint32_t *type) {
    bk_name text = now->match.whole;
    uint8_t small[TYPE_BYTES_MAX];
    BK_ASSERT(more != BK_NAME_NONE);
    if (text.size > sizeof(small)) return paint_fail(self, BK_LINE_WRONG);
    if ((now->language->flags & BK_LANGUAGE_IGNORES_CASE) != 0) {
        for (uint32_t index = 0; index < text.size; index += 1) {
            const uint8_t byte = text.text[index];
            small[index] = byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte | 0x20U) : byte;
        }
        text.text = small;
    }
    const uint32_t name = bk_names_find(&self->lexer->languages->names, text);
    BK_ASSERT(now->language->brackets != NULL);
    for (uint32_t index = 0; name != BK_NAME_NONE && index < now->language->brackets_count;
        index += 1) {
        const bk_bracket *bracket = &now->language->brackets[index];
        if (bracket->open != name && bracket->close != name) continue;
        *type = type_join(self->lexer, bk_lexer_name(self->lexer, bracket->token),
            bk_lexer_name(self->lexer, more));
        return *type != BK_NAME_NONE || paint_fail(self, BK_LINE_WRONG);
    }
    return paint_fail(self, BK_LINE_WRONG);
}

// Where it goes ----------------------------------------------------------------------------------

static bool next_name(painter *self, const scan *now, uint32_t kind, uint32_t name, uint32_t *to) {
    const bool is_late = kind == BK_NEXT_LATE || kind == BK_NEXT_SWITCH_LATE;
    *to = name;
    BK_ASSERT(kind >= BK_NEXT_NAME);
    if (!is_late) return true;
    bk_name text;
    if (!bk_lexer_replace(self->lexer, &now->match, name, &text)) {
        return paint_fail(self, BK_LINE_WRONG);
    }
    if (text.size > 0 && text.text[0] == '@') {
        text.text += 1;
        text.size -= 1;
    }
    *to = bk_lexer_name_add(self->lexer, text);
    BK_ASSERT(*to != name || text.size == 0 || !is_late || *to < self->lexer->names.id_first);
    return *to != BK_NAME_NONE || paint_fail(self, BK_LINE_WRONG);
}

static bool scan_move(painter *self, scan *now, const bk_action *action) {
    bk_lexer *lexer = self->lexer;
    const bk_stack *stack = &lexer->stacks[now->stack];
    const uint32_t kind = action->next_kind;
    const uint32_t language = now->match.language;
    BK_ASSERT(stack->language == language);
    if (kind == BK_NEXT_NONE) return true;
    if (kind == BK_NEXT_POP) {
        now->stack = stack->parent;
        return now->stack != BK_LEXER_NONE || paint_fail(self, BK_LINE_WRONG);
    }
    if (kind == BK_NEXT_POP_ALL) {
        while (lexer->stacks[now->stack].parent != BK_LEXER_NONE) {
            now->stack = lexer->stacks[now->stack].parent;
        }
        return true;
    }
    uint32_t name = stack->name;
    uint32_t parent = now->stack;
    if (kind == BK_NEXT_PUSH) {
        if (stack->depth >= PUSH_DEPTH_MAX) return paint_fail(self, BK_LINE_WRONG);
    } else if (!next_name(self, now, kind, action->next, &name)) {
        return false;
    }
    if (kind == BK_NEXT_SWITCH || kind == BK_NEXT_SWITCH_LATE) parent = stack->parent;
    if (stack->depth >= STACK_DEPTH_MAX) return paint_fail(self, BK_LINE_WRONG);
    now->stack = bk_lexer_stack(lexer, language, parent, name);
    BK_ASSERT(now->stack == BK_LEXER_NONE || now->stack < lexer->stacks_table.count_top);
    return now->stack != BK_LEXER_NONE || paint_fail(self, BK_LINE_WRONG);
}

// Opens or closes a language inside. `*entering` is the one that starts now.
static bool scan_embed(painter *self, scan *now, const bk_action *action, bk_line_state *entering) {
    bk_lexer *lexer = self->lexer;
    BK_ASSERT(entering->embedded == BK_LEXER_NONE);
    BK_ASSERT(action->kind == BK_ACTION_FULL);
    if (action->embedded_kind == BK_NEXT_NONE) return true;
    if (action->embedded_kind == BK_NEXT_POP) {
        if (now->embedded == BK_LEXER_NONE) return paint_fail(self, BK_LINE_WRONG);
        now->embedded = BK_LEXER_NONE;
        now->nested = BK_LEXER_NONE;
        return true;
    }
    if (now->embedded != BK_LEXER_NONE) return paint_fail(self, BK_LINE_WRONG);
    bk_name wanted = bk_lexer_name(lexer, action->embedded);
    if (action->embedded_kind == BK_NEXT_LATE &&
        !bk_lexer_replace(lexer, &now->match, action->embedded, &wanted)) {
        return paint_fail(self, BK_LINE_WRONG);
    }
    const uint32_t found = bk_languages_find(lexer->languages, wanted);
    if (found != BK_INDEX_NONE) {
        entering->embedded = found;
        entering->nested = bk_lexer_start(lexer, found);
        return entering->nested != BK_LEXER_NONE || paint_fail(self, BK_LINE_WRONG);
    }
    if (wanted.size > TYPE_BYTES_MAX) wanted.size = 0; // Nobody has that name.
    const uint32_t name = bk_lexer_name_add(lexer, wanted);
    if (name == BK_NAME_NONE) return paint_fail(self, BK_LINE_WRONG);
    entering->embedded = BK_LANGUAGE_UNKNOWN | name;
    return true;
}

// One turn ---------------------------------------------------------------------------------------

// What a turn changed, to know whether the line goes on.
typedef struct turn {
    uint32_t at;
    uint32_t stack;
    uint32_t groups_left;
} turn;

static bool scan_act(painter *self, scan *now, const bk_action *action, token_answer *token,
    bk_line_state *entering) {
    BK_ASSERT(action->kind == BK_ACTION_TOKEN || action->kind == BK_ACTION_FULL);
    BK_ASSERT(entering->nested == BK_LEXER_NONE);
    *token = (token_answer){.type = action->token, .kind = action->token_kind};
    if (action->kind == BK_ACTION_TOKEN) return true;
    if (token->kind == BK_TOKEN_LATE && !token_replace(self, now, action, token)) return false;
    if (!scan_embed(self, now, action, entering)) return false;
    now->at -= action->go_back < now->at ? action->go_back : now->at;
    while (now->at > 0 && now->at < now->size && bk_utf8_is_tail(now->text[now->at])) now->at -= 1;
    return scan_move(self, now, action);
}

// Takes what matched, with its colour. False if the line ends here for an error.
static bool scan_take(
    painter *self, scan *now, const frame *piece, const turn *before, const token_answer *token) {
    uint32_t type = token->type;
    BK_ASSERT(token->kind != BK_TOKEN_REMATCH);
    BK_ASSERT(before->at <= now->size);
    if (token->kind == BK_TOKEN_BRACKETS && !token_bracket(self, now, token->type, &type)) {
        return false;
    }
    if (before->at < now->size_plain) {
        paint_token(self, piece->start + before->at, type, piece->language);
    }
    return true;
}

// `*is_entering` if another language starts, and then the piece goes on from there.
static bool scan_turn(painter *self, scan *now, frame *piece, bool *is_entering) {
    const turn before = {.at = now->at, .stack = now->stack, .groups_left = now->groups_left};
    const bk_action *action = NULL;
    const bk_action plain = {.kind = BK_ACTION_TOKEN, .token = now->language->plain};
    bk_line_state entering = {.embedded = BK_LEXER_NONE, .nested = BK_LEXER_NONE};
    token_answer token;
    *is_entering = false;
    if (!scan_next(self, now, &action)) return false;
    if (action == NULL) action = &plain;
    if (action->kind == BK_ACTION_GROUPS) return scan_open_groups(self, now, action);
    if (!scan_act(self, now, action, &token, &entering)) return false;
    uint32_t matched = now->match.whole.size;
    const bool is_rematch = token.kind == BK_TOKEN_REMATCH;
    if (is_rematch) {
        BK_ASSERT(now->at >= matched || action->go_back > 0);
        now->at -= matched < now->at ? matched : now->at;
        matched = 0;
    }
    const bool has_embedded = entering.embedded != BK_LEXER_NONE;
    if (!is_rematch || !has_embedded) {
        if (matched == 0) {
            // Taking nothing is fine only if something else changed.
            const bool is_moving = now->size == 0 || now->stack != before.stack ||
                                   now->groups_left != before.groups_left;
            return is_moving || paint_fail(self, BK_LINE_WRONG);
        }
        if (!scan_take(self, now, piece, &before, &token)) return false;
    }
    if (!has_embedded) return true;
    BK_ASSERT(now->stack != BK_LEXER_NONE);
    entering.stack = now->stack;
    const uint32_t state = bk_lexer_line(self->lexer, &entering);
    if (state == BK_LEXER_NONE) return paint_fail(self, BK_LINE_WRONG);
    piece->state = state;
    piece->start += now->at < now->size_plain ? now->at : now->size_plain;
    *is_entering = true;
    return true;
}

// The rules of the language of the piece, up to its end or up to where another language starts.
static bool frame_scan(painter *self, frame *piece) {
    scan now = scan_open(self, piece);
    const bool has_places = self->places != NULL && !self->is_apart;
    const bool is_walk = self->walk != NULL && !self->is_apart;
    if (has_places) scan_take_place(self, &now);
    if (is_walk) scan_walk_start(self, &now);
    BK_ASSERT(piece->start <= piece->end);
    BK_ASSERT(self->lexer->stacks[now.stack].language == piece->language);
    while (now.is_forced || now.at < now.size) {
        bool is_entering = false;
        if (!scan_turn(self, &now, piece, &is_entering)) return false;
        if (self->is_known) return true;
        if (!is_entering) {
            if (is_walk) self->is_known = scan_walk_leave(self, &now);
            if (self->is_known) return true;
            if (!has_places) continue;
            scan_leave_place(self, &now);
            // Nothing that comes later is before the column, so the token there has its type.
            self->is_known = now.at > self->column;
            if (self->is_known) return true;
            continue;
        }
        if (now.at < now.size) return true;
        self->result = piece->state;
        self->frames_count -= 1;
        return true;
    }
    const bk_line_state state = {
        .stack = now.stack, .embedded = now.embedded, .nested = now.nested};
    return frame_end(self, &state);
}

static bool painter_run(painter *self) {
    while (self->frames_count > 0 && !self->is_known) {
        BK_ASSERT(self->frames_count <= FRAMES_MAX);
        BK_ASSERT(self->colours->outcome == BK_LINE_GOOD);
        const uint32_t count = self->frames_count;
        frame *piece = &self->frames[count - 1U];
        bool is_own = true;
        if (piece->is_waiting) {
            if (!frame_go_on(self, piece)) return false;
        } else {
            if (!frame_enter(self, piece, &is_own)) return false;
        }
        if (is_own && self->frames_count == count && !frame_scan(self, piece)) return false;
    }
    return true;
}

static bool line_is_long(const bk_line_text *line, uint32_t units_max) {
    BK_ASSERT(line->text != NULL || line->size_bytes == 0);
    if (line->size_bytes < units_max) return false;
    if (line->size_bytes > BK_LINE_BYTES_MAX) return true;
    const bk_utf8_counts counts = bk_utf8_count(line->text, line->size_bytes);
    BK_ASSERT(counts.units <= line->size_bytes);
    return counts.units >= units_max;
}

// The whole line, or up to what is asked.
static void painter_line(painter *self, uint32_t language, uint32_t state) {
    bk_lexer *lexer = self->lexer;
    bk_line_colours *colours = self->colours;
    const bk_line_text *line = self->line;
    BK_ASSERT(state < lexer->lines_table.count_top);
    BK_ASSERT(self->frames_count == 0);
    // An empty line may come without a text, and adding to NULL is not defined, not even zero.
    const bk_line_text empty = {.text = lexer->line, .has_newline = line->has_newline};
    if (line->text == NULL) self->line = &empty;
    self->result = BK_LEXER_NONE;
    self->last_type = BK_NAME_NONE;
    colours->tokens_count = 0;
    colours->is_cut = false;
    colours->outcome = line_is_long(line, lexer->limits.line_units) ? BK_LINE_TOO_LONG
                                                                    : BK_LINE_GOOD;
    colours->state = state;
    lexer->room.steps_left = lexer->limits.steps_per_line;
    if (colours->outcome == BK_LINE_GOOD) {
        const frame whole = {.language = language,
            .state = state,
            .end = line->size_bytes,
            .has_newline = line->has_newline};
        if (frame_push(self, whole) && painter_run(self) && !self->is_known) {
            BK_ASSERT(self->result != BK_LEXER_NONE);
            colours->state = self->result;
        }
    }
    self->line = line;
    lexer->was_full = colours->outcome == BK_LINE_FULL;
}

void bk_lexer_colour(bk_lexer *lexer, uint32_t language, uint32_t state, const bk_line_text *line,
    bk_line_colours *colours) {
    painter self = {.lexer = lexer, .line = line, .colours = colours};
    BK_ASSERT(colours->tokens_max > 0);
    painter_line(&self, language, state);
    BK_ASSERT(colours->tokens_count <= colours->tokens_max);
    if (colours->outcome == BK_LINE_GOOD) return;
    const bk_name nothing = {.text = NULL, .size = 0};
    colours->tokens[0] = (blk_token){
        .start = 0, .type = bk_lexer_name_find(lexer, nothing), .language = language};
    colours->tokens_count = 1;
    colours->is_cut = false; // The ones that did not fit are not of this line any more.
}

void bk_lexer_places_open(bk_lexer_places *places, uint32_t size_bytes) {
    BK_ASSERT(places != NULL);
    BK_ASSERT(size_bytes <= BK_LINE_BYTES_MAX);
    *places = (bk_lexer_places){.part_bytes = 1U + (size_bytes / BK_LEXER_PLACES)};
}

bk_line_outcome bk_lexer_type_at(bk_lexer *lexer, uint32_t state, const bk_line_text *line,
    uint32_t column, bk_lexer_places *places, uint32_t *type) {
    bk_line_colours colours = {.tokens = NULL};
    painter self = {.lexer = lexer,
        .line = line,
        .colours = &colours,
        .places = places,
        .column = column,
        .type = BK_NAME_NONE};
    BK_ASSERT(column < line->size_bytes);
    BK_ASSERT(places->part_bytes > 0);
    const uint32_t stack = lexer->lines[state].stack;
    painter_line(&self, lexer->stacks[stack].language, state);
    *type = colours.outcome == BK_LINE_GOOD ? self.type : BK_NAME_NONE;
    return colours.outcome;
}

void bk_lexer_walk_line(bk_lexer *lexer, uint32_t state, const bk_line_text *line,
    bk_lexer_walk *walk, bk_line_colours *colours) {
    painter self = {.lexer = lexer, .line = line, .colours = colours, .walk = walk};
    BK_ASSERT(walk->places_max > 0);
    BK_ASSERT(colours->tokens_max > 0);
    walk->count = 0;
    const uint32_t stack = lexer->lines[state].stack;
    painter_line(&self, lexer->stacks[stack].language, state);
}
