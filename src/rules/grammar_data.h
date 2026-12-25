// The data of a grammar, as `oracle/grammars-write.mjs` writes it. It comes from outside, so every
// number is looked at before anybody uses it.
#pragma once

#include "blinky.h"

#include "rules/grammar.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_GRAMMAR_VERSION 2U
#define BK_GRAMMAR_STRINGS_MAX 16384U // Of one grammar.
#define BK_GRAMMAR_RULES_MAX 8192U
// The largest one of Monaco has 87 states, and 378 rules in all of them. Many states may have the
// same rules, and each one has a list of them for each byte: these are the most that all of the
// states have, and then those lists take 40 MiB.
#define BK_GRAMMAR_STATES_MAX BK_GRAMMAR_STRINGS_MAX
#define BK_GRAMMAR_STATE_RULES_MAX 65536U

typedef enum bk_grammar_table {
    BK_TABLE_STATES,
    BK_TABLE_RULES,
    BK_TABLE_ACTIONS,
    BK_TABLE_GUARDS,
    BK_TABLE_WORDS,
    BK_TABLE_BRACKETS,
    BK_TABLE_ALIASES,
    BK_TABLE_LISTS,
    BK_TABLE_OWN_PATTERNS,
    BK_TABLE_PAIRS,
    BK_TABLE_ENTERS,
    BK_TABLE_FILES,
} bk_grammar_table;
#define BK_GRAMMAR_TABLES 12U

/// The first numbers. Then go the sizes of the texts, and then the tables.
typedef struct bk_grammar_head {
    uint32_t version;
    uint32_t flags;
    uint32_t strings_count;
    uint32_t counts[BK_GRAMMAR_TABLES];
    uint32_t name;
    uint32_t postfix;
    uint32_t start;
    uint32_t plain;
    bk_own_rules own;
} bk_grammar_head;

typedef struct bk_grammar_data {
    blk_grammar grammar; // As this library knows it.
    uint32_t *starts;    // Where each text is. There is room for `BK_GRAMMAR_STRINGS_MAX`.
    uint32_t *sizes;
    bk_grammar_head head;
    const uint32_t *tables[BK_GRAMMAR_TABLES];
} bk_grammar_data;

/// Finds the tables. BK_INVALID if something is not where it has to be, and BK_UNSUPPORTED if it
/// was written for another version of this library. Then nothing can be used.
bk_result bk_grammar_open(bk_grammar_data *data, const blk_grammar *grammar);

bk_name bk_grammar_text(const bk_grammar_data *data, uint32_t string);

/// How many numbers a row of that table has.
uint32_t bk_grammar_width(bk_grammar_table table);
