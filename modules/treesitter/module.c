// The functions of `blinky_treesitter.h`. What an app says is checked here.
#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "treesitter/block.h"
#include "treesitter/colours.h"
#include "treesitter/names.h"
#include "treesitter/paint.h"
#include "treesitter/parse.h"
#include "treesitter/structs.h"

#include <stdalign.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define QUERY_BLOCK_BYTES (8U << 20U) // C++ needs 4.8 MB while it compiles.
#define QUERY_STACK_BYTES (256U << 10U)
#define QUERY_PATTERNS_BYTES (128U << 10U)
#define QUERY_BYTES_MAX (1U << 20U)
#define PATTERN_WAYS_MAX 1024U
#define PATTERN_MARKS_WORDS 1024U
#define PART_BYTES (64U << 10U) // Of one answer, so that none takes long.
#define TOKENS_MAX (1U << 24U)  // Of one answer. A `blk_given` has no room for more.
#define CHANGES_READ 16U        // At a time.

_Static_assert(BLK_PIECE_NO_TYPE == TS_NO_VALUE, "the same number");

// ----------------------------------------------------------------------------- A language

struct blk_ts_language {
    bk_ts_colours colours;
    blk_allocator allocator;
    uint64_t size_bytes;
};

typedef struct language_layout {
    blk_ts_language *self;
    void *block;
    void *patterns;
    bk_pattern_workshop shop;
} language_layout;

static language_layout language_lay(bk_arena *arena) {
    static const bk_pattern_limits limits = {.nodes_max = 2048,
        .ops_max = 2048,
        .sets_max = 128,
        .ranges_max = 2048,
        .drafts_max = 1024};
    BK_ASSERT(!arena->sealed);
    language_layout made = {
        .self = bk_arena_take(arena, sizeof(blk_ts_language), alignof(blk_ts_language))};
    made.block = bk_arena_take(arena, QUERY_BLOCK_BYTES, BK_ARENA_ALIGNMENT_BYTES_MAX);
    made.patterns = bk_arena_take(arena, QUERY_PATTERNS_BYTES, BK_ARENA_ALIGNMENT_BYTES_MAX);
    made.shop = bk_pattern_workshop_create(arena, &limits);
    BK_ASSERT(arena->used_bytes > QUERY_BLOCK_BYTES);
    return made;
}

static bool grammar_is_good(const blk_ts_grammar *grammar) {
    if (grammar == NULL) return false;
    const uint32_t version = ts_language_abi_version((const TSLanguage *)grammar);
    return version >= TREE_SITTER_MIN_COMPATIBLE_LANGUAGE_VERSION &&
           version <= TREE_SITTER_LANGUAGE_VERSION;
}

static blk_result memory_answer(bk_result result) {
    if (result == BK_OK) return BLK_OK;
    BK_ASSERT(result == BK_INVALID || result == BK_OUT_OF_MEMORY);
    return result == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
}

static blk_result query_answer(bk_ts_query_result result) {
    switch (result) {
    case TS_QUERY_GOOD:
        return BLK_OK;
    case TS_QUERY_WRONG:
        return BLK_INVALID;
    case TS_QUERY_UNKNOWN:
        return BLK_UNSUPPORTED;
    case TS_QUERY_FULL:
        return BLK_LIMIT_REACHED;
    }
    BK_ASSERT(false);
    return BLK_INVALID;
}

