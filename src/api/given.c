// The part of `blinky.h` about given tokens. What the app says is checked here, and
// `language/given_tokens.h` keeps them.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/users.h"
#include "language/given_tokens.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The app gives the ones of the core.
_Static_assert(BLK_GIVEN_LAYERS == BK_GIVEN_LAYERS, "the same number");
_Static_assert(BLK_PIECE_NO_TYPE == BK_GIVEN_NONE, "the same number");
_Static_assert(sizeof(blk_given_token) == sizeof(bk_given_token), "the same struct");
_Static_assert(offsetof(blk_given_token, start) == offsetof(bk_given_token, start), "the same");
_Static_assert(offsetof(blk_given_token, end) == offsetof(bk_given_token, end), "the same");
_Static_assert(offsetof(blk_given_token, value) == offsetof(bk_given_token, value), "the same");

// One block of the allocator of the app: this, then the tokens.
typedef struct api_given {
    bk_given inside;
    blk_allocator allocator;
    uint64_t size_bytes;
    bk_users *users; // Views: `counted`, also for who may not change the rest.
    bk_users counted;
} api_given;

static api_given *given_of(blk_given *given) {
    BK_ASSERT(given != NULL);
    api_given *same = (api_given *)given;
    BK_ASSERT(same->inside.document != NULL);
    return same;
}

const bk_given *bk_api_given(const blk_given *given, const bk_document *document) {
    BK_ASSERT(given != NULL);
    BK_ASSERT(document != NULL);
    const api_given *self = (const api_given *)given;
    return self->inside.document == document ? &self->inside : NULL;
}

bk_users *bk_api_given_users(const blk_given *given) {
    BK_ASSERT(given != NULL);
    const api_given *self = (const api_given *)given;
    BK_ASSERT(self->users == &self->counted);
    return self->users;
}

static api_given *given_layout(bk_arena *arena, uint32_t count_max, bool keeps_lines) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= BK_GIVEN_MAX);
    api_given *self = bk_arena_take(arena, sizeof(api_given), alignof(api_given));
    const bk_given inside = bk_given_create(arena, count_max, keeps_lines);
    if (bk_arena_is_measuring(arena)) return NULL;
    self->inside = inside;
    return self;
}

blk_result blk_given_create(const blk_allocator *allocator, blk_document *document,
    uint32_t count_max, uint32_t flags, blk_given **given) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT(given != NULL);
    if (document == NULL || count_max == 0 || count_max > BK_GIVEN_MAX) return BLK_INVALID;
    if (flags > BLK_GIVEN_KEEPS_LINES) return BLK_UNSUPPORTED;
    const bool keeps_lines = flags == BLK_GIVEN_KEEPS_LINES;
    bk_arena arena = bk_arena_measure();
    (void)given_layout(&arena, count_max, keeps_lines);
    const bk_result taken = bk_app_memory_take(allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_given *self = given_layout(&arena, count_max, keeps_lines);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = *allocator;
    self->size_bytes = arena.size_bytes;
    bk_users_open(&self->counted);
    self->users = &self->counted;
    const bk_result result = bk_given_attach(&self->inside, bk_api_document(document));
    if (result != BK_OK) {
        bk_app_memory_release(allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    *given = (blk_given *)self;
    return BLK_OK;
}

void blk_given_destroy(blk_given *given) {
    api_given *self = given_of(given);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(!bk_users_has_any(&self->counted)); // The views leave them first.
    bk_given_detach(&self->inside);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

static bool given_is_good(const blk_given_answer *answer) {
    if (answer->tokens == NULL && answer->count > 0) return false;
    if (answer->start > answer->end || answer->end > UINT32_MAX) return false;
    uint32_t start = 0;
    for (uint32_t index = 0; index < answer->count; index += 1) {
        const blk_given_token *token = &answer->tokens[index];
        if (token->start < start || token->end < token->start) return false;
        if (token->value == BLK_PIECE_NO_TYPE) return false;
        start = token->start;
    }
    BK_ASSERT(answer->start <= UINT32_MAX);
    BK_ASSERT(answer->count == 0 || answer->tokens != NULL);
    return true;
}

blk_result blk_given_set(blk_given *given, const blk_given_answer *answer, uint32_t *left_out) {
    api_given *self = given_of(given);
    BK_ASSERT(answer != NULL);
    BK_ASSERT(left_out != NULL);
    blk_given_answer own;
    const blk_result known = bk_app_given_answer_read(&own, answer);
    if (known != BLK_OK) return known;
    if (!given_is_good(&own)) return BLK_INVALID;
    const bk_given_answer inside = {.version = own.version,
        .range = {.start = (uint32_t)own.start, .end = (uint32_t)own.end},
        .tokens = (const bk_given_token *)own.tokens,
        .count = own.count};
    return bk_api_result(bk_given_set(&self->inside, &inside, left_out));
}

void blk_given_clear(blk_given *given) {
    api_given *self = given_of(given);
    bk_given_clear(&self->inside);
    BK_ASSERT(self->inside.shown.count == 0);
    BK_ASSERT(self->inside.document != NULL);
}
