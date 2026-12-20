#include "rules/grammar.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GRAMMAR_VERSION 1U
#define STRINGS_MAX 16384U // Of one grammar.
#define RULES_MAX 8192U
#define TABLES 8U

// What the first numbers are.
typedef struct grammar_head {
    uint32_t version;
    uint32_t flags;
    uint32_t strings_count;
    uint32_t counts[TABLES];
    uint32_t name;
    uint32_t postfix;
    uint32_t start;
    uint32_t plain;
} grammar_head;

#define HEAD_NUMBERS ((uint32_t)(sizeof(grammar_head) / sizeof(uint32_t)))

typedef enum grammar_table {
    TABLE_STATES,
    TABLE_RULES,
    TABLE_ACTIONS,
    TABLE_GUARDS,
    TABLE_WORDS,
    TABLE_BRACKETS,
    TABLE_ALIASES,
    TABLE_LISTS,
} grammar_table;

static const uint32_t table_widths[TABLES] = {3, 4, 9, 4, 2, 3, 1, 1};
_Static_assert(sizeof(bk_state) == 3U * sizeof(uint32_t), "a state is three numbers");
_Static_assert(sizeof(bk_rule) == 4U * sizeof(uint32_t), "a rule is four");
_Static_assert(sizeof(bk_action) == 9U * sizeof(uint32_t), "an action is nine");
_Static_assert(sizeof(bk_guard) == 4U * sizeof(uint32_t), "a guard is four");
_Static_assert(sizeof(bk_words) == 2U * sizeof(uint32_t), "a list of words is two");
_Static_assert(sizeof(bk_bracket) == 3U * sizeof(uint32_t), "a bracket is three");

// The bytes where a rule may start.
typedef struct rule_first {
    uint64_t bytes[4];
    bool is_any;
} rule_first;

// Only while the languages are made.
typedef struct loader {
    bk_pattern_workshop shop;
    uint32_t *ids;    // For each text of the grammar, its number among all the languages.
    uint32_t *starts; // Where each one is in its text.
    uint32_t *sizes;
    rule_first *firsts;
    uint16_t *lists[2]; // Of one byte, and of the one before.
    bk_names *names;
    const blk_grammar *grammar;
    grammar_head head;
    const uint32_t *tables[TABLES];
    uint32_t choices_count;
    bool is_bad;
} loader;

static void loader_layout(loader *self, bk_arena *arena) {
    static const bk_pattern_limits limits = {.nodes_max = 16384,
        .ops_max = 32768,
        .sets_max = 2048,
        .ranges_max = 16384,
        .drafts_max = 4096};
    const uint64_t strings_bytes = (uint64_t)sizeof(uint32_t) * STRINGS_MAX;
    const uint64_t list_bytes = (uint64_t)sizeof(uint16_t) * (RULES_MAX + 1U);
    BK_ASSERT(self != NULL);
    BK_ASSERT(RULES_MAX < BK_CHOICE_END);
    self->shop = bk_pattern_workshop_create(arena, &limits);
    self->ids = bk_arena_take(arena, strings_bytes, alignof(uint32_t));
    self->starts = bk_arena_take(arena, strings_bytes, alignof(uint32_t));
    self->sizes = bk_arena_take(arena, strings_bytes, alignof(uint32_t));
    self->firsts = bk_arena_take(
        arena, (uint64_t)sizeof(rule_first) * RULES_MAX, alignof(rule_first));
    self->lists[0] = bk_arena_take(arena, list_bytes, alignof(uint16_t));
    self->lists[1] = bk_arena_take(arena, list_bytes, alignof(uint16_t));
}

// Looking at the data ----------------------------------------------------------------------------

static bool range_is_good(uint32_t first, uint32_t count, uint32_t total) {
    BK_ASSERT(total != BK_INDEX_NONE);
    return first <= total && count <= total - first;
}

