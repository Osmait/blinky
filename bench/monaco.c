// Writes what Blinky is measured with, so that Monaco is measured with the very same: E6 of
// PLAN.md.
//
// Usage: monaco_data KIND BYTES LINES STATE WHAT
//
// The text is the one of `bench/corpus.c`, cut after LINES lines if that is not zero. STATE is
// `new`, or `edited` for the text after the 50,000 edits of `bench/session.c`. WHAT is:
//
// - `text`: the bytes of the file, before any edit.
// - `edits`: what the edits are, as JSON. Lines and columns count from zero, in UTF-16.
// - `end`: the text of the document in that state, with `\n` between its lines. A harness compares
//   it with the one of its own editor, so nobody measures another text.
// - `places`: 2,000 places by chance, as JSON. The last number of each is a part of one, for a
//   scroll.
// - `marks`: two lists of 10,000 pieces of one line, as JSON, for decorations.
#include "blinky.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "corpus.h"
#include "data.h"
#include "session.h"
#include "test.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1U << 20U)

static void *data_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    void *memory = NULL;
    const size_t alignment = alignment_bytes < 64 ? 64 : (size_t)alignment_bytes;
    TEST_CHECK(posix_memalign(&memory, alignment, (size_t)size_bytes) == 0);
    return memory;
}

static void data_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static void string_write(const uint8_t *text, uint64_t text_bytes) {
    (void)putchar('"');
    for (uint64_t at = 0; at < text_bytes; at += 1) {
        const uint8_t byte = text[at];
        if (byte == '"' || byte == '\\') {
            (void)printf("\\%c", byte);
        } else if (byte < 0x20U) {
            (void)printf("\\u%04x", byte);
        } else {
            (void)putchar(byte);
        }
    }
    (void)putchar('"');
}

static bk_position position_of(const bk_document *document, uint32_t byte) {
    const bk_reader reader = bk_document_reader(document);
    const bk_tree_sums place = bk_reader_place(&reader, (bk_byte){byte});
    return bk_position_of(&reader, &place, BK_ENCODING_UTF16);
}

static void edits_run(const corpus *text, bk_document *document, bool writes) {
    test_random random = {.state = 7};
    session day = {.text = text, .document = document, .random = &random};
    if (writes) (void)printf("[[\n");
    for (uint32_t turn = 0; turn < SESSION_EDITS; turn += 1) {
        const blk_edit edit = session_edit(&day, turn);
        if (writes) {
            const bk_position start = position_of(document, (uint32_t)edit.start);
            const bk_position end = position_of(document, (uint32_t)edit.end);
            (void)printf("%s[%d,%u,%u,%u,%u,", turn == 0 ? "" : ",\n",
                session_continues(turn) ? 1 : 0, start.line.at, start.column, end.line.at,
                end.column);
            string_write(edit.text, edit.text_bytes);
            (void)putchar(']');
        }
        const bk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = session_continues(turn), .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        session_follow(&day);
    }
    // How many there are, so that a list that was cut is noticed.
    if (writes) (void)printf("\n],%u]\n", SESSION_EDITS);
}

static void document_write(const bk_document *document) {
    static uint8_t buffer[1U << 16U];
    const bk_reader reader = bk_document_reader(document);
    const uint32_t bytes = session_text_bytes(document);
    uint32_t at = 0;
    while (at < bytes) {
        const uint64_t size = bk_reader_copy(&reader, (bk_byte){at}, buffer, sizeof(buffer));
        TEST_CHECK(size > 0);
        const size_t written = fwrite(buffer, 1, (size_t)size, stdout);
        TEST_CHECK(written == size);
        at += (uint32_t)size;
    }
}

static void places_write(const bk_document *document) {
    static data_place places[DATA_PLACES];
    data_places(document, places);
    (void)putchar('[');
    for (uint32_t index = 0; index < DATA_PLACES; index += 1) {
        const bk_position place = position_of(document, places[index].byte);
        (void)printf("%s[%u,%u,%u,%.6f]", index == 0 ? "" : ",", place.line.at, place.column,
            places[index].byte, (double)places[index].share / DATA_SHARE);
    }
    (void)printf("]\n");
}

static void marks_write(const bk_document *document) {
    static data_mark marks[DATA_MARKS * 2U];
    data_marks(document, marks);
    (void)putchar('[');
    for (uint32_t index = 0; index < DATA_MARKS * 2U; index += 1) {
        const bk_position start = position_of(document, marks[index].start);
        const bk_position end = position_of(document, marks[index].end);
        TEST_CHECK(start.line.at == end.line.at);
        if (index % DATA_MARKS == 0) (void)printf("%s[", index == 0 ? "" : "],");
        (void)printf("%s[%u,%u,%u]", index % DATA_MARKS == 0 ? "" : ",", start.line.at,
            start.column, end.column - start.column);
    }
    (void)printf("]]\n");
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 6);
    const uint32_t size_bytes = (uint32_t)strtoul(argv[2], NULL, 10);
    const uint32_t lines = (uint32_t)strtoul(argv[3], NULL, 10);
    const bool is_edited = strcmp(argv[4], "edited") == 0;
    const char *what = argv[5];
    TEST_CHECK(is_edited || strcmp(argv[4], "new") == 0);
    TEST_CHECK(size_bytes >= 4096);
    TEST_CHECK(size_bytes <= 1024U * MIB);
    corpus text = corpus_create(argv[1], size_bytes);
    data_lines_cut(&text, lines);
    if (strcmp(what, "text") == 0) {
        const size_t written = fwrite(text.text, 1, text.size_bytes, stdout);
        TEST_CHECK(written == text.size_bytes);
        corpus_destroy(&text);
        return 0;
    }
    const bk_document_options options = {
        .allocator = {.allocate = data_allocate, .release = data_release},
        // The session adds less than a megabyte. The rest is for undo.
        .limits = {.text_bytes_max = (uint64_t)text.size_bytes + (32ULL * MIB),
            .undo_records_max = 200000U,
            .edits_max = 16,
            .anchors_max = 64},
        .text = text.text,
        .text_bytes = text.size_bytes,
    };
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    const bool writes_edits = strcmp(what, "edits") == 0;
    if (is_edited || writes_edits) edits_run(&text, document, writes_edits);
    if (strcmp(what, "end") == 0) {
        document_write(document);
    } else if (strcmp(what, "places") == 0) {
        places_write(document);
    } else if (strcmp(what, "marks") == 0) {
        marks_write(document);
    } else {
        TEST_CHECK(writes_edits);
    }
    const int flushed = fflush(stdout);
    TEST_CHECK(flushed == 0);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    corpus_destroy(&text);
    return 0;
}
