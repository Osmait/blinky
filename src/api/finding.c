// The part of `blinky.h` about find and replace. `features/finding.h` does the work, and here its
// matches go to the view: the ones that it paints, and the one that has to be seen.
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
#include "edit/spots.h"
#include "features/finding.h"
#include "features/finding_seed.h"
#include "features/matches.h"
#include "rules/lexer.h"
#include "rules/pattern_parse.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/search.h"
#include "view/decorations.h"
#include "view/lanes.h"
#include "view/layers.h"
#include "view/scroll.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_USUAL 16384U
#define MATCHES_USUAL 19999U // `MATCHES_LIMIT`.
#define SCOPES_USUAL 64U
#define ROUND_EDITS_USUAL 16384U
#define WRITTEN_USUAL 1048576U // 1 MiB.
#define SELECTED_USUAL 10000U
#define TEXT_MAX (1U << 24U)
#define ASKED_ALL 63U
#define SEED_ALL 7U

_Static_assert(ASKED_ALL == 2U * BLK_FINDING_MOVING - 1U, "everything that is asked");
_Static_assert(SEED_ALL == 2U * BLK_SEED_REGEX - 1U, "every way to take a text");
_Static_assert(BLK_FINDING_NEXT == (uint32_t)BK_FINDING_NEXT, "the same number");
_Static_assert(BLK_FINDING_PREVIOUS == (uint32_t)BK_FINDING_PREVIOUS, "the same number");
_Static_assert(BLK_FINDING_GO == (uint32_t)BK_FINDING_GO, "the same number");
_Static_assert(BLK_FINDING_REPLACE == (uint32_t)BK_FINDING_REPLACE, "the same number");
_Static_assert(BLK_FINDING_REPLACE_ALL == (uint32_t)BK_FINDING_REPLACE_ALL, "the same number");
_Static_assert(BLK_FINDING_SELECT_ALL == (uint32_t)BK_FINDING_SELECT_ALL, "the same number");
_Static_assert(BLK_PATTERN_WRONG == (uint32_t)BK_PATTERN_WRONG, "the same number");
_Static_assert(BLK_PATTERN_UNKNOWN == (uint32_t)BK_PATTERN_UNKNOWN, "the same number");
_Static_assert(BLK_PATTERN_TOO_LARGE == (uint32_t)BK_PATTERN_TOO_LARGE, "the same number");

// One block of the allocator of the app: this, then the box.
typedef struct api_finding {
    bk_finding inside;
    blk_finding_looks looks;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *owner; // NULL while it is closed.
    bk_users users;    // Views.
    bk_users *editor;  // What it uses while it is open.
} api_finding;

static api_finding *finding_of(blk_finding *finding) {
    BK_ASSERT(finding != NULL);
    api_finding *same = (api_finding *)finding;
    BK_ASSERT((same->owner == NULL) == (same->inside.editor == NULL));
    return same;
}

bk_users *bk_api_finding_users(blk_finding *finding) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

static const api_finding *finding_const(const blk_finding *finding) {
    BK_ASSERT(finding != NULL);
    const api_finding *same = (const api_finding *)finding;
    BK_ASSERT((same->owner == NULL) == (same->inside.editor == NULL));
    return same;
}

// Making and destroying --------------------------------------------------------------------------

static blk_result look_check(const blk_decoration *look) {
    BK_ASSERT(look != NULL);
    BK_ASSERT(BK_LANES_MAX > 0);
    if (look->paint > BK_PAINT_ALL || look->flags > BK_DECORATION_FLAGS) return BLK_UNSUPPORTED;
    if ((look->paint & BK_PAINT_GLYPH) != 0) return BLK_INVALID;
    return look->lane < BK_LANES_MAX ? BLK_OK : BLK_INVALID;
}

