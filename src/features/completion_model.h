// Which proposals match what is written before the cursor, and in what order they are seen: the
// `CompletionModel` of Monaco.
#pragma once

#include "base/arena.h"
#include "features/completion_list.h"
#include "features/fuzzy.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// How much of the line before the cursor is kept.
#define BK_COMPLETION_LINE_BYTES_MAX 4096U

typedef struct bk_completion_model_options {
    bk_completion_snippets snippets;
    bool is_graceful;     // `suggest.filterGraceful`: letters may be swapped.
    bool is_weak_allowed; // The opposite of `suggest.matchOnWordStartOnly`.
} bk_completion_model_options;

/// The line before the cursor.
typedef struct bk_completion_line {
    bk_name text;    // Its last bytes, up to BK_COMPLETION_LINE_BYTES_MAX.
    uint32_t column; // Of the cursor, in units of the whole line.
} bk_completion_line;

/// The last proposals that were looked at.
typedef struct bk_completion_source {
    uint32_t count;
    bool is_incomplete;
} bk_completion_source;

/// The list belongs to whoever has the model, and does not change while it filters.
typedef struct bk_completion_model {
    bk_completion_list *list;
    const uint32_t *distances; // One for each item, or NULL.
    bk_fuzzy_room fuzzy;
    bk_completion_model_options options;
    uint8_t *line;
    uint32_t line_bytes;
    uint32_t column;
    // Three lists of numbers of items, which change places: two are of the list.
    uint32_t *shown;
    uint32_t *from;
    uint32_t *spare;
    uint32_t *own;
    uint32_t shown_count;
    uint32_t from_count;
    bool is_from_all;         // Every item was looked at, in their first order.
    bool is_ready;            // It has filtered at least once.
    bool is_graceful_now;     // Of the last time: with too many it is not.
    uint32_t pattern_units;   // The word that is in `pattern` has so many, before it is cut.
    uint32_t pattern_blanks;  // And so many blanks at the start.
    uint64_t pattern_letters; // From `pattern_start` on.
    uint32_t pattern_start;
    bk_fuzzy_pattern pattern;
    bk_fuzzy_text word;
    bk_completion_source sources[BK_COMPLETION_SOURCES_MAX];
} bk_completion_model;

/// The list has to live as long as the model.
void bk_completion_model_create(
    bk_completion_model *model, bk_arena *arena, bk_completion_list *list);

/// Starts again, after the list changed. `distances` are borrowed until the next time.
void bk_completion_model_open(bk_completion_model *model,
    const bk_completion_model_options *options, const uint32_t *distances);

/// Filters and puts in order. With the same line as before nothing changes, and after some letters
/// more only the ones that matched are looked at.
void bk_completion_model_filter(bk_completion_model *model, const bk_completion_line *line);

/// The same, but every proposal is looked at again.
void bk_completion_model_filter_all(bk_completion_model *model, const bk_completion_line *line);

/// The number in the list of one that is seen.
uint32_t bk_completion_model_item(const bk_completion_model *model, uint32_t at);
int32_t bk_completion_model_score(const bk_completion_model *model, uint32_t at);

/// The letters of the label that matched, in bytes, from the first one to the last one.
void bk_completion_model_places(
    bk_completion_model *model, uint32_t at, uint32_t *places, uint32_t *count);

/// The sources whose lists are not complete, of the proposals that were looked at the last time.
uint64_t bk_completion_model_incomplete(const bk_completion_model *model);

/// Leaves in the list only the ones of some sources that were looked at the last time. After it,
/// `bk_completion_model_open` has to be called.
void bk_completion_model_keep(bk_completion_model *model, uint64_t sources);
