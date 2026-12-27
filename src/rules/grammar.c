#include "rules/grammar.h"

#include "blinky.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/users.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar_data.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The bytes where a rule may start.
typedef struct rule_first {
    uint64_t bytes[4];
    bool is_any;
} rule_first;

// Only while the languages are made.
typedef struct loader {
    bk_pattern_workshop shop;
    bk_grammar_data data;
    uint32_t *ids; // For each text of the grammar, its number among all the languages.
    rule_first *firsts;
    uint16_t *lists[2]; // Of one byte, and of the one before.
    bk_names *names;
    uint32_t choices_count;
    bool is_bad;
} loader;

static void loader_layout(loader *self, bk_arena *arena) {
    static const bk_pattern_limits limits = {.nodes_max = 16384,
        .ops_max = 32768,
        .sets_max = 2048,
        .ranges_max = 16384,
        .drafts_max = 4096};
    const uint64_t strings_bytes = (uint64_t)sizeof(uint32_t) * BK_GRAMMAR_STRINGS_MAX;
    const uint64_t list_bytes = (uint64_t)sizeof(uint16_t) * (BK_GRAMMAR_RULES_MAX + 1U);
    BK_ASSERT(self != NULL);
    BK_ASSERT(BK_GRAMMAR_RULES_MAX < BK_CHOICE_END);
    self->shop = bk_pattern_workshop_create(arena, &limits);
    self->ids = bk_arena_take(arena, strings_bytes, alignof(uint32_t));
    self->data.starts = bk_arena_take(arena, strings_bytes, alignof(uint32_t));
    self->data.sizes = bk_arena_take(arena, strings_bytes, alignof(uint32_t));
    self->firsts = bk_arena_take(
        arena, (uint64_t)sizeof(rule_first) * BK_GRAMMAR_RULES_MAX, alignof(rule_first));
    self->lists[0] = bk_arena_take(arena, list_bytes, alignof(uint16_t));
    self->lists[1] = bk_arena_take(arena, list_bytes, alignof(uint16_t));
}

// Compiling --------------------------------------------------------------------------------------

static uint32_t loader_flags(const loader *self) {
    const uint32_t flags = self->data.head.flags;
    BK_ASSERT(self->data.grammar.numbers != NULL);
    BK_ASSERT(flags < 8);
    return ((flags & BK_LANGUAGE_IGNORES_CASE) != 0 ? BK_PATTERN_IGNORES_CASE : 0U) |
           ((flags & BK_LANGUAGE_UNICODE) != 0 ? BK_PATTERN_UNICODE : 0U);
}

// The same texts with the numbers of everybody.
static void loader_add_names(loader *self) {
    BK_ASSERT(self->names != NULL);
    for (uint32_t index = 0; index < self->data.head.strings_count; index += 1) {
        self->ids[index] = bk_names_add(self->names, bk_grammar_text(&self->data, index));
        BK_ASSERT(self->ids[index] != BK_NAME_NONE);
    }
}

static void loader_compile(
    loader *self, bk_arena *arena, uint32_t string, uint32_t flags, bk_pattern *made) {
    const bk_name source = bk_grammar_text(&self->data, string);
    bk_pattern pattern;
    BK_ASSERT(arena != NULL);
    const bk_pattern_error error = bk_pattern_compile(
        &self->shop, source.text, source.size, flags, &pattern);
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
    const bk_rule *rules = (const bk_rule *)(const void *)self->data.tables[BK_TABLE_RULES];
    const bk_guard *guards = (const bk_guard *)(const void *)self->data.tables[BK_TABLE_GUARDS];
    const uint32_t flags = loader_flags(self);
    const uint64_t rules_bytes = (uint64_t)sizeof(bk_pattern) * language->rules_count;
    const uint64_t guards_bytes = (uint64_t)sizeof(bk_pattern) * language->guards_count;
    bk_pattern *patterns = bk_arena_take(arena, rules_bytes + 1U, alignof(bk_pattern));
    bk_pattern *inside = bk_arena_take(arena, rules_bytes + 1U, alignof(bk_pattern));
    bk_pattern *of_guards = bk_arena_take(arena, guards_bytes + 1U, alignof(bk_pattern));
    for (uint32_t index = 0; index < language->rules_count; index += 1) {
        // Without a pattern yet, every byte is tried.
        self->firsts[index] = (rule_first){.is_any = true};
        if ((rules[index].flags & BK_RULE_LATE) != 0) continue;
        loader_compile(
            self, arena, rules[index].source, flags, is_measuring ? NULL : &patterns[index]);
        if (self->is_bad) return;
        // The last node is the whole pattern.
        const bk_pattern_node *root = &self->shop.nodes[self->shop.nodes_count - 1U];
        const uint64_t wide = root->is_first_wide ? UINT64_MAX : 0;
        self->firsts[index] = (rule_first){
            .bytes = {root->first[0], root->first[1], wide, wide}, .is_any = root->may_be_empty};
        if ((rules[index].flags & BK_RULE_ENDS) == 0) continue;
        loader_compile(
            self, arena, rules[index].inside, flags, is_measuring ? NULL : &inside[index]);
        if (self->is_bad) return;
    }
    for (uint32_t index = 0; index < language->guards_count; index += 1) {
        const uint32_t op = guards[index].op;
        if (op != BK_GUARD_PATTERN && op != BK_GUARD_NOT_PATTERN) continue;
        loader_compile(
            self, arena, guards[index].value, flags, is_measuring ? NULL : &of_guards[index]);
        if (self->is_bad) return;
    }
    language->patterns = patterns;
    language->patterns_inside = inside;
    language->patterns_guards = of_guards;
}

