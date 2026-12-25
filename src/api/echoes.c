// The part of `blinky.h` about the places that are the same as the selection or the word.
// `features/echoes.h` finds them, and here they go to the view.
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
#include "edit/editor.h"
#include "edit/reveals.h"
#include "features/echoes.h"
#include "features/matches.h"
#include "text/marks.h"
#include "text/search.h"
#include "view/decorations.h"
#include "view/lanes.h"
#include "view/layers.h"
#include "view/scroll.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ECHO_TEXT_USUAL 16384U
#define ECHO_TEXT_MAX (1U << 24U)
#define ECHOES_USUAL 999U // `MATCHES_LIMIT` of `SelectionHighlighter`.

_Static_assert(BLK_ECHO_TEXT == (uint32_t)BK_ECHO_TEXT, "the same number");
_Static_assert(BLK_ECHO_READ == (uint32_t)BK_ECHO_READ, "the same number");
_Static_assert(BLK_ECHO_WRITE == (uint32_t)BK_ECHO_WRITE, "the same number");
_Static_assert(API_ECHO_LAYERS_MAX == BLK_ECHO_KINDS, "a layer for each kind");

// One block of the allocator of the app: this, then the marks.
typedef struct api_echoes {
    bk_echoes inside;
    blk_decoration looks[BLK_ECHO_KINDS];
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *owner; // NULL while they are closed.
    bk_echo *given;    // Room for the ones of a language server.
    bk_users users;    // Views.
    bk_users *editor;  // What it uses while it is open.
} api_echoes;

static api_echoes *echoes_of(blk_echoes *echoes) {
    BK_ASSERT(echoes != NULL);
    api_echoes *same = (api_echoes *)echoes;
    BK_ASSERT((same->owner == NULL) == (same->inside.editor == NULL));
    return same;
}

bk_users *bk_api_echoes_users(blk_echoes *echoes) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

static blk_result echo_look_check(const blk_decoration *look) {
    BK_ASSERT(look != NULL);
    BK_ASSERT(BK_LANES_MAX > 0);
    // A glyph needs its lane counted, as with the matches of find.
    if (look->paint > BK_PAINT_ALL) return BLK_UNSUPPORTED;
    if ((look->paint & BK_PAINT_GLYPH) != 0) return BLK_INVALID;
    if (look->flags > BK_DECORATION_FLAGS) return BLK_UNSUPPORTED;
    return look->lane < BK_LANES_MAX ? BLK_OK : BLK_INVALID;
}

static blk_result echoes_options_check(const blk_echoes_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(ECHOES_USUAL <= BK_MARKS_MAX);
    if (options->reserved != 0) return BLK_UNSUPPORTED;
    if (options->text_bytes_max > ECHO_TEXT_MAX) return BLK_INVALID;
    if (options->matches_max > BK_MARKS_MAX) return BLK_INVALID;
    for (uint32_t kind = 0; kind < BLK_ECHO_KINDS; kind += 1) {
        const blk_result known = echo_look_check(&options->looks[kind]);
        if (known != BLK_OK) return known;
    }
    return BLK_OK;
}

static api_echoes *echoes_layout(bk_arena *arena, const bk_echoes_limits *limits) {
    BK_ASSERT(limits->matches_max > 0);
    BK_ASSERT(limits->text_bytes_max > 0);
    api_echoes *self = bk_arena_take(arena, sizeof(api_echoes), alignof(api_echoes));
    const bk_echoes inside = bk_echoes_create(arena, limits);
    bk_echo *given = bk_arena_take(
        arena, (uint64_t)sizeof(bk_echo) * limits->matches_max, alignof(bk_echo));
    if (bk_arena_is_measuring(arena)) return NULL;
    self->inside = inside;
    self->given = given;
    self->owner = NULL;
    self->editor = NULL;
    bk_users_open(&self->users);
    return self;
}

blk_result blk_echoes_create(const blk_echoes_options *options, blk_echoes **echoes) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(echoes != NULL);
    blk_echoes_options own;
    blk_result known = bk_app_echoes_options_read(&own, options);
    if (known == BLK_OK) known = echoes_options_check(&own);
    if (known != BLK_OK) return known;
    const bk_echoes_limits limits = {
        .text_bytes_max = own.text_bytes_max == 0 ? ECHO_TEXT_USUAL : own.text_bytes_max,
        .matches_max = own.matches_max == 0 ? ECHOES_USUAL : own.matches_max};
    bk_arena arena = bk_arena_measure();
    (void)echoes_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_echoes *self = echoes_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT(self != NULL);
    BK_ASSERT((void *)self == (void *)arena.memory);
    for (uint32_t kind = 0; kind < BLK_ECHO_KINDS; kind += 1) {
        self->looks[kind] = own.looks[kind];
    }
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    *echoes = (blk_echoes *)self;
    return BLK_OK;
}

void blk_echoes_destroy(blk_echoes *echoes) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(!bk_users_has_any(&self->users)); // The views leave it first.
    blk_echoes_close(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(self->owner == NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

blk_result blk_echoes_open(blk_echoes *echoes, blk_editor *editor) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(editor != NULL);
    if (self->owner != NULL) return BLK_NOTHING_TO_DO;
    const bk_result result = bk_echoes_open(&self->inside, bk_api_editor(editor));
    if (result == BK_OK) {
        self->owner = editor;
        bk_users_use(&self->editor, bk_api_editor_users(editor));
    }
    BK_ASSERT((self->owner == NULL) == (self->inside.editor == NULL));
    return bk_api_result(result);
}

void blk_echoes_close(blk_echoes *echoes) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (self->owner == NULL) return;
    bk_echoes_close(&self->inside);
    self->owner = NULL;
    bk_users_use(&self->editor, NULL);
    BK_ASSERT(self->inside.editor == NULL);
}

