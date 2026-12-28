// From the text of a pattern to a tree. Everything that it needs is in a workshop, which can be
// used again for the next pattern.
#pragma once

#include "base/arena.h"
#include "rules/pattern.h"
#include "rules/pattern_set.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_NODE_NONE UINT16_MAX
#define BK_PATTERN_DEPTH_MAX 64U
#define BK_PATTERN_TASKS_MAX ((4U * BK_PATTERN_DEPTH_MAX) + 8U)

typedef enum bk_pattern_error {
    BK_PATTERN_GOOD,
    BK_PATTERN_WRONG,     // JavaScript would not take it either.
    BK_PATTERN_UNKNOWN,   // JavaScript has it, and this engine does not.
    BK_PATTERN_TOO_LARGE, // For the workshop.
} bk_pattern_error;

typedef enum bk_node_kind {
    BK_NODE_SEQUENCE, // What is inside, one after the other.
    BK_NODE_CHOICE,   // One of the sequences inside, the first one that fits.
    BK_NODE_SET,
    BK_NODE_REPEAT,
    BK_NODE_GROUP,
    BK_NODE_LOOK,
    BK_NODE_REFERENCE,
    BK_NODE_ASSERT,
} bk_node_kind;

typedef struct bk_pattern_node {
    uint8_t kind;
    uint8_t op; // Of an assertion or a look: the `bk_pattern_kind`. Of a reference: one if the
                // case does not count.
    bool is_lazy;
    bool is_back;
    bool may_be_empty;
    bool is_first_wide; // It may start with a letter that is not ASCII.
    uint16_t inside;    // The first node inside.
    uint16_t next;      // In the same list.
    uint16_t value;     // The set, the group, whether an assertion is wide, or how far a look goes.
    uint16_t least;
    uint16_t most;
    uint16_t groups_first; // Inside of a repetition.
    uint16_t groups_count;
    uint64_t first[2]; // The letters of ASCII where it may start.
} bk_pattern_node;

typedef struct bk_pattern_name {
    uint32_t start; // In the source.
    uint32_t size;
} bk_pattern_name;

/// Something that is open: a parenthesis, or the whole pattern.
typedef struct bk_pattern_frame {
    uint8_t kind; // Of the node that it will be. A sequence if it is only a parenthesis.
    uint8_t op;
    bool is_back;
    uint16_t group;       // Or how far back a look goes.
    uint16_t items_first; // Of the sequence of now.
    uint16_t items_last;
    uint16_t choices_first; // The sequences before it.
    uint16_t choices_last;
    uint16_t groups_before;
    uint32_t flags; // The ones outside.
} bk_pattern_frame;

typedef struct bk_pattern_limits {
    uint32_t nodes_max; // Below 65,535.
    uint32_t ops_max;
    uint32_t sets_max;
    uint32_t ranges_max;
    uint32_t drafts_max; // Ranges of one set, before they are joined.
} bk_pattern_limits;

/// A node whose program is being written, and how far it is.
typedef struct bk_pattern_task {
    uint16_t node;
    uint16_t child; // The next one inside.
    uint16_t turn;  // Of a repetition.
    uint16_t loop;
    uint32_t mark;  // An op that does not know yet where it goes.
    uint32_t jumps; // A list of them, through `to`.
    uint32_t ops;   // How many there were when the turn of a repetition started.
} bk_pattern_task;

typedef struct bk_pattern_workshop {
    bk_pattern_limits limits;
    bk_pattern_node *nodes;
    bk_pattern_op *ops;
    bk_pattern_set *sets;
    bk_pattern_range *ranges;
    bk_pattern_frame *frames;
    bk_pattern_task *tasks;
    bk_set_draft draft;
    bk_set_draft part; // Of what is joined to the other one.
    bk_set_draft other;
    uint32_t nodes_count;
    uint32_t ops_count;
    uint32_t sets_count;
    uint32_t ranges_count;
    uint32_t frames_count;
    uint32_t tasks_count;

    const uint8_t *source;
    uint32_t source_bytes;
    uint16_t root; // The node of the whole pattern.
    uint32_t at;
    uint32_t flags;  // In the parenthesis that is open.
    uint32_t groups; // With the whole match.
    uint32_t groups_total;
    uint32_t loops;
    bool has_references;
    bool has_names;
    bk_pattern_error error;                       // The first one.
    bk_pattern_name names[BK_PATTERN_GROUPS_MAX]; // Also of the groups that come later.
} bk_pattern_workshop;

bk_pattern_workshop bk_pattern_workshop_create(bk_arena *arena, const bk_pattern_limits *limits);

/// Keeps the first error, and answers `BK_NODE_NONE`.
uint16_t bk_pattern_fail(bk_pattern_workshop *shop, bk_pattern_error error);

/// The set that a node is, if there is nothing more in it. `(?:a)` is the same as `a`. NULL if it
/// is something else.
const bk_pattern_node *bk_pattern_node_set(const bk_pattern_workshop *shop, uint16_t node);

/// Reads a pattern, which has to be UTF-8, and answers the node of all of it. `BK_NODE_NONE` if
/// there is an error.
uint16_t bk_pattern_parse(
    bk_pattern_workshop *shop, const uint8_t *source, uint32_t source_bytes, uint32_t flags);

/// The number of a group of the last pattern by its name, or zero if there is none.
uint32_t bk_pattern_group_named(const bk_pattern_workshop *shop, const char *name);