// The patterns of the rules of the language, which have flags of their own.
static void language_compile_own(loader *self, bk_arena *arena, bk_language *language) {
    const bk_own_pattern *sources = language->own_sources;
    const uint64_t bytes = (uint64_t)sizeof(bk_pattern) * language->own_patterns_count;
    bk_pattern *patterns = bk_arena_take(arena, bytes + 1U, alignof(bk_pattern));
    const bool is_measuring = bk_arena_is_measuring(arena);
    if (is_measuring) {
        const uint32_t *table = self->data.tables[BK_TABLE_OWN_PATTERNS];
        sources = (const bk_own_pattern *)(const void *)table;
    }
    BK_ASSERT(sources != NULL);
    BK_ASSERT(language->own.word <= language->own_patterns_count);
    for (uint32_t index = 0; index < language->own_patterns_count; index += 1) {
        loader_compile(self, arena, sources[index].source, sources[index].flags,
            is_measuring ? NULL : &patterns[index]);
        if (self->is_bad) return;
    }
    language->patterns_own = patterns;
}

// Which rule may match --------------------------------------------------------------------------

// The rules of a state for one byte, and answers how many numbers it wrote, with the end.
static uint32_t choices_fill(
    const loader *self, const bk_state *state, uint32_t byte, uint16_t *list) {
    uint32_t count = 0;
    BK_ASSERT(byte < BK_CHOICES);
    BK_ASSERT(state->rules_count <= BK_GRAMMAR_RULES_MAX);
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

_Static_assert(
    ((uint64_t)BK_GRAMMAR_STATE_RULES_MAX + BK_GRAMMAR_STATES_MAX) * BK_CHOICES < UINT32_MAX,
    "the lists of a grammar are counted in 32 bits");

// Counts the numbers of all the lists, and writes them if there is a place for it.
static void language_choose(loader *self, bk_choices *choices, uint16_t *lists) {
    const bk_state *states = (const bk_state *)(const void *)self->data.tables[BK_TABLE_STATES];
    self->choices_count = 0;
    BK_ASSERT(self->lists[0] != self->lists[1]);
    BK_ASSERT((choices == NULL) == (lists == NULL));
    for (uint32_t state = 0; state < self->data.head.counts[BK_TABLE_STATES]; state += 1) {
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

static void *table_copy(const loader *self, bk_arena *arena, bk_grammar_table table) {
    const uint64_t numbers = (uint64_t)self->data.head.counts[table] * bk_grammar_width(table);
    uint32_t *copy = bk_arena_take(arena, (numbers + 1U) * sizeof(uint32_t), alignof(uint32_t));
    BK_ASSERT(table < BK_GRAMMAR_TABLES);
    if (!bk_arena_is_measuring(arena)) {
        BK_ASSERT(copy != NULL);
        bk_memory_copy(copy, self->data.tables[table], numbers * sizeof(uint32_t));
    }
    return copy;
}

// The texts of every table, with the numbers of everybody.
static void language_rename(const loader *self, bk_language *language) {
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
        const uint32_t into = action->embedded_kind;
        if (into == BK_NEXT_NAME || into == BK_NEXT_LATE) language->has_others = true;
        if (action->go_back > 0) language->goes_back = true;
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

// The same, for the rules of the language.
static void language_rename_own(const loader *self, bk_language *language) {
    const uint32_t *ids = self->ids;
    bk_own_rules *own = &language->own;
    BK_ASSERT(ids != NULL);
    BK_ASSERT(own->comment < self->data.head.strings_count);
    own->comment = ids[own->comment];
    own->comment_open = ids[own->comment_open];
    own->comment_close = ids[own->comment_close];
    own->close_before = ids[own->close_before];
    for (uint32_t index = 0; index < language->own_patterns_count; index += 1) {
        language->own_sources[index].source = ids[language->own_sources[index].source];
    }
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        language->pairs[index].open = ids[language->pairs[index].open];
        language->pairs[index].close = ids[language->pairs[index].close];
    }
    for (uint32_t index = 0; index < language->enters_count; index += 1) {
        language->enters[index].append = ids[language->enters[index].append];
    }
    for (uint32_t index = 0; index < language->files_count; index += 1) {
        language->files[index].text = ids[language->files[index].text];
    }
}

// Sorts the words by their number, so that one is found without going over all of them.
static void words_sort(const loader *self, const bk_language *language, const bk_words *words) {
    uint32_t *list = &language->lists[words->first];
    BK_ASSERT(words->first + words->count <= language->lists_count);
    BK_ASSERT(list != NULL);
    for (uint32_t index = 0; index < words->count; index += 1) {
        const uint32_t word = self->ids[self->data.tables[BK_TABLE_LISTS][words->first + index]];
        uint32_t at = index;
        while (at > 0 && list[at - 1U] > word) {
            list[at] = list[at - 1U];
            at -= 1;
        }
        list[at] = word;
    }
}

static void language_load(loader *self, bk_arena *arena, bk_language *language) {
    const uint32_t *counts = self->data.head.counts;
    BK_ASSERT(counts[BK_TABLE_STATES] > 0);
    BK_ASSERT(self->names != NULL);
    *language = (bk_language){
        .flags = self->data.head.flags,
        .states_count = counts[BK_TABLE_STATES],
        .rules_count = counts[BK_TABLE_RULES],
        .actions_count = counts[BK_TABLE_ACTIONS],
        .guards_count = counts[BK_TABLE_GUARDS],
        .words_count = counts[BK_TABLE_WORDS],
        .brackets_count = counts[BK_TABLE_BRACKETS],
        .lists_count = counts[BK_TABLE_LISTS],
        .aliases_count = counts[BK_TABLE_ALIASES],
        .own_patterns_count = counts[BK_TABLE_OWN_PATTERNS],
        .pairs_count = counts[BK_TABLE_PAIRS],
        .enters_count = counts[BK_TABLE_ENTERS],
        .files_count = counts[BK_TABLE_FILES],
        .own = self->data.head.own,
        .states = table_copy(self, arena, BK_TABLE_STATES),
        .rules = table_copy(self, arena, BK_TABLE_RULES),
        .actions = table_copy(self, arena, BK_TABLE_ACTIONS),
        .guards = table_copy(self, arena, BK_TABLE_GUARDS),
        .words = table_copy(self, arena, BK_TABLE_WORDS),
        .brackets = table_copy(self, arena, BK_TABLE_BRACKETS),
        .aliases = table_copy(self, arena, BK_TABLE_ALIASES),
        .lists = table_copy(self, arena, BK_TABLE_LISTS),
        .own_sources = table_copy(self, arena, BK_TABLE_OWN_PATTERNS),
        .pairs = table_copy(self, arena, BK_TABLE_PAIRS),
        .enters = table_copy(self, arena, BK_TABLE_ENTERS),
        .files = table_copy(self, arena, BK_TABLE_FILES),
    };
    language_compile(self, arena, language);
    if (self->is_bad) return;
    language_compile_own(self, arena, language);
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
    language->name = self->ids[self->data.head.name];
    language->postfix = self->ids[self->data.head.postfix];
    language->start = self->ids[self->data.head.start];
    language->plain = self->ids[self->data.head.plain];
    language_rename(self, language);
    language_rename_own(self, language);
    for (uint32_t index = 0; index < language->words_count; index += 1) {
        words_sort(self, language, &language->words[index]);
    }
}

// All of them ------------------------------------------------------------------------------------

// The texts of all the grammars, each one with what goes before its letters.
#define NAMES_BYTES_MAX (UINT32_MAX / 4U)

typedef struct names_room {
    uint32_t count;
    uint32_t bytes;
    uint32_t bracket_kinds;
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
    made->bracket_kinds = bk_bracket_kinds_create(arena, room.bracket_kinds, made->count);
    if (!is_measuring) bk_names_clear(&made->names);
    self->names = &made->names;
    for (uint32_t index = 0; index < made->count; index += 1) {
        const bk_result opened = bk_grammar_open(&self->data, grammars[index]);
        if (opened != BK_OK) return opened;
        bk_language language;
        language_load(self, arena, &language);
        if (self->is_bad) return BK_INVALID;
        if (is_measuring) continue;
        made->languages[index] = language;
        bk_bracket_kinds_add(&made->bracket_kinds, &made->names, &language, index);
    }
    // What Enter adds is empty when no rule says it, also if no grammar has that text.
    if (!is_measuring) (void)bk_names_add(&made->names, (bk_name){.text = NULL, .size = 0});
    return BK_OK;
}

static bk_result languages_fill(loader *self, const blk_allocator *allocator,
    const blk_grammar *const *grammars, bk_languages *measured, bk_languages **created) {
    names_room room = {.count = 1, .bytes = BK_NAME_HEAD_BYTES}; // The empty text.
    BK_ASSERT(created != NULL);
    BK_ASSERT(measured->count > 0);
    for (uint32_t index = 0; index < measured->count; index += 1) {
        const bk_result opened = bk_grammar_open(&self->data, grammars[index]);
        if (opened != BK_OK) return opened;
        const uint64_t heads_bytes = (uint64_t)self->data.head.strings_count * BK_NAME_HEAD_BYTES;
        const uint32_t free_bytes = NAMES_BYTES_MAX - room.bytes;
        if (heads_bytes > free_bytes) return BK_LIMIT_REACHED;
        if (self->data.grammar.text_bytes > free_bytes - heads_bytes) return BK_LIMIT_REACHED;
        room.count += self->data.head.strings_count;
        room.bytes += (uint32_t)(self->data.grammar.text_bytes + heads_bytes);
        BK_ASSERT(room.bytes <= NAMES_BYTES_MAX);
        const bk_pair *pairs = (const bk_pair *)(const void *)self->data.tables[BK_TABLE_PAIRS];
        room.bracket_kinds += bk_bracket_kinds_room(pairs, self->data.head.counts[BK_TABLE_PAIRS]);
    }
    bk_arena arena = bk_arena_measure();
    (void)bk_arena_take(&arena, sizeof(bk_languages), alignof(bk_languages));
    const bk_result result = languages_layout(self, &arena, measured, grammars, room);
    if (result != BK_OK) return result;
    const bk_result taken = bk_app_memory_take(allocator, &arena);
    if (taken != BK_OK) return taken;
    bk_languages *made = bk_arena_take(&arena, sizeof(bk_languages), alignof(bk_languages));
    *made = (bk_languages){.allocator = *allocator,
        .memory = arena.memory,
        .memory_bytes = arena.size_bytes,
        .count = measured->count};
    const bk_result filled = languages_layout(self, &arena, made, grammars, room);
    BK_ASSERT(filled == BK_OK);
    bk_arena_seal(&arena);
    bk_users_open(&made->counted);
    made->users = &made->counted;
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
    const bk_result taken = bk_app_memory_take(allocator, &arena);
    if (taken != BK_OK) return taken;
    loader_layout(&self, &arena);
    bk_languages measured = {.count = grammars_count};
    const bk_result result = languages_fill(&self, allocator, grammars, &measured, created);
    bk_app_memory_release(allocator, arena.memory, arena.size_bytes);
    return result;
}

void bk_languages_destroy(bk_languages *languages) {
    BK_ASSERT(languages != NULL);
    BK_ASSERT(languages->memory == (void *)languages);
    BK_ASSERT(!bk_users_has_any(&languages->counted)); // What was made with them goes first.
    bk_app_memory_release(&languages->allocator, languages->memory, languages->memory_bytes);
}

const bk_languages *bk_languages_none(void) {
    static const bk_languages none = {.count = 0};
    BK_ASSERT(none.languages == NULL);
    BK_ASSERT(none.names.count_max == 0);
    BK_ASSERT(none.bracket_kinds.count == 0);
    return &none;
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
    for (uint32_t left = languages->count; left > 0; left -= 1) {
        const bk_language *language = &languages->languages[left - 1U];
        BK_ASSERT(language->aliases != NULL);
        for (uint32_t alias = 0; alias < language->aliases_count; alias += 1) {
            const uint32_t other = language->aliases[alias];
            if (other == id || other == id_small) return left - 1U;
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
