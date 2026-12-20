#include "text/append.h"

#include "base/assert.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/source.h"

#include <stddef.h>
#include <stdint.h>

uint32_t blk_append(blk_document *document, blk_source *source) {
    BLK_ASSERT(source->at == 0);
    blk_blocks *blocks = &document->blocks;
    const uint32_t blocks_before = blocks->count_free;
    uint32_t root = BLK_TREE_NONE;
    if (blk_source_is_done(source)) return root;

    const uint32_t tail_room = blk_blocks_tail_room(blocks);
    const uint64_t size_bytes = blk_source_count(source); // Without the `\r` of each `\r\n`.
    if (size_bytes > tail_room && size_bytes <= BLK_APPEND_WHOLE_BYTES) {
        blk_blocks_tail_next(blocks, document->age);
    }
    // Each turn fills a block, or starts another one. It ends because there are not so many free.
    for (uint32_t turn = 0; turn <= 2U * blocks_before; turn += 1) {
        if (blk_source_is_done(source)) break;
        const uint32_t room = blk_blocks_tail_room(blocks);
        uint32_t written = 0;
        if (room > 0) written = blk_source_write(source, blk_blocks_tail(blocks), room);
        if (written == 0) {
            blk_blocks_tail_next(blocks, document->age);
            continue;
        }
        const blk_tree_item piece = blk_blocks_commit(blocks, written);
        const blk_tree_sums end = blk_tree_total(&document->nodes, root);
        const blk_tree_change change = {
            .start = end, .end = end, .item = &piece, .tree = BLK_TREE_NONE};
        blk_tree_run removed;
        (void)blk_tree_replace(&document->nodes, &root, &change, &removed);
    }
    BLK_ASSERT(blk_source_is_done(source));
    BLK_ASSERT(root != BLK_TREE_NONE);
    return root;
}

uint32_t blk_append_blocks(const blk_document *document, uint64_t text_bytes) {
    BLK_ASSERT(text_bytes <= UINT32_MAX);
    if (text_bytes <= blk_blocks_tail_room(&document->blocks)) return 0;
    // Each block may end before it is full, if the next text goes whole to another one.
    const uint32_t useful = blk_blocks_room(&document->blocks) - BLK_APPEND_WHOLE_BYTES;
    BLK_ASSERT(useful > 0);
    return ((uint32_t)text_bytes / useful) + 1U;
}
