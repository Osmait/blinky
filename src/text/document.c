#include "text/document.h"
#include "text/change.h"

#include "base/allocator.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "text/anchors.h"
#include "text/append.h"
#include "text/blocks.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/snapshot.h"
#include "text/source.h"

#include <stdalign.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// With this many blocks or less, they are small, so that a small document stays small.
#define BLOCKS_SMALL_MAX 256U
#define NODES_LEAST 40U
#define NODES_PER_EDIT 2U

static const uint8_t document_mark[] = {0xEF, 0xBB, 0xBF};

/// How much of each thing a limit needs. `docs/budgets/text.md` has the reasons.
typedef struct document_plan {
    uint32_t block_log2;
    uint32_t blocks;
    uint32_t blocks_spare;
    uint32_t nodes;
} document_plan;

static uint32_t plan_block_log2(uint64_t text_bytes) {
    uint32_t log2 = ED_BLOCK_LOG2_MIN;
    while (log2 < ED_BLOCK_LOG2_MAX && (text_bytes >> log2) > BLOCKS_SMALL_MAX) log2 += 1;
    ED_ASSERT(log2 >= ED_BLOCK_LOG2_MIN);
    ED_ASSERT(log2 <= ED_BLOCK_LOG2_MAX);
    return log2;
}

static document_plan document_plan_make(
    uint64_t text_bytes, uint32_t block_log2, uint32_t edits_max) {
    ED_ASSERT(text_bytes > 0);
    ED_ASSERT(text_bytes <= UINT32_MAX);
    const uint32_t room = (1U << block_log2) - 1U;
    const uint32_t text_blocks = ((uint32_t)text_bytes / room) + 1U;
    const uint32_t spare = (text_blocks / 32U) + 3U;
    ED_ASSERT(edits_max <= ED_EDITS_MAX);
    const uint32_t nodes = ((uint32_t)text_bytes / 256U / 14U) + NODES_LEAST +
                           (NODES_PER_EDIT * edits_max);
    const uint32_t rest = nodes % ED_TREE_CHUNK_NODES;
    return (document_plan){
        .block_log2 = block_log2,
        .blocks = text_blocks + (text_blocks / 15U) + spare + 3U,
        .blocks_spare = spare,
        .nodes = rest == 0 ? nodes : nodes + ED_TREE_CHUNK_NODES - rest,
    };
}

static bool limits_are_valid(const ed_document_limits *limits) {
    ED_ASSERT(limits != NULL);
    ED_ASSERT(ED_EDITS_MAX < UINT32_MAX / 64U);
    if (limits->text_bytes_max == 0 || limits->text_bytes_max > UINT32_MAX) return false;
    if (limits->undo_records_max == 0 || limits->undo_records_max > ED_UNDO_RECORDS_MAX) {
        return false;
    }
    if (limits->anchors_max == 0 || limits->anchors_max > ED_ANCHORS_MAX) return false;
    return limits->edits_max > 0 && limits->edits_max <= ED_EDITS_MAX;
}

static bool plan_fits(const document_plan *plan, uint32_t blocks_old) {
    ED_ASSERT(plan->blocks > 0);
    ED_ASSERT(plan->block_log2 <= ED_BLOCK_LOG2_MAX);
    const uint64_t blocks = (uint64_t)blocks_old + plan->blocks;
    return (blocks << plan->block_log2) <= UINT32_MAX;
}

// Runs twice: to count, and to share out. Nothing else decides how much is reserved.
static void document_layout(
    ed_document *document, ed_arena *arena, const ed_document_limits *limits, document_plan plan) {
    ED_ASSERT(limits->undo_records_max > 0);
    ED_ASSERT(limits->edits_max > 0);
    document->history = ed_history_create(arena, limits->undo_records_max);
    document->anchors = ed_anchors_create(arena, limits->anchors_max);
    document->changes = ed_arena_take(
        arena, (uint64_t)sizeof(ed_change) * limits->edits_max, alignof(ed_change));
    document->nodes = ed_tree_nodes_empty();
    document->blocks = ed_blocks_empty(plan.block_log2);
    ed_tree_nodes_add(&document->nodes, arena, plan.nodes);
    ed_blocks_add(&document->blocks, arena, plan.blocks);
}

