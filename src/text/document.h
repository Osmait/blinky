// A document: its text, its undo, and the memory of both. This file creates it and destroys it.
// `text/edit.h` changes it, `text/reader.h` reads it, and `text/snapshot.h` keeps old versions.
//
// One thread at a time writes in a document. All its memory is reserved when it is created.
#pragma once

#include "base/allocator.h"
#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/history.h"
#include "text/reader.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#define ED_SNAPSHOTS_MAX 16U
#define ED_DOCUMENT_REGIONS_MAX 16U
#define ED_UNDO_RECORDS_MAX (1U << 26U)
#define ED_EDITS_MAX (1U << 20U)
#define ED_ANCHORS_MAX (1U << 20U)

typedef struct ed_document ed_document;

/// Another thread may read all of it except `next`.
typedef struct ed_snapshot {
    _Atomic uint32_t references;
    struct ed_snapshot *next; // Once released, in the list that the writer collects.
    ed_document *document;
    ed_tree_nodes nodes; // The tables when it was taken. A document that grows makes new ones.
    ed_reader reader;
    uint64_t age;
    bool is_used; // Only the writer touches it.
} ed_snapshot;

typedef enum ed_recovery_phase {
    ED_RECOVERY_NONE,
    ED_RECOVERY_RECORDS,
    ED_RECOVERY_TEXT,
} ed_recovery_phase;

/// Takes the live text out of blocks that are almost empty, a little in each edit.
typedef struct ed_recovery {
    ed_recovery_phase phase;
    bool joins;            // It also makes one piece of several small ones.
    bool is_cut;           // There was no room to join all of them.
    uint32_t join_from;    // Before this byte of the text, the last one joined them. A hint.
    uint32_t join_next;    // Where this one was cut.
    uint32_t record;       // Where it goes.
    uint32_t byte;         // Inside the text, or inside the tree of that record.
    uint32_t edits_wait;   // After one that could not start.
    uint32_t nodes_after;  // In use when the last one that joined ended.
    uint64_t cycles;       // How many have ended.
    uint64_t trees_cut;    // Moves that took many pieces out at once. They cost the most.
    uint32_t blocks_spare; // Nobody else may use the last ones.
} ed_recovery;

/// Trees that were forgotten, and whose text is still to be given back.
typedef struct ed_dying {
    uint32_t root; // The next one is in its node.
    uint32_t byte;
} ed_dying;

typedef struct ed_region {
    void *memory;
    uint64_t size_bytes;
} ed_region;

/// None can be zero.
typedef struct ed_document_limits {
    uint64_t text_bytes_max; // Of the text and its undo together.
    uint32_t undo_records_max;
    // With this many edits or less, a command that may forget old undo is never refused because of
    // the nodes it needs. It is also how many changes are told one by one.
    uint32_t edits_max;
    uint32_t anchors_max;
} ed_document_limits;

typedef struct ed_document_options {
    ed_allocator allocator;
    ed_document_limits limits;
    const uint8_t *text; // Copied. It may be NULL if there is none.
    uint64_t text_bytes;
    bool replaces_invalid; // What is not UTF-8 becomes U+FFFD. If not, it is refused.
} ed_document_options;

struct ed_document {
    ed_allocator allocator;
    ed_document_limits limits;
    ed_tree_nodes nodes;
    ed_blocks blocks;
    ed_history history;
    ed_anchors anchors;
    ed_recovery recovery;
    ed_dying dying;
    uint32_t root;

    uint64_t version;       // It only goes up.
    uint32_t content;       // Going back gives the number that there was.
    uint32_t content_count; // The last number given.
    bool newline_is_pair;   // What is written when saving: `\r\n` or `\n`.
    bool newline_is_mixed;  // The file had more than one kind.
    bool has_mark;          // The file started with a byte order mark.

    ed_change *changes; // Of the last command.
    uint32_t changes_count;

    uint64_t age; // In snapshots taken.
    ed_snapshot snapshots[ED_SNAPSHOTS_MAX];
    _Atomic(ed_snapshot *) released;

    ed_region regions[ED_DOCUMENT_REGIONS_MAX];
    uint32_t regions_count;
};

/// Allocates once. `*created` lives until it is destroyed.
ed_result ed_document_create(const ed_document_options *options, ed_document **created);

/// ED_BUSY, and nothing happens, while there are snapshots.
ed_result ed_document_destroy(ed_document *document);

/// Allocates once, to have room for more text. What was there does not move.
ed_result ed_document_reserve(ed_document *document, uint64_t text_bytes);

/// Valid until the next change of the document.
ed_reader ed_document_reader(const ed_document *document);

/// A new number for a content that was never seen.
uint32_t ed_document_content_next(ed_document *document);

/// All the memory that it asked for.
uint64_t ed_document_reserved_bytes(const ed_document *document);
