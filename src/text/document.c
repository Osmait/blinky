#include "text/document.h"
#include "text/change.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/users.h"
#include "blinky.h"
#include "text/anchors.h"
#include "text/append.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/growers.h"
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
    uint32_t log2 = BK_BLOCK_LOG2_MIN;
    while (log2 < BK_BLOCK_LOG2_MAX && (text_bytes >> log2) > BLOCKS_SMALL_MAX) log2 += 1;
    BK_ASSERT(log2 >= BK_BLOCK_LOG2_MIN);
    BK_ASSERT(log2 <= BK_BLOCK_LOG2_MAX);
    return log2;
}

static document_plan document_plan_make(
    uint64_t text_bytes, uint32_t block_log2, uint32_t edits_max) {
    BK_ASSERT(text_bytes > 0);
    BK_ASSERT(text_bytes <= UINT32_MAX);
    const uint32_t room = (1U << block_log2) - 1U;
    const uint32_t text_blocks = ((uint32_t)text_bytes / room) + 1U;
    const uint32_t spare = (text_blocks / 32U) + 3U;
    BK_ASSERT(edits_max <= BK_EDITS_MAX);
    const uint32_t nodes = ((uint32_t)text_bytes / BK_DOCUMENT_NODE_BYTES) + NODES_LEAST +
                           (NODES_PER_EDIT * edits_max);
    const uint32_t rest = nodes % BK_TREE_CHUNK_NODES;
    return (document_plan){
        .block_log2 = block_log2,
        .blocks = text_blocks + (text_blocks / 15U) + spare + 3U,
        .blocks_spare = spare,
        .nodes = rest == 0 ? nodes : nodes + BK_TREE_CHUNK_NODES - rest,
    };
}

static bool limits_are_valid(const bk_document_limits *limits) {
    BK_ASSERT(limits != NULL);
    BK_ASSERT(BK_EDITS_MAX < UINT32_MAX / 64U);
    if (limits->text_bytes_max == 0 || limits->text_bytes_max > UINT32_MAX) return false;
    if (limits->undo_records_max == 0 || limits->undo_records_max > BK_UNDO_RECORDS_MAX) {
        return false;
    }
    if (limits->anchors_max == 0 || limits->anchors_max > BK_ANCHORS_MAX) return false;
    if (limits->changes_max > BK_EDITS_MAX) return false;
    return limits->edits_max > 0 && limits->edits_max <= BK_EDITS_MAX;
}

// Whether a text may fit, without reading it: at most it has a mark, and each line break in two
// bytes.
static bool text_may_fit(const bk_document_options *options) {
    BK_ASSERT(options->text != NULL || options->text_bytes == 0);
    BK_ASSERT(options->limits.text_bytes_max <= UINT32_MAX);
    if (options->text_bytes > SIZE_MAX) return false;
    return options->text_bytes <= (options->limits.text_bytes_max * 2U) + sizeof(document_mark);
}

static bool plan_fits(const document_plan *plan, uint32_t blocks_old) {
    BK_ASSERT(plan->blocks > 0);
    BK_ASSERT(plan->block_log2 <= BK_BLOCK_LOG2_MAX);
    const uint64_t blocks = (uint64_t)blocks_old + plan->blocks;
    return (blocks << plan->block_log2) <= UINT32_MAX;
}

// Runs twice: to count, and to share out. Nothing else decides how much is reserved.
static void document_layout(
    bk_document *document, bk_arena *arena, const bk_document_limits *limits, document_plan plan) {
    BK_ASSERT(limits->undo_records_max > 0);
    BK_ASSERT(limits->changes_max > 0);
    document->history = bk_history_create(arena, limits->undo_records_max);
    document->anchors = bk_anchors_create(arena, limits->anchors_max);
    document->changes = bk_arena_take(
        arena, sizeof(bk_change) * (limits->changes_max + UINT64_C(1)), alignof(bk_change));
    document->nodes = bk_tree_nodes_empty();
    document->blocks = bk_blocks_empty(plan.block_log2);
    bk_tree_nodes_add(&document->nodes, arena, plan.nodes);
    bk_blocks_add(&document->blocks, arena, plan.blocks);
}

static void document_release(bk_document *document) {
    const blk_allocator allocator = document->allocator;
    const uint32_t count = document->regions_count;
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_DOCUMENT_REGIONS_MAX);
    bk_region regions[BK_DOCUMENT_REGIONS_MAX];
    for (uint32_t index = 0; index < count; index += 1) regions[index] = document->regions[index];
    // The document is in the first region, so that one goes at the end.
    for (uint32_t index = count; index > 0; index -= 1) {
        const bk_region *region = &regions[index - 1U];
        bk_app_memory_release(&allocator, region->memory, region->size_bytes);
    }
}

// The kind of the majority, as Monaco does. Without any, `\n`.
static void document_newline_choose(bk_document *document, const bk_source *source) {
    const bk_reader reader = bk_document_reader(document);
    const uint64_t total = bk_reader_end(&reader).of[BK_SUM_BREAKS];
    const uint64_t with_return = source->returns + source->pairs;
    BK_ASSERT(with_return <= total);
    BK_ASSERT(bk_source_is_done(source));
    const uint64_t alone = total - with_return;
    document->newline_is_pair = with_return > total / 2U;
    const bool other = document->newline_is_pair ? alone > 0 : source->pairs > 0;
    document->newline_is_mixed = other || source->returns > 0;
}

