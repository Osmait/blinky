// The part of `blinky.h` about the colours of the lines of a document.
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
#include "edit/colours.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "language/bracket_pairs.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

api_colours *bk_api_colours(blk_document_colours *colours) {
    BK_ASSERT(colours != NULL);
    api_colours *same = (api_colours *)colours;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    BK_ASSERT(same->colours.document != NULL);
    return same;
}

static bool colours_options_are_good(const blk_document_colours_options *options) {
    BK_ASSERT(options != NULL);
    if (options->document == NULL) return false;
    if (options->lines_max == 1) return false; // The state after a line is one more.
    uint32_t language = BK_INDEX_NONE;
    return bk_api_language(options->languages, options->language, &language);
}

static bk_colours_limits colours_limits(const blk_document_colours_options *options) {
    BK_ASSERT(colours_options_are_good(options));
    const bk_document *document = bk_api_document(options->document);
    bk_colours_limits limits = bk_colours_limits_usual(document->limits.text_bytes_max);
    if (options->lines_max > 0) limits.lines_max = options->lines_max;
    if (options->command_lines > 0) limits.command_lines = options->command_lines;
    // One for each edit of a command, and what was there before them.
    const uint32_t changes_max = document->limits.changes_max;
    if (changes_max >= limits.kept_max) limits.kept_max = changes_max + 2U;
    BK_ASSERT(limits.lines_max > 0);
    return limits;
}

// The same layout when it measures and when it makes.
static api_colours *api_colours_layout(
    bk_arena *arena, const bk_languages *languages, const bk_colours_limits *limits) {
    api_colours *made = bk_arena_take(arena, sizeof(api_colours), alignof(api_colours));
    const bk_colours colours = bk_colours_create(arena, languages, limits);
    BK_ASSERT(arena->used_bytes > sizeof(api_colours));
    BK_ASSERT((made == NULL) == bk_arena_is_measuring(arena));
    if (made != NULL) made->colours = colours;
    return made;
}

blk_result blk_document_colours_create(
    const blk_document_colours_options *options, blk_document_colours **colours) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(colours != NULL);
    blk_document_colours_options own;
    const blk_result known = bk_app_document_colours_options_read(&own, options);
    if (known != BLK_OK) return known;
    if (!colours_options_are_good(&own)) return BLK_INVALID;
    const bk_colours_limits limits = colours_limits(&own);
    const bk_languages *languages = bk_api_languages(own.languages);
    bk_arena arena = bk_arena_measure();
    (void)api_colours_layout(&arena, languages, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_colours *made = api_colours_layout(&arena, languages, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)made == (void *)arena.memory);
    made->allocator = own.allocator;
    made->memory_bytes = arena.size_bytes;
    uint32_t language = BK_INDEX_NONE;
    (void)bk_api_language(own.languages, own.language, &language);
    bk_colours_open(&made->colours, bk_api_document(own.document), language);
    made->brackets = NULL;
    bk_users_open(&made->users);
    made->document = NULL;
    made->languages = NULL;
    bk_users_use(&made->document, &bk_api_document(own.document)->users);
    bk_users_use(&made->languages, languages->users);
    BK_ASSERT(made->colours.document == bk_api_document(own.document));
    *colours = (blk_document_colours *)made;
    return BLK_OK;
}

void blk_document_colours_destroy(blk_document_colours *colours) {
    api_colours *made = bk_api_colours(colours);
    BK_ASSERT(made->brackets == NULL); // They go first, and so do the editors.
    BK_ASSERT(!bk_users_has_any(&made->users));
    bk_users_use(&made->document, NULL);
    bk_users_use(&made->languages, NULL);
    bk_app_memory_release(&made->allocator, colours, made->memory_bytes);
}

blk_result blk_document_colours_language_set(blk_document_colours *colours, uint32_t language) {
    api_colours *made = bk_api_colours(colours);
    const blk_languages *languages = (const blk_languages *)made->colours.lexer.languages;
    BK_ASSERT(languages != NULL);
    uint32_t inside = BK_INDEX_NONE;
    if (!bk_api_language(languages, language, &inside)) return BLK_INVALID;
    bk_colours_open(&made->colours, made->colours.document, inside);
    BK_ASSERT(made->colours.language == inside);
    if (made->brackets != NULL) {
        bk_bracket_pairs_reset(made->brackets, inside, made->brackets->tokens);
    }
    return BLK_OK;
}

uint32_t blk_document_colours_run(blk_document_colours *colours, uint32_t lines) {
    api_colours *made = bk_api_colours(colours);
    BK_ASSERT(made->colours.limits.lines_max > 0);
    uint32_t left = lines;
    const bool is_complete = bk_colours_run(&made->colours, &left);
    BK_ASSERT(left <= lines);
    return is_complete ? 1U : 0U;
}

blk_result blk_document_colours_info_get(
    blk_document_colours *colours, blk_document_colours_info *info) {
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_document_colours_info_fits(info);
    if (known != BLK_OK) return known;
    bk_colours *inside = &bk_api_colours(colours)->colours;
    bk_colours_follow(inside);
    // There is a state before each line, and the one after the last of them.
    const uint32_t lines_max = inside->limits.lines_max - 1U;
    BK_ASSERT(inside->known <= inside->limits.lines_max);
    const blk_document_colours_info own = {
        .lines_known = inside->known > 0 ? inside->known - 1U : 0,
        .lines_max = lines_max,
        .is_full = inside->lines_count > lines_max ? 1U : 0U};
    bk_app_document_colours_info_write(info, &own);
    return BLK_OK;
}

blk_result blk_editor_colours_set(blk_editor *editor, blk_document_colours *colours) {
    bk_editor *inside = bk_api_editor(editor);
    api_colours *made = colours != NULL ? bk_api_colours(colours) : NULL;
    if (made != NULL && made->colours.document != inside->document) return BLK_INVALID;
    // A frame knows them by their place, and new ones may be in the place of the ones before.
    const bk_colours *before = inside->tokens.colours;
    const bool is_same = before == (made != NULL ? &made->colours : NULL);
    blk_view *view = bk_api_editor_view(editor);
    if (!is_same && view != NULL) bk_api_view_forget(view);
    if (made == NULL) {
        inside->tokens = (bk_tokens){.source = BK_TOKENS_NONE};
        bk_api_editor_colours_use(editor, NULL);
        BK_ASSERT(inside->tokens.colours == NULL);
        return BLK_OK;
    }
    inside->tokens = (bk_tokens){.source = BK_TOKENS_COLOURS, .colours = &made->colours};
    bk_api_editor_colours_use(editor, &made->users);
    BK_ASSERT(inside->tokens.colours->document == inside->document);
    return BLK_OK;
}

blk_result blk_document_colours_type(const blk_document_colours *colours, uint32_t type,
    const uint8_t **name, uint64_t *name_bytes) {
    BK_ASSERT(colours != NULL);
    BK_ASSERT(name != NULL);
    BK_ASSERT(name_bytes != NULL);
    const bk_lexer *lexer = &((const api_colours *)colours)->colours.lexer;
    if (!bk_lexer_name_is_used(lexer, type)) return BLK_INVALID;
    const bk_name found = bk_lexer_name(lexer, type);
    *name = found.text;
    *name_bytes = found.size;
    return BLK_OK;
}