static blk_result finding_options_check(const blk_finding_options *options) {
    BK_ASSERT(options != NULL);
    const blk_finding_looks *looks = &options->looks;
    BK_ASSERT(looks != NULL);
    if (options->text_bytes_max > TEXT_MAX || options->scopes_max > BK_MARKS_MAX)
        return BLK_INVALID;
    if (options->matches_max > BK_MARKS_MAX || options->shown_max > BK_MARKS_MAX)
        return BLK_INVALID;
    if (options->selections_max >= UINT32_MAX / 4U) return BLK_INVALID;
    if (options->edits_max >= UINT32_MAX / 4U) return BLK_INVALID;
    blk_result known = look_check(&looks->match);
    if (known == BLK_OK) known = look_check(&looks->current);
    if (known == BLK_OK) known = look_check(&looks->current_line);
    return known == BLK_OK ? look_check(&looks->scope) : known;
}

static uint32_t finding_limit(uint32_t asked, uint32_t usual) {
    BK_ASSERT(usual > 0);
    const uint32_t limit = asked == 0 ? usual : asked;
    BK_ASSERT(limit > 0);
    return limit;
}

static bk_finding_options finding_inside(const blk_finding_options *options) {
    BK_ASSERT(finding_options_check(options) == BLK_OK);
    const bk_lexer_limits room = bk_lexer_limits_usual();
    const uint32_t matches = finding_limit(options->matches_max, MATCHES_USUAL);
    const uint32_t shown = finding_limit(options->shown_max, matches);
    BK_ASSERT(room.ways_max > 0);
    return (bk_finding_options){
        .text_bytes_max = finding_limit(options->text_bytes_max, TEXT_USUAL),
        .matches_max = matches,
        .shown_max = shown > matches ? shown : matches,
        .scopes_max = finding_limit(options->scopes_max, SCOPES_USUAL),
        .edits_max = finding_limit(options->edits_max, ROUND_EDITS_USUAL),
        .written_bytes_max = finding_limit(options->written_bytes_max, WRITTEN_USUAL),
        .selections_max = finding_limit(options->selections_max, SELECTED_USUAL),
        .ways_max = room.ways_max,
        .marks_words = room.marks_words,
        // The ones of a text of 16 KiB, which is already a pattern that nobody writes.
        .pattern = {.nodes_max = 8192,
            .ops_max = 16384,
            .sets_max = 1024,
            .ranges_max = 8192,
            .drafts_max = 4096},
    };
}

static api_finding *finding_layout(bk_arena *arena, const bk_finding_options *options) {
    BK_ASSERT(options->matches_max > 0);
    BK_ASSERT(options->shown_max >= options->matches_max);
    api_finding *self = bk_arena_take(arena, sizeof(api_finding), alignof(api_finding));
    const bk_finding inside = bk_finding_create(arena, options);
    if (bk_arena_is_measuring(arena)) return NULL;
    self->inside = inside;
    self->owner = NULL;
    self->editor = NULL;
    bk_users_open(&self->users);
    return self;
}

blk_result blk_finding_create(const blk_finding_options *options, blk_finding **finding) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(finding != NULL);
    blk_finding_options own;
    blk_result known = bk_app_finding_options_read(&own, options);
    if (known == BLK_OK) known = finding_options_check(&own);
    if (known != BLK_OK) return known;
    const bk_finding_options inside = finding_inside(&own);
    bk_arena arena = bk_arena_measure();
    (void)finding_layout(&arena, &inside);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_finding *self = finding_layout(&arena, &inside);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->looks = own.looks;
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    *finding = (blk_finding *)self;
    return BLK_OK;
}

void blk_finding_destroy(blk_finding *finding) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(!bk_users_has_any(&self->users)); // The views leave it first.
    blk_finding_close(finding);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(self->owner == NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

blk_result blk_finding_open(blk_finding *finding, blk_editor *editor) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(editor != NULL);
    if (self->owner != NULL) return BLK_NOTHING_TO_DO;
    bk_editor *inside = bk_api_editor(editor);
    if (self->inside.options.edits_max > inside->executor.operations_max) return BLK_INVALID;
    const bk_result result = bk_finding_open(&self->inside, inside);
    if (result == BK_OK) {
        self->owner = editor;
        bk_users_use(&self->editor, bk_api_editor_users(editor));
    }
    BK_ASSERT((self->owner == NULL) == (self->inside.editor == NULL));
    return bk_api_result(result);
}

