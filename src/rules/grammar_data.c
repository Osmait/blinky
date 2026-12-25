#include "rules/grammar_data.h"
#include "base/app_structs.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HEAD_NUMBERS ((uint32_t)(sizeof(bk_grammar_head) / sizeof(uint32_t)))

static const uint8_t table_widths[BK_GRAMMAR_TABLES] = {3, 4, 9, 4, 2, 3, 1, 1, 2, 5, 6, 2};
_Static_assert(sizeof(bk_state) == 3U * sizeof(uint32_t), "a state is three numbers");
_Static_assert(sizeof(bk_rule) == 4U * sizeof(uint32_t), "a rule is four");
_Static_assert(sizeof(bk_action) == 9U * sizeof(uint32_t), "an action is nine");
_Static_assert(sizeof(bk_guard) == 4U * sizeof(uint32_t), "a guard is four");
_Static_assert(sizeof(bk_words) == 2U * sizeof(uint32_t), "a list of words is two");
_Static_assert(sizeof(bk_bracket) == 3U * sizeof(uint32_t), "a bracket is three");
_Static_assert(sizeof(bk_own_pattern) == 2U * sizeof(uint32_t), "a pattern is two");
_Static_assert(sizeof(bk_pair) == 5U * sizeof(uint32_t), "a pair is five");
_Static_assert(sizeof(bk_enter_rule) == 6U * sizeof(uint32_t), "a rule of Enter is six");
_Static_assert(sizeof(bk_file) == 2U * sizeof(uint32_t), "a name of a file is two");

uint32_t bk_grammar_width(bk_grammar_table table) {
    BK_ASSERT(table < BK_GRAMMAR_TABLES);
    BK_ASSERT(table_widths[table] > 0);
    return table_widths[table];
}

bk_name bk_grammar_text(const bk_grammar_data *data, uint32_t string) {
    BK_ASSERT(string < data->head.strings_count);
    BK_ASSERT(data->starts[string] <= data->grammar.text_bytes);
    return (bk_name){
        .text = &data->grammar.text[data->starts[string]], .size = data->sizes[string]};
}

static bool range_is_good(uint32_t first, uint32_t count, uint32_t total) {
    BK_ASSERT(total != BK_INDEX_NONE);
    return first <= total && count <= total - first;
}

static bool action_is_good(const bk_grammar_data *data, const bk_action *action) {
    const uint32_t strings = data->head.strings_count;
    const uint32_t lists = data->head.counts[BK_TABLE_LISTS];
    BK_ASSERT(action != NULL);
    BK_ASSERT(strings <= BK_GRAMMAR_STRINGS_MAX);
    if (action->kind == BK_ACTION_GROUPS) {
        return action->token < BK_PATTERN_GROUPS_MAX &&
               range_is_good(action->token_kind, action->token, lists);
    }
    if (action->kind == BK_ACTION_CASES) {
        return range_is_good(
                   action->token_kind, action->token, data->head.counts[BK_TABLE_GUARDS]) &&
               action->next_kind < data->head.counts[BK_TABLE_ACTIONS];
    }
    return action->kind <= BK_ACTION_FULL && action->token_kind <= BK_TOKEN_LATE &&
           action->token < strings && action->next_kind <= BK_NEXT_SWITCH_LATE &&
           action->next < strings && action->embedded_kind <= BK_NEXT_LATE &&
           action->embedded < strings;
}

static bool rules_are_good(const bk_grammar_data *data) {
    const uint32_t strings = data->head.strings_count;
    const uint32_t *counts = data->head.counts;
    const bk_state *states = (const bk_state *)(const void *)data->tables[BK_TABLE_STATES];
    const bk_rule *rules = (const bk_rule *)(const void *)data->tables[BK_TABLE_RULES];
    const bk_action *actions = (const bk_action *)(const void *)data->tables[BK_TABLE_ACTIONS];
    const bk_guard *guards = (const bk_guard *)(const void *)data->tables[BK_TABLE_GUARDS];
    BK_ASSERT(counts[BK_TABLE_RULES] <= BK_GRAMMAR_RULES_MAX);
    BK_ASSERT(states != NULL);
    uint32_t state_rules = 0;
    bool has_start = false;
    for (uint32_t index = 0; index < counts[BK_TABLE_STATES]; index += 1) {
        const bk_state *state = &states[index];
        if (state->name >= strings) return false;
        if (!range_is_good(state->rules_first, state->rules_count, counts[BK_TABLE_RULES])) {
            return false;
        }
        if (state->rules_count > BK_GRAMMAR_STATE_RULES_MAX - state_rules) return false;
        state_rules += state->rules_count;
        has_start = has_start || state->name == data->head.start;
    }
    if (!has_start) return false;
    for (uint32_t index = 0; index < counts[BK_TABLE_RULES]; index += 1) {
        const bk_rule *rule = &rules[index];
        if (rule->source >= strings || rule->inside >= strings) return false;
        if (rule->action >= counts[BK_TABLE_ACTIONS]) return false;
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_ACTIONS]; index += 1) {
        if (!action_is_good(data, &actions[index])) return false;
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_GUARDS]; index += 1) {
        const bk_guard *guard = &guards[index];
        const uint32_t op = guard->op & BK_GUARD_OP_MASK;
        const bool is_words = op == BK_GUARD_WORDS || op == BK_GUARD_NOT_WORDS;
        if (guard->value >= (is_words ? counts[BK_TABLE_WORDS] : strings)) return false;
        if (guard->action >= counts[BK_TABLE_ACTIONS]) return false;
        if (guard->op >= 2U * BK_GUARD_LATE) return false;
        const bool is_whole = guard->looked == BK_INDEX_NONE;
        if (!is_whole && guard->looked >= 2U * BK_GUARD_STATE_PART) return false;
    }
    return true;
}

