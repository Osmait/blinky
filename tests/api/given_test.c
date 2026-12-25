// Given tokens, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static blk_given *given_open(view_world *self, uint32_t count_max, uint32_t flags) {
    const blk_allocator allocator = app_allocator(&self->memory);
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, self->document, count_max, flags, &given) == BLK_OK);
    return given;
}

static uint64_t version_of(const view_world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

static blk_given_answer answer_of(
    uint64_t version, uint64_t end, const blk_given_token *tokens, uint32_t count) {
    return (blk_given_answer){.size = sizeof(blk_given_answer),
        .count = count,
        .version = version,
        .end = end,
        .tokens = tokens};
}

static void piece_is(const blk_frame *frame, uint32_t index, uint32_t end, uint32_t value) {
    TEST_CHECK(index < frame->pieces_count);
    TEST_CHECK(frame->pieces[index].range.end == end);
    TEST_CHECK(frame->pieces[index].given[0] == value);
}

static void they_are_in_the_pieces(void) {
    view_world self;
    view_world_open(&self, "one two", NULL);
    blk_given *below = given_open(&self, 10, 0);
    blk_given *above = given_open(&self, 10, 0);
    TEST_CHECK(blk_view_given_set(self.view, 0, below) == BLK_OK);
    TEST_CHECK(blk_view_given_set(self.view, 1, above) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].pieces_count == 1);
    piece_is(&frame, 0, 7, BLK_PIECE_NO_TYPE);
    TEST_CHECK(frame.pieces[0].given[1] == BLK_PIECE_NO_TYPE);
    const uint64_t stamp = frame.rows[0].stamp;

    static const blk_given_token words[] = {{0, 3, 11}, {4, 7, 12}};
    static const blk_given_token letters[] = {{2, 5, 21}};
    uint32_t left_out = 9;
    blk_given_answer answer = answer_of(version_of(&self), 7, words, 2);
    TEST_CHECK(blk_given_set(below, &answer, &left_out) == BLK_OK && left_out == 0);
    answer = answer_of(version_of(&self), 7, letters, 1);
    TEST_CHECK(blk_given_set(above, &answer, &left_out) == BLK_OK && left_out == 0);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].stamp != stamp);
    TEST_CHECK(frame.rows[0].pieces_count == 5);
    piece_is(&frame, 0, 2, 11);
    piece_is(&frame, 1, 3, 11);
    piece_is(&frame, 2, 4, BLK_PIECE_NO_TYPE);
    piece_is(&frame, 3, 5, 12);
    piece_is(&frame, 4, 7, 12);
    TEST_CHECK(frame.pieces[0].given[1] == BLK_PIECE_NO_TYPE);
    TEST_CHECK(frame.pieces[1].given[1] == 21 && frame.pieces[3].given[1] == 21);

    blk_given_clear(above);
    TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].pieces_count == 1);
    TEST_CHECK(blk_view_given_set(self.view, 1, NULL) == BLK_OK);
    blk_given_destroy(above);
    blk_given_destroy(below);
    view_world_close(&self);
}

static void a_late_answer(void) {
    view_world self;
    view_world_open(&self, "one two", NULL);
    blk_given *given = given_open(&self, 2, BLK_GIVEN_KEEPS_LINES);
    TEST_CHECK(blk_view_given_set(self.view, 0, given) == BLK_OK);
    const uint64_t asked = version_of(&self);
    view_world_cursor(&self, 0);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "zero ") == BLK_OK);
    static const blk_given_token words[] = {{0, 1, 1}, {1, 2, 2}, {4, 7, 3}};
    uint32_t left_out = 0;
    blk_given_answer answer = answer_of(asked, 7, &words[2], 1);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK && left_out == 0);
    blk_frame frame = view_world_frame(&self);
    piece_is(&frame, 0, 9, BLK_PIECE_NO_TYPE);
    piece_is(&frame, 1, 12, 3);
    // There is room for two.
    answer = answer_of(asked, 7, words, 3);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK && left_out == 1);
    TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
    blk_given_destroy(given);
    view_world_close(&self);
}

// Who answers for a part of the text says nothing of the letters out of it.
static void a_part_of_a_long_token(void) {
    view_world self;
    view_world_open(&self, "0123456789", NULL);
    static const blk_given_token all[] = {{0, 10, 1}};
    static const blk_given_token two[] = {{4, 6, 2}};
    static const blk_given_token one[] = {{4, 6, 1}};
    for (uint32_t flags = 0; flags <= BLK_GIVEN_KEEPS_LINES; flags += 1) {
        blk_given *given = given_open(&self, 9, flags);
        TEST_CHECK(blk_view_given_set(self.view, 0, given) == BLK_OK);
        uint32_t left_out = 0;
        blk_given_answer answer = answer_of(version_of(&self), 10, all, 1);
        TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK);
        answer = answer_of(version_of(&self), 6, two, 1);
        answer.start = 4;
        TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK && left_out == 0);
        blk_frame frame = view_world_frame(&self);
        // As Monaco, the token that was there is gone. Or it is not, but for that part.
        TEST_CHECK(frame.rows[0].pieces_count == 3);
        piece_is(&frame, 0, 4, flags == 0 ? BLK_PIECE_NO_TYPE : 1);
        piece_is(&frame, 1, 6, 2);
        piece_is(&frame, 2, 10, flags == 0 ? BLK_PIECE_NO_TYPE : 1);
        answer.tokens = one;
        TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK && left_out == 0);
        frame = view_world_frame(&self);
        TEST_CHECK(frame.rows[0].pieces_count == (flags == 0 ? 3U : 1U));
        TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
        blk_given_destroy(given);
    }
    view_world_close(&self);
}

