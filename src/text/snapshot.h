// Versions of a document that any thread can read while it changes.
#pragma once

#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_SNAPSHOTS_NONE UINT64_MAX

/// Keeps the text as it is now. It costs the same for any size. NULL if there are already
/// `BK_SNAPSHOTS_MAX`. Only from the thread that writes.
bk_snapshot *bk_snapshot_take(bk_document *document);

/// One more owner. From any thread that has one.
void bk_snapshot_retain(bk_snapshot *snapshot);

/// From any thread. It never waits: the writer gives the memory back in one of its next edits.
void bk_snapshot_release(bk_snapshot *snapshot);

/// From any thread. Valid until the snapshot is released.
const bk_reader *bk_snapshot_reader(const bk_snapshot *snapshot);

/// Takes back what other threads released, and says whether there was any. Only for the writer.
bool bk_snapshots_collect(bk_document *document);

/// The age of the oldest one that is alive, or `BK_SNAPSHOTS_NONE`.
uint64_t bk_snapshots_oldest(const bk_document *document);
