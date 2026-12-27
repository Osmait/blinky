// The tree of a document by itself, with a parser that does what the ones of the module do not.
#define BLK_UNSTABLE
#include "treesitter/parse.h"

#include "blinky.h"
#include "blinky_treesitter.h"
#include "block_check.h"
#include "test.h"
#include "text/app.h"
#include "treesitter/block.h"
#include "treesitter/names.h"
#include "treesitter/parts_model.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <tree_sitter/api.h>

#define BLOCK_BYTES (1U << 20U)
#define STACK_BYTES (256U << 10U)
#define STEPS_MAX 100000U
#define TURNS_MAX 100U
#define SESSIONS 40U

typedef struct world {
    app_memory memory;
    blk_document *document;
    bk_ts_parse parse;
} world;

static alignas(TS_BLOCK_ALIGNMENT_BYTES) uint8_t block[BLOCK_BYTES];

static void world_open(world *self, const char *text) {
    memset(self, 0, sizeof(*self));
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1000};
    TEST_CHECK(blk_document_create(&options, &self->document) == BLK_OK);
    bk_ts_block_open(&self->parse.block, block, BLOCK_BYTES, STACK_BYTES);
    bk_ts_parse_open(&self->parse, (const TSLanguage *)blk_ts_grammar_json(), STEPS_MAX);
}

static void world_close(world *self) {
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// Until it ends. One that goes on for ever ends the test.
static bk_ts_parse_result parse_finish(world *self) {
    for (uint32_t turn = 0; turn < TURNS_MAX; turn += 1) {
        const bk_ts_parse_result result = bk_ts_parse_run(
            &self->parse, blk_document_text(self->document), 1000);
        if (result != TS_PARSE_MORE) return result;
    }
    TEST_CHECK(false);
    return TS_PARSE_GAVE_UP;
}

// tree-sitter gives no tree when it has no language, as when a scanner fails: at once, and without
// asking if it has to pause.
static void language_take(void *context) {
    const bk_ts_parse *parse = context;
    TEST_CHECK(ts_parser_set_language(parse->parser, NULL));
}

// The edits go to the old tree once. The text starts from zero, with another parser.
static void a_parser_that_gives_no_tree(void) {
    static world self;
    world_open(&self, "[1, 2, 3]");
    bk_ts_parse_begin(&self.parse, &(bk_ts_edits){.count = 0});
    TEST_CHECK(parse_finish(&self) == TS_PARSE_DONE);
    for (uint32_t round = 0; round < 3; round += 1) {
        TEST_CHECK(self.parse.tree != NULL);
        TEST_CHECK(bk_ts_block_run(&self.parse.block, language_take, &self.parse) == TS_BLOCK_DONE);
        const blk_edit key = {
            .start = 1, .end = 1, .text = (const uint8_t *)"4, ", .text_bytes = 3};
        const blk_command command = {.size = sizeof(command), .edits = &key, .count = 1};
        TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
        bk_ts_edits edits = {.count = 0};
        bk_ts_edits_add(&edits, &(TSInputEdit){.start_byte = 1,
                                    .old_end_byte = 1,
                                    .new_end_byte = 4,
                                    .start_point = {.column = 1},
                                    .old_end_point = {.column = 1},
                                    .new_end_point = {.column = 4}});
        bk_ts_parse_begin(&self.parse, &edits);
        TEST_CHECK(parse_finish(&self) == TS_PARSE_DONE);
        const uint32_t size = (uint32_t)blk_text_end(blk_document_text(self.document)).byte;
        TEST_CHECK(ts_node_end_byte(ts_tree_root_node(self.parse.tree)) == size);
        TEST_CHECK(self.parse.parts_count == 1);
        TEST_CHECK(self.parse.parts[0].start == 0 && self.parse.parts[0].end == size);
        block_check(&self.parse.block);
    }
    world_close(&self);
}

// The same letters are read in another way for what comes before them, in a node of the same kind
// and size, so what is far from the edit has to be painted again too (#589).
static void a_word_that_is_read_in_another_way(void) {
    static parts_model self;
    // Up to `<`, `C` is a type, and then it is a value.
    TEST_CHECK(parts_open(&self, blk_ts_grammar_cpp(), "d o(I,c){\n\n\nt<P,C>);}"));
    TEST_CHECK(parts_edit(&self, 3, 0, 1));
    TEST_CHECK(parts_edit(&self, 3, 1, 0));
    parts_close(&self);
    // Here the node of the same size has as many nodes inside too.
    TEST_CHECK(parts_open(&self, blk_ts_grammar_cpp(), "{e n go<>(f,)\n\n;}p=l<C,s<C I>,t>0d)"));
    TEST_CHECK(parts_edit(&self, 12, 0, 3));
    TEST_CHECK(parts_edit(&self, 12, 1, 0));
    parts_close(&self);
}

static void sessions_of_templates(void) {
    static parts_model self;
    test_random random = {.state = 589};
    for (uint32_t session = 0; session < SESSIONS; session += 1) {
        TEST_CHECK(parts_open(&self, blk_ts_grammar_cpp(), parts_templates));
        bool is_open = true;
        for (uint32_t edit = 0; edit < 24U && is_open; edit += 1) {
            const uint32_t place = test_random_next(&random);
            const uint32_t taken = test_random_next(&random) % 12U;
            const uint32_t bytes = taken < 8U ? 0 : taken - 7U;
            is_open = parts_edit(&self, place, bytes, test_random_next(&random) % PARTS_WORDS);
        }
        if (is_open) parts_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_parser_that_gives_no_tree),
        TEST_CASE(a_word_that_is_read_in_another_way),
        TEST_CASE(sessions_of_templates),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