static bool action_is_good(const loader *self, const bk_action *action) {
    const uint32_t strings = self->head.strings_count;
    const uint32_t lists = self->head.counts[TABLE_LISTS];
    BK_ASSERT(action != NULL);
    BK_ASSERT(strings <= STRINGS_MAX);
    if (action->kind == BK_ACTION_GROUPS) {
        return action->token < BK_PATTERN_GROUPS_MAX &&
               range_is_good(action->token_kind, action->token, lists);
    }
    if (action->kind == BK_ACTION_CASES) {
        return range_is_good(action->token_kind, action->token, self->head.counts[TABLE_GUARDS]) &&
               action->next_kind < self->head.counts[TABLE_ACTIONS];
    }
    return action->kind <= BK_ACTION_FULL && action->token_kind <= BK_TOKEN_LATE &&
           action->token < strings && action->next_kind <= BK_NEXT_SWITCH_LATE &&
           action->next < strings && action->embedded_kind <= BK_NEXT_LATE &&
           action->embedded < strings;
}

static bool rules_are_good(const loader *self) {
    const uint32_t strings = self->head.strings_count;
    const uint32_t *counts = self->head.counts;
    const bk_state *states = (const bk_state *)(const void *)self->tables[TABLE_STATES];
    const bk_rule *rules = (const bk_rule *)(const void *)self->tables[TABLE_RULES];
    const bk_action *actions = (const bk_action *)(const void *)self->tables[TABLE_ACTIONS];
    const bk_guard *guards = (const bk_guard *)(const void *)self->tables[TABLE_GUARDS];
    BK_ASSERT(counts[TABLE_RULES] <= RULES_MAX);
    BK_ASSERT(states != NULL);
    for (uint32_t index = 0; index < counts[TABLE_STATES]; index += 1) {
        const bk_state *state = &states[index];
        if (state->name >= strings) return false;
        if (!range_is_good(state->rules_first, state->rules_count, counts[TABLE_RULES])) {
            return false;
        }
    }
    for (uint32_t index = 0; index < counts[TABLE_RULES]; index += 1) {
        const bk_rule *rule = &rules[index];
        if (rule->source >= strings || rule->inside >= strings) return false;
        if (rule->action >= counts[TABLE_ACTIONS]) return false;
    }
    for (uint32_t index = 0; index < counts[TABLE_ACTIONS]; index += 1) {
        if (!action_is_good(self, &actions[index])) return false;
    }
    for (uint32_t index = 0; index < counts[TABLE_GUARDS]; index += 1) {
        const bk_guard *guard = &guards[index];
        const uint32_t op = guard->op & BK_GUARD_OP_MASK;
        const bool is_words = op == BK_GUARD_WORDS || op == BK_GUARD_NOT_WORDS;
        if (guard->value >= (is_words ? counts[TABLE_WORDS] : strings)) return false;
        if (guard->action >= counts[TABLE_ACTIONS]) return false;
        if (guard->op >= 2U * BK_GUARD_LATE) return false;
    }
    return true;
}

static bool lists_are_good(const loader *self) {
    const uint32_t strings = self->head.strings_count;
    const uint32_t *counts = self->head.counts;
    const bk_words *words = (const bk_words *)(const void *)self->tables[TABLE_WORDS];
    const bk_bracket *brackets = (const bk_bracket *)(const void *)self->tables[TABLE_BRACKETS];
    BK_ASSERT(words != NULL);
    BK_ASSERT(brackets != NULL);
    for (uint32_t index = 0; index < counts[TABLE_WORDS]; index += 1) {
        if (!range_is_good(words[index].first, words[index].count, counts[TABLE_LISTS])) {
            return false;
        }
        for (uint32_t word = 0; word < words[index].count; word += 1) {
            if (self->tables[TABLE_LISTS][words[index].first + word] >= strings) return false;
        }
    }
    for (uint32_t index = 0; index < counts[TABLE_BRACKETS]; index += 1) {
        const bk_bracket *bracket = &brackets[index];
        if (bracket->open >= strings || bracket->close >= strings) return false;
        if (bracket->token >= strings) return false;
    }
    for (uint32_t index = 0; index < counts[TABLE_ALIASES]; index += 1) {
        if (self->tables[TABLE_ALIASES][index] >= strings) return false;
    }
    return true;
}