static void what_is_wrong(void) {
    view_world self;
    view_world_open(&self, "one two", NULL);
    const blk_allocator allocator = app_allocator(&self.memory);
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, NULL, 5, 0, &given) == BLK_INVALID);
    TEST_CHECK(blk_given_create(&allocator, self.document, 0, 0, &given) == BLK_INVALID);
    TEST_CHECK(blk_given_create(&allocator, self.document, UINT32_MAX, 0, &given) == BLK_INVALID);
    TEST_CHECK(blk_given_create(&allocator, self.document, 5, 2, &given) == BLK_UNSUPPORTED);
    given = given_open(&self, 5000, 0);

    const uint64_t version = version_of(&self);
    uint32_t left_out = 0;
    static const blk_given_token good[] = {{0, 3, 1}, {4, 7, 2}};
    static const blk_given_token mixed[] = {{4, 7, 2}, {0, 3, 1}};
    static const blk_given_token backwards[] = {{3, 1, 1}};
    static const blk_given_token none[] = {{0, 3, BLK_PIECE_NO_TYPE}};
    blk_given_answer answer = answer_of(version, 7, good, 2);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK);
    answer.size = 0;
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer = answer_of(version, 7, NULL, 2);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer = answer_of(version, 7, mixed, 2);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer = answer_of(version, 7, backwards, 1);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer = answer_of(version, 7, none, 1);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer = answer_of(version + 1U, 7, good, 2);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer = answer_of(version, UINT64_MAX, good, 2);
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);
    answer.end = 1;
    answer.start = 2;
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_INVALID);

    // None of them changed anything.
    TEST_CHECK(blk_view_given_set(self.view, BLK_GIVEN_LAYERS, given) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_view_given_set(self.view, 0, given) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    piece_is(&frame, 0, 3, 1);
    piece_is(&frame, 1, 4, BLK_PIECE_NO_TYPE);
    piece_is(&frame, 2, 7, 2);

    // Of another document.
    view_world other;
    view_world_open(&other, "one two", NULL);
    TEST_CHECK(blk_view_given_set(other.view, 0, given) == BLK_INVALID);
    view_world_close(&other);
    TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
    blk_given_destroy(given);
    view_world_close(&self);
}

// It gives nothing, and writes down what it was asked for.
static void *size_note(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    TEST_CHECK(alignment_bytes > 0);
    uint64_t *noted = context;
    *noted = size_bytes;
    return NULL;
}

static void size_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)alignment_bytes;
    TEST_CHECK(memory == NULL && size_bytes == 0); // Nothing was given.
}

static void what_they_take(void) {
    view_world self;
    view_world_open(&self, "one two", NULL);
    uint64_t noted = 0;
    const blk_allocator allocator = {
        .context = &noted, .allocate = size_note, .release = size_release};
    static const uint32_t counts[] = {1, 129, 5000, 300000};
    for (uint32_t index = 0; index < 4; index += 1) {
        blk_given *given = NULL;
        TEST_CHECK(blk_given_create(&allocator, self.document, counts[index], 0, &given) ==
                   BLK_OUT_OF_MEMORY);
        TEST_CHECK(noted <= ((uint64_t)counts[index] * 25U) + 16384U);
    }
    view_world_close(&self);
}

// An allocator with one place, which it gives again and again.
typedef struct one_place {
    alignas(64) uint8_t memory[1U << 16U];
    bool is_taken;
} one_place;

static void *place_take(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    one_place *self = context;
    TEST_CHECK(!self->is_taken && size_bytes <= sizeof(self->memory) && alignment_bytes <= 64);
    self->is_taken = true;
    return self->memory;
}

static void place_release(
    void *context, void *released, uint64_t size_bytes, uint64_t alignment_bytes) {
    one_place *self = context;
    TEST_CHECK(self->is_taken && released == self->memory);
    TEST_CHECK(size_bytes > 0 && alignment_bytes > 0);
    self->is_taken = false;
}

static blk_given *given_in(one_place *place, view_world *world, const blk_given_token *tokens) {
    const blk_allocator allocator = {
        .context = place, .allocate = place_take, .release = place_release};
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, world->document, 10, 0, &given) == BLK_OK);
    TEST_CHECK(blk_view_given_set(world->view, 0, given) == BLK_OK);
    const blk_given_answer answer = answer_of(version_of(world), 7, tokens, 1);
    uint32_t left_out = 9;
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK && left_out == 0);
    return given;
}

// A server starts again, and the tokens of the new one are where the old ones were (#361).
static void others_at_the_same_place(void) {
    static one_place place;
    static const blk_given_token old[] = {{0, 3, 7}};
    static const blk_given_token young[] = {{0, 3, 9}};
    view_world self;
    view_world_open(&self, "one two", NULL);
    blk_given *given = given_in(&place, &self, old);
    blk_frame frame = view_world_frame(&self);
    piece_is(&frame, 0, 3, 7);
    const uint64_t stamp = frame.rows[0].stamp;
    TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
    const blk_given *before = given;
    blk_given_destroy(given);
    given = given_in(&place, &self, young);
    TEST_CHECK(given == before);
    frame = view_world_frame(&self);
    piece_is(&frame, 0, 3, 9);
    TEST_CHECK(frame.rows[0].stamp != stamp);
    const uint64_t stamp_new = frame.rows[0].stamp;
    TEST_CHECK(blk_view_given_set(self.view, 0, given) == BLK_OK);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].stamp == stamp_new); // It is the same one.
    TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
    blk_given_destroy(given);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(they_are_in_the_pieces),
        TEST_CASE(a_late_answer),
        TEST_CASE(a_part_of_a_long_token),
        TEST_CASE(what_is_wrong),
        TEST_CASE(what_they_take),
        TEST_CASE(others_at_the_same_place),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