void blk_finding_close(blk_finding *finding) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (self->owner == NULL) return;
    bk_finding_close(&self->inside);
    self->owner = NULL;
    bk_users_use(&self->editor, NULL);
    BK_ASSERT(self->inside.editor == NULL);
}

// What is asked -----------------------------------------------------------------------------------

// The view of the editor shows the match that was selected last.
static void finding_show(api_finding *self) {
    BK_ASSERT(self->owner != NULL);
    if (!self->inside.is_revealing) return;
    self->inside.is_revealing = false;
    blk_view *view = bk_api_editor_view(self->owner);
    if (view == NULL) return;
    const bk_reader reader = bk_document_reader(self->inside.editor->document);
    const bk_match match = self->inside.reveal;
    BK_ASSERT(match.start.at <= match.end.at);
    const bk_done done = {.result = BK_OK,
        .reveal = {.what = BK_REVEAL_RANGE,
            .range = {.anchor = bk_spot_at(&reader, match.start.at),
                .place = bk_spot_at(&reader, match.end.at)},
            .is_centered = true}};
    const bk_scroll_state before = bk_api_view_before(view);
    bk_api_view_after(view, &before, &done);
}

// Shows what was found, and tells the objects of the editor if the call before it changed the text
// or the selections. `was_selecting`: all the matches were going to be selected.
static void finding_did(api_finding *self, uint64_t version, bool was_selecting) {
    const bool has_edited = self->inside.editor->document->version != version;
    const bool has_selected = was_selecting && self->inside.job != BK_FINDING_SELECTING;
    const bool is_told = self->inside.is_revealing || has_edited || has_selected;
    BK_ASSERT(self->owner != NULL);
    finding_show(self);
    BK_ASSERT(!self->inside.is_revealing);
    if (is_told) bk_api_editor_did(self->owner, &(bk_done){.result = BK_OK}, false);
}

static bool finding_flag(uint32_t flags, uint32_t one) {
    BK_ASSERT(one > 0);
    BK_ASSERT((one & (one - 1U)) == 0);
    return (flags & one) != 0;
}

blk_result blk_finding_change(blk_finding *finding, const blk_finding_asked *asked) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(asked != NULL);
    if (self->owner == NULL) return BLK_INVALID;
    blk_finding_asked own;
    const blk_result known = bk_app_finding_asked_read(&own, asked);
    if (known != BLK_OK) return known;
    if (own.flags > ASKED_ALL) return BLK_UNSUPPORTED;
    const blk_piece *text = &own.text;
    const blk_piece *replacement = &own.replacement;
    if (text->text == NULL && text->text_bytes > 0) return BLK_INVALID;
    if (replacement->text == NULL && replacement->text_bytes > 0) return BLK_INVALID;
    const uint32_t bytes_max = self->inside.options.text_bytes_max;
    if (text->text_bytes > bytes_max) return BLK_LIMIT_REACHED;
    if (replacement->text_bytes > bytes_max) return BLK_LIMIT_REACHED;
    BK_ASSERT(bytes_max <= TEXT_MAX);
    const bk_finding_asked inside = {
        .text = text->text,
        .text_bytes = (uint32_t)text->text_bytes,
        .replacement = replacement->text,
        .replacement_bytes = (uint32_t)replacement->text_bytes,
        .is_regex = finding_flag(own.flags, BLK_FINDING_REGEX),
        .is_whole_word = finding_flag(own.flags, BLK_FINDING_WHOLE_WORD),
        .is_matching_case = finding_flag(own.flags, BLK_FINDING_MATCHING_CASE),
        .is_keeping_case = finding_flag(own.flags, BLK_FINDING_KEEPING_CASE),
        .is_looping = finding_flag(own.flags, BLK_FINDING_LOOPING),
    };
    const bool is_moving = finding_flag(own.flags, BLK_FINDING_MOVING);
    return bk_api_result(bk_finding_change(&self->inside, &inside, is_moving));
}