static bool lists_are_good(const bk_grammar_data *data) {
    const uint32_t strings = data->head.strings_count;
    const uint32_t *counts = data->head.counts;
    const bk_words *words = (const bk_words *)(const void *)data->tables[BK_TABLE_WORDS];
    const bk_bracket *brackets = (const bk_bracket *)(const void *)data->tables[BK_TABLE_BRACKETS];
    BK_ASSERT(words != NULL);
    BK_ASSERT(brackets != NULL);
    for (uint32_t index = 0; index < counts[BK_TABLE_WORDS]; index += 1) {
        if (!range_is_good(words[index].first, words[index].count, counts[BK_TABLE_LISTS])) {
            return false;
        }
        for (uint32_t word = 0; word < words[index].count; word += 1) {
            if (data->tables[BK_TABLE_LISTS][words[index].first + word] >= strings) return false;
        }
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_BRACKETS]; index += 1) {
        const bk_bracket *bracket = &brackets[index];
        if (bracket->open >= strings || bracket->close >= strings) return false;
        if (bracket->token >= strings) return false;
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_ALIASES]; index += 1) {
        if (data->tables[BK_TABLE_ALIASES][index] >= strings) return false;
    }
    return true;
}

// Whether a list of words has a part of this one. The words are sorted in their place.
static bool list_has_words(const bk_grammar_data *data, uint32_t first, uint32_t count) {
    const bk_words *words = (const bk_words *)(const void *)data->tables[BK_TABLE_WORDS];
    BK_ASSERT(words != NULL);
    BK_ASSERT(range_is_good(first, count, data->head.counts[BK_TABLE_LISTS]));
    for (uint32_t index = 0; index < data->head.counts[BK_TABLE_WORDS]; index += 1) {
        const bk_words *each = &words[index];
        if (each->count == 0 || count == 0) continue;
        if (each->first < first + count && first < each->first + each->count) return true;
    }
    return false;
}

// The lists of actions have indexes of actions, and the other ones have texts.
static bool groups_are_good(const bk_grammar_data *data) {
    const bk_action *actions = (const bk_action *)(const void *)data->tables[BK_TABLE_ACTIONS];
    BK_ASSERT(actions != NULL);
    BK_ASSERT(data->tables[BK_TABLE_LISTS] != NULL);
    for (uint32_t index = 0; index < data->head.counts[BK_TABLE_ACTIONS]; index += 1) {
        const bk_action *action = &actions[index];
        if (action->kind != BK_ACTION_GROUPS) continue;
        if (list_has_words(data, action->token_kind, action->token)) return false;
        for (uint32_t group = 0; group < action->token; group += 1) {
            const uint32_t each = data->tables[BK_TABLE_LISTS][action->token_kind + group];
            if (each >= data->head.counts[BK_TABLE_ACTIONS]) return false;
        }
    }
    return true;
}

static bool own_head_is_good(const bk_grammar_data *data) {
    const bk_own_rules *own = &data->head.own;
    const uint32_t strings = data->head.strings_count;
    const uint32_t patterns[] = {own->word, own->indent_more, own->indent_less, own->indent_next,
        own->indent_never, own->fold_open, own->fold_close, own->first_line};
    const uint32_t texts[] = {
        own->comment, own->comment_open, own->comment_close, own->close_before};
    BK_ASSERT(strings <= BK_GRAMMAR_STRINGS_MAX);
    BK_ASSERT(data->grammar.numbers != NULL);
    for (uint32_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index += 1) {
        if (patterns[index] > data->head.counts[BK_TABLE_OWN_PATTERNS]) return false;
    }
    for (uint32_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index += 1) {
        if (texts[index] >= strings) return false;
    }
    // Folding looks for both marks of a region.
    if ((own->fold_open == 0) != (own->fold_close == 0)) return false;
    return own->word > 0;
}