// The lists of actions have indexes of actions, and the other ones have texts.
static bool groups_are_good(const loader *self) {
    const bk_action *actions = (const bk_action *)(const void *)self->tables[TABLE_ACTIONS];
    BK_ASSERT(actions != NULL);
    BK_ASSERT(self->tables[TABLE_LISTS] != NULL);
    for (uint32_t index = 0; index < self->head.counts[TABLE_ACTIONS]; index += 1) {
        const bk_action *action = &actions[index];
        if (action->kind != BK_ACTION_GROUPS) continue;
        for (uint32_t group = 0; group < action->token; group += 1) {
            const uint32_t each = self->tables[TABLE_LISTS][action->token_kind + group];
            if (each >= self->head.counts[TABLE_ACTIONS]) return false;
        }
    }
    return true;
}

// Finds the tables of a grammar, and looks at every number that says where something is.
static bool loader_open(loader *self, const blk_grammar *grammar) {
    BK_ASSERT(grammar != NULL);
    BK_ASSERT(self->starts != NULL);
    if (grammar->size != sizeof(*grammar) || grammar->numbers_count < HEAD_NUMBERS) return false;
    self->grammar = grammar;
    bk_memory_copy(&self->head, grammar->numbers, sizeof(self->head));
    const grammar_head *head = &self->head;
    if (head->version != GRAMMAR_VERSION || head->strings_count > STRINGS_MAX) return false;
    if (head->counts[TABLE_STATES] == 0 || head->counts[TABLE_RULES] > RULES_MAX) return false;
    uint64_t at = (uint64_t)HEAD_NUMBERS + head->strings_count;
    for (uint32_t table = 0; table < TABLES; table += 1) {
        if (at > grammar->numbers_count) return false;
        self->tables[table] = &grammar->numbers[at];
        at += (uint64_t)head->counts[table] * table_widths[table];
    }
    if (at != grammar->numbers_count) return false;
    uint64_t start = 0;
    for (uint32_t index = 0; index < head->strings_count; index += 1) {
        self->starts[index] = (uint32_t)start;
        self->sizes[index] = grammar->numbers[HEAD_NUMBERS + index];
        start += self->sizes[index];
        if (start > grammar->text_bytes) return false;
    }
    if (start != grammar->text_bytes) return false;
    if (head->name >= head->strings_count || head->postfix >= head->strings_count) return false;
    if (head->start >= head->strings_count || head->plain >= head->strings_count) return false;
    return rules_are_good(self) && lists_are_good(self) && groups_are_good(self);
}

// Compiling --------------------------------------------------------------------------------------

static bk_name loader_text(const loader *self, uint32_t string) {
    BK_ASSERT(string < self->head.strings_count);
    BK_ASSERT(self->starts[string] <= self->grammar->text_bytes);
    return (bk_name){
        .text = &self->grammar->text[self->starts[string]], .size = self->sizes[string]};
}

static uint32_t loader_flags(const loader *self) {
    const uint32_t flags = self->head.flags;
    BK_ASSERT(self->head.version == GRAMMAR_VERSION);
    BK_ASSERT(self->grammar != NULL);
    return ((flags & BK_LANGUAGE_IGNORES_CASE) != 0 ? BK_PATTERN_IGNORES_CASE : 0U) |
           ((flags & BK_LANGUAGE_UNICODE) != 0 ? BK_PATTERN_UNICODE : 0U);
}

// The same texts with the numbers of everybody.
static void loader_add_names(loader *self) {
    BK_ASSERT(self->names != NULL);
    for (uint32_t index = 0; index < self->head.strings_count; index += 1) {
        self->ids[index] = bk_names_add(self->names, loader_text(self, index));
        BK_ASSERT(self->ids[index] != BK_NAME_NONE);
    }
}

