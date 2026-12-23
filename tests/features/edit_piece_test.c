#include "features/edit_piece.h"

#include "base/result.h"
#include "base/units.h"
#include "features/suggestions.h"
#include "test.h"
#include "text/app.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct piece_world {
    app_memory memory;
    bk_document *document;
    bk_edit_piece piece;
} piece_world;

static void piece_open(
    piece_world *self, const char *text, uint32_t start, uint32_t end, const char *with) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 4096);
    const bk_reader reader = bk_document_reader(self->document);
    const bk_suggestion_edit edit = {.start = {start},
        .end = {end},
        .text = {.text = (const uint8_t *)with, .size = (uint32_t)strlen(with)}};
    self->piece = bk_edit_piece_make(&reader, &edit);
}

static void piece_close(piece_world *self) {
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_edit_piece_fate change(
    piece_world *self, uint32_t start, uint32_t end, const char *with) {
    const bk_reader before = bk_document_reader(self->document);
    const uint32_t size = (uint32_t)strlen(with);
    bk_change one = {.start = bk_reader_place(&before, (bk_byte){start}),
        .end_old = bk_reader_place(&before, (bk_byte){end})};
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)with, .text_bytes = size};
    const bk_edit_batch batch = {.edits = &edit, .count = 1};
    bk_answer answer = {0};
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
    const bk_reader after = bk_document_reader(self->document);
    one.end_new = bk_reader_place(&after, (bk_byte){start + size});
    return bk_edit_piece_follow(&self->piece, &after, &one);
}

static void piece_is(const piece_world *self, uint32_t start, uint32_t end, const char *text) {
    const bk_suggestion_edit *edit = &self->piece.edit;
    TEST_CHECK(edit->start.at == start);
    TEST_CHECK(edit->end.at == end);
    TEST_CHECK(edit->text.size == strlen(text));
    TEST_CHECK(edit->text.size == 0 || memcmp(edit->text.text, text, edit->text.size) == 0);
}

static void typing_all_of_it(void) {
    piece_world self;
    piece_open(&self, "ab", 1, 1, "xyz");
    TEST_CHECK(change(&self, 1, 1, "x") == BK_EDIT_PIECE_NEARER);
    piece_is(&self, 2, 2, "yz");
    TEST_CHECK(!bk_edit_piece_is_done(&self.piece));
    TEST_CHECK(change(&self, 2, 2, "yz") == BK_EDIT_PIECE_NEARER);
    TEST_CHECK(bk_edit_piece_is_done(&self.piece));
    piece_close(&self);
}

// The whole word stays in the piece, as it is painted.
static void typing_in_a_word(void) {
    piece_world self;
    piece_open(&self, "getSize", 0, 7, "getFontSize");
    TEST_CHECK(self.piece.prefix == 3 && self.piece.suffix == 4);
    TEST_CHECK(change(&self, 3, 3, "Fo") == BK_EDIT_PIECE_NEARER);
    piece_is(&self, 0, 9, "getFontSize");
    TEST_CHECK(change(&self, 5, 5, "nt") == BK_EDIT_PIECE_NEARER);
    TEST_CHECK(bk_edit_piece_is_done(&self.piece));
    piece_close(&self);
}

static void deleting(void) {
    piece_world self;
    piece_open(&self, "one two three", 3, 7, "");
    TEST_CHECK(change(&self, 4, 6, "") == BK_EDIT_PIECE_NEARER);
    piece_is(&self, 3, 5, "");
    TEST_CHECK(change(&self, 3, 5, "") == BK_EDIT_PIECE_NEARER);
    TEST_CHECK(bk_edit_piece_is_done(&self.piece));
    piece_close(&self);
}

static void the_same_edit(void) {
    piece_world self;
    piece_open(&self, "let a = 1;", 8, 9, "25");
    TEST_CHECK(change(&self, 8, 9, "25") == BK_EDIT_PIECE_NEARER);
    TEST_CHECK(bk_edit_piece_is_done(&self.piece));
    piece_close(&self);
}

static void somewhere_else(void) {
    piece_world self;
    piece_open(&self, "one two three", 4, 7, "2");
    TEST_CHECK(change(&self, 9, 9, "x") == BK_EDIT_PIECE_AWAY);
    piece_is(&self, 4, 7, "2");
    TEST_CHECK(change(&self, 0, 1, "zero o") == BK_EDIT_PIECE_AWAY);
    piece_is(&self, 9, 12, "2");
    piece_close(&self);
}

static void something_else(void) {
    static const struct {
        uint32_t start;
        uint32_t end;
        const char *text;
    } changes[] = {{4, 4, "3"}, {7, 7, "x"}, {2, 5, ""}, {5, 6, "y"}, {4, 7, "3"}, {3, 4, ""}};
    for (uint32_t index = 0; index < sizeof(changes) / sizeof(changes[0]); index += 1) {
        piece_world self;
        piece_open(&self, "one two three", 4, 7, "2");
        const bk_edit_piece_fate fate = change(
            &self, changes[index].start, changes[index].end, changes[index].text);
        TEST_CHECK(fate == BK_EDIT_PIECE_LOST);
        piece_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(typing_all_of_it),
        TEST_CASE(typing_in_a_word),
        TEST_CASE(deleting),
        TEST_CASE(the_same_edit),
        TEST_CASE(somewhere_else),
        TEST_CASE(something_else),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
