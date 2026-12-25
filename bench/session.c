#include "session.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "corpus.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

uint32_t session_below(test_random *random, uint32_t limit) {
    return limit == 0 ? 0 : test_random_next(random) % limit;
}

uint32_t session_text_bytes(const bk_document *document) {
    const bk_reader reader = bk_document_reader(document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

uint32_t session_place_before(const bk_document *document, uint32_t byte) {
    const bk_reader reader = bk_document_reader(document);
    uint32_t place = byte;
    while (!bk_reader_is_place(&reader, place)) place -= 1;
    return place;
}

static const char *const letters[] = {"e", " ", "\xE4\xB8\xAD", "t", "\n", "\xF0\x9F\x98\x80"};

blk_edit session_key(session *self, uint32_t turn) {
    if (self->jumps || turn % 256U == 0) {
        self->byte = session_place_before(
            self->document, session_below(self->random, session_text_bytes(self->document)));
    }
    if (turn % 8U == 7U && self->byte > 0) {
        const uint32_t end = self->byte;
        self->byte = session_place_before(self->document, end - 1U);
        return (blk_edit){.start = self->byte, .end = end};
    }
    const char *letter = letters[turn % 6U];
    const uint32_t start = self->byte;
    self->byte += (uint32_t)strlen(letter);
    return (blk_edit){.start = start,
        .end = start,
        .text = (const uint8_t *)letter,
        .text_bytes = strlen(letter)};
}

blk_edit session_edit(session *self, uint32_t turn) {
    blk_edit edit = session_key(self, turn);
    if (turn % 16U != 15U) return edit;
    uint32_t size = session_below(self->random, turn % 256U == 255U ? 4096U : 32U);
    BK_ASSERT(self->text->size_bytes > 0);
    if (size >= self->text->size_bytes) size = self->text->size_bytes - 1U; // A small corpus.
    const uint32_t from = corpus_place(
        self->text, session_below(self->random, self->text->size_bytes - size));
    const uint32_t bytes = session_text_bytes(self->document);
    const uint32_t start = session_below(self->random, bytes > 64U ? bytes - 64U : 0);
    edit.start = session_place_before(self->document, start);
    const uint32_t end = (uint32_t)edit.start + session_below(self->random, 64U);
    edit.end = session_place_before(self->document, end < bytes ? end : bytes);
    edit.text = self->text->text + from;
    const uint32_t to = corpus_place(self->text, from + size);
    edit.text_bytes = to - from;
    self->byte = (uint32_t)edit.start + to - from;
    return edit;
}

bool session_continues(uint32_t turn) {
    return turn % 4U != 0;
}

void session_follow(session *self) {
    // The text has `\r\n` in the corpus and `\n` inside, so the place may have moved.
    const uint32_t bytes = session_text_bytes(self->document);
    self->byte = session_place_before(self->document, self->byte < bytes ? self->byte : 0);
}
