// The part of `blinky.h` about the brackets of a document, over `src/language`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/growth.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/stretches.h"
#include "base/users.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"
#include "language/bracket_tree.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/growers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TAB_SIZE_FIRST 4U // Until an editor says it.

// One block of the allocator of the app: this, then the brackets.
typedef struct api_brackets {
    blk_allocator allocator;
    uint64_t memory_bytes;
    bk_bracket_pairs pairs;
    bk_tokens tokens;     // What `pairs` reads.
    api_colours *colours; // Or NULL.
    bk_users users;       // Editors.
    bk_users *languages;  // What they use.
    uint32_t brackets_max;
    api_growth growth;
} api_brackets;

static api_brackets *brackets_of(blk_document_brackets *brackets) {
    BK_ASSERT(brackets != NULL);
    api_brackets *same = (api_brackets *)brackets;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    BK_ASSERT(same->pairs.document != NULL);
    return same;
}

bk_bracket_pairs *bk_api_brackets(blk_document_brackets *brackets) {
    api_brackets *self = brackets_of(brackets);
    BK_ASSERT(self->pairs.tokens == &self->tokens);
    return &self->pairs;
}

bk_users *bk_api_brackets_users(blk_document_brackets *brackets) {
    api_brackets *self = brackets_of(brackets);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

static const bk_languages *brackets_languages(const blk_document_brackets_options *options) {
    BK_ASSERT(options != NULL);
    if (options->colours == NULL) return bk_api_languages(options->languages);
    const bk_languages *languages = bk_api_colours(options->colours)->colours.lexer.languages;
    BK_ASSERT(languages != NULL);
    return languages;
}

static blk_result brackets_options_check(const blk_document_brackets_options *options) {
    BK_ASSERT(options != NULL);
    if (options->reserved != 0) return BLK_UNSUPPORTED;
    if (options->document == NULL || options->brackets_max > BK_BRACKET_ITEMS_MAX)
        return BLK_INVALID;
    if (options->colours != NULL) {
        const bk_document *document = bk_api_document(options->document);
        return bk_api_colours(options->colours)->colours.document == document ? BLK_OK
                                                                              : BLK_INVALID;
    }
    uint32_t language = BK_INDEX_NONE;
    return bk_api_language(options->languages, options->language, &language) ? BLK_OK : BLK_INVALID;
}

// The same layout when it measures and when it makes.
static api_brackets *brackets_layout(
    bk_arena *arena, const bk_languages *languages, uint32_t brackets_max) {
    BK_ASSERT(brackets_max > 0);
    BK_ASSERT(languages != NULL);
    api_brackets *self = bk_arena_take(arena, sizeof(api_brackets), alignof(api_brackets));
    const bk_bracket_pairs pairs = bk_bracket_pairs_create(arena, languages, brackets_max);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    if (self != NULL) self->pairs = pairs;
    return self;
}

static bk_result brackets_room_take(void *context, uint64_t text_bytes_max) {
    api_brackets *self = context;
    const uint64_t text_bytes = self->pairs.document->limits.text_bytes_max;
    BK_ASSERT(text_bytes_max > text_bytes);
    const uint32_t more = bk_bracket_pairs_usual(text_bytes_max) -
                          bk_bracket_pairs_usual(text_bytes);
    // Nobody knows how many a text has while they do not fit.
    const uint32_t before = self->brackets_max;
    const uint64_t used = self->pairs.is_full ? 2U * (uint64_t)before : before;
    const uint32_t limit = bk_api_growth_limit(before,
        used < BK_BRACKET_ITEMS_MAX ? (uint32_t)used : BK_BRACKET_ITEMS_MAX, more,
        BK_BRACKET_ITEMS_MAX);
    if (limit == before) return BK_OK;
    bk_arena arena = bk_arena_measure();
    (void)bk_bracket_pairs_room_create(&arena, limit);
    return bk_api_growth_take(&self->growth, &self->allocator, &arena, limit);
}

static void brackets_room_end(void *context, bool is_good) {
    api_brackets *self = context;
    BK_ASSERT(self->pairs.document != NULL);
    if (!bk_api_growth_is_ready(&self->growth)) return;
    if (is_good) {
        bk_arena arena = bk_api_growth_arena(&self->growth);
        self->brackets_max = self->growth.next_max;
        const bk_bracket_pairs_room room = bk_bracket_pairs_room_create(&arena, self->brackets_max);
        bk_arena_seal(&arena);
        bk_bracket_pairs_grow(&self->pairs, &room);
    }
    bk_api_growth_end(&self->growth, &self->allocator, is_good);
    BK_ASSERT(!bk_api_growth_is_ready(&self->growth));
}

static bk_result api_brackets_open(
    api_brackets *self, const blk_document_brackets_options *options) {
    BK_ASSERT(self->pairs.document == NULL);
    BK_ASSERT(self->pairs.languages == brackets_languages(options));
    uint32_t language = BK_INDEX_NONE;
    self->colours = NULL;
    self->tokens = (bk_tokens){.source = BK_TOKENS_NONE};
    if (options->colours != NULL) {
        self->colours = bk_api_colours(options->colours);
        self->tokens = (bk_tokens){.source = BK_TOKENS_COLOURS, .colours = &self->colours->colours};
        language = self->colours->colours.language;
    } else {
        (void)bk_api_language(options->languages, options->language, &language);
    }
    const bk_bracket_text_of text = {.document = bk_api_document(options->document),
        .language = language,
        .tokens = &self->tokens,
        .tab_size = TAB_SIZE_FIRST};
    const bk_result result = bk_bracket_pairs_open(&self->pairs, &text);
    if (result == BK_OK && self->colours != NULL) self->colours->brackets = &self->pairs;
    BK_ASSERT((result == BK_OK) == (self->pairs.document != NULL));
    return result;
}

blk_result blk_document_brackets_create(
    const blk_document_brackets_options *options, blk_document_brackets **brackets) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(brackets != NULL);
    blk_document_brackets_options own;
    blk_result known = bk_app_document_brackets_options_read(&own, options);
    if (known == BLK_OK) known = brackets_options_check(&own);
    if (known != BLK_OK) return known;
    if (own.colours != NULL && bk_api_colours(own.colours)->brackets != NULL) {
        return BLK_BUSY;
    }
    const uint64_t text_bytes = bk_api_document(own.document)->limits.text_bytes_max;
    const uint32_t brackets_max = own.brackets_max > 0 ? own.brackets_max
                                                       : bk_bracket_pairs_usual(text_bytes);
    const bk_languages *languages = brackets_languages(&own);
    bk_arena arena = bk_arena_measure();
    (void)brackets_layout(&arena, languages, brackets_max);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_brackets *self = brackets_layout(&arena, languages, brackets_max);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = own.allocator;
    self->memory_bytes = arena.size_bytes;
    self->languages = NULL;
    bk_users_open(&self->users);
    const bk_result result = api_brackets_open(self, &own);
    if (result != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    bk_users_use(&self->languages, languages->users);
    self->brackets_max = brackets_max;
    bk_api_growth_open(&self->growth, self->pairs.document,
        (bk_grower){.context = self, .prepare = brackets_room_take, .finish = brackets_room_end});
    *brackets = (blk_document_brackets *)self;
    return BLK_OK;
}

void blk_document_brackets_destroy(blk_document_brackets *brackets) {
    api_brackets *self = brackets_of(brackets);
    BK_ASSERT(self->colours == NULL || self->colours->brackets == &self->pairs);
    BK_ASSERT(!bk_users_has_any(&self->users)); // The editors leave them first.
    if (self->colours != NULL) self->colours->brackets = NULL;
    bk_users_use(&self->languages, NULL);
    bk_api_growth_close(&self->growth, &self->allocator);
    bk_bracket_pairs_close(&self->pairs);
    BK_ASSERT(self->pairs.document == NULL);
    bk_app_memory_release(&self->allocator, self, self->memory_bytes);
}

blk_result blk_document_brackets_tokens_set(blk_document_brackets *brackets,
    const blk_code_tokens *tokens, uint32_t line_start, uint32_t line_end) {
    api_brackets *self = brackets_of(brackets);
    bk_bracket_pairs *pairs = &self->pairs;
    if (self->colours != NULL) return BLK_INVALID;
    if (line_start > line_end || line_end > pairs->lines) return BLK_INVALID;
    const bool was_given = self->tokens.source == BK_TOKENS_GIVEN;
    bk_tokens made = {.source = BK_TOKENS_NONE};
    if (tokens != NULL) {
        const blk_result known = bk_api_code_tokens(
            tokens, pairs->document, pairs->languages, &made);
        if (known != BLK_OK) return known;
    }
    self->tokens = made;
    if (tokens != NULL && was_given) {
        bk_bracket_pairs_given(pairs, (bk_stretch){.start = line_start, .end = line_end});
    } else if (tokens != NULL || was_given) {
        // The tokens of every line come from another place.
        bk_bracket_pairs_reset(pairs, pairs->language, &self->tokens);
    }
    BK_ASSERT(pairs->tokens == &self->tokens);
    return BLK_OK;
}

uint32_t blk_document_brackets_run(blk_document_brackets *brackets, uint32_t lines) {
    api_brackets *self = brackets_of(brackets);
    BK_ASSERT(self->pairs.lines_known <= self->pairs.lines);
    uint32_t left = lines;
    const bool is_complete = bk_bracket_pairs_run(&self->pairs, &left);
    BK_ASSERT(left <= lines);
    // Without room for the next lines there is nothing more to do, once the known ones are right.
    const bool has_ended = self->pairs.is_full && !bk_bracket_pairs_is_waiting(&self->pairs);
    return is_complete || has_ended ? 1U : 0U;
}

blk_result blk_document_brackets_info_get(
    const blk_document_brackets *brackets, blk_document_brackets_info *info) {
    BK_ASSERT(brackets != NULL);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_document_brackets_info_fits(info);
    if (known != BLK_OK) return known;
    const bk_bracket_pairs *pairs = &((const api_brackets *)brackets)->pairs;
    const blk_document_brackets_info own = {.lines_known = pairs->lines_known,
        .version = pairs->version,
        .is_full = pairs->is_full ? 1U : 0U};
    bk_app_document_brackets_info_write(info, &own);
    return BLK_OK;
}

// Whether a place of the app is one of the text.
static bool place_is_good(const api_brackets *self, uint64_t place) {
    const bk_reader reader = bk_document_reader(self->pairs.document);
    BK_ASSERT(self->pairs.document != NULL);
    BK_ASSERT(self->memory_bytes > 0);
    return place <= bk_reader_end(&reader).of[BK_SUM_BYTES];
}

blk_result blk_document_brackets_pair(
    blk_document_brackets *brackets, uint32_t how, uint64_t place, blk_bracket_pair *pair) {
    api_brackets *self = brackets_of(brackets);
    BK_ASSERT(pair != NULL);
    if (how > BLK_BRACKET_AROUND) return BLK_UNSUPPORTED;
    if (!place_is_good(self, place)) return BLK_INVALID;
    const uint32_t at = (uint32_t)place;
    bk_bracket_pair found;
    bool is_there = false;
    if (how == BLK_BRACKET_BESIDE) {
        is_there = bk_bracket_find_match(&self->pairs, at, &found);
    } else if (how == BLK_BRACKET_ENCLOSING) {
        is_there = bk_bracket_find_enclosing(&self->pairs, at, &found);
    } else {
        is_there = bk_bracket_find_around(&self->pairs, at, &found);
    }
    if (!is_there) return BLK_NOTHING_TO_DO;
    BK_ASSERT(found.open.start < found.end);
    *pair = (blk_bracket_pair){.open = {.start = found.open.start, .end = found.open.end},
        .close = {.start = found.end, .end = found.end},
        .end = found.end,
        .level = found.level,
        .level_same = found.level_same,
        .is_closed = found.is_closed ? 1U : 0U};
    if (found.is_closed) pair->close.start = found.close.start;
    return BLK_OK;
}

blk_result blk_document_brackets_next(
    blk_document_brackets *brackets, uint64_t place, uint32_t is_back, blk_range *bracket) {
    api_brackets *self = brackets_of(brackets);
    BK_ASSERT(bracket != NULL);
    if (!place_is_good(self, place)) return BLK_INVALID;
    const uint32_t at = (uint32_t)place;
    bk_bracket_at found;
    const bool is_there = is_back != 0 ? bk_bracket_find_previous(&self->pairs, at, &found)
                                       : bk_bracket_find_next(&self->pairs, at, &found);
    if (!is_there) return BLK_NOTHING_TO_DO;
    BK_ASSERT(found.start < found.end);
    *bracket = (blk_range){.start = found.start, .end = found.end};
    return BLK_OK;
}
