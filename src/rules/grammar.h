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
#include "base/users.h"
#include "rules/bracket_kinds.h"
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

// The rules of the language ----------------------------------------------------------------------

/// A pattern that is not of a rule of colours.
typedef struct bk_own_pattern {
    uint32_t source;
    uint32_t flags; // The ones of `pattern.h`.
} bk_own_pattern;

typedef enum bk_pair_kind {
    BK_PAIR_BRACKET,
    BK_PAIR_ENTER,       // Enter between the two opens a block.
    BK_PAIR_COLORED,     // It gets the colour of how deep it is.
    BK_PAIR_CLOSING,     // Writing the first writes the second.
    BK_PAIR_SURROUNDING, // Writing the first puts both around what is selected.
} bk_pair_kind;

#define BK_PAIR_NOT_IN_STRING 1U
#define BK_PAIR_NOT_IN_COMMENT 2U
#define BK_PAIR_NOT_IN_REGEX 4U

typedef struct bk_pair {
    uint32_t kind;
    uint32_t open;
    uint32_t close;
    uint32_t not_in;
    uint32_t before; // A pattern for what is before, or 0.
} bk_pair;

typedef enum bk_indent_action {
    BK_INDENT_SAME,
    BK_INDENT_MORE,
    BK_INDENT_BLOCK, // Two lines: one inside, and the other for what closes the block.
    BK_INDENT_LESS,
} bk_indent_action;

/// What Enter does. The three patterns have to match, and 0 is none.
typedef struct bk_enter_rule {
    uint32_t before;
    uint32_t after;
    uint32_t previous; // The line above.
    uint32_t action;
    uint32_t append;
    uint32_t remove; // Letters of the indentation.
} bk_enter_rule;

typedef enum bk_file_kind {
    BK_FILE_ENDING,
    BK_FILE_NAME,
} bk_file_kind;

typedef struct bk_file {
    uint32_t kind;
    uint32_t text; // Without capitals.
} bk_file;

#define BK_OWN_COMMENT_AT_START 1U // The mark of a comment goes in the first column.
#define BK_OWN_OFF_SIDE 2U         // The blocks are only indentation, as in Python.
#define BK_OWN_CLOSE_BEFORE 4U     // `close_before` is the one of the language.

/// The texts are names, and empty if there is none. The patterns are numbers from 1 on, and 0 is
/// none.
typedef struct bk_own_rules {
    uint32_t flags;
    uint32_t comment;
    uint32_t comment_open;
    uint32_t comment_close;
    uint32_t close_before; // The letters that let a pair close itself before them.
    uint32_t word;
    uint32_t indent_more;
    uint32_t indent_less;
    uint32_t indent_next; // Only the next line.
    uint32_t indent_never;
    uint32_t fold_open;
    uint32_t fold_close;
    uint32_t first_line; // Of a file that has this language.
} bk_own_rules;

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
    uint32_t own_patterns_count;
    uint32_t pairs_count;
    uint32_t enters_count;
    uint32_t files_count;
    bk_own_rules own;
    bk_state *states;
    bk_rule *rules;
    bk_action *actions;
    bk_guard *guards;
    bk_words *words;
    bk_bracket *brackets;
    uint32_t *lists;
    uint32_t *aliases;
    bk_own_pattern *own_sources;
    bk_pair *pairs;
    bk_enter_rule *enters;
    bk_file *files;
    const bk_pattern *patterns;        // One for each rule.
    const bk_pattern *patterns_inside; // The ones that look for an end.
    const bk_pattern *patterns_guards;
    const bk_pattern *patterns_own;
    const bk_choices *choices; // One for each state.
    const uint16_t *choices_lists;
    bool has_others; // Some rule goes into another language.
    bool goes_back;  // And some one leaves letters that it matched, or that are before it.
} bk_language;

typedef struct bk_languages {
    blk_allocator allocator;
    void *memory;
    uint64_t memory_bytes;
    bk_names names;
    uint32_t count;
    bk_language *languages;
    bk_bracket_kinds bracket_kinds; // Of all the languages.
    bk_users *users; // `counted`, also for who may not change the rest. NULL if they are none.
    bk_users counted;
} bk_languages;

/// Allocates twice, and gives one back before it ends: compiling needs a place to work. BK_INVALID
/// if the data of a grammar is not good, and BK_UNSUPPORTED if it is for another version.
bk_result bk_languages_create(const blk_allocator *allocator, const blk_grammar *const *grammars,
    uint32_t grammars_count, bk_languages **created);
void bk_languages_destroy(bk_languages *languages);

/// For who has none and needs some: without a language, a name nor a bracket. Nobody destroys them.
const bk_languages *bk_languages_none(void);

/// By its id, one of its other names, or its type, as in `text/css`. If there are two, the last
/// one. `BK_INDEX_NONE` if there is none.
uint32_t bk_languages_find(const bk_languages *languages, bk_name name);

/// Whether a text is in a list of words.
bool bk_language_has_word(const bk_language *language, uint32_t words, uint32_t name);
