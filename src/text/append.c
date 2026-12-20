#include "text/append.h"

#include "base/assert.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/source.h"

#include <stddef.h>
#include <stdint.h>

uint32_t ed_append(ed_document *document, ed_source *source) {
    ED_ASSERT(source->at == 0);
    ed_blocks *blocks = &document->blocks;
    const uint32_t blocks_before = blocks->count_free;
    uint32_t root = ED_TREE_NONE;
    if (ed_source_is_done(source)) return root;

    const uint32_t tail_room = ed_blocks_tail_room(blocks);
    const uint64_t size_bytes = ed_source_count(source); // Without the `\r` of each `\r\n`.
    if (size_bytes > tail_room && size_bytes <= ED_APPEND_WHOLE_BYTES) {
        ed_blocks_tail_next(blocks, document->age);
    }
    // Each turn fills a block, or starts another one. It ends because there are not so many free.
    for (uint32_t turn = 0; turn <= 2U * blocks_before; turn += 1) {
        if (ed_source_is_done(source)) break;
        const uint32_t room = ed_blocks_tail_room(blocks);
        uint32_t written = 0;
        if (room > 0) written = ed_source_write(source, ed_blocks_tail(blocks), room);
        if (written == 0) {
            ed_blocks_tail_next(blocks, document->age);
            continue;
        }
        const ed_tree_item piece = ed_blocks_commit(blocks, written);
        const ed_tree_sums end = ed_tree_total(&document->nodes, root);
        const ed_tree_change change = {
            .start = end, .end = end, .item = &piece, .tree = ED_TREE_NONE};
        ed_tree_run removed;
        (void)ed_tree_replace(&document->nodes, &root, &change, &removed);
    }
    ED_ASSERT(ed_source_is_done(source));
    ED_ASSERT(root != ED_TREE_NONE);
    return root;
}

uint32_t ed_append_blocks(const ed_document *document, uint64_t text_bytes) {
    ED_ASSERT(text_bytes <= UINT32_MAX);
    if (text_bytes <= ed_blocks_tail_room(&document->blocks)) return 0;
    // Each block may end before it is full, if the next text goes whole to another one.
    const uint32_t useful = ed_blocks_room(&document->blocks) - ED_APPEND_WHOLE_BYTES;
    ED_ASSERT(useful > 0);
    return ((uint32_t)text_bytes / useful) + 1U;
}
