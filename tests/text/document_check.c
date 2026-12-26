#include "text/document_check.h"

#include "base/tree.h"
#include "base/tree_check.h"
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
    const bk_document *document;
    uint32_t *references; // Of each node.
    uint32_t *stack;
    uint64_t *live; // Of each block.
    uint32_t stack_count;
    uint32_t reached;
} check;

static void check_piece(const check *self, const bk_tree_item *piece) {
    const bk_block_places places = bk_blocks_places(&self->document->blocks);
    const uint8_t *text = bk_block_letters(&places, piece->slot);
    const uint32_t size = piece->sums.of[BK_SUM_BYTES];
    // No letter is ever cut between two pieces.
    TEST_CHECK(bk_utf8_is_valid(text, size));
    const bk_utf8_counts counts = bk_utf8_count(text, size);
    TEST_CHECK(piece->sums.of[BK_SUM_BREAKS] == counts.breaks);
    TEST_CHECK(piece->sums.of[BK_SUM_POINTS] == counts.points);
    TEST_CHECK(piece->sums.of[BK_SUM_UNITS] == counts.units);
}

static void check_reference(check *self, uint32_t index) {
    if (index == BK_TREE_NONE) return;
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
        const bk_tree_node *node = bk_tree_node_at(&self->document->nodes, index);
        for (uint32_t at = 0; at < node->count; at += 1) {
            const bk_tree_item item = bk_tree_node_item(node, at);
            if (node->level > 0) {
                check_reference(self, item.slot);
            } else if (has_text) {
                check_piece(self, &item);
            }
        }
    }
}

static void check_live(check *self, uint32_t root, uint32_t from) {
    const bk_document *document = self->document;
    const uint32_t size = bk_tree_total(&document->nodes, root).of[BK_SUM_BYTES];
    uint32_t byte = from;
    while (byte < size) {
        bk_tree_sums before;
        const bk_tree_node *leaf = bk_tree_leaf(&document->nodes, root, byte, &before);
        TEST_CHECK(before.of[BK_SUM_BYTES] == byte);
        for (uint32_t at = 0; at < leaf->count; at += 1) {
            const bk_tree_item piece = bk_tree_node_item(leaf, at);
            self->live[piece.slot >> document->blocks.block_log2] += piece.sums.of[BK_SUM_BYTES];
            byte += piece.sums.of[BK_SUM_BYTES];
        }
    }
}

static void check_tree(check *self, uint32_t root, uint32_t from) {
    tree_check(&self->document->nodes, root);
    check_reference(self, root);
    check_live(self, root, from);
}

static void check_records(check *self) {
    const bk_history *history = &self->document->history;
    uint32_t trees = 0;
    uint32_t trees_last = 0;
    const uint32_t group = bk_history_undo_group(history);
    TEST_CHECK(history->undo_count <= history->redo_end);
    TEST_CHECK(history->redo_end <= history->count);
    TEST_CHECK(history->count <= history->count_max);
    for (uint32_t index = 0; index < history->count; index += 1) {
        const bk_record *record = bk_history_at(history, index);
        if (index == 0 && history->redo_end > 0) {
            TEST_CHECK((record->flags & BK_RECORD_OPENS) != 0);
        }
        if ((record->flags & BK_RECORD_NEWLINE) != 0) continue;
        if ((record->flags & BK_RECORD_TREE) != 0) {
            const bool is_last = index < history->undo_count &&
                                 index >= history->undo_count - group;
            trees += 1;
            trees_last += is_last ? 1U : 0U;
            const bk_tree_sums total = bk_tree_total(&self->document->nodes, record->slot);
            TEST_CHECK(total.of[BK_SUM_BYTES] == record->removed_bytes);
            check_tree(self, record->slot, 0);
        } else if (record->removed_bytes > 0) {
            const bk_tree_item piece = bk_record_piece(record);
            check_piece(self, &piece);
            self->live[piece.slot >> self->document->blocks.block_log2] += record->removed_bytes;
        }
    }
    TEST_CHECK(trees == history->trees);
    TEST_CHECK((trees == trees_last) == bk_history_trees_are_last(history));
}

static void check_dying(check *self) {
    uint32_t root = self->document->dying.root;
    uint32_t from = self->document->dying.byte;
    while (root != BK_TREE_NONE) {
        check_tree(self, root, from);
        root = bk_tree_node_at(&self->document->nodes, root)->next;
        from = 0;
    }
}