blk_result blk_ts_language_create(const blk_allocator *allocator,
    const blk_ts_language_options *options, blk_ts_language **language, uint32_t *error_byte) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(language != NULL);
    BK_ASSERT(error_byte != NULL);
    *error_byte = 0;
    if (allocator == NULL) return BLK_INVALID;
    blk_ts_language_options own;
    if (!bk_app_ts_language_options_read(&own, options)) return BLK_INVALID;
    if (!grammar_is_good(own.grammar) || own.value_of == NULL) return BLK_INVALID;
    if (own.query == NULL || own.query_bytes > QUERY_BYTES_MAX) return BLK_INVALID;
    bk_arena arena = bk_arena_measure();
    (void)language_lay(&arena);
    const blk_result taken = memory_answer(bk_app_memory_take(allocator, &arena));
    if (taken != BLK_OK) return taken;
    language_layout made = language_lay(&arena);
    bk_arena_seal(&arena);
    blk_ts_language *self = made.self;
    self->allocator = *allocator;
    self->size_bytes = arena.size_bytes;
    bk_ts_block_open(&self->colours.block, made.block, QUERY_BLOCK_BYTES, QUERY_STACK_BYTES);
    bk_arena patterns = bk_arena_open(made.patterns, QUERY_PATTERNS_BYTES);
    const bk_ts_colours_source source = {.grammar = (const TSLanguage *)own.grammar,
        .query = own.query,
        .query_bytes = own.query_bytes,
        .value_of = own.value_of,
        .context = own.context};
    const bk_ts_query_result result = bk_ts_colours_open(
        &self->colours, &source, &made.shop, &patterns);
    if (result != TS_QUERY_GOOD) {
        *error_byte = self->colours.error_at;
        blk_ts_language_destroy(self);
        return query_answer(result);
    }
    *language = self;
    return BLK_OK;
}

void blk_ts_language_destroy(blk_ts_language *language) {
    BK_ASSERT(language != NULL);
    BK_ASSERT(language->size_bytes > QUERY_BLOCK_BYTES);
    bk_app_memory_release(&language->allocator, language, language->size_bytes);
}

// -------------------------------------------------------------------------------- A parse

typedef enum parse_state {
    PARSE_IDLE,
    PARSE_READING,
    PARSE_PAINTING,
    PARSE_ANSWERED, // Nobody took the answer yet.
} parse_state;

struct blk_ts_parse {
    bk_ts_parse inside;
    const blk_ts_language *language;
    blk_allocator allocator;
    uint64_t size_bytes;

    bk_ts_edits waiting;   // What the writer wrote down since the last `begin`.
    uint64_t version_seen; // Of the document, up to where `waiting` tells what changed.
    bool is_new;           // There is something to parse.

    // Whose turn it is: the one of the writer if it is idle or answered, and if not the one of
    // `run`. What is below and `inside` are only for the one whose turn it is, who writes this
    // last. What is above is always for the writer.
    _Atomic(parse_state) state;
    blk_snapshot *snapshot; // Of the text that is being parsed.
    uint64_t version;       // Of the document in that moment.
    bk_ts_part answer;
    uint32_t answer_count;
    bk_ts_paint_room room;
    bk_pattern_room patterns;
};

static parse_state state_get(const blk_ts_parse *parse) {
    BK_ASSERT(parse != NULL);
    const parse_state state = atomic_load_explicit(&parse->state, memory_order_acquire);
    BK_ASSERT(state <= PARSE_ANSWERED);
    return state;
}

// Everything that was written before is for whoever sees it.
static void state_set(blk_ts_parse *parse, parse_state state) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(state <= PARSE_ANSWERED);
    atomic_store_explicit(&parse->state, state, memory_order_release);
}

