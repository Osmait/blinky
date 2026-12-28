// A document: its text, its undo, and the memory of both. This file creates it and destroys it.
// `text/edit.h` changes it, `text/reader.h` reads it, and `text/snapshot.h` keeps old versions.
//
// One thread at a time writes in a document. All its memory is reserved when it is created.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/users.h"
#include "blinky.h"
#include "text/anchors.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/followers.h"
#include "text/growers.h"
#include "text/history.h"
#include "text/reader.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#define BK_SNAPSHOTS_MAX 16U
#define BK_DOCUMENT_REGIONS_MAX 32U
/// A reserve of so many bytes brings a node with it, besides a few that come with any reserve.
#define BK_DOCUMENT_NODE_BYTES 3584U
#define BK_UNDO_RECORDS_MAX (1U << 26U)
#define BK_EDITS_MAX (1U << 20U)
#define BK_ANCHORS_MAX (1U << 20U)

typedef struct bk_document bk_document;

/// Another thread may read all of it except `next`.
typedef struct bk_snapshot {
    _Atomic bool is_held;     // Nobody released it yet.
    struct bk_snapshot *next; // Once released, in the list that the writer collects.
    bk_document *document;
    bk_tree_nodes nodes; // The tables when it was taken. A document that grows makes new ones.
    bk_reader reader;
    uint64_t age;
    bool is_used; // Only the writer touches it.
} bk_snapshot;

typedef enum bk_recovery_phase {
    BK_RECOVERY_NONE,
    BK_RECOVERY_RECORDS,
    BK_RECOVERY_TEXT,
} bk_recovery_phase;

/// Takes the live text out of blocks that are almost empty, a little in each edit.
typedef struct bk_recovery {
    bk_recovery_phase phase;
    bool joins;         // It also makes one piece of several small ones.
    bool is_cut;        // There was no room to join all of them.
    uint32_t join_from; // Before this byte of the text, the last one joined them. A hint.
    uint32_t join_next; // Where this one was cut.
    // Where it goes. In the text, the first record that somebody changed since it saw them.
    uint32_t record;
    uint32_t byte;         // Inside the text, or inside the tree of that record.
    uint32_t text_byte;    // In the records, where it goes on with the text.
    uint32_t edits_wait;   // After one that could not start.
    uint32_t nodes_after;  // In use when the last one that joined ended.
    uint64_t cycles;       // How many have ended.
    uint64_t trees_cut;    // Moves that took many pieces out at once. They cost the most.
    uint32_t blocks_spare; // Nobody else may use the last ones.
} bk_recovery;

/// Trees that were forgotten, and whose text is still to be given back.
typedef struct bk_dying {
    uint32_t root; // The next one is in its node.
    uint32_t byte;
} bk_dying;

typedef struct bk_region {
    void *memory;
    uint64_t size_bytes;
} bk_region;

/// None can be zero but the last one.
typedef struct bk_document_limits {
    uint64_t text_bytes_max; // Of the text and its undo together.
    uint32_t undo_records_max;
    // With this many edits or less in its step of undo, a command that may forget old undo is never
    // refused because of the nodes it needs, and neither is its undo.
    uint32_t edits_max;
    // How many changes of a command are told one by one. Zero is as `edits_max`.
    uint32_t changes_max;
    uint32_t anchors_max;
} bk_document_limits;

typedef struct bk_document_options {
    blk_allocator allocator;
    bk_document_limits limits;
    const uint8_t *text; // Copied. It may be NULL if there is none.
    uint64_t text_bytes;
    bool replaces_invalid; // What is not UTF-8 becomes U+FFFD. If not, it is refused.
    bool refuses_undo;     // As the one of the document.
} bk_document_options;

struct bk_document {
    blk_allocator allocator;
    bk_document_limits limits;
    bk_tree_nodes nodes;
    bk_blocks blocks;
    bk_history history;
    bk_anchors anchors;
    bk_followers followers;
    bk_grower *growers; // The first one, or NULL.
    bk_authorship authorship;
    bk_users users; // Editors and colours, which do not follow it.
    bk_recovery recovery;
    bk_dying dying;
    uint32_t root;

    uint64_t version;       // It only goes up.
    uint64_t version_held;  // The last one with a `BK_SNAPSHOT_HOLDS_MEMORY`, or UINT64_MAX.
    uint64_t content;       // Going back gives the number that there was.
    uint64_t content_count; // The last number given, up to BK_CONTENT_MAX.
    bool newline_is_pair;   // What is written when saving: `\r\n` or `\n`.
    bool newline_is_mixed;  // The file had more than one kind.
    bool has_mark;          // The file started with a byte order mark.
    bool is_group_open;     // `text/edit.h` says what it is.
    bool refuses_undo;      // To the app. The core may take out what it did itself.
    bool is_locked;         // An editor is in the middle of a sequence: `bk_document_lock`.

    // Of the last command. If it made several edits (`bk_document_gather`), the ones of the last
    // edit start at `changes_first`, and the ones before may be told as one that covers them.
    bk_change *changes; // One more than `edits_max`, for that one.
    uint32_t changes_count;
    uint32_t changes_first;
    uint64_t changes_since; // The version that the first one of them found.
    bool is_keeping;        // The last group of undo: `bk_document_keep`.
    // How many of the next edits have their room, and the work of `bk_room_tidy` done.
    uint32_t edits_ready;
    bool is_gathering; // A command is not over.
    bool is_gathered;  // It has some edit already.

    bk_reader shown; // What the app is reading, until the next change.
    uint64_t age;    // In snapshots taken.
    bk_snapshot snapshots[BK_SNAPSHOTS_MAX];
    _Atomic(bk_snapshot *) released;

    bk_region regions[BK_DOCUMENT_REGIONS_MAX];
    uint32_t regions_count;
};

/// Allocates once. `*created` lives until it is destroyed.
bk_result bk_document_create(const bk_document_options *options, bk_document **created);

/// BK_BUSY, and nothing happens, while there are snapshots or an author.
bk_result bk_document_destroy(bk_document *document);

/// Allocates once, to have room for more text, and once for each of its growers. What was there
/// does not move. If any of them cannot, nothing changes.
bk_result bk_document_reserve(bk_document *document, uint64_t text_bytes);

/// Valid until the next change of the document.
bk_reader bk_document_reader(const bk_document *document);

/// A new number for a content that was never seen.
uint64_t bk_document_content_next(bk_document *document);

/// All the memory that it asked for.
uint64_t bk_document_reserved_bytes(const bk_document *document);

/// An editor is in the middle of a sequence, such as a paste and then its indentation, that waits
/// for tokens of the text in the middle (D15). Until `bk_document_unlock`, edits, undo, redo and
/// the kind of line break answer BK_BUSY and change nothing.
void bk_document_lock(bk_document *document);
void bk_document_unlock(bk_document *document);
