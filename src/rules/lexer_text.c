#include "rules/lexer_text.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCRATCH_BYTES BK_LINE_BYTES_MAX
#define CASES_DEPTH_MAX 16U

bk_name bk_lexer_group(const bk_lexer_match *match, uint32_t group) {
    BK_ASSERT(match->groups <= BK_PATTERN_GROUPS_MAX);
    if (group >= match->groups) return (bk_name){.text = match->text, .size = 0};
    const uint32_t place = 2U * group;
    const uint32_t start = match->places[place];
    const uint32_t end = match->places[place + 1U];
    if (start == BK_PLACE_NONE) return (bk_name){.text = match->text, .size = 0};
    BK_ASSERT(end <= match->text_bytes);
    return (bk_name){.text = &match->text[start], .size = end - start};
}

// What a group is inside another text. One that did not take part has a name, as in JavaScript.
static bk_name group_written(const bk_lexer_match *match, uint32_t group) {
    static const char missing[] = "undefined";
    BK_ASSERT(match->groups > 0);
    BK_ASSERT(group < 100);
    const uint32_t place = 2U * group;
    if (group < match->groups && match->places[place] == BK_PLACE_NONE) {
        return (bk_name){.text = (const uint8_t *)missing, .size = sizeof(missing) - 1U};
    }
    return bk_lexer_group(match, group);
}

// The parts of `a.b.c`: the first one is `a`, and zero is all of it. Without that part, nothing.
static bk_name state_part(bk_name state, uint32_t number) {
    BK_ASSERT(number < 100);
    if (number == 0) return state;
    uint32_t start = 0;
    uint32_t part = 1;
    for (uint32_t at = 0; at <= state.size; at += 1) {
        if (at < state.size && state.text[at] != '.') continue;
        if (part == number) return (bk_name){.text = &state.text[start], .size = at - start};
        part += 1;
        start = at + 1U;
    }
    BK_ASSERT(part > 1);
    return (bk_name){.text = state.text, .size = 0};
}

// Replacing --------------------------------------------------------------------------------------

typedef struct writer {
    uint8_t *to;
    uint32_t size;
    bool is_full;
} writer;

static void write_byte(writer *self, uint8_t byte) {
    BK_ASSERT(self->to != NULL);
    BK_ASSERT(self->size <= SCRATCH_BYTES);
    if (self->size == SCRATCH_BYTES) {
        self->is_full = true;
        return;
    }
    self->to[self->size] = byte;
    self->size += 1;
}

static uint8_t byte_small(uint8_t byte) {
    return byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte | 0x20U) : byte;
}

// Something that took the place of a `$`. In a pattern, what could be an operator is escaped.
static void write_part(writer *self, bk_name part, bool is_small, bool is_pattern) {
    static const char operators[] = "\\{}*+?|^$.[]()";
    BK_ASSERT(part.text != NULL || part.size == 0);
    for (uint32_t index = 0; index < part.size; index += 1) {
        const uint8_t byte = is_small ? byte_small(part.text[index]) : part.text[index];
        for (uint32_t op = 0; is_pattern && op + 1U < sizeof(operators); op += 1) {
            if ((uint8_t)operators[op] == byte) write_byte(self, '\\');
        }
        write_byte(self, byte);
    }
    BK_ASSERT(self->size <= SCRATCH_BYTES);
}

// Up to two digits. Answers how many there were.
static uint32_t number_read(bk_name from, uint32_t at, uint32_t *number) {
    uint32_t count = 0;
    BK_ASSERT(at <= from.size);
    *number = 0;
    while (count < 2 && at + count < from.size) {
        const uint8_t digit = from.text[at + count];
        if (digit < '0' || digit > '9') break;
        *number = (*number * 10U) + digit - '0';
        count += 1;
    }
    BK_ASSERT(*number < 100);
    return count;
}

typedef struct replacing {
    const bk_lexer_match *match; // NULL in the pattern of a rule, which only knows the state.
    bk_name state;
    bool is_small;
} replacing;