blk_result blk_finding_scopes_set(
    blk_finding *finding, const blk_range *scopes, uint32_t count, uint32_t flags) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(scopes != NULL || count == 0);
    if (self->owner == NULL) return BLK_INVALID;
    if ((flags & ~BLK_FINDING_MOVING) != 0) return BLK_UNSUPPORTED;
    if (count > self->inside.options.scopes_max) return BLK_LIMIT_REACHED;
    if (self->inside.job == BK_FINDING_REPLACING) return BLK_BUSY;
    const bk_document *document = self->inside.editor->document;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_range *scope = &scopes[index];
        if (!bk_api_range_is_good(document, scope->start, scope->end)) return BLK_INVALID;
    }
    // The next search makes them again, so there is room for the new ones there.
    self->inside.job = BK_FINDING_IDLE;
    bk_match *inside = self->inside.areas;
    for (uint32_t index = 0; index < count; index += 1) {
        BK_ASSERT(scopes[index].end <= UINT32_MAX);
        inside[index] = (bk_match){
            .start = {(uint32_t)scopes[index].start}, .end = {(uint32_t)scopes[index].end}};
    }
    return bk_api_result(bk_finding_scopes_set(
        &self->inside, inside, count, finding_flag(flags, BLK_FINDING_MOVING)));
}

blk_result blk_finding_scopes_take(blk_finding *finding, uint32_t flags) {
    api_finding *self = finding_of(finding);
    const uint32_t flags_all = BLK_FINDING_MOVING | BLK_FINDING_TRIMMED;
    BK_ASSERT(self->inside.options.scopes_max > 0);
    if (self->owner == NULL) return BLK_INVALID;
    if ((flags & ~flags_all) != 0) return BLK_UNSUPPORTED;
    return bk_api_result(bk_finding_scopes_take(&self->inside,
        finding_flag(flags, BLK_FINDING_TRIMMED), finding_flag(flags, BLK_FINDING_MOVING)));
}

blk_result blk_editor_seed(
    blk_editor *editor, uint32_t flags, uint8_t *text, uint32_t text_max, uint32_t *text_bytes) {
    BK_ASSERT(text != NULL || text_max == 0);
    BK_ASSERT(text_bytes != NULL);
    if (flags > SEED_ALL) return BLK_UNSUPPORTED;
    const bk_seed_options options = {.is_multiple = finding_flag(flags, BLK_SEED_MULTIPLE),
        .is_only_taken = finding_flag(flags, BLK_SEED_ONLY_TAKEN),
        .is_regex = finding_flag(flags, BLK_SEED_REGEX)};
    return bk_api_result(
        bk_finding_seed(bk_api_editor(editor), &options, text, text_max, text_bytes));
}

// Commands ---------------------------------------------------------------------------------------

blk_result blk_finding_do(blk_finding *finding, uint32_t command, uint32_t index) {
    api_finding *self = finding_of(finding);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    if (self->owner == NULL) return BLK_INVALID;
    if (command > BLK_FINDING_SELECT_ALL) return BLK_UNSUPPORTED;
    const uint64_t version = self->inside.editor->document->version;
    const bk_result result = bk_finding_do(&self->inside, (bk_finding_command)command, index);
    BK_ASSERT(self->inside.editor != NULL);
    finding_did(self, version, result == BK_OK && command == BLK_FINDING_SELECT_ALL);
    return bk_api_result(result);
}

blk_result blk_finding_moved(blk_finding *finding) {
    api_finding *self = finding_of(finding);
    if (self->owner == NULL) return BLK_INVALID;
    if (self->inside.job == BK_FINDING_REPLACING) return BLK_BUSY;
    bk_finding_moved(&self->inside);
    BK_ASSERT(self->inside.current == BK_MATCHES_NONE);
    return BLK_OK;
}