static void loader_compile(loader *self, bk_arena *arena, uint32_t string, bk_pattern *made) {
    const bk_name source = loader_text(self, string);
    bk_pattern pattern;
    BK_ASSERT(arena != NULL);
    const bk_pattern_error error = bk_pattern_compile(
        &self->shop, source.text, source.size, loader_flags(self), &pattern);
    if (error != BK_PATTERN_GOOD) {
        self->is_bad = true;
        return;
    }
    const bk_pattern copy = bk_pattern_copy(arena, &pattern);
    BK_ASSERT(copy.ops_count > 0);
    if (made != NULL) *made = copy;
}

static void language_compile(loader *self, bk_arena *arena, bk_language *language) {
    const bool is_measuring = bk_arena_is_measuring(arena);
    const bk_rule *rules = (const bk_rule *)(const void *)self->tables[TABLE_RULES];
    const bk_guard *guards = (const bk_guard *)(const void *)self->tables[TABLE_GUARDS];
    const uint64_t rules_bytes = (uint64_t)sizeof(bk_pattern) * language->rules_count;
    const uint64_t guards_bytes = (uint64_t)sizeof(bk_pattern) * language->guards_count;
    bk_pattern *patterns = bk_arena_take(arena, rules_bytes, alignof(bk_pattern));
    bk_pattern *inside = bk_arena_take(arena, rules_bytes, alignof(bk_pattern));
    bk_pattern *of_guards = bk_arena_take(arena, guards_bytes + 1U, alignof(bk_pattern));
    for (uint32_t index = 0; index < language->rules_count; index += 1) {
        // Without a pattern yet, every byte is tried.
        self->firsts[index] = (rule_first){.is_any = true};
        if ((rules[index].flags & BK_RULE_LATE) != 0) continue;
        loader_compile(self, arena, rules[index].source, is_measuring ? NULL : &patterns[index]);
        if (self->is_bad) return;
        // The last node is the whole pattern.
        const bk_pattern_node *root = &self->shop.nodes[self->shop.nodes_count - 1U];
        const uint64_t wide = root->is_first_wide ? UINT64_MAX : 0;
        self->firsts[index] = (rule_first){
            .bytes = {root->first[0], root->first[1], wide, wide}, .is_any = root->may_be_empty};
        if ((rules[index].flags & BK_RULE_ENDS) == 0) continue;
        loader_compile(self, arena, rules[index].inside, is_measuring ? NULL : &inside[index]);
        if (self->is_bad) return;
    }
    for (uint32_t index = 0; index < language->guards_count; index += 1) {
        const uint32_t op = guards[index].op;
        if (op != BK_GUARD_PATTERN && op != BK_GUARD_NOT_PATTERN) continue;
        loader_compile(self, arena, guards[index].value, is_measuring ? NULL : &of_guards[index]);
        if (self->is_bad) return;
    }
    language->patterns = patterns;
    language->patterns_inside = inside;
    language->patterns_guards = of_guards;
}

// Which rule may match --------------------------------------------------------------------------

// The rules of a state for one byte, and answers how many numbers it wrote, with the end.
static uint32_t choices_fill(
    const loader *self, const bk_state *state, uint32_t byte, uint16_t *list) {
    uint32_t count = 0;
    BK_ASSERT(byte < BK_CHOICES);
    BK_ASSERT(state->rules_count <= RULES_MAX);
    for (uint32_t index = 0; index < state->rules_count; index += 1) {
        const rule_first *first = &self->firsts[state->rules_first + index];
        const bool has_byte = byte < BK_BYTES &&
                              ((first->bytes[byte >> 6U] >> (byte & 63U)) & 1U) != 0;
        if (!first->is_any && !has_byte) continue;
        list[count] = (uint16_t)index;
        count += 1;
    }
    list[count] = BK_CHOICE_END;
    return count + 1U;
}