static blk_ts_parse *parse_lay(bk_arena *arena, const blk_ts_parse_options *options, void **block) {
    BK_ASSERT(options->tokens_max > 0);
    blk_ts_parse *self = bk_arena_take(arena, sizeof(blk_ts_parse), alignof(blk_ts_parse));
    *block = bk_arena_take(arena, options->block_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    blk_given_token *tokens = bk_arena_take(
        arena, (uint64_t)options->tokens_max * sizeof(blk_given_token), alignof(blk_given_token));
    const bk_pattern_room patterns = bk_pattern_room_create(
        arena, PATTERN_WAYS_MAX, PATTERN_MARKS_WORDS);
    if (bk_arena_is_measuring(arena)) return NULL;
    *self = (blk_ts_parse){.is_new = true, .state = PARSE_IDLE, .patterns = patterns};
    self->room = (bk_ts_paint_room){
        .tokens = tokens, .tokens_max = options->tokens_max, .patterns = &self->patterns};
    return self;
}

blk_result blk_ts_parse_create(const blk_allocator *allocator, const blk_ts_language *language,
    const blk_ts_parse_options *options, blk_ts_parse **parse) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(options != NULL);
    if (allocator == NULL || language == NULL) return BLK_INVALID;
    blk_ts_parse_options own;
    if (!bk_app_ts_parse_options_read(&own, options)) return BLK_INVALID;
    if (own.block_bytes < TS_BLOCK_BYTES_MIN || own.block_bytes > TS_BLOCK_BYTES_MAX) {
        return BLK_INVALID;
    }
    if (own.stack_bytes == 0 || own.tokens_max == 0) return BLK_INVALID;
    if (own.tokens_max > TOKENS_MAX || own.steps_max == 0) return BLK_INVALID;
    void *block = NULL;
    bk_arena arena = bk_arena_measure();
    (void)parse_lay(&arena, &own, &block);
    const blk_result taken = memory_answer(bk_app_memory_take(allocator, &arena));
    if (taken != BLK_OK) return taken;
    blk_ts_parse *self = parse_lay(&arena, &own, &block);
    bk_arena_seal(&arena);
    self->language = language;
    self->allocator = *allocator;
    self->size_bytes = arena.size_bytes;
    bk_ts_block_open(&self->inside.block, block, own.block_bytes, own.stack_bytes);
    bk_ts_parse_open(&self->inside, language->colours.grammar, own.steps_max);
    *parse = self;
    return BLK_OK;
}

void blk_ts_parse_destroy(blk_ts_parse *parse) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(parse->language != NULL);
    if (parse->snapshot != NULL) blk_snapshot_release(parse->snapshot);
    bk_app_memory_release(&parse->allocator, parse, parse->size_bytes);
}

// ---------------------------------------------------------------------------- Its edits

// False if it is not between two letters.
static bool point_of(const blk_text *text, uint32_t byte, TSPoint *point) {
    BK_ASSERT(point != NULL);
    blk_place place = {.byte = 0};
    if (blk_text_place(text, byte, &place) != BLK_OK) return false;
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_result line = blk_text_line(text, place.line, &start, &end);
    BK_ASSERT(line == BLK_OK);
    *point = (TSPoint){.row = (uint32_t)place.line, .column = byte - (uint32_t)start};
    return true;
}

static uint64_t version_of(const blk_document *document) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result known = blk_document_info_get(document, &info);
    BK_ASSERT(known == BLK_OK);
    BK_ASSERT(info.version >= blk_document_changes_since(document));
    return info.version;
}

// One more change of a command, in the text that the ones before left.
static void edit_join(TSInputEdit *edit, const blk_change *change) {
    const uint32_t start = (uint32_t)change->start.byte;
    const uint32_t end_old = (uint32_t)change->end_old.byte;
    const uint32_t end_new = (uint32_t)change->end_new.byte;
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    if (start < edit->start_byte) edit->start_byte = start;
    if (end_old > edit->new_end_byte) {
        edit->old_end_byte += end_old - edit->new_end_byte;
        edit->new_end_byte = end_old;
    }
    edit->new_end_byte = edit->new_end_byte - end_old + end_new;
}

// The changes of a command are one after the other, each one in the text that the last one left,
// and nobody has those texts any more. So here they are one that covers all of them.
static TSInputEdit edit_of(const blk_document *document) {
    blk_change changes[CHANGES_READ];
    const uint32_t count = blk_document_changes_from(document, 0, changes, CHANGES_READ);
    BK_ASSERT(count > 0);
    // Nothing changed yet, just where the first one starts.
    const uint32_t start = (uint32_t)changes[0].start.byte;
    TSInputEdit edit = {.start_byte = start, .old_end_byte = start, .new_end_byte = start};
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t place = index % CHANGES_READ;
        if (index > 0 && place == 0) {
            const uint32_t same = blk_document_changes_from(document, index, changes, CHANGES_READ);
            BK_ASSERT(same == count);
        }
        edit_join(&edit, &changes[place]);
    }
    return edit;
}