static bool own_rules_are_good(const bk_grammar_data *data) {
    const uint32_t strings = data->head.strings_count;
    const uint32_t *counts = data->head.counts;
    const uint32_t total = counts[BK_TABLE_OWN_PATTERNS];
    const uint32_t *const *tables = data->tables;
    const bk_own_pattern *patterns = (const bk_own_pattern *)(const void *)
        tables[BK_TABLE_OWN_PATTERNS];
    const bk_pair *pairs = (const bk_pair *)(const void *)tables[BK_TABLE_PAIRS];
    const bk_enter_rule *enters = (const bk_enter_rule *)(const void *)tables[BK_TABLE_ENTERS];
    const bk_file *files = (const bk_file *)(const void *)tables[BK_TABLE_FILES];
    BK_ASSERT(patterns != NULL);
    BK_ASSERT(files != NULL);
    for (uint32_t index = 0; index < total; index += 1) {
        if (patterns[index].source >= strings) return false;
        if (patterns[index].flags >= 2U * BK_PATTERN_DOT_ALL) return false;
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_PAIRS]; index += 1) {
        const bk_pair *pair = &pairs[index];
        if (pair->kind > BK_PAIR_SURROUNDING || pair->before > total) return false;
        if (pair->open >= strings || pair->close >= strings) return false;
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_ENTERS]; index += 1) {
        const bk_enter_rule *rule = &enters[index];
        if (rule->before > total || rule->after > total || rule->previous > total) return false;
        if (rule->action > BK_INDENT_LESS || rule->append >= strings) return false;
    }
    for (uint32_t index = 0; index < counts[BK_TABLE_FILES]; index += 1) {
        if (files[index].kind > BK_FILE_NAME || files[index].text >= strings) return false;
    }
    return own_head_is_good(data);
}

// Looks at every number that says where something is.
static bool tables_are_good(const bk_grammar_data *data) {
    BK_ASSERT(data->grammar.numbers != NULL);
    BK_ASSERT(data->head.version == BK_GRAMMAR_VERSION);
    return rules_are_good(data) && lists_are_good(data) && groups_are_good(data) &&
           own_rules_are_good(data);
}

bk_result bk_grammar_open(bk_grammar_data *data, const blk_grammar *grammar) {
    BK_ASSERT(grammar != NULL);
    BK_ASSERT(data->starts != NULL);
    blk_grammar *own = &data->grammar;
    const blk_result known = bk_app_grammar_read(own, grammar);
    if (known != BLK_OK) return known == BLK_UNSUPPORTED ? BK_UNSUPPORTED : BK_INVALID;
    if (own->numbers_count < HEAD_NUMBERS) return BK_INVALID;
    bk_memory_copy(&data->head, own->numbers, sizeof(data->head));
    const bk_grammar_head *head = &data->head;
    if (head->version != BK_GRAMMAR_VERSION) return BK_UNSUPPORTED;
    if (head->strings_count > BK_GRAMMAR_STRINGS_MAX) return BK_INVALID;
    if (head->counts[BK_TABLE_STATES] == 0 || head->counts[BK_TABLE_RULES] > BK_GRAMMAR_RULES_MAX)
        return BK_INVALID;
    if (head->counts[BK_TABLE_STATES] > BK_GRAMMAR_STATES_MAX) return BK_INVALID;
    uint64_t at = (uint64_t)HEAD_NUMBERS + head->strings_count;
    for (uint32_t table = 0; table < BK_GRAMMAR_TABLES; table += 1) {
        if (at > own->numbers_count) return BK_INVALID;
        data->tables[table] = &own->numbers[at];
        at += (uint64_t)head->counts[table] * table_widths[table];
    }
    if (at != own->numbers_count) return BK_INVALID;
    uint64_t start = 0;
    for (uint32_t index = 0; index < head->strings_count; index += 1) {
        data->starts[index] = (uint32_t)start;
        data->sizes[index] = own->numbers[HEAD_NUMBERS + index];
        start += data->sizes[index];
        if (start > own->text_bytes) return BK_INVALID;
    }
    if (start != own->text_bytes) return BK_INVALID;
    BK_ASSERT(at >= HEAD_NUMBERS);
    if (head->name >= head->strings_count || head->postfix >= head->strings_count)
        return BK_INVALID;
    if (head->start >= head->strings_count || head->plain >= head->strings_count) return BK_INVALID;
    if (head->flags >= 2U * BK_LANGUAGE_UNICODE) return BK_UNSUPPORTED;
    return tables_are_good(data) ? BK_OK : BK_INVALID;
}
