// Versions of a document that any thread can read while it changes.
#pragma once

#include "text/document.h"
#include "text/reader.h"

#include <stdint.h>

#define ED_SNAPSHOTS_NONE UINT64_MAX

/// Keeps the text as it is now. It costs the same for any size. NULL if there are already
/// `ED_SNAPSHOTS_MAX`. Only from the thread that writes.
ed_snapshot *ed_snapshot_take(ed_document *document);

/// One more owner. From any thread that has one.
void ed_snapshot_retain(ed_snapshot *snapshot);

/// From any thread. It never waits: the writer gives the memory back in one of its next edits.
void ed_snapshot_release(ed_snapshot *snapshot);

/// From any thread. Valid until the snapshot is released.
const ed_reader *ed_snapshot_reader(const ed_snapshot *snapshot);

/// Takes back what other threads released. Only for the writer.
void ed_snapshots_collect(ed_document *document);

/// The age of the oldest one that is alive, or `ED_SNAPSHOTS_NONE`.
uint64_t ed_snapshots_oldest(const ed_document *document);