// False if `before` is not the text before that command, so nobody knows what changed.
static bool edit_place(TSInputEdit *edit, const blk_text *before, const blk_text *now) {
    BK_ASSERT(edit->start_byte <= edit->old_end_byte);
    BK_ASSERT(edit->start_byte <= edit->new_end_byte);
    const uint64_t bytes = blk_text_end(before).byte;
    if (edit->old_end_byte > bytes) return false;
    if (bytes - edit->old_end_byte + edit->new_end_byte != blk_text_end(now).byte) return false;
    return point_of(now, edit->start_byte, &edit->start_point) &&
           point_of(before, edit->old_end_byte, &edit->old_end_point) &&
           point_of(now, edit->new_end_byte, &edit->new_end_point);
}

void blk_ts_parse_edited(blk_ts_parse *parse, blk_document *document, const blk_text *before) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(before != NULL);
    const uint64_t version = version_of(document);
    if (version == parse->version_seen) return; // That command did nothing.
    // If there was another command that nobody told about, nobody knows what it changed.
    const bool is_next = blk_document_changes_since(document) == parse->version_seen;
    parse->version_seen = version;
    // The text is the same after another kind of line ends.
    if (is_next && blk_document_changes(document, NULL, 0) == 0) return;
    parse->is_new = true;
    if (!is_next) parse->waiting.is_lost = true;
    if (parse->waiting.is_lost) return; // Nobody reads the edits.
    TSInputEdit edit = edit_of(document);
    if (edit_place(&edit, before, blk_document_text(document))) {
        bk_ts_edits_add(&parse->waiting, &edit);
    } else {
        parse->waiting.is_lost = true;
    }
}

// ------------------------------------------------------------------------------- Its turns

blk_result blk_ts_parse_begin(blk_ts_parse *parse, blk_document *document, uint32_t flags) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(document != NULL);
    if (flags > BLK_TS_ASKED) return BLK_INVALID;
    if (state_get(parse) != PARSE_IDLE) return BLK_BUSY;
    const uint64_t version = version_of(document);
    if (version != parse->version_seen) { // A command that nobody told about.
        parse->version_seen = version;
        parse->waiting.is_lost = true;
        parse->is_new = true;
    }
    if (!parse->is_new && flags == 0) return BLK_NOTHING_TO_DO;
    const uint64_t bytes = blk_text_end(blk_document_text(document)).byte;
    if (bk_ts_parse_must_wait(&parse->inside, (uint32_t)bytes, flags == BLK_TS_ASKED)) {
        return BLK_LIMIT_REACHED;
    }
    const blk_result taken = blk_snapshot_take(document, &parse->snapshot);
    if (taken != BLK_OK) {
        parse->snapshot = NULL;
        return taken;
    }
    parse->version = version;
    bk_ts_parse_begin(&parse->inside, &parse->waiting);
    parse->waiting = (bk_ts_edits){.count = 0};
    parse->is_new = false;
    state_set(parse, PARSE_READING);
    return BLK_OK;
}

static uint32_t parse_end(blk_ts_parse *parse, uint32_t answer) {
    BK_ASSERT(parse->snapshot != NULL);
    BK_ASSERT(state_get(parse) != PARSE_IDLE);
    blk_snapshot_release(parse->snapshot);
    parse->snapshot = NULL;
    state_set(parse, PARSE_IDLE);
    return answer;
}