// `$n` is a group, `$Sn` a part of the state, `$#` all that matched, and `$$` one of them. Answers
// how many bytes of the text that was.
static uint32_t write_dollar(writer *self, const replacing *about, bk_name from, uint32_t at) {
    const uint8_t next = at + 1U < from.size ? from.text[at + 1U] : 0;
    const bool is_state = next == 's' || next == 'S';
    const bool is_rule = about->match == NULL;
    uint32_t number = 0;
    BK_ASSERT(from.text[at] == '$');
    BK_ASSERT(at < from.size);
    const uint32_t digits = number_read(from, is_state ? at + 2U : at + 1U, &number);
    if (is_state && digits > 0) {
        write_part(self, state_part(about->state, number), about->is_small, is_rule);
        return 2U + digits;
    }
    if (!is_rule && digits > 0) {
        write_part(self, group_written(about->match, number), about->is_small, false);
        return 1U + digits;
    }
    if (!is_rule && next == '#') {
        write_part(self, about->match->whole, about->is_small, false);
        return 2;
    }
    write_byte(self, '$');
    return !is_rule && next == '$' ? 2 : 1;
}

static void write_replaced(writer *self, const replacing *about, bk_name from) {
    BK_ASSERT(self->to != NULL);
    BK_ASSERT(from.text != NULL || from.size == 0);
    uint32_t at = 0;
    while (at < from.size && !self->is_full) {
        if (from.text[at] == '$') {
            at += write_dollar(self, about, from, at);
        } else {
            write_byte(self, from.text[at]);
            at += 1;
        }
    }
}

static bool language_is_small(const bk_lexer *lexer, uint32_t language) {
    BK_ASSERT(language < lexer->languages->count);
    BK_ASSERT(lexer->languages->languages != NULL);
    return (lexer->languages->languages[language].flags & BK_LANGUAGE_IGNORES_CASE) != 0;
}

static replacing replacing_open(const bk_lexer *lexer, const bk_lexer_match *match) {
    BK_ASSERT(match != NULL);
    BK_ASSERT(match->state_name != BK_NAME_NONE);
    return (replacing){.match = match,
        .state = bk_lexer_name(lexer, match->state_name),
        .is_small = language_is_small(lexer, match->language)};
}

bool bk_lexer_replace(
    bk_lexer *lexer, const bk_lexer_match *match, uint32_t name, bk_name *replaced) {
    const replacing about = replacing_open(lexer, match);
    writer to = {.to = lexer->scratch};
    BK_ASSERT(replaced != NULL);
    write_replaced(&to, &about, bk_lexer_name(lexer, name));
    *replaced = (bk_name){.text = lexer->scratch, .size = to.size};
    BK_ASSERT(to.size <= SCRATCH_BYTES);
    return !to.is_full;
}

// Late patterns ----------------------------------------------------------------------------------

// The place of the pattern that nobody used for longest.
static bk_late_pattern *late_take(bk_lexer *lexer) {
    bk_late_pattern *oldest = &lexer->late[0];
    BK_ASSERT(oldest->memory != NULL);
    for (uint32_t index = 1; index < BK_LEXER_LATE_MAX; index += 1) {
        if (lexer->late[index].used < oldest->used) oldest = &lexer->late[index];
    }
    BK_ASSERT(oldest->used <= lexer->late_clock);
    oldest->used = 0;
    return oldest;
}