static void *document_allocate(const ed_allocator *allocator, uint64_t size_bytes) {
    ED_ASSERT(allocator->allocate != NULL);
    ED_ASSERT(allocator->release != NULL);
    if (size_bytes > SIZE_MAX) return NULL;
    return allocator->allocate(allocator->context, size_bytes, ED_ARENA_ALIGNMENT_BYTES_MAX);
}

static void document_release(ed_document *document) {
    const ed_allocator allocator = document->allocator;
    const uint32_t count = document->regions_count;
    ED_ASSERT(count > 0);
    ED_ASSERT(count <= ED_DOCUMENT_REGIONS_MAX);
    ed_region regions[ED_DOCUMENT_REGIONS_MAX];
    for (uint32_t index = 0; index < count; index += 1) regions[index] = document->regions[index];
    // The document is in the first region, so that one goes at the end.
    for (uint32_t index = count; index > 0; index -= 1) {
        const ed_region *region = &regions[index - 1U];
        ed_memory_allow(region->memory, region->size_bytes);
        allocator.release(
            allocator.context, region->memory, region->size_bytes, ED_ARENA_ALIGNMENT_BYTES_MAX);
    }
}

// The kind of the majority, as Monaco does. Without any, `\n`.
static void document_newline_choose(ed_document *document, const ed_source *source) {
    const ed_reader reader = ed_document_reader(document);
    const uint64_t total = ed_reader_end(&reader).of[ED_SUM_BREAKS];
    const uint64_t with_return = source->returns + source->pairs;
    ED_ASSERT(with_return <= total);
    ED_ASSERT(ed_source_is_done(source));
    const uint64_t alone = total - with_return;
    document->newline_is_pair = with_return > total / 2U;
    const bool other = document->newline_is_pair ? alone > 0 : source->pairs > 0;
    document->newline_is_mixed = other || source->returns > 0;
}

static ed_result document_load(ed_document *document, const ed_document_options *options) {
    ED_ASSERT(options->text != NULL || options->text_bytes == 0);
    ED_ASSERT(document->root == ED_TREE_NONE);
    const uint32_t mark_bytes = sizeof(document_mark);
    const uint8_t *text = options->text;
    uint64_t size_bytes = options->text_bytes;
    if (size_bytes >= mark_bytes) {
        document->has_mark = text[0] == document_mark[0] && text[1] == document_mark[1] &&
                             text[2] == document_mark[2];
    }
    if (document->has_mark) {
        text = &text[mark_bytes];
        size_bytes -= mark_bytes;
    }
    ed_source source = ed_source_open(text, size_bytes);
    if (!source.is_valid && !options->replaces_invalid) return ED_INVALID;
    if (ed_source_count(&source) > document->limits.text_bytes_max) return ED_LIMIT_REACHED;
    document->root = ed_append(document, &source);
    document_newline_choose(document, &source);
    return ED_OK;
}

