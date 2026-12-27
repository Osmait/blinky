// The part of `blinky.h` about the tokens that an app with its own lexer gives to the commands and
// to the brackets. The arrays are of the app: they are checked here, and nobody copies them.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The app gives the ones of the core.
_Static_assert(BLK_CODE_PLAIN == (uint32_t)BK_CODE_PLAIN, "the same number");
_Static_assert(BLK_CODE_COMMENT == (uint32_t)BK_CODE_COMMENT, "the same number");
_Static_assert(BLK_CODE_STRING == (uint32_t)BK_CODE_STRING, "the same number");
_Static_assert(BLK_CODE_REGEX == (uint32_t)BK_CODE_REGEX, "the same number");
_Static_assert(BLK_LANGUAGE_OF_TEXT == BK_INDEX_NONE, "the same number");

blk_result bk_api_code_tokens(const blk_code_tokens *said, const bk_document *document,
    const bk_languages *languages, bk_tokens *tokens) {
    BK_ASSERT(said != NULL);
    BK_ASSERT(document != NULL);
    blk_code_tokens own;
    const blk_result known = bk_app_code_tokens_read(&own, said);
    if (known != BLK_OK) return known;
    if (own.version != document->version) return BLK_INVALID;
    bk_tokens made = {.source = BK_TOKENS_GIVEN,
        .version = own.version,
        .tokens = own.tokens,
        .line_first = own.line_first,
        .lines_count = own.lines_count,
        .inserted = own.inserted,
        .inserted_count = own.inserted_count};
    const bk_reader reader = bk_document_reader(document);
    const bk_tokens_bounds bounds = {.tokens_count = own.tokens_count,
        .languages_count = languages == NULL ? 0 : languages->count,
        .lines = bk_line_count(&reader)};
    if (!bk_tokens_check(&made, &bounds) || !bk_tokens_are_placed(&made, &reader))
        return BLK_INVALID;
    *tokens = made;
    return BLK_OK;
}

blk_result blk_editor_tokens_set(blk_editor *editor, const blk_code_tokens *tokens) {
    bk_editor *inside = bk_api_editor(editor);
    bk_tokens made = {.source = BK_TOKENS_NONE};
    if (tokens != NULL) {
        const blk_result known = bk_api_code_tokens(
            tokens, inside->document, inside->languages, &made);
        if (known != BLK_OK) return known;
    }
    // A view painted the colours that go.
    blk_view *view = bk_api_editor_view(editor);
    if (inside->tokens.source == BK_TOKENS_COLOURS && view != NULL) bk_api_view_forget(view);
    inside->tokens = made;
    bk_api_editor_colours_use(editor, NULL);
    BK_ASSERT(inside->tokens.colours == NULL);
    BK_ASSERT((tokens == NULL) == (inside->tokens.source == BK_TOKENS_NONE));
    return BLK_OK;
}

blk_result blk_editor_tokens_need(blk_editor *editor, blk_code_need *need) {
    const bk_editor *inside = bk_api_editor(editor);
    BK_ASSERT(need != NULL);
    const blk_result known = bk_app_code_need_fits(need);
    if (known != BLK_OK) return known;
    if (inside->need_version != inside->document->version) return BLK_NOTHING_TO_DO;
    BK_ASSERT(inside->need.letter != 0 || inside->need.column == 0);
    const blk_code_need own = {
        .line = inside->need.line, .column = inside->need.column, .letter = inside->need.letter};
    bk_app_code_need_write(need, &own);
    return BLK_OK;
}