uint32_t blk_finding_step(blk_finding *finding, uint32_t work) {
    api_finding *self = finding_of(finding);
    if (self->owner == NULL) return 1;
    const uint64_t version = self->inside.editor->document->version;
    const bool was_selecting = self->inside.job == BK_FINDING_SELECTING;
    const bool is_more = bk_finding_step(&self->inside, work > 0 ? work : 1U);
    BK_ASSERT(is_more == (self->inside.job != BK_FINDING_IDLE));
    finding_did(self, version, was_selecting);
    return is_more ? 0 : 1U;
}

// What there is ----------------------------------------------------------------------------------

blk_result blk_finding_get(const blk_finding *finding, blk_finding_state *state) {
    const api_finding *self = finding_const(finding);
    BK_ASSERT(state != NULL);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    const blk_result known = bk_app_finding_state_fits(state);
    if (known != BLK_OK) return known;
    if (self->owner == NULL) return BLK_NOTHING_TO_DO;
    const bk_finding *inside = &self->inside;
    uint32_t flags = 0;
    if (inside->is_cut) flags |= BLK_FINDING_IS_CUT;
    if (inside->count > 0 && bk_finding_can_go(inside, false)) flags |= BLK_FINDING_CAN_GO_NEXT;
    if (inside->count > 0 && bk_finding_can_go(inside, true)) flags |= BLK_FINDING_CAN_GO_BACK;
    if (inside->scopes.count > 0) flags |= BLK_FINDING_HAS_SCOPES;
    if (inside->job != BK_FINDING_IDLE) flags |= BLK_FINDING_IS_BUSY;
    const blk_finding_state own = {.flags = flags,
        .count = inside->count,
        .at = inside->at,
        .pattern = inside->error,
        .lines_left = inside->lines_left,
        .left_out = inside->left_out,
        .result = bk_api_result(inside->result),
        .missing_bytes = inside->answer.missing_bytes,
        .undo_forgotten = inside->answer.forgotten_records};
    bk_app_finding_state_write(state, &own);
    BK_ASSERT(own.at <= own.count);
    return BLK_OK;
}

blk_result blk_finding_match(const blk_finding *finding, uint32_t index, blk_range *match) {
    const api_finding *self = finding_const(finding);
    BK_ASSERT(match != NULL);
    if (index >= bk_matches_count(&self->inside.matches)) return BLK_NOTHING_TO_DO;
    BK_ASSERT(self->owner != NULL);
    const bk_match found = bk_matches_at(&self->inside.matches, index);
    BK_ASSERT(found.start.at <= found.end.at);
    *match = (blk_range){.start = found.start.at, .end = found.end.at};
    return BLK_OK;
}

uint32_t bk_api_finding_layers(
    const blk_finding *finding, const bk_editor *editor, bk_layer *layers) {
    const api_finding *self = finding_const(finding);
    BK_ASSERT(editor != NULL);
    BK_ASSERT(layers != NULL);
    if (self->inside.editor != editor) return 0;
    const bk_finding *inside = &self->inside;
    const bool has_current = inside->current != BK_MATCHES_NONE;
    uint32_t count = 0;
    layers[count] = (bk_layer){
        .marks = &inside->scopes, .left_out = BK_LAYERS_NO_MARK, .look = self->looks.scope};
    count += 1;
    // The number of a match is also the index of its mark.
    layers[count] = (bk_layer){.marks = bk_matches_marks(&inside->matches),
        .left_out = has_current ? inside->current : BK_LAYERS_NO_MARK,
        .look = self->looks.match};
    count += 1;
    if (!has_current) return count;
    const bk_match current = bk_matches_at(&inside->matches, inside->current);
    const bk_mark_range range = {.start = current.start.at, .end = current.end.at};
    layers[count] = (bk_layer){.range = range, .look = self->looks.current_line};
    count += 1;
    layers[count] = (bk_layer){.range = range, .look = self->looks.current};
    count += 1;
    BK_ASSERT(count == API_FINDING_LAYERS_MAX);
    return count;
}