// Counts the numbers of all the lists, and writes them if there is a place for it.
static void language_choose(loader *self, bk_choices *choices, uint16_t *lists) {
    const bk_state *states = (const bk_state *)(const void *)self->tables[TABLE_STATES];
    self->choices_count = 0;
    BK_ASSERT(self->lists[0] != self->lists[1]);
    BK_ASSERT((choices == NULL) == (lists == NULL));
    for (uint32_t state = 0; state < self->head.counts[TABLE_STATES]; state += 1) {
        uint32_t before = 0; // How long the list of the byte before was.
        uint32_t start = 0;
        for (uint32_t byte = 0; byte < BK_CHOICES; byte += 1) {
            uint16_t *list = self->lists[byte % 2U];
            const uint32_t count = choices_fill(self, &states[state], byte, list);
            const uint64_t list_bytes = (uint64_t)sizeof(uint16_t) * count;
            // Most bytes have the list of the one before.
            const bool is_same = byte > 0 && count == before &&
                                 bk_memory_is_equal(
                                     list, self->lists[1U - (byte % 2U)], list_bytes);
            if (!is_same) {
                start = self->choices_count;
                self->choices_count += count;
                if (lists != NULL) bk_memory_copy(&lists[start], list, list_bytes);
            }
            before = count;
            if (choices != NULL) choices[state].lists[byte] = start;
        }
    }
    BK_ASSERT(self->choices_count > 0);
}

// A language -------------------------------------------------------------------------------------

static void *table_copy(const loader *self, bk_arena *arena, grammar_table table) {
    const uint64_t numbers = (uint64_t)self->head.counts[table] * table_widths[table];
    uint32_t *copy = bk_arena_take(arena, (numbers + 1U) * sizeof(uint32_t), alignof(uint32_t));
    BK_ASSERT(table < TABLES);
    if (!bk_arena_is_measuring(arena)) {
        BK_ASSERT(copy != NULL);
        bk_memory_copy(copy, self->tables[table], numbers * sizeof(uint32_t));
    }
    return copy;
}

// The texts of every table, with the numbers of everybody.
static void language_rename(const loader *self, const bk_language *language) {
    const uint32_t *ids = self->ids;
    bk_state *states = language->states;
    bk_rule *rules = language->rules;
    bk_action *actions = language->actions;
    bk_guard *guards = language->guards;
    bk_bracket *brackets = language->brackets;
    uint32_t *aliases = language->aliases;
    BK_ASSERT(ids != NULL);
    BK_ASSERT(states != NULL);
    for (uint32_t index = 0; index < language->states_count; index += 1) {
        states[index].name = ids[states[index].name];
    }
    for (uint32_t index = 0; index < language->rules_count; index += 1) {
        rules[index].source = ids[rules[index].source];
        rules[index].inside = ids[rules[index].inside];
    }
    for (uint32_t index = 0; index < language->actions_count; index += 1) {
        bk_action *action = &actions[index];
        if (action->kind > BK_ACTION_FULL) continue;
        action->token = ids[action->token];
        action->next = ids[action->next];
        action->embedded = ids[action->embedded];
    }
    for (uint32_t index = 0; index < language->guards_count; index += 1) {
        const uint32_t op = guards[index].op & BK_GUARD_OP_MASK;
        if (op == BK_GUARD_WORDS || op == BK_GUARD_NOT_WORDS) continue;
        guards[index].value = ids[guards[index].value];
    }
    for (uint32_t index = 0; index < language->brackets_count; index += 1) {
        brackets[index].open = ids[brackets[index].open];
        brackets[index].close = ids[brackets[index].close];
        brackets[index].token = ids[brackets[index].token];
    }
    for (uint32_t index = 0; index < language->aliases_count; index += 1) {
        aliases[index] = ids[aliases[index]];
    }
}

// Sorts the words by their number, so that one is found without going over all of them.
static void words_sort(const loader *self, const bk_language *language, const bk_words *words) {
    uint32_t *list = &language->lists[words->first];
    BK_ASSERT(words->first + words->count <= language->lists_count);
    BK_ASSERT(list != NULL);
    for (uint32_t index = 0; index < words->count; index += 1) {
        const uint32_t word = self->ids[self->tables[TABLE_LISTS][words->first + index]];
        uint32_t at = index;
        while (at > 0 && list[at - 1U] > word) {
            list[at] = list[at - 1U];
            at -= 1;
        }
        list[at] = word;
    }
}

