#include "text/append.h"

#include "base/result.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/source.h"

#include <stddef.h>
#include <stdint.h>

#define TEXT_BYTES 5000U

// The answer of `blk_append_blocks` is enough, for one text and for many small ones.
static void it_never_needs_more_blocks_than_it_said(void) {
    static uint8_t text[TEXT_BYTES];
    static const uint8_t letter[] = {0xF0, 0x9F, 0x98, 0x80};
    for (uint32_t at = 0; at < TEXT_BYTES; at += 1) text[at] = letter[at % 4U];
    for (uint32_t part = 4; part <= TEXT_BYTES; part *= 2U) {
        app_memory memory = {.allocations = 0};
        blk_document *document = app_document(&memory, "abc", 20000);
        const uint32_t free = document->blocks.count_free;
        const uint32_t needed = blk_append_blocks(document, TEXT_BYTES);
        for (uint32_t at = 0; at < TEXT_BYTES; at += part) {
            const uint32_t size = part < TEXT_BYTES - at ? part : TEXT_BYTES - at;
            blk_source source = blk_source_open(&text[at], size);
            const uint32_t root = blk_append(document, &source);
            TEST_CHECK(blk_tree_total(&document->nodes, root).of[BLK_SUM_BYTES] == size);
            blk_tree_release(&document->nodes, root);
            blk_tree_nodes_reclaim(&document->nodes, 100);
        }
        TEST_CHECK(free - document->blocks.count_free <= needed);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    }
}

// With `\r\n` it is shorter inside than outside, and only what is inside takes room.
static void a_text_that_fits_stays_in_its_block(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "abc", 4096);
    static uint8_t text[60];
    const uint32_t tail = document->blocks.tail;
    while (blk_blocks_tail_room(&document->blocks) > 40U) app_edit(document, 0, 0, "a");
    for (uint32_t at = 0; at < sizeof(text); at += 1) text[at] = at % 2U == 0 ? '\r' : '\n';
    TEST_CHECK(blk_append_blocks(document, 30) == 0);
    blk_source source = blk_source_open(text, sizeof(text));
    blk_tree_release(&document->nodes, blk_append(document, &source));
    TEST_CHECK(document->blocks.tail == tail);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void nothing_needs_no_tree(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "abc", 4096);
    blk_source source = blk_source_open(NULL, 0);
    TEST_CHECK(blk_append(document, &source) == BLK_TREE_NONE);
    TEST_CHECK(blk_append_blocks(document, 10) == 0);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_never_needs_more_blocks_than_it_said),
        TEST_CASE(a_text_that_fits_stays_in_its_block),
        TEST_CASE(nothing_needs_no_tree),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