ed_result ed_document_create(const ed_document_options *options, ed_document **created) {
    ED_ASSERT(options != NULL);
    ED_ASSERT(created != NULL);
    const ed_document_limits *limits = &options->limits;
    if (!limits_are_valid(limits)) return ED_LIMIT_REACHED;
    const document_plan plan = document_plan_make(
        limits->text_bytes_max, plan_block_log2(limits->text_bytes_max), limits->edits_max);
    if (!plan_fits(&plan, 0)) return ED_LIMIT_REACHED;

    ed_arena arena = ed_arena_measure();
    ed_document measured = {.regions_count = 0};
    (void)ed_arena_take(&arena, sizeof(ed_document), alignof(ed_document));
    document_layout(&measured, &arena, limits, plan);
    const uint64_t size_bytes = arena.used_bytes;
    void *memory = document_allocate(&options->allocator, size_bytes);
    if (memory == NULL) return ED_OUT_OF_MEMORY;

    arena = ed_arena_open(memory, size_bytes);
    ed_document *document = ed_arena_take(&arena, sizeof(ed_document), alignof(ed_document));
    ed_memory_zero(document, sizeof(*document));
    document->allocator = options->allocator;
    document->limits = *limits;
    document->root = ED_TREE_NONE;
    document->dying.root = ED_TREE_NONE;
    document->recovery.blocks_spare = plan.blocks_spare;
    atomic_init(&document->released, NULL);
    document_layout(document, &arena, limits, plan);
    ed_arena_seal(&arena);
    document->regions[0] = (ed_region){.memory = memory, .size_bytes = size_bytes};
    document->regions_count = 1;

    const ed_result result = document_load(document, options);
    if (result != ED_OK) {
        document_release(document);
        return result;
    }
    *created = document;
    return ED_OK;
}

ed_result ed_document_destroy(ed_document *document) {
    ED_ASSERT(document != NULL);
    ED_ASSERT(document->regions_count > 0);
    ed_snapshots_collect(document);
    if (ed_snapshots_oldest(document) != ED_SNAPSHOTS_NONE) return ED_BUSY;
    document_release(document);
    return ED_OK;
}

ed_result ed_document_reserve(ed_document *document, uint64_t text_bytes) {
    ED_ASSERT(document != NULL);
    ED_ASSERT(text_bytes > 0);
    if (document->regions_count == ED_DOCUMENT_REGIONS_MAX) return ED_LIMIT_REACHED;
    if (text_bytes > UINT32_MAX - document->limits.text_bytes_max) return ED_LIMIT_REACHED;
    const document_plan plan = document_plan_make(text_bytes, document->blocks.block_log2, 0);
    if (!plan_fits(&plan, document->blocks.count_total)) return ED_LIMIT_REACHED;

    ed_arena arena = ed_arena_measure();
    ed_tree_nodes_add(&document->nodes, &arena, plan.nodes);
    ed_blocks_add(&document->blocks, &arena, plan.blocks);
    const uint64_t size_bytes = arena.used_bytes;
    void *memory = document_allocate(&document->allocator, size_bytes);
    if (memory == NULL) return ED_OUT_OF_MEMORY;

    arena = ed_arena_open(memory, size_bytes);
    ed_tree_nodes_add(&document->nodes, &arena, plan.nodes);
    ed_blocks_add(&document->blocks, &arena, plan.blocks);
    ed_arena_seal(&arena);
    const uint32_t index = document->regions_count;
    document->regions[index] = (ed_region){.memory = memory, .size_bytes = size_bytes};
    document->regions_count += 1;
    document->limits.text_bytes_max += text_bytes;
    document->recovery.blocks_spare += plan.blocks_spare;
    return ED_OK;
}

ed_reader ed_document_reader(const ed_document *document) {
    ED_ASSERT(document != NULL);
    ED_ASSERT(document->regions_count > 0);
    return (ed_reader){
        .nodes = &document->nodes,
        .places = ed_blocks_places(&document->blocks),
        .root = document->root,
    };
}

uint32_t ed_document_content_next(ed_document *document) {
    ED_ASSERT(document->content <= document->content_count);
    ED_ASSERT(document->content_count < UINT32_MAX);
    document->content_count += 1;
    return document->content_count;
}

uint64_t ed_document_reserved_bytes(const ed_document *document) {
    ED_ASSERT(document->regions_count > 0);
    ED_ASSERT(document->regions_count <= ED_DOCUMENT_REGIONS_MAX);
    uint64_t total = 0;
    for (uint32_t index = 0; index < document->regions_count; index += 1) {
        total += document->regions[index].size_bytes;
    }
    return total;
}