static void language_load(loader *self, bk_arena *arena, bk_language *language) {
    const uint32_t *counts = self->head.counts;
    BK_ASSERT(counts[TABLE_STATES] > 0);
    BK_ASSERT(self->names != NULL);
    *language = (bk_language){
        .flags = self->head.flags,
        .states_count = counts[TABLE_STATES],
        .rules_count = counts[TABLE_RULES],
        .actions_count = counts[TABLE_ACTIONS],
        .guards_count = counts[TABLE_GUARDS],
        .words_count = counts[TABLE_WORDS],
        .brackets_count = counts[TABLE_BRACKETS],
        .lists_count = counts[TABLE_LISTS],
        .aliases_count = counts[TABLE_ALIASES],
        .states = table_copy(self, arena, TABLE_STATES),
        .rules = table_copy(self, arena, TABLE_RULES),
        .actions = table_copy(self, arena, TABLE_ACTIONS),
        .guards = table_copy(self, arena, TABLE_GUARDS),
        .words = table_copy(self, arena, TABLE_WORDS),
        .brackets = table_copy(self, arena, TABLE_BRACKETS),
        .aliases = table_copy(self, arena, TABLE_ALIASES),
        .lists = table_copy(self, arena, TABLE_LISTS),
    };
    language_compile(self, arena, language);
    if (self->is_bad) return;
    language_choose(self, NULL, NULL);
    bk_choices *choices = bk_arena_take(
        arena, (uint64_t)sizeof(bk_choices) * language->states_count, alignof(bk_choices));
    uint16_t *lists = bk_arena_take(
        arena, (uint64_t)sizeof(uint16_t) * self->choices_count, alignof(uint16_t));
    language->choices = choices;
    language->choices_lists = lists;
    if (bk_arena_is_measuring(arena)) return;
    BK_ASSERT(choices != NULL);
    language_choose(self, choices, lists);
    loader_add_names(self);
    language->name = self->ids[self->head.name];
    language->postfix = self->ids[self->head.postfix];
    language->start = self->ids[self->head.start];
    language->plain = self->ids[self->head.plain];
    language_rename(self, language);
    for (uint32_t index = 0; index < language->words_count; index += 1) {
        words_sort(self, language, &language->words[index]);
    }
}

// All of them ------------------------------------------------------------------------------------

typedef struct names_room {
    uint32_t count;
    uint32_t bytes;
} names_room;

// Runs twice, to count and to share out. The first time, `made` is only used to work.
static bk_result languages_layout(loader *self, bk_arena *arena, bk_languages *made,
    const blk_grammar *const *grammars, names_room room) {
    const bool is_measuring = bk_arena_is_measuring(arena);
    BK_ASSERT(made->count > 0);
    BK_ASSERT(room.count > 0);
    made->names = bk_names_create(arena, room.count, room.bytes, 0);
    made->languages = bk_arena_take(
        arena, (uint64_t)sizeof(bk_language) * made->count, alignof(bk_language));
    if (!is_measuring) bk_names_clear(&made->names);
    self->names = &made->names;
    for (uint32_t index = 0; index < made->count; index += 1) {
        if (!loader_open(self, grammars[index])) return BK_INVALID;
        bk_language language;
        language_load(self, arena, &language);
        if (self->is_bad) return BK_INVALID;
        if (!is_measuring) made->languages[index] = language;
    }
    return BK_OK;
}

