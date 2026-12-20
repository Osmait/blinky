#include "text/snapshot.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

ed_snapshot *ed_snapshot_take(ed_document *document) {
    ED_ASSERT(document != NULL);
    ed_snapshots_collect(document);
    for (uint32_t index = 0; index < ED_SNAPSHOTS_MAX; index += 1) {
        ed_snapshot *snapshot = &document->snapshots[index];
        if (snapshot->is_used) continue;
        document->age += 1;
        snapshot->document = document;
        snapshot->next = NULL;
        snapshot->nodes = document->nodes;
        snapshot->reader = ed_document_reader(document);
        snapshot->reader.nodes = &snapshot->nodes;
        snapshot->age = document->age;
        snapshot->is_used = true;
        ed_tree_retain(&document->nodes, document->root);
        ED_ASSERT(atomic_load_explicit(&snapshot->references, memory_order_relaxed) == 0);
        atomic_store_explicit(&snapshot->references, 1, memory_order_relaxed);
        return snapshot;
    }
    return NULL;
}

void ed_snapshot_retain(ed_snapshot *snapshot) {
    ED_ASSERT(snapshot != NULL);
    const uint32_t before = atomic_fetch_add_explicit(
        &snapshot->references, 1, memory_order_relaxed);
    ED_ASSERT(before > 0);
    ED_ASSERT(before < UINT32_MAX);
}

void ed_snapshot_release(ed_snapshot *snapshot) {
    ED_ASSERT(snapshot != NULL);
    const uint32_t before = atomic_fetch_sub_explicit(
        &snapshot->references, 1, memory_order_acq_rel);
    ED_ASSERT(before > 0);
    if (before > 1) return;
    _Atomic(ed_snapshot *) *released = &snapshot->document->released;
    ed_snapshot *first = atomic_load_explicit(released, memory_order_relaxed);
    // It repeats only when another thread released one at the same time, and there are few.
    do {
        snapshot->next = first;
    } while (!atomic_compare_exchange_weak_explicit(
        released, &first, snapshot, memory_order_release, memory_order_relaxed));
}

const ed_reader *ed_snapshot_reader(const ed_snapshot *snapshot) {
    ED_ASSERT(snapshot != NULL);
    ED_ASSERT(snapshot->reader.nodes == &snapshot->nodes);
    return &snapshot->reader;
}

void ed_snapshots_collect(ed_document *document) {
    ED_ASSERT(document != NULL);
    if (atomic_load_explicit(&document->released, memory_order_relaxed) == NULL) return;
    ed_snapshot *snapshot = atomic_exchange_explicit(
        &document->released, NULL, memory_order_acquire);
    for (uint32_t step = 0; step < ED_SNAPSHOTS_MAX && snapshot != NULL; step += 1) {
        ED_ASSERT(snapshot->is_used);
        ed_tree_release(&document->nodes, snapshot->reader.root);
        snapshot->is_used = false;
        snapshot = snapshot->next;
    }
    ED_ASSERT(snapshot == NULL);
}

uint64_t ed_snapshots_oldest(const ed_document *document) {
    ED_ASSERT(document != NULL);
    uint64_t oldest = ED_SNAPSHOTS_NONE;
    for (uint32_t index = 0; index < ED_SNAPSHOTS_MAX; index += 1) {
        const ed_snapshot *snapshot = &document->snapshots[index];
        if (!snapshot->is_used) continue;
        ED_ASSERT(snapshot->age <= document->age);
        if (snapshot->age < oldest) oldest = snapshot->age;
    }
    return oldest;
}