static bk_result document_load(bk_document *document, const bk_document_options *options) {
    BK_ASSERT(options->text != NULL || options->text_bytes == 0);
    BK_ASSERT(document->root == BK_TREE_NONE);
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
    bk_source source = bk_source_open(text, size_bytes);
    if (!source.is_valid && !options->replaces_invalid) return BK_INVALID;
    if (bk_source_count(&source) > document->limits.text_bytes_max) return BK_LIMIT_REACHED;
    document->root = bk_append(document, &source);
    document_newline_choose(document, &source);
    return BK_OK;
}

bk_result bk_document_create(const bk_document_options *options, bk_document **created) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(created != NULL);
    if (!limits_are_valid(&options->limits) || !text_may_fit(options)) return BK_LIMIT_REACHED;
    bk_document_limits own = options->limits;
    if (own.changes_max == 0) own.changes_max = own.edits_max;
    const bk_document_limits *limits = &own;
    const document_plan plan = document_plan_make(
        limits->text_bytes_max, plan_block_log2(limits->text_bytes_max), limits->edits_max);
    if (!plan_fits(&plan, 0)) return BK_LIMIT_REACHED;

    bk_arena arena = bk_arena_measure();
    bk_document measured = {.regions_count = 0};
    (void)bk_arena_take(&arena, sizeof(bk_document), alignof(bk_document));
    document_layout(&measured, &arena, limits, plan);
    const bk_result taken = bk_app_memory_take(&options->allocator, &arena);
    if (taken != BK_OK) return taken;

    bk_document *document = bk_arena_take(&arena, sizeof(bk_document), alignof(bk_document));
    bk_memory_zero(document, sizeof(*document));
    document->allocator = options->allocator;
    document->limits = *limits;
    document->refuses_undo = options->refuses_undo;
    document->root = BK_TREE_NONE;
    document->dying.root = BK_TREE_NONE;
    document->version_held = UINT64_MAX;
    document->recovery.blocks_spare = plan.blocks_spare;
    atomic_init(&document->released, NULL);
    bk_users_open(&document->users);
    for (uint32_t index = 0; index < BK_SNAPSHOTS_MAX; index += 1) {
        atomic_init(&document->snapshots[index].is_held, false);
    }
    document_layout(document, &arena, limits, plan);
    bk_arena_seal(&arena);
    document->regions[0] = (bk_region){.memory = arena.memory, .size_bytes = arena.size_bytes};
    document->regions_count = 1;

    const bk_result result = document_load(document, options);
    if (result != BK_OK) {
        document_release(document);
        return result;
    }
    *created = document;
    return BK_OK;
}

bk_result bk_document_destroy(bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->regions_count > 0);
    if (document->followers.count > 0 || bk_users_has_any(&document->users)) return BK_BUSY;
    if (bk_author_is_on(document)) return BK_BUSY;
    (void)bk_snapshots_collect(document);
    if (bk_snapshots_oldest(document) != BK_SNAPSHOTS_NONE) return BK_BUSY;
    document_release(document);
    return BK_OK;
}

void bk_document_lock(bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(!document->is_locked);
    document->is_locked = true;
}

void bk_document_unlock(bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->is_locked);
    document->is_locked = false;
}

bk_result bk_document_reserve(bk_document *document, uint64_t text_bytes) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(text_bytes > 0);
    if (document->regions_count == BK_DOCUMENT_REGIONS_MAX) return BK_LIMIT_REACHED;
    if (text_bytes > UINT32_MAX - document->limits.text_bytes_max) return BK_LIMIT_REACHED;
    const document_plan plan = document_plan_make(text_bytes, document->blocks.block_log2, 0);
    if (!plan_fits(&plan, document->blocks.count_total)) return BK_LIMIT_REACHED;
    const bk_result prepared = bk_growers_prepare(
        document, document->limits.text_bytes_max + text_bytes);
    if (prepared != BK_OK) return prepared;

    bk_arena arena = bk_arena_measure();
    bk_tree_nodes_add(&document->nodes, &arena, plan.nodes);
    bk_blocks_add(&document->blocks, &arena, plan.blocks);
    const bk_result taken = bk_app_memory_take(&document->allocator, &arena);
    if (taken != BK_OK) {
        bk_growers_finish(document, false);
        return taken;
    }

    bk_tree_nodes_add(&document->nodes, &arena, plan.nodes);
    bk_blocks_add(&document->blocks, &arena, plan.blocks);
    bk_arena_seal(&arena);
    const uint32_t index = document->regions_count;
    document->regions[index] = (bk_region){.memory = arena.memory, .size_bytes = arena.size_bytes};
    document->regions_count += 1;
    document->limits.text_bytes_max += text_bytes;
    document->recovery.blocks_spare += plan.blocks_spare;
    bk_growers_finish(document, true);
    return BK_OK;
}

bk_reader bk_document_reader(const bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->regions_count > 0);
    // Two documents that are close in memory have numbers that are far.
    const uint64_t address = (uint64_t)(uintptr_t)document * UINT64_C(0x9E3779B97F4A7C15);
    return (bk_reader){
        .nodes = &document->nodes,
        .places = bk_blocks_places(&document->blocks),
        .root = document->root,
        .number = (uint32_t)(address >> 32U) + (uint32_t)document->version,
    };
}

uint64_t bk_document_content_next(bk_document *document) {
    BK_ASSERT(document->content <= document->content_count);
    BK_ASSERT(document->content_count < BK_CONTENT_MAX);
    document->content_count += 1;
    return document->content_count;
}

uint64_t bk_document_reserved_bytes(const bk_document *document) {
    BK_ASSERT(document->regions_count > 0);
    BK_ASSERT(document->regions_count <= BK_DOCUMENT_REGIONS_MAX);
    uint64_t total = 0;
    for (uint32_t index = 0; index < document->regions_count; index += 1) {
        total += document->regions[index].size_bytes;
    }
    return total;
}