// Compiles what is in the scratch.
static const bk_pattern *late_compile(
    bk_lexer *lexer, bk_late_pattern *late, uint32_t language, uint32_t source_bytes) {
    const uint32_t flags = lexer->languages->languages[language].flags;
    const uint32_t pattern_flags = ((flags & BK_LANGUAGE_IGNORES_CASE) != 0
                                           ? BK_PATTERN_IGNORES_CASE
                                           : 0U) |
                                   ((flags & BK_LANGUAGE_UNICODE) != 0 ? BK_PATTERN_UNICODE : 0U);
    bk_pattern made;
    BK_ASSERT(late->used == 0);
    BK_ASSERT(source_bytes <= SCRATCH_BYTES);
    const bk_pattern_error error = bk_pattern_compile(
        &lexer->shop, lexer->scratch, source_bytes, pattern_flags, &made);
    if (error != BK_PATTERN_GOOD) return NULL;
    bk_arena measure = bk_arena_measure();
    (void)bk_pattern_copy(&measure, &made);
    if (measure.used_bytes > BK_LEXER_LATE_BYTES) return NULL;
    bk_memory_allow(late->memory, BK_LEXER_LATE_BYTES);
    bk_arena arena = bk_arena_open(late->memory, BK_LEXER_LATE_BYTES);
    late->pattern = bk_pattern_copy(&arena, &made);
    lexer->late_clock += 1;
    late->used = lexer->late_clock;
    return &late->pattern;
}

const bk_pattern *bk_lexer_late_rule(
    bk_lexer *lexer, uint32_t language, uint32_t rule, bool is_inside, uint32_t state_name) {
    const bk_rule *about = &lexer->languages->languages[language].rules[rule];
    BK_ASSERT(language < lexer->languages->count);
    BK_ASSERT((about->flags & BK_RULE_LATE) != 0);
    BK_ASSERT(rule < lexer->languages->languages[language].rules_count);
    for (uint32_t index = 0; index < BK_LEXER_LATE_MAX; index += 1) {
        bk_late_pattern *late = &lexer->late[index];
        if (late->used == 0 || late->rule != rule || late->language != language) continue;
        if (late->state_name != state_name || late->is_inside != is_inside) continue;
        lexer->late_clock += 1;
        late->used = lexer->late_clock;
        return &late->pattern;
    }
    const replacing replaced = {
        .state = bk_lexer_name(lexer, state_name), .is_small = language_is_small(lexer, language)};
    writer to = {.to = lexer->scratch};
    write_replaced(&to, &replaced, bk_lexer_name(lexer, is_inside ? about->inside : about->source));
    if (to.is_full) return NULL;
    bk_late_pattern *late = late_take(lexer);
    late->language = language;
    late->rule = rule;
    late->is_inside = is_inside;
    late->state_name = state_name;
    return late_compile(lexer, late, language, to.size);
}

// A guard says more than the state, so its pattern is made each time.
static const bk_pattern *late_guard(
    bk_lexer *lexer, const bk_lexer_match *match, const bk_guard *guard) {
    const replacing about = replacing_open(lexer, match);
    writer to = {.to = lexer->scratch};
    BK_ASSERT((guard->op & BK_GUARD_LATE) != 0);
    write_byte(&to, '^');
    write_replaced(&to, &about, bk_lexer_name(lexer, guard->value));
    write_byte(&to, '$');
    if (to.is_full) return NULL;
    bk_late_pattern *late = late_take(lexer);
    late->rule = BK_INDEX_NONE;
    BK_ASSERT(to.size >= 2);
    return late_compile(lexer, late, match->language, to.size);
}

// Guards -----------------------------------------------------------------------------------------

static bk_name guard_looked(
    const bk_lexer *lexer, const bk_lexer_match *match, const bk_guard *guard) {
    BK_ASSERT(match->groups > 0);
    BK_ASSERT(guard->op != BK_GUARD_ALWAYS);
    if (guard->looked == BK_INDEX_NONE) return match->whole;
    if (guard->looked < BK_GUARD_STATE_PART) return bk_lexer_group(match, guard->looked);
    return state_part(bk_lexer_name(lexer, match->state_name), guard->looked - BK_GUARD_STATE_PART);
}

static bool guard_has_word(
    bk_lexer *lexer, const bk_lexer_match *match, const bk_guard *guard, bk_name looked) {
    const bk_language *language = &lexer->languages->languages[match->language];
    BK_ASSERT(looked.size <= BK_LINE_BYTES_MAX);
    BK_ASSERT(language->words_count > 0);
    if (language_is_small(lexer, match->language)) {
        for (uint32_t index = 0; index < looked.size; index += 1) {
            lexer->small[index] = byte_small(looked.text[index]);
        }
        looked.text = lexer->small;
    }
    const uint32_t name = bk_names_find(&lexer->languages->names, looked);
    return name != BK_NAME_NONE && bk_language_has_word(language, guard->value, name);
}