// The next piece of the parts that may have other colours.
static uint32_t parse_paint(blk_ts_parse *parse, const blk_text *text, uint32_t steps) {
    bk_ts_parse *inside = &parse->inside;
    BK_ASSERT(state_get(parse) == PARSE_PAINTING);
    if (inside->parts_count == 0) return parse_end(parse, BLK_TS_END);
    bk_ts_part *last = &inside->parts[inside->parts_count - 1U];
    BK_ASSERT(last->start < last->end);
    const uint32_t text_bytes = (uint32_t)blk_text_end(text).byte;
    if (parse->language->colours.is_far && !inside->is_reach_done) {
        const bk_ts_paint_result reached = bk_ts_paint_reach(
            inside, &parse->language->colours, text, steps);
        if (reached != TS_PAINT_GAVE_UP) return BLK_TS_MORE;
        bk_ts_parse_forget(inside, text_bytes);
        return parse_end(parse, BLK_TS_FULL);
    }
    bk_ts_part part = *last;
    if (part.end - part.start > PART_BYTES) {
        part.end = part.start + PART_BYTES;
        blk_place place;
        while (blk_text_place(text, part.end, &place) != BLK_OK) part.end -= 1; // Up to 3 times.
    }
    const bk_ts_paint_result painted = bk_ts_paint(
        inside, &parse->language->colours, text, part, &parse->room, steps);
    if (painted == TS_PAINT_MORE) return BLK_TS_MORE;
    if (painted == TS_PAINT_GAVE_UP) {
        bk_ts_parse_forget(inside, text_bytes);
        return parse_end(parse, BLK_TS_FULL);
    }
    parse->answer = (bk_ts_part){.start = part.start, .end = parse->room.flat.place};
    parse->answer_count = parse->room.flat.count;
    last->start = parse->answer.end;
    if (last->start == last->end) {
        inside->parts_count -= 1;
        inside->is_reach_done = false;
    }
    state_set(parse, PARSE_ANSWERED);
    return BLK_TS_ANSWER;
}

uint32_t blk_ts_parse_run(blk_ts_parse *parse, uint32_t steps) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(steps > 0);
    const parse_state state = state_get(parse);
    if (state == PARSE_IDLE) return BLK_TS_END;
    if (state == PARSE_ANSWERED) return BLK_TS_ANSWER;
    const blk_text *text = blk_snapshot_text(parse->snapshot);
    if (state == PARSE_PAINTING) return parse_paint(parse, text, steps);
    const bk_ts_parse_result result = bk_ts_parse_run(&parse->inside, text, steps);
    if (result == TS_PARSE_GAVE_UP) return parse_end(parse, BLK_TS_FULL);
    if (result == TS_PARSE_DONE) state_set(parse, PARSE_PAINTING);
    return BLK_TS_MORE;
}

blk_result blk_ts_parse_publish(blk_ts_parse *parse, blk_given *given, uint32_t *left_out) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(given != NULL);
    if (state_get(parse) != PARSE_ANSWERED) return BLK_NOTHING_TO_DO;
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = parse->answer_count,
        .version = parse->version,
        .start = parse->answer.start,
        .end = parse->answer.end,
        .tokens = parse->room.tokens};
    const blk_result result = blk_given_set(given, &answer, left_out);
    if (result == BLK_INVALID) { // Too many edits meanwhile. The next one paints everything.
        parse->waiting.is_lost = true;
        parse->is_new = true;
        parse->inside.parts_count = 0; // They are of the same text, so nobody would take them.
    }
    state_set(parse, PARSE_PAINTING); // The next answer goes over the tokens of this one.
    return result;
}

blk_result blk_ts_parse_info_get(const blk_ts_parse *parse, blk_ts_parse_info *info) {
    BK_ASSERT(parse != NULL);
    BK_ASSERT(info != NULL);
    if (!bk_app_ts_parse_info_fits(info)) return BLK_INVALID;
    const blk_ts_parse_info own = {.block_bytes_used = parse->inside.block.used_bytes,
        .block_bytes_peak = parse->inside.block.used_bytes_peak,
        .has_tree = parse->inside.tree != NULL ? 1U : 0U};
    bk_app_ts_parse_info_write(info, &own);
    return BLK_OK;
}
