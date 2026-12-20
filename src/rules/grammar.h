// The grammars of Monarch, ready to be used. Monarch is how Monaco colours code: a state has rules,
// each rule has a pattern and an action, and the state at the end of a line goes to the next one.
//
// `oracle/grammars-write.mjs` writes the data. Here its patterns are compiled, and its texts get a
// number that is the same for all the languages. After that nothing changes, so many threads can
// use it.
#pragma once

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "rules/names.h"
#include "rules/pattern.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LANGUAGES_MAX 256U
#define BK_INDEX_NONE UINT32_MAX

/// Its lines end with `\n` while they are coloured.
#define BK_LANGUAGE_HAS_NEWLINE 1U
#define BK_LANGUAGE_IGNORES_CASE 2U
#define BK_LANGUAGE_UNICODE 4U

/// Only at the start of the line.
#define BK_RULE_AT_START 1U
/// Its pattern has the name of the state inside, so it is made while colouring.
#define BK_RULE_LATE 2U
/// It ends a language that is inside of this one.
#define BK_RULE_ENDS 4U

typedef struct bk_state {
    uint32_t name;
    uint32_t rules_first;
    uint32_t rules_count;
} bk_state;

typedef struct bk_rule {
    uint32_t source; // Anchored.
    uint32_t inside; // The same without the anchor, to look for the end of another language.
    uint32_t flags;
    uint32_t action;
} bk_rule;

typedef enum bk_action_kind {
    BK_ACTION_TOKEN, // Only a colour.
    BK_ACTION_FULL,
    BK_ACTION_GROUPS, // One for each group: `token` is how many, and `token_kind` where they start.
    BK_ACTION_CASES,  // `token` guards from `token_kind` on, and `next_kind` if none is good.
} bk_action_kind;

typedef enum bk_token_kind {
    BK_TOKEN_NAME,
    BK_TOKEN_REMATCH,  // Nothing is taken, and it is tried again in the new state.
    BK_TOKEN_BRACKETS, // The colour of that bracket, with something more.
    BK_TOKEN_LATE,     // With `$` inside.
} bk_token_kind;

typedef enum bk_next_kind {
    BK_NEXT_NONE,
    BK_NEXT_PUSH,
    BK_NEXT_POP,
    BK_NEXT_POP_ALL,
    BK_NEXT_NAME,
    BK_NEXT_LATE,
    BK_NEXT_SWITCH, // As a pop and a push.
    BK_NEXT_SWITCH_LATE,
} bk_next_kind;

typedef struct bk_action {
    uint32_t kind;
    uint32_t token_kind;
    uint32_t token;
    uint32_t next_kind;
    uint32_t next;
    uint32_t embedded_kind; // `BK_NEXT_NAME`, `BK_NEXT_LATE` or `BK_NEXT_POP`.
    uint32_t embedded;
    uint32_t go_back; // Letters.
    uint32_t reserved;
} bk_action;

typedef enum bk_guard_op {
    BK_GUARD_ALWAYS,
    BK_GUARD_AT_END,
    BK_GUARD_EQUAL,
    BK_GUARD_NOT_EQUAL,
    BK_GUARD_WORDS,
    BK_GUARD_NOT_WORDS,
    BK_GUARD_PATTERN,
    BK_GUARD_NOT_PATTERN,
} bk_guard_op;
#define BK_GUARD_OP_MASK 7U
#define BK_GUARD_LATE 8U
#define BK_GUARD_STATE_PART 100U // From here on, what is looked at is a part of the state.

typedef struct bk_guard {
    uint32_t looked; // A group, a part of the state, or `BK_INDEX_NONE` for the whole match.
    uint32_t op;
    uint32_t value;
    uint32_t action;
} bk_guard;

typedef struct bk_words {
    uint32_t first; // In the lists. They are sorted.
    uint32_t count;
} bk_words;

typedef struct bk_bracket {
    uint32_t open;
    uint32_t close;
    uint32_t token;
} bk_bracket;

#define BK_BYTES 256U
#define BK_CHOICES (BK_BYTES + 1U) // The last one is the end of the line.
#define BK_CHOICE_END UINT16_MAX

/// The rules of a state that can match when each byte comes next, and when nothing does.
typedef struct bk_choices {
    uint32_t lists[BK_CHOICES]; // Where each list starts. It ends with `BK_CHOICE_END`.
} bk_choices;

typedef struct bk_language {
    uint32_t name;
    uint32_t postfix;
    uint32_t start;
    uint32_t plain; // The colour of what no rule takes.
    uint32_t flags;
    uint32_t states_count;
    uint32_t rules_count;
    uint32_t actions_count;
    uint32_t guards_count;
    uint32_t words_count;
    uint32_t brackets_count;
    uint32_t lists_count;
    uint32_t aliases_count;
    bk_state *states;
    bk_rule *rules;
    bk_action *actions;
    bk_guard *guards;
    bk_words *words;
    bk_bracket *brackets;
    uint32_t *lists;
    uint32_t *aliases;
    const bk_pattern *patterns;        // One for each rule.
    const bk_pattern *patterns_inside; // The ones that look for an end.
    const bk_pattern *patterns_guards;
    const bk_choices *choices; // One for each state.
    const uint16_t *choices_lists;
} bk_language;

typedef struct bk_languages {
    blk_allocator allocator;
    void *memory;
    uint64_t memory_bytes;
    bk_names names;
    uint32_t count;
    bk_language *languages;
} bk_languages;

/// Allocates twice, and gives one back before it ends: compiling needs a place to work. BK_INVALID
/// if the data of a grammar is not good.
bk_result bk_languages_create(const blk_allocator *allocator, const blk_grammar *const *grammars,
    uint32_t grammars_count, bk_languages **created);
void bk_languages_destroy(bk_languages *languages);

/// By its name, one of its other names, or its type, as in `text/css`. `BK_INDEX_NONE` if there is
/// none.
uint32_t bk_languages_find(const bk_languages *languages, bk_name name);

/// Whether a text is in a list of words.
bool bk_language_has_word(const bk_language *language, uint32_t words, uint32_t name);