static void check_blocks(const check *self) {
    const bk_blocks *blocks = &self->document->blocks;
    uint64_t live = 0;
    uint64_t written = 0;
    uint64_t waiting = 0;
    uint64_t leaving = 0;
    uint32_t free = 0;
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        const bk_block *block = &blocks->blocks[index];
        TEST_CHECK(self->live[index] == block->live_bytes);
        TEST_CHECK(block->live_bytes <= block->written_bytes);
        live += block->live_bytes;
        written += block->written_bytes;
        free += block->state == BK_BLOCK_FREE ? 1U : 0U;
        waiting += block->state == BK_BLOCK_WAITING ? block->written_bytes : 0U;
        leaving += block->state == BK_BLOCK_LEAVING ? block->live_bytes : 0U;
        const bool is_empty = block->state == BK_BLOCK_USED && block->live_bytes == 0;
        TEST_CHECK(!is_empty || index == blocks->tail);
    }
    TEST_CHECK(live == blocks->live_bytes);
    TEST_CHECK(written == blocks->written_bytes);
    TEST_CHECK(waiting == blocks->waiting_bytes);
    TEST_CHECK(leaving == blocks->leaving_bytes);
    TEST_CHECK(free == blocks->count_free);
}

static void check_anchors(const bk_document *document) {
    const bk_reader reader = bk_document_reader(document);
    const bk_anchors *anchors = &document->anchors;
    uint32_t count = 0;
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        const bk_anchor_slot *slot = &anchors->slots[index];
        if (slot->age % 2U == 0) continue;
        const uint32_t block_at = index / BK_ANCHORS_BLOCK;
        const bk_anchor_block *block = &anchors->blocks[block_at];
        const bk_anchor_group *group = &anchors->groups[block_at / BK_ANCHORS_GROUP];
        const uint32_t place = slot->byte + block->shift + group->shift;
        TEST_CHECK(!slot->is_inside);
        TEST_CHECK(!block->has_inside);
        TEST_CHECK(bk_reader_is_place(&reader, place));
        TEST_CHECK(place >= block->low + group->shift && place <= block->high + group->shift);
        TEST_CHECK(place >= group->low && place <= group->high);
        count += 1;
    }
    TEST_CHECK(count == anchors->count_used);
    const uint32_t end = bk_reader_end(&reader).of[BK_SUM_BYTES];
    uint32_t in_group = 0;
    for (uint32_t at = 0; at < anchors->count_top; at += BK_ANCHORS_BLOCK) {
        const uint32_t block_at = at / BK_ANCHORS_BLOCK;
        const bk_anchor_block *block = &anchors->blocks[block_at];
        const bk_anchor_group *group = &anchors->groups[block_at / BK_ANCHORS_GROUP];
        if (block_at % BK_ANCHORS_GROUP == 0) {
            TEST_CHECK(in_group == 0);
            in_group = group->count;
            // A range out of the text could go around with the next long insertion.
            TEST_CHECK(in_group == 0 || (group->low <= group->high && group->high <= end));
        }
        TEST_CHECK(block->count <= in_group);
        in_group -= block->count;
        count -= block->count;
        const uint32_t low = block->low + group->shift;
        const uint32_t high = block->high + group->shift;
        TEST_CHECK(block->count == 0 || (low <= high && high <= end));
    }
    TEST_CHECK(in_group == 0);
    TEST_CHECK(count == 0);
}

void document_check(const bk_document *document) {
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
    for (uint32_t index = 0; index < BK_SNAPSHOTS_MAX; index += 1) {
        const bk_snapshot *snapshot = &document->snapshots[index];
        if (snapshot->is_used) check_reference(&self, snapshot->reader.root);
    }
    check_nodes(&self, true);

    check_dying(&self);
    uint32_t pending = document->nodes.pending_first;
    uint32_t pending_count = 0;
    while (pending != BK_TREE_NONE) {
        const bk_tree_node *node = bk_tree_node_at(&document->nodes, pending);
        TEST_CHECK(node->references == 0);
        for (uint32_t at = 0; node->level > 0 && at < node->count; at += 1) {
            check_reference(&self, node->slots[at]);
        }
        pending_count += 1;
        pending = node->next;
    }
    check_nodes(&self, false);
    check_blocks(&self);
    uint32_t leaf_items = 0; // A free one has none.
    for (uint32_t index = 0; index < document->nodes.count_fresh; index += 1) {
        const bk_tree_node *node = bk_tree_node_at(&document->nodes, index);
        TEST_CHECK(node->references == self.references[index]);
        leaf_items += node->level == 0 ? node->count : 0U;
    }
    TEST_CHECK(leaf_items == document->nodes.leaf_items);
    TEST_CHECK(self.reached + pending_count + document->nodes.count_free == node_count);
    free(self.references);
    free(self.stack);
    free(self.live);
}