static bk_result languages_fill(loader *self, const blk_allocator *allocator,
    const blk_grammar *const *grammars, bk_languages *measured, bk_languages **created) {
    names_room room = {.count = 1};
    BK_ASSERT(created != NULL);
    BK_ASSERT(measured->count > 0);
    for (uint32_t index = 0; index < measured->count; index += 1) {
        if (!loader_open(self, grammars[index])) return BK_INVALID;
        if (self->grammar->text_bytes > UINT32_MAX / 4U - room.bytes) return BK_LIMIT_REACHED;
        room.count += self->head.strings_count;
        room.bytes += (uint32_t)self->grammar->text_bytes +
                      (self->head.strings_count * BK_NAME_HEAD_BYTES);
    }
    bk_arena arena = bk_arena_measure();
    (void)bk_arena_take(&arena, sizeof(bk_languages), alignof(bk_languages));
    const bk_result result = languages_layout(self, &arena, measured, grammars, room);
    if (result != BK_OK) return result;
    const uint64_t size = arena.used_bytes;
    if (size > SIZE_MAX) return BK_OUT_OF_MEMORY;
    void *memory = allocator->allocate(allocator->context, size, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size);
    bk_languages *made = bk_arena_take(&arena, sizeof(bk_languages), alignof(bk_languages));
    *made = (bk_languages){
        .allocator = *allocator, .memory = memory, .memory_bytes = size, .count = measured->count};
    const bk_result filled = languages_layout(self, &arena, made, grammars, room);
    BK_ASSERT(filled == BK_OK);
    bk_arena_seal(&arena);
    *created = made;
    return BK_OK;
}

bk_result bk_languages_create(const blk_allocator *allocator, const blk_grammar *const *grammars,
    uint32_t grammars_count, bk_languages **created) {
    BK_ASSERT(grammars != NULL);
    BK_ASSERT(created != NULL);
    if (grammars_count == 0 || grammars_count > BK_LANGUAGES_MAX) return BK_INVALID;
    bk_arena arena = bk_arena_measure();
    loader self = {.is_bad = false};
    loader_layout(&self, &arena);
    const uint64_t size = arena.used_bytes;
    void *memory = allocator->allocate(allocator->context, size, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size);
    loader_layout(&self, &arena);
    bk_languages measured = {.count = grammars_count};
    const bk_result result = languages_fill(&self, allocator, grammars, &measured, created);
    bk_arena_close(&arena);
    allocator->release(allocator->context, memory, size, BK_ARENA_ALIGNMENT_BYTES_MAX);
    return result;
}

void bk_languages_destroy(bk_languages *languages) {
    BK_ASSERT(languages != NULL);
    BK_ASSERT(languages->memory == (void *)languages);
    const blk_allocator allocator = languages->allocator;
    void *memory = languages->memory;
    const uint64_t size = languages->memory_bytes;
    bk_memory_allow(memory, size);
    allocator.release(allocator.context, memory, size, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

// Looking for something --------------------------------------------------------------------------

uint32_t bk_languages_find(const bk_languages *languages, bk_name name) {
    BK_ASSERT(languages->count > 0);
    uint8_t small[128];
    if (name.size > sizeof(small)) return BK_INDEX_NONE;
    for (uint32_t index = 0; index < name.size; index += 1) {
        const uint8_t byte = name.text[index];
        small[index] = byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte | 0x20U) : byte;
    }
    const uint32_t id = bk_names_find(&languages->names, name);
    const uint32_t id_small = bk_names_find(
        &languages->names, (bk_name){.text = small, .size = name.size});
    if (id == BK_NAME_NONE && id_small == BK_NAME_NONE) return BK_INDEX_NONE;
    for (uint32_t index = 0; index < languages->count; index += 1) {
        const bk_language *language = &languages->languages[index];
        BK_ASSERT(language->aliases != NULL);
        for (uint32_t alias = 0; alias < language->aliases_count; alias += 1) {
            const uint32_t other = language->aliases[alias];
            if (other == id || other == id_small) return index;
        }
    }
    return BK_INDEX_NONE;
}

bool bk_language_has_word(const bk_language *language, uint32_t words, uint32_t name) {
    BK_ASSERT(words < language->words_count);
    const bk_words *list = &language->words[words];
    const uint32_t *ids = &language->lists[list->first];
    uint32_t low = 0;
    uint32_t high = list->count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (ids[middle] < name) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= list->count);
    return low < list->count && ids[low] == name;
}