typedef enum guard_answer {
    GUARD_NO,
    GUARD_YES,
    GUARD_GAVE_UP,
} guard_answer;

static guard_answer guard_match(
    bk_lexer *lexer, const bk_lexer_match *match, const bk_guard *guard, bk_name looked) {
    const bk_language *language = &lexer->languages->languages[match->language];
    BK_ASSERT(guard >= language->guards);
    const uint32_t index = (uint32_t)(guard - language->guards);
    BK_ASSERT(index < language->guards_count);
    const bk_pattern *pattern = (guard->op & BK_GUARD_LATE) != 0
                                    ? late_guard(lexer, match, guard)
                                    : &language->patterns_guards[index];
    if (pattern == NULL) return GUARD_GAVE_UP;
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern_text text = {
        .text = looked.text, .size_bytes = looked.size, .is_anchored = true};
    const bk_match_result result = bk_pattern_match(pattern, &lexer->room, &text, places);
    if (result == BK_MATCH_GAVE_UP) return GUARD_GAVE_UP;
    return result == BK_MATCH_FOUND ? GUARD_YES : GUARD_NO;
}

static guard_answer guard_ask(bk_lexer *lexer, const bk_lexer_match *match, const bk_guard *guard) {
    const uint32_t op = guard->op & BK_GUARD_OP_MASK;
    BK_ASSERT(guard->op < 2U * BK_GUARD_LATE);
    if (op == BK_GUARD_ALWAYS) return GUARD_YES;
    if (op == BK_GUARD_AT_END) return match->is_end ? GUARD_YES : GUARD_NO;
    const bk_name looked = guard_looked(lexer, match, guard);
    guard_answer answer = GUARD_NO;
    if (op == BK_GUARD_EQUAL || op == BK_GUARD_NOT_EQUAL) {
        bk_name value = bk_lexer_name(lexer, guard->value);
        if ((guard->op & BK_GUARD_LATE) != 0 &&
            !bk_lexer_replace(lexer, match, guard->value, &value)) {
            return GUARD_GAVE_UP;
        }
        const bool is_same = looked.size == value.size &&
                             bk_memory_is_equal(looked.text, value.text, value.size);
        answer = is_same ? GUARD_YES : GUARD_NO;
    } else if (op == BK_GUARD_WORDS || op == BK_GUARD_NOT_WORDS) {
        answer = guard_has_word(lexer, match, guard, looked) ? GUARD_YES : GUARD_NO;
    } else {
        answer = guard_match(lexer, match, guard, looked);
    }
    const bool is_not = op % 2U == 1;
    BK_ASSERT(op >= BK_GUARD_EQUAL);
    if (answer == GUARD_GAVE_UP || !is_not) return answer;
    return answer == GUARD_YES ? GUARD_NO : GUARD_YES;
}

const bk_action *bk_lexer_decide(
    bk_lexer *lexer, const bk_lexer_match *match, const bk_action *action) {
    const bk_language *language = &lexer->languages->languages[match->language];
    BK_ASSERT(match->language < lexer->languages->count);
    for (uint32_t depth = 0; depth < CASES_DEPTH_MAX; depth += 1) {
        BK_ASSERT(action->kind <= BK_ACTION_CASES);
        if (action->kind != BK_ACTION_CASES) return action;
        const bk_action *found = &language->actions[action->next_kind];
        for (uint32_t index = 0; index < action->token; index += 1) {
            const bk_guard *guard = &language->guards[action->token_kind + index];
            BK_ASSERT(action->token_kind + index < language->guards_count);
            const guard_answer answer = guard_ask(lexer, match, guard);
            if (answer == GUARD_GAVE_UP) return NULL;
            if (answer == GUARD_NO) continue;
            found = &language->actions[guard->action];
            break;
        }
        action = found;
    }
    return NULL;
}
