// Gives back the memory of text that nobody needs. Blocks hold text that is alive next to text that
// is not, so the live part is copied to the last block until some blocks are empty. ADR 0004 has
// the measurements.
//
// It goes in steps, with a few in each edit. What a person sees never changes.
#pragma once

#include "text/change.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

/// A removed piece up to this size stays in its record. A longer one needs a tree.
#define BLK_RECORD_PIECE_BYTES_MAX 4096U

/// Free blocks that an edit may not take, because the recovery needs them to end.
uint32_t blk_recovery_blocks_kept(const blk_document *document);

/// Whether it is time to start.
bool blk_recovery_is_due(const blk_document *document);

/// Chooses the blocks to leave. False if there would be nothing to win. It can also be asked to
/// make one piece of several small ones, which gives nodes back.
bool blk_recovery_start(blk_document *document, bool joins_asked);

/// Does one step. False if it needs nodes that are not there.
bool blk_recovery_step(blk_document *document);

/// What every edit must tell: these bytes changed for others.
void blk_recovery_follow(blk_document *document, const blk_change *change);

/// A record was swapped with the text, so what was seen of both has to be seen again.
void blk_recovery_follow_record(blk_document *document, uint32_t record, const blk_change *change);

/// There is a new record in this place, and nobody has seen it.
void blk_recovery_follow_added(blk_document *document, uint32_t record);

/// The oldest record went away.
void blk_recovery_follow_removed_first(blk_document *document);

/// Nobody has a tree any more. Its text is given back in steps.
void blk_dying_add(blk_document *document, uint32_t root);

/// Gives back a few records and one leaf of what was forgotten. False if there was nothing.
bool blk_dying_step(blk_document *document);

/// The text of a record is not needed. The record is left empty.
void blk_record_drop(blk_document *document, blk_record *record);

/// The longest piece that a record keeps without a tree.
uint32_t blk_record_piece_bytes_max(const blk_document *document);
