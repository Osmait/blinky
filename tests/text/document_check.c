#include "text/document_check.h"

#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"
#include "test.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/history.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct check {
    const blk_document *document;
    uint32_t *references; // Of each node.
    uint32_t *stack;
    uint64_t *live; // Of each block.
    uint32_t stack_count;
    uint32_t reached;
} check;

static void check_piece(const check *self, const blk_tree_item *piece) {
    const blk_block_places places = blk_blocks_places(&self->document->blocks);
    const uint8_t *text = blk_block_letters(&places, piece->slot);
    const uint32_t size = piece->sums.of[BLK_SUM_BYTES];
    // No letter is ever cut between two pieces.
    TEST_CHECK(blk_utf8_is_valid(text, size));
    const blk_utf8_counts counts = blk_utf8_count(text, size);
    TEST_CHECK(piece->sums.of[BLK_SUM_BREAKS] == counts.breaks);
    TEST_CHECK(piece->sums.of[BLK_SUM_POINTS] == counts.points);
    TEST_CHECK(piece->sums.of[BLK_SUM_UNITS] == counts.units);
}

static void check_reference(check *self, uint32_t index) {
    if (index == BLK_TREE_NONE) return;
    TEST_CHECK(index < self->document->nodes.count_total);
    self->references[index] += 1;
    if (self->references[index] > 1) return;
    self->stack[self->stack_count] = index;
    self->stack_count += 1;
    self->reached += 1;
}

// Without text, the blocks of those pieces may be free already.
static void check_nodes(check *self, bool has_text) {
    while (self->stack_count > 0) {
        self->stack_count -= 1;
        const uint32_t index = self->stack[self->stack_count];
        const blk_tree_node *node = blk_tree_node_at(&self->document->nodes, index);
        for (uint32_t at = 0; at < node->count; at += 1) {
            const blk_tree_item item = blk_tree_node_item(node, at);
            if (node->level > 0) {
                check_reference(self, item.slot);
            } else if (has_text) {
                check_piece(self, &item);
            }
        }
    }
}

static void check_live(check *self, uint32_t root, uint32_t from) {
    const blk_document *document = self->document;
    const uint32_t size = blk_tree_total(&document->nodes, root).of[BLK_SUM_BYTES];
    uint32_t byte = from;
    while (byte < size) {
        blk_tree_sums before;
        const blk_tree_node *leaf = blk_tree_leaf(&document->nodes, root, byte, &before);
        TEST_CHECK(before.of[BLK_SUM_BYTES] == byte);
        for (uint32_t at = 0; at < leaf->count; at += 1) {
            const blk_tree_item piece = blk_tree_node_item(leaf, at);
            self->live[piece.slot >> document->blocks.block_log2] += piece.sums.of[BLK_SUM_BYTES];
            byte += piece.sums.of[BLK_SUM_BYTES];
        }
    }
}

static void check_tree(check *self, uint32_t root, uint32_t from) {
    blk_tree_check(&self->document->nodes, root);
    check_reference(self, root);
    check_live(self, root, from);
}

static void check_records(check *self) {
    const blk_history *history = &self->document->history;
    TEST_CHECK(history->undo_count <= history->redo_end);
    TEST_CHECK(history->redo_end <= history->count);
    TEST_CHECK(history->count <= history->count_max);
    for (uint32_t index = 0; index < history->count; index += 1) {
        const blk_record *record = blk_history_at(history, index);
        if (index == 0 && history->redo_end > 0) {
            TEST_CHECK((record->flags & BLK_RECORD_OPENS) != 0);
        }
        if ((record->flags & BLK_RECORD_NEWLINE) != 0) continue;
        if ((record->flags & BLK_RECORD_TREE) != 0) {
            const blk_tree_sums total = blk_tree_total(&self->document->nodes, record->slot);
            TEST_CHECK(total.of[BLK_SUM_BYTES] == record->removed_bytes);
            check_tree(self, record->slot, 0);
        } else if (record->removed_bytes > 0) {
            const blk_tree_item piece = blk_record_piece(record);
            check_piece(self, &piece);
            self->live[piece.slot >> self->document->blocks.block_log2] += record->removed_bytes;
        }
    }
}

