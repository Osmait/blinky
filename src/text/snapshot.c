#include "text/snapshot.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_snapshot *blk_snapshot_take(blk_document *document) {
    BLK_ASSERT(document != NULL);
    blk_snapshots_collect(document);
    for (uint32_t index = 0; index < BLK_SNAPSHOTS_MAX; index += 1) {
        blk_snapshot *snapshot = &document->snapshots[index];
        if (snapshot->is_used) continue;
        document->age += 1;
        snapshot->document = document;
        snapshot->next = NULL;
        snapshot->nodes = document->nodes;
        snapshot->reader = blk_document_reader(document);
        snapshot->reader.nodes = &snapshot->nodes;
        snapshot->age = document->age;
        snapshot->is_used = true;
        blk_tree_retain(&document->nodes, document->root);
        BLK_ASSERT(atomic_load_explicit(&snapshot->references, memory_order_relaxed) == 0);
        atomic_store_explicit(&snapshot->references, 1, memory_order_relaxed);
        return snapshot;
    }
    return NULL;
}

void blk_snapshot_retain(blk_snapshot *snapshot) {
    BLK_ASSERT(snapshot != NULL);
    const uint32_t before = atomic_fetch_add_explicit(
        &snapshot->references, 1, memory_order_relaxed);
    BLK_ASSERT(before > 0);
    BLK_ASSERT(before < UINT32_MAX);
}

void blk_snapshot_release(blk_snapshot *snapshot) {
    BLK_ASSERT(snapshot != NULL);
    const uint32_t before = atomic_fetch_sub_explicit(
        &snapshot->references, 1, memory_order_acq_rel);
    BLK_ASSERT(before > 0);
    if (before > 1) return;
    _Atomic(blk_snapshot *) *released = &snapshot->document->released;
    blk_snapshot *first = atomic_load_explicit(released, memory_order_relaxed);
    // It repeats only when another thread released one at the same time, and there are few.
    do {
        snapshot->next = first;
    } while (!atomic_compare_exchange_weak_explicit(
        released, &first, snapshot, memory_order_release, memory_order_relaxed));
}

const blk_reader *blk_snapshot_reader(const blk_snapshot *snapshot) {
    BLK_ASSERT(snapshot != NULL);
    BLK_ASSERT(snapshot->reader.nodes == &snapshot->nodes);
    return &snapshot->reader;
}

void blk_snapshots_collect(blk_document *document) {
    BLK_ASSERT(document != NULL);
    if (atomic_load_explicit(&document->released, memory_order_relaxed) == NULL) return;
    blk_snapshot *snapshot = atomic_exchange_explicit(
        &document->released, NULL, memory_order_acquire);
    for (uint32_t step = 0; step < BLK_SNAPSHOTS_MAX && snapshot != NULL; step += 1) {
        BLK_ASSERT(snapshot->is_used);
        blk_tree_release(&document->nodes, snapshot->reader.root);
        snapshot->is_used = false;
        snapshot = snapshot->next;
    }
    BLK_ASSERT(snapshot == NULL);
}

uint64_t blk_snapshots_oldest(const blk_document *document) {
    BLK_ASSERT(document != NULL);
    uint64_t oldest = BLK_SNAPSHOTS_NONE;
    for (uint32_t index = 0; index < BLK_SNAPSHOTS_MAX; index += 1) {
        const blk_snapshot *snapshot = &document->snapshots[index];
        if (!snapshot->is_used) continue;
        BLK_ASSERT(snapshot->age <= document->age);
        if (snapshot->age < oldest) oldest = snapshot->age;
    }
    return oldest;
}
