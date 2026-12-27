#define BLK_UNSTABLE
#include "treesitter/parts_model.h"

#include "blinky.h"
#include "blinky_treesitter.h"
#include "test.h"
#include "text/app.h"
#include "treesitter/block.h"
#include "treesitter/edits.h"
#include "treesitter/names.h"
#include "treesitter/parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <tree_sitter/api.h>

#define BLOCK_BYTES (2U << 20U)
#define STACK_BYTES (256U << 10U)
#define STEPS_MAX 1000U // A text of this size takes less than 100, if it is not too wrong.
#define TURNS_MAX 1000U

const char parts_templates[] = "template <class C, class I, class T = V<I>>\n"
                               "bool u = same<C, D>::value && !fixed<T>::value;\n"
                               "\n"
                               "template <class P, class I, class C, when<!fast<C, I>, int> = 0>\n"
                               "bool part(I first, I last, C less) {\n"
                               "  return go<C>(first, last - 1);\n"
                               "}\n"
                               "\n"
                               "template <class C, class I, when<fast<C, I>, int> = 0>\n"
                               "void other(I a, C c) { sort<P, C>(a, c); }\n";

static alignas(TS_BLOCK_ALIGNMENT_BYTES) uint8_t block[BLOCK_BYTES];

static uint32_t text_bytes_of(const parts_model *self) {
    return (uint32_t)blk_text_end(blk_document_text(self->document)).byte;
}

static void kinds_read(const parts_model *self, uint16_t *kinds) {
    const TSNode root = ts_tree_root_node(self->parse.tree);
    const uint32_t bytes = text_bytes_of(self);
    memset(kinds, 0, sizeof(self->kinds));
    uint32_t at = 0;
    while (at < bytes) {
        const TSNode node = ts_node_descendant_for_byte_range(root, at, at + 1U);
        const bool is_word = !ts_node_is_null(node) && ts_node_child_count(node) == 0 &&
                             ts_node_start_byte(node) <= at && ts_node_end_byte(node) > at;
        const uint32_t end = is_word ? ts_node_end_byte(node) : at + 1U;
        for (; at < end && at < bytes; at += 1) kinds[at] = is_word ? ts_node_symbol(node) : 0;
    }
}

static bool parse_finish(parts_model *self) {
    for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const bk_ts_parse_result result = bk_ts_parse_run(
            &self->parse, blk_document_text(self->document), 1000);
        if (result == TS_PARSE_DONE) return true;
        if (result == TS_PARSE_GAVE_UP) return false;
    }
    TEST_CHECK(false); // It has to end.
    return false;
}

static bool is_in_a_part(const bk_ts_parse *parse, uint32_t byte) {
    for (uint32_t index = 0; index < parse->parts_count; index += 1) {
        if (parse->parts[index].start <= byte && parse->parts[index].end > byte) return true;
    }
    return false;
}

bool parts_open(parts_model *self, const blk_ts_grammar *grammar, const char *text) {
    memset(self, 0, sizeof(*self));
    self->document = (blk_document *)app_document(&self->memory, text, PARTS_TEXT_MAX);
    bk_ts_block_open(&self->parse.block, block, BLOCK_BYTES, STACK_BYTES);
    bk_ts_parse_open(&self->parse, (const TSLanguage *)grammar, STEPS_MAX);
    bk_ts_parse_begin(&self->parse, &(bk_ts_edits){.count = 0});
    if (!parse_finish(self)) {
        parts_close(self);
        return false;
    }
    kinds_read(self, self->kinds);
    return true;
}

void parts_close(parts_model *self) {
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// The kinds of before, where their letters are now. The ones of the word are in a part anyway.
static void kinds_move(parts_model *self, uint32_t start, uint32_t end, uint32_t written) {
    static uint16_t after[PARTS_TEXT_MAX];
    const uint32_t now = text_bytes_of(self);
    TEST_CHECK(start + written <= now);
    const uint32_t rest = now - start - written;
    memcpy(after, &self->kinds[end], rest * sizeof(after[0]));
    memset(&self->kinds[start], 0, written * sizeof(after[0]));
    memcpy(&self->kinds[start + written], after, rest * sizeof(after[0]));
}

bool parts_edit(parts_model *self, uint32_t place, uint32_t bytes, uint32_t word) {
    static const char *const words[PARTS_WORDS] = {"", "<", ">", "T", " ", "\n", "(", ")", "{", "}",
        "[", "]", ",", ";", ":", "=", "&", "*", "!", ".", "a", "0", "\"", "'", "//", "/*", "*/",
        "<!", "::", "typename ", "class ", "return "};
    static uint16_t kinds[PARTS_TEXT_MAX];
    TEST_CHECK(word < PARTS_WORDS);
    const uint32_t size = text_bytes_of(self);
    const uint32_t start = place % (size + 1U);
    const uint32_t end = start + (bytes < size - start ? bytes : size - start);
    const blk_edit edit = {.start = start,
        .end = end,
        .text = (const uint8_t *)words[word],
        .text_bytes = strlen(words[word])};
    if (size + edit.text_bytes > PARTS_TEXT_MAX || (start == end && edit.text_bytes == 0))
        return true;
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    blk_snapshot *before = NULL;
    TEST_CHECK(blk_snapshot_take(self->document, &before) == BLK_OK);
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
    bk_ts_edits edits = {.count = 0};
    bk_ts_edits_command(&edits, self->document, blk_snapshot_text(before));
    blk_snapshot_release(before);
    bk_ts_parse_begin(&self->parse, &edits);
    if (!parse_finish(self)) {
        parts_close(self);
        return false;
    }
    kinds_move(self, start, end, (uint32_t)edit.text_bytes);
    kinds_read(self, kinds);
    for (uint32_t at = 0; at < text_bytes_of(self); at += 1) {
        const bool is_right = kinds[at] == self->kinds[at] || is_in_a_part(&self->parse, at);
        if (!is_right)
            (void)fprintf(stderr, "the byte %u, after '%s' at %u\n", at, words[word], start);
        TEST_CHECK(is_right);
    }
    memcpy(self->kinds, kinds, sizeof(kinds));
    return true;
}
