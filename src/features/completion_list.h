// The proposals of a list in their first order, as `provideSuggestionItems` of Monaco leaves them:
// by `sortText`, then by label, and then by kind. The texts that are compared are copied here.
#pragma once

#include "base/arena.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// The app has up to so many sources of proposals, each one with its number.
#define BK_COMPLETION_SOURCES_MAX 64U

/// `CompletionItemKind` of Monaco, whose numbers decide the order of two that are the same in all
/// the rest. The ones of LSP are others.
typedef enum bk_completion_kind {
    BK_COMPLETION_METHOD,
    BK_COMPLETION_FUNCTION,
    BK_COMPLETION_CONSTRUCTOR,
    BK_COMPLETION_FIELD,
    BK_COMPLETION_VARIABLE,
    BK_COMPLETION_CLASS,
    BK_COMPLETION_STRUCT,
    BK_COMPLETION_INTERFACE,
    BK_COMPLETION_MODULE,
    BK_COMPLETION_PROPERTY,
    BK_COMPLETION_EVENT,
    BK_COMPLETION_OPERATOR,
    BK_COMPLETION_UNIT,
    BK_COMPLETION_VALUE,
    BK_COMPLETION_CONSTANT,
    BK_COMPLETION_ENUM,
    BK_COMPLETION_ENUM_MEMBER,
    BK_COMPLETION_KEYWORD,
    BK_COMPLETION_TEXT,
    BK_COMPLETION_COLOR,
    BK_COMPLETION_FILE,
    BK_COMPLETION_REFERENCE,
    BK_COMPLETION_CUSTOM_COLOR,
    BK_COMPLETION_FOLDER,
    BK_COMPLETION_TYPE_PARAMETER,
    BK_COMPLETION_USER,
    BK_COMPLETION_ISSUE,
    BK_COMPLETION_TOOL,
    BK_COMPLETION_SNIPPET,
    BK_COMPLETION_KINDS,
} bk_completion_kind;

/// `snippetSuggestions`: where the snippets go. BK_COMPLETION_SNIPPETS_NONE leaves them out.
typedef enum bk_completion_snippets {
    BK_COMPLETION_SNIPPETS_INLINE,
    BK_COMPLETION_SNIPPETS_TOP,
    BK_COMPLETION_SNIPPETS_BOTTOM,
    BK_COMPLETION_SNIPPETS_NONE,
} bk_completion_snippets;

/// A range of the text as it was when the list was asked, in lines and units of UTF-16.
typedef struct bk_completion_range {
    uint32_t line;
    uint32_t start;
    uint32_t line_end;
    uint32_t end;
} bk_completion_range;

/// What the app gives. The texts are copied, and they have to be valid UTF-8.
typedef struct bk_completion_proposal {
    bk_name label;
    bk_name filter; // `filterText`, or a NULL text to filter by the label.
    bk_name sort;   // `sortText`, or nothing to sort by the label.
    bk_name insert; // `insertText`.
    /// What it takes the place of when it is inserted, and in the mode `replace`. Both start at the
    /// same place of the line where the list was asked. Without `has_range`, the word there.
    bk_completion_range range_insert;
    bk_completion_range range_replace;
    bk_completion_kind kind;
    uint32_t id; // Of the app.
    bool has_range;
    bool is_snippet; // `InsertAsSnippet`.
    /// `KeepWhitespace`: its lines are not indented as the one of the cursor.
    bool is_keeping_blanks;
    bool is_preselected; // `preselect`.
    bool is_deprecated;
    bool has_edits; // `additionalTextEdits`, that the app gives when it is accepted.
} bk_completion_proposal;

#define BK_COMPLETION_IS_SNIPPET (1U << 0U)
#define BK_COMPLETION_KEEPS_BLANKS (1U << 1U)
#define BK_COMPLETION_IS_PRESELECTED (1U << 2U)
#define BK_COMPLETION_HAS_EDITS (1U << 3U)
#define BK_COMPLETION_HAS_FILTER (1U << 4U)
#define BK_COMPLETION_IS_ALIKE (1U << 5U) // Its filter text and its label only change the case.
#define BK_COMPLETION_IS_INCOMPLETE (1U << 6U)

/// A proposal as it is kept. Its texts are one after another, from the label on.
typedef struct bk_completion_item {
    uint64_t letters; // The ones of the text that is filtered (`bk_fuzzy_letters`).
    uint32_t label;
    uint32_t label_bytes;
    uint32_t filter;
    uint32_t filter_bytes;
    uint32_t sort; // In lower case.
    uint32_t sort_bytes;
    uint32_t insert;
    uint32_t insert_bytes;
    uint32_t place; // Where the list was asked, in units of the line, and its range there.
    uint32_t start;
    uint32_t insert_end;
    uint32_t replace_end;
    uint32_t id;
    uint8_t source;
    uint8_t kind;
    uint8_t flags;
} bk_completion_item;

typedef struct bk_completion_list {
    bk_completion_item *items;
    uint8_t *texts;
    uint64_t *keys;  // One for each item, for whoever needs them.
    uint32_t *order; // The same, twice: numbers of items.
    uint32_t *spare;
    uint32_t count;
    uint32_t count_max;
    uint32_t texts_used;
    uint32_t texts_max;
    uint32_t invalid_count; // They are left out, as Monaco does when it filters.
    uint32_t missing_count; // These did not fit.
} bk_completion_list;

/// Which ones to leave out, and where the word is for the ones without a range.
typedef struct bk_completion_add {
    uint32_t source;
    bool is_incomplete;
    bool has_deprecated;   // `suggest.showDeprecated`.
    uint32_t hidden_kinds; // A bit for each kind.
    uint32_t line;         // Where it was asked, in units, and the word there.
    uint32_t place;
    uint32_t word_start;
    uint32_t word_end;
} bk_completion_add;

bk_completion_list bk_completion_list_create(
    bk_arena *arena, uint32_t count_max, uint32_t texts_max);

/// Leaves only the ones of some sources: a bit for each one. `from` has the ones that may stay in
/// their order, or is NULL for all of them.
void bk_completion_list_keep(
    bk_completion_list *list, uint64_t sources, const uint32_t *from, uint32_t from_count);

/// Adds a proposal at the end, if it is one to show. False if it did not fit.
bool bk_completion_list_add(
    bk_completion_list *list, const bk_completion_add *add, const bk_completion_proposal *proposal);

/// Puts them in order. Two that are the same stay as they came.
void bk_completion_list_sort(bk_completion_list *list, bk_completion_snippets snippets);

bk_name bk_completion_item_label(const bk_completion_list *list, uint32_t index);
bk_name bk_completion_item_filter(const bk_completion_list *list, uint32_t index);
bk_name bk_completion_item_insert(const bk_completion_list *list, uint32_t index);
