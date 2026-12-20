// Versions of a document that any thread can read while it changes.
#pragma once

#include "text/document.h"
#include "text/reader.h"

#include <stdint.h>

#define BLK_SNAPSHOTS_NONE UINT64_MAX

/// Keeps the text as it is now. It costs the same for any size. NULL if there are already
/// `BLK_SNAPSHOTS_MAX`. Only from the thread that writes.
blk_snapshot *blk_snapshot_take(blk_document *document);

/// One more owner. From any thread that has one.
void blk_snapshot_retain(blk_snapshot *snapshot);

/// From any thread. It never waits: the writer gives the memory back in one of its next edits.
void blk_snapshot_release(blk_snapshot *snapshot);

/// From any thread. Valid until the snapshot is released.
const blk_reader *blk_snapshot_reader(const blk_snapshot *snapshot);

/// Takes back what other threads released. Only for the writer.
void blk_snapshots_collect(blk_document *document);

/// The age of the oldest one that is alive, or `BLK_SNAPSHOTS_NONE`.
uint64_t blk_snapshots_oldest(const blk_document *document);
