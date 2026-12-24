#include "text/snapshot.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_snapshot *bk_snapshot_take(bk_document *document) {
    BK_ASSERT(document != NULL);
    (void)bk_snapshots_collect(document);
    for (uint32_t index = 0; index < BK_SNAPSHOTS_MAX; index += 1) {
        bk_snapshot *snapshot = &document->snapshots[index];
        if (snapshot->is_used) continue;
        document->age += 1;
        snapshot->document = document;
        snapshot->next = NULL;
        snapshot->nodes = document->nodes;
        snapshot->reader = bk_document_reader(document);
        snapshot->reader.nodes = &snapshot->nodes;
        snapshot->age = document->age;
        snapshot->is_used = true;
        bk_tree_retain(&document->nodes, document->root);
        BK_ASSERT(atomic_load_explicit(&snapshot->references, memory_order_relaxed) == 0);
        atomic_store_explicit(&snapshot->references, 1, memory_order_relaxed);
        return snapshot;
    }
    return NULL;
}

void bk_snapshot_retain(bk_snapshot *snapshot) {
    BK_ASSERT(snapshot != NULL);
    const uint32_t before = atomic_fetch_add_explicit(
        &snapshot->references, 1, memory_order_relaxed);
    BK_ASSERT(before > 0);
    BK_ASSERT(before < UINT32_MAX);
}

void bk_snapshot_release(bk_snapshot *snapshot) {
    BK_ASSERT(snapshot != NULL);
    const uint32_t before = atomic_fetch_sub_explicit(
        &snapshot->references, 1, memory_order_acq_rel);
    BK_ASSERT(before > 0);
    if (before > 1) return;
    _Atomic(bk_snapshot *) *released = &snapshot->document->released;
    bk_snapshot *first = atomic_load_explicit(released, memory_order_relaxed);
    // It repeats only when another thread released one at the same time, and there are few.
    do {
        snapshot->next = first;
    } while (!atomic_compare_exchange_weak_explicit(
        released, &first, snapshot, memory_order_release, memory_order_relaxed));
}

const bk_reader *bk_snapshot_reader(const bk_snapshot *snapshot) {
    BK_ASSERT(snapshot != NULL);
    BK_ASSERT(snapshot->reader.nodes == &snapshot->nodes);
    return &snapshot->reader;
}

bool bk_snapshots_collect(bk_document *document) {
    BK_ASSERT(document != NULL);
    if (atomic_load_explicit(&document->released, memory_order_relaxed) == NULL) return false;
    bk_snapshot *snapshot = atomic_exchange_explicit(
        &document->released, NULL, memory_order_acquire);
    for (uint32_t step = 0; step < BK_SNAPSHOTS_MAX && snapshot != NULL; step += 1) {
        BK_ASSERT(snapshot->is_used);
        bk_tree_release(&document->nodes, snapshot->reader.root);
        snapshot->is_used = false;
        snapshot = snapshot->next;
    }
    BK_ASSERT(snapshot == NULL);
    return true;
}

uint64_t bk_snapshots_oldest(const bk_document *document) {
    BK_ASSERT(document != NULL);
    uint64_t oldest = BK_SNAPSHOTS_NONE;
    for (uint32_t index = 0; index < BK_SNAPSHOTS_MAX; index += 1) {
        const bk_snapshot *snapshot = &document->snapshots[index];
        if (!snapshot->is_used) continue;
        BK_ASSERT(snapshot->age <= document->age);
        if (snapshot->age < oldest) oldest = snapshot->age;
    }
    return oldest;
}
