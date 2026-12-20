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
#define ED_RECORD_PIECE_BYTES_MAX 4096U

/// Free blocks that an edit may not take, because the recovery needs them to end.
uint32_t ed_recovery_blocks_kept(const ed_document *document);

/// Whether it is time to start.
bool ed_recovery_is_due(const ed_document *document);

/// Chooses the blocks to leave. False if there would be nothing to win. It can also be asked to
/// make one piece of several small ones, which gives nodes back.
bool ed_recovery_start(ed_document *document, bool joins_asked);

/// Does one step. False if it needs nodes that are not there.
bool ed_recovery_step(ed_document *document);

/// What every edit must tell: these bytes changed for others.
void ed_recovery_follow(ed_document *document, const ed_change *change);

/// A record was swapped with the text, so what was seen of both has to be seen again.
void ed_recovery_follow_record(ed_document *document, uint32_t record, const ed_change *change);

/// There is a new record in this place, and nobody has seen it.
void ed_recovery_follow_added(ed_document *document, uint32_t record);

/// The oldest record went away.
void ed_recovery_follow_removed_first(ed_document *document);

/// Nobody has a tree any more. Its text is given back in steps.
void ed_dying_add(ed_document *document, uint32_t root);

/// Gives back a few records and one leaf of what was forgotten. False if there was nothing.
bool ed_dying_step(ed_document *document);

/// The text of a record is not needed. The record is left empty.
void ed_record_drop(ed_document *document, ed_record *record);

/// The longest piece that a record keeps without a tree.
uint32_t ed_record_piece_bytes_max(const ed_document *document);
