// The state of Monarch at the end of each line of a document, and what it needs to colour one more.
//
// A state is a number, and the same state always has the same one. So when a line ends as it did
// before, the lines after it keep their colours. There is room for so many: whoever keeps the
// states of the lines says which ones are still in use, and the others are forgotten.
#pragma once

#include "base/arena.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LEXER_NONE UINT32_MAX
#define BK_LEXER_LATE_MAX 16U
#define BK_LEXER_LATE_BYTES 8192U // Of the memory of each one.
// Letters of UTF-16, as Monaco. A longer line has no colours.
#define BK_LINE_UNITS_MAX 20000U
#define BK_LINE_BYTES_MAX 60000U // Three for each one, at most.
/// Only inside of `embedded`: the name of a language that nobody knows.
#define BK_LANGUAGE_UNKNOWN 0x80000000U

/// A state of a grammar, and the ones that it came from.
typedef struct bk_stack {
    uint32_t parent; // `BK_LEXER_NONE` for the first one.
    uint32_t name;   // As `string.double`. It may say more than the state of the grammar.
    uint32_t state;  // Where its rules are.
    uint32_t language;
    uint32_t depth;
} bk_stack;

typedef struct bk_line_state {
    uint32_t stack;
    uint32_t embedded; // The language inside, or `BK_LEXER_NONE`.
    uint32_t nested;   // The state of that language. Another number as this one.
} bk_line_state;

/// A pattern that was made while colouring.
typedef struct bk_late_pattern {
    uint32_t language;
    uint32_t rule; // `BK_INDEX_NONE` if it cannot be used again.
    uint32_t state_name;
    bool is_inside;
    uint64_t used; // When. Zero is never.
    uint8_t *memory;
    bk_pattern pattern;
} bk_late_pattern;

/// Numbers that are found by what they mean.
typedef struct bk_lexer_table {
    uint32_t *places; // Numbers plus one.
    uint32_t mask;
    uint32_t count_max;
    uint32_t count_top;
    uint32_t free_first; // Through the first field of what is free.
    uint32_t free_count;
} bk_lexer_table;

typedef struct bk_lexer_limits {
    uint32_t stacks_max;
    uint32_t lines_max;
    uint32_t names_max; // Of the ones that appear while colouring.
    uint32_t names_bytes_max;
    uint32_t ways_max;
    uint32_t marks_words;
    uint32_t steps_per_line;
    uint32_t line_units; // A line with so many letters of UTF-16 has no colours.
} bk_lexer_limits;

/// What is usual. It takes 1 MiB.
bk_lexer_limits bk_lexer_limits_usual(void);

typedef struct bk_lexer {
    const bk_languages *languages;
    bk_lexer_limits limits;
    bk_names names;
    bk_stack *stacks;
    bk_line_state *lines;
    bk_lexer_table stacks_table;
    bk_lexer_table lines_table;
    uint64_t *stacks_kept; // One bit for each one. Only while forgetting.
    uint64_t *lines_kept;
    uint64_t *names_kept;
    bk_late_pattern *late;
    uint64_t late_clock;
    bk_pattern_workshop shop; // For the late ones.
    bk_pattern_room room;
    uint8_t *line;           // A line with its `\n`.
    uint8_t *scratch;        // What comes out of replacing `$`.
    uint8_t *small;          // A text without capitals.
    bool is_full;            // Something did not fit since this was last looked at.
    bool was_full;           // The last line that was coloured had no room, so it has no colours.
    uint64_t names_version;  // Up when the number of a name may be of another one from now on.
    uint64_t states_version; // The same for the states.
} bk_lexer;

/// Over an arena that measures it only counts. The languages have to live longer.
bk_lexer bk_lexer_create(
    bk_arena *arena, const bk_languages *languages, const bk_lexer_limits *limits);

/// Forgets everything. It goes before the first line.
void bk_lexer_clear(bk_lexer *lexer);

/// The state before the first line of a text. `BK_LEXER_NONE` if there is no room.
uint32_t bk_lexer_start(bk_lexer *lexer, uint32_t language);

/// The text of a type of a token, or of the name of a state.
bk_name bk_lexer_name(const bk_lexer *lexer, uint32_t id);
/// Whether there is one with this number.
bool bk_lexer_name_is_used(const bk_lexer *lexer, uint32_t id);
uint32_t bk_lexer_name_find(const bk_lexer *lexer, bk_name name);
uint32_t bk_lexer_name_add(bk_lexer *lexer, bk_name name);

/// The number of a state, which may be new. `BK_LEXER_NONE` if there is no room, or if the grammar
/// has no such state.
uint32_t bk_lexer_stack(bk_lexer *lexer, uint32_t language, uint32_t parent, uint32_t name);
uint32_t bk_lexer_line(bk_lexer *lexer, const bk_line_state *state);

/// To make room: first open, then one call for each number that somebody still uses, and then
/// close.
void bk_lexer_keep_open(bk_lexer *lexer);
void bk_lexer_keep_state(bk_lexer *lexer, uint32_t state);
void bk_lexer_keep_name(bk_lexer *lexer, uint32_t name);
void bk_lexer_keep_close(bk_lexer *lexer);

/// For how many more there is room, of whatever has room for fewer.
uint32_t bk_lexer_room(const bk_lexer *lexer);