blk_result blk_echoes_of_selection(blk_echoes *echoes, uint32_t flags, uint32_t units_max) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(self->inside.limits.text_bytes_max > 0);
    if (self->owner == NULL) return BLK_INVALID;
    if (flags > BLK_ECHOES_SEVERAL_LINES) return BLK_UNSUPPORTED;
    const bk_echoes_options options = {
        .units_max = units_max, .has_lines = flags == BLK_ECHOES_SEVERAL_LINES};
    return bk_api_result(bk_echoes_of_selection(&self->inside, &options));
}

blk_result blk_echoes_of_word(blk_echoes *echoes) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(self->inside.limits.text_bytes_max > 0);
    if (self->owner == NULL) return BLK_INVALID;
    return bk_api_result(bk_echoes_of_word(&self->inside));
}

blk_result blk_echoes_give(blk_echoes *echoes, const blk_echo *given, uint32_t count) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(given != NULL || count == 0);
    BK_ASSERT(self->given != NULL);
    if (self->owner == NULL) return BLK_INVALID;
    if (count > self->inside.limits.matches_max) return BLK_LIMIT_REACHED;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_echo *each = &given[index];
        if (each->kind >= BLK_ECHO_KINDS || each->reserved != 0) return BLK_UNSUPPORTED;
        if (each->range.start > UINT32_MAX || each->range.end > UINT32_MAX) return BLK_INVALID;
        self->given[index] = (bk_echo){
            .match = {.start = {(uint32_t)each->range.start}, .end = {(uint32_t)each->range.end}},
            .kind = (bk_echo_kind)each->kind};
    }
    // It looks at the places and at their order.
    return bk_api_result(bk_echoes_give(&self->inside, self->given, count));
}

void blk_echoes_clear(blk_echoes *echoes) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (self->owner == NULL) return;
    bk_echoes_clear(&self->inside);
    BK_ASSERT(bk_matches_count(&self->inside.matches) == 0);
}

uint32_t blk_echoes_step(blk_echoes *echoes, uint32_t work) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (self->owner == NULL) return 1;
    return bk_echoes_step(&self->inside, work > 0 ? work : 1U) ? 0 : 1U;
}

uint32_t blk_echoes_find(
    blk_echoes *echoes, uint64_t start, uint64_t end, blk_echo *found, uint32_t found_max) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(found != NULL || found_max == 0);
    if (self->owner == NULL || start > end || start > UINT32_MAX) return 0;
    const uint32_t last = end > UINT32_MAX ? UINT32_MAX : (uint32_t)end;
    const bk_match part = {.start = {(uint32_t)start}, .end = {last}};
    bk_echoes_walk walk = bk_echoes_walk_open(&self->inside, part);
    uint32_t count = 0;
    bk_echo echo;
    while (bk_echoes_walk_next(&walk, &echo)) {
        if (count < found_max) {
            found[count] = (blk_echo){
                .range = {.start = echo.match.start.at, .end = echo.match.end.at},
                .kind = (uint32_t)echo.kind};
        }
        count += 1;
    }
    BK_ASSERT(count <= bk_matches_count(&self->inside.matches));
    BK_ASSERT(count <= self->inside.limits.matches_max);
    return count;
}

blk_result blk_echoes_go(blk_echoes *echoes, uint32_t is_back) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (self->owner == NULL) return BLK_INVALID;
    bk_done done = {.result = BK_OK};
    const bk_result result = bk_echoes_go(&self->inside, is_back != 0, &done.reveal);
    if (result != BK_OK) return bk_api_result(result);
    blk_view *view = bk_api_editor_view(self->owner);
    if (view != NULL) {
        const bk_scroll_state before = bk_api_view_before(view);
        bk_api_view_after(view, &before, &done);
    }
    bk_api_editor_did(self->owner, &done, false);
    BK_ASSERT(self->inside.editor != NULL);
    return BLK_OK;
}

// As a layer asks: the owner is the marks, and the kind is one of the three.
static bool echo_layer_shows(
    const void *owner, uint32_t kind, uint32_t index, bk_mark_range range) {
    BK_ASSERT(owner != NULL);
    BK_ASSERT(kind < BLK_ECHO_KINDS);
    const bk_echoes *echoes = (const bk_echoes *)owner;
    const bk_echo_kind own = bk_echoes_kind(echoes, index);
    if ((uint32_t)own != kind) return false;
    return bk_echoes_shows(echoes, (bk_match){.start = {range.start}, .end = {range.end}});
}

uint32_t bk_api_echo_layers(blk_echoes *echoes, const bk_editor *editor, bk_layer *layers) {
    api_echoes *self = echoes_of(echoes);
    BK_ASSERT(editor != NULL);
    BK_ASSERT(layers != NULL);
    if (self->inside.editor != editor) return 0;
    if (bk_matches_count(&self->inside.matches) == 0) return 0;
    bk_echoes_look(&self->inside);
    // The ones that Blinky finds are all of the first kind.
    const uint32_t kinds = self->inside.is_given ? BLK_ECHO_KINDS : 1U;
    for (uint32_t kind = 0; kind < kinds; kind += 1) {
        layers[kind] = (bk_layer){.marks = bk_matches_marks(&self->inside.matches),
            .left_out = BK_LAYERS_NO_MARK,
            .shows = echo_layer_shows,
            .owner = &self->inside,
            .kind = kind,
            .look = self->looks[kind]};
    }
    return kinds;
}
