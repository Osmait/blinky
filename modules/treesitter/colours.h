// The query of a language: which nodes of a tree have a colour, and under which conditions. It
// never changes after it is made, so all the documents of the language share it, in any thread.
#pragma once

#include "base/arena.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/reader.h"
#include "treesitter/block.h"

#include <stdbool.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define TS_CONDITIONS_MAX 128U // Of one query. The largest of ours has less than 20.
#define TS_NAMES_MAX 128U      // Of colours.
#define TS_WORDS_MAX 16U       // That `#any-of?` may have.
#define TS_NO_VALUE UINT32_MAX

typedef enum ts_condition_kind {
    TS_CONDITION_MATCH, // `#match?`
    TS_CONDITION_WORDS, // `#eq?` and `#any-of?`
    TS_CONDITION_SAME,  // `#eq?` between two nodes.
} ts_condition_kind;

typedef struct ts_condition {
    ts_condition_kind kind;
    bool is_not;
    uint32_t pattern; // Of the query: it only holds with all its conditions.
    uint32_t capture;
    uint32_t other;               // The other capture, or how many words.
    uint32_t words[TS_WORDS_MAX]; // Strings of the query.
    bk_pattern match;
} ts_condition;

typedef enum ts_query_result {
    TS_QUERY_GOOD,
    TS_QUERY_WRONG,   // `error_at` says where.
    TS_QUERY_UNKNOWN, // It asks something that this does not know.
    TS_QUERY_FULL,    // It does not fit in its block, or in one of the limits above.
} ts_query_result;

/// The number of the app for the name of a colour, or `TS_NO_VALUE`.
typedef uint32_t (*ts_value_of)(void *context, const char *name, uint32_t name_bytes);

typedef struct ts_colours {
    ts_block block; // With the query.
    const TSLanguage *grammar;
    const TSQuery *query;
    uint32_t values[TS_NAMES_MAX]; // Of each capture.
    ts_condition conditions[TS_CONDITIONS_MAX];
    uint32_t conditions_count;
    uint32_t error_at;
} ts_colours;

typedef struct ts_colours_source {
    const TSLanguage *grammar;
    const char *query;
    uint32_t query_bytes;
    ts_value_of value_of;
    void *context;
} ts_colours_source;

/// Its block is open and empty. What `#match?` compiles in `shop` is copied to `patterns`, which
/// lives as long as this. Inside of the block nothing else is needed.
ts_query_result ts_colours_open(ts_colours *colours, const ts_colours_source *source,
    bk_pattern_workshop *shop, bk_arena *patterns);

/// Whether the conditions of a match hold in that text. A pattern that takes too long does not.
bool ts_colours_hold(const ts_colours *colours, const TSQueryMatch *match, const bk_reader *text,
    bk_pattern_room *room);