static void check_dying(check *self) {
    uint32_t root = self->document->dying.root;
    uint32_t from = self->document->dying.byte;
    while (root != BLK_TREE_NONE) {
        check_tree(self, root, from);
        root = blk_tree_node_at(&self->document->nodes, root)->next;
        from = 0;
    }
}

static void check_blocks(const check *self) {
    const blk_blocks *blocks = &self->document->blocks;
    uint64_t live = 0;
    uint64_t written = 0;
    uint64_t waiting = 0;
    uint64_t leaving = 0;
    uint32_t free = 0;
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        const blk_block *block = &blocks->blocks[index];
        TEST_CHECK(self->live[index] == block->live_bytes);
        TEST_CHECK(block->live_bytes <= block->written_bytes);
        live += block->live_bytes;
        written += block->written_bytes;
        free += block->state == BLK_BLOCK_FREE ? 1U : 0U;
        waiting += block->state == BLK_BLOCK_WAITING ? block->written_bytes : 0U;
        leaving += block->state == BLK_BLOCK_LEAVING ? block->live_bytes : 0U;
        const bool is_empty = block->state == BLK_BLOCK_USED && block->live_bytes == 0;
        TEST_CHECK(!is_empty || index == blocks->tail);
    }
    TEST_CHECK(live == blocks->live_bytes);
    TEST_CHECK(written == blocks->written_bytes);
    TEST_CHECK(waiting == blocks->waiting_bytes);
    TEST_CHECK(leaving == blocks->leaving_bytes);
    TEST_CHECK(free == blocks->count_free);
}

static void check_anchors(const blk_document *document) {
    const blk_reader reader = blk_document_reader(document);
    const blk_anchors *anchors = &document->anchors;
    uint32_t count = 0;
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        const blk_anchor_slot *slot = &anchors->slots[index];
        if (slot->age % 2U == 0) continue;
        TEST_CHECK(!slot->is_inside);
        TEST_CHECK(blk_reader_is_place(&reader, slot->byte));
        count += 1;
    }
    TEST_CHECK(count == anchors->count_used);
}

void document_check(const blk_document *document) {
    check_anchors(document);
    const uint32_t node_count = document->nodes.count_total;
    check self = {
        .document = document,
        .references = calloc(node_count, sizeof(uint32_t)),
        .stack = calloc(node_count, sizeof(uint32_t)),
        .live = calloc(document->blocks.count_total, sizeof(uint64_t)),
    };
    TEST_CHECK(self.references != NULL);
    TEST_CHECK(self.stack != NULL);
    TEST_CHECK(self.live != NULL);
    check_tree(&self, document->root, 0);
    check_records(&self);
    for (uint32_t index = 0; index < BLK_SNAPSHOTS_MAX; index += 1) {
        const blk_snapshot *snapshot = &document->snapshots[index];
        if (snapshot->is_used) check_reference(&self, snapshot->reader.root);
    }
    check_nodes(&self, true);

    check_dying(&self);
    uint32_t pending = document->nodes.pending_first;
    uint32_t pending_count = 0;
    while (pending != BLK_TREE_NONE) {
        const blk_tree_node *node = blk_tree_node_at(&document->nodes, pending);
        TEST_CHECK(node->references == 0);
        for (uint32_t at = 0; node->level > 0 && at < node->count; at += 1) {
            check_reference(&self, node->slots[at]);
        }
        pending_count += 1;
        pending = node->next;
    }
    check_nodes(&self, false);
    check_blocks(&self);
    for (uint32_t index = 0; index < document->nodes.count_fresh; index += 1) {
        const blk_tree_node *node = blk_tree_node_at(&document->nodes, index);
        TEST_CHECK(node->references == self.references[index]);
    }
    TEST_CHECK(self.reached + pending_count + document->nodes.count_free == node_count);
    free(self.references);
    free(self.stack);
    free(self.live);
}
