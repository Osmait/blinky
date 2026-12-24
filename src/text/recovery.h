// Gives back the memory of text that nobody needs. Blocks hold text that is alive next to text that
// is not, so the live part is copied to the last block until some blocks are empty. ADR 0004 has
// the measurements.
//
// It goes in steps, with a few in each edit. What a person sees never changes.
#pragma once

#include "base/tree.h"
#include "text/change.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

/// A removed piece up to this size stays in its record. A longer one needs a tree.
#define BK_RECORD_PIECE_BYTES_MAX 4096U

/// Free blocks that an edit may not take, because the recovery needs them to end.
uint32_t bk_recovery_blocks_kept(const bk_document *document);

/// Whether it is time to start.
bool bk_recovery_is_due(const bk_document *document);

/// Chooses the blocks to leave. False if there would be nothing to win. It can also be asked to
/// make one piece of several small ones, which gives nodes back.
bool bk_recovery_start(bk_document *document, bool joins_asked);

/// Does one step. False if it needs nodes that are not there.
bool bk_recovery_step(bk_document *document);

/// What every edit must tell: these bytes changed for others.
void bk_recovery_follow(bk_document *document, const bk_change *change);

/// A record was swapped with the text, so what was seen of both has to be seen again.
void bk_recovery_follow_record(bk_document *document, uint32_t record, const bk_change *change);

/// There is a new record in this place, and nobody has seen it.
void bk_recovery_follow_added(bk_document *document, uint32_t record);

/// The oldest record went away.
void bk_recovery_follow_removed_first(bk_document *document);

/// Nobody has a tree any more. Its text is given back in steps.
void bk_dying_add(bk_document *document, uint32_t root);

/// Gives back a few records and one leaf of what was forgotten. False if there was nothing.
bool bk_dying_step(bk_document *document);

/// What a change took out of a tree, as `bk_tree_replace` gives it, is not needed.
void bk_removed_drop(bk_document *document, const bk_tree_run *removed, uint32_t tree);

/// The text of a record is not needed. The record is left empty.
void bk_record_drop(bk_document *document, bk_record *record);

/// The longest piece that a record keeps without a tree.
uint32_t bk_record_piece_bytes_max(const bk_document *document);
