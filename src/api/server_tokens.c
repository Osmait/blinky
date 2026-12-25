// The part of `blinky.h` about what a language server answers. `language/server_tokens.h` reads it.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "language/given_tokens.h"
#include "language/server_tokens.h"
#include "text/positions.h"

#include <stddef.h>
#include <stdint.h>

// The app gives the edits of the core, and gets its tokens.
_Static_assert(sizeof(blk_server_edit) == sizeof(bk_server_edit), "the same struct");
_Static_assert(offsetof(blk_server_edit, start) == offsetof(bk_server_edit, start), "the same");
_Static_assert(offsetof(blk_server_edit, removed) == offsetof(bk_server_edit, removed), "the same");
_Static_assert(offsetof(blk_server_edit, numbers) == offsetof(bk_server_edit, numbers), "the same");
_Static_assert(offsetof(blk_server_edit, count) == offsetof(bk_server_edit, count), "the same");
_Static_assert(BLK_ENCODING_UTF8 == (uint32_t)BK_ENCODING_UTF8, "the same number");
_Static_assert(BLK_ENCODING_UTF16 == (uint32_t)BK_ENCODING_UTF16, "the same number");
_Static_assert(BLK_ENCODING_UTF32 == (uint32_t)BK_ENCODING_UTF32, "the same number");

blk_result blk_server_tokens_read(const blk_text *text, const blk_server_tokens *said,
    blk_given_token *tokens, uint32_t *tokens_count, uint32_t *wrong) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(tokens_count != NULL);
    BK_ASSERT(wrong != NULL);
    blk_server_tokens own;
    const blk_result known = bk_app_server_tokens_read(&own, said);
    if (known != BLK_OK) return known;
    if (own.encoding > BLK_ENCODING_UTF32) return BLK_UNSUPPORTED;
    if (own.value_of == NULL) return BLK_INVALID;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (own.count > 0 && (own.numbers == NULL || tokens == NULL)) return BLK_INVALID;
    const bk_server_tokens inside = {.numbers = own.numbers,
        .count = own.count,
        .encoding = (bk_encoding)own.encoding,
        .value_of = own.value_of,
        .context = own.context};
    *tokens_count = bk_server_tokens_read(
        bk_api_reader(text), &inside, (bk_given_token *)tokens, wrong);
    return BLK_OK;
}

blk_result blk_server_tokens_change(
    const blk_server_change *change, uint32_t *numbers, uint32_t max, uint32_t *count) {
    BK_ASSERT(change != NULL);
    BK_ASSERT(count != NULL);
    blk_server_change own;
    const blk_result known = bk_app_server_change_read(&own, change);
    if (known != BLK_OK) return known;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (own.numbers == NULL && own.count > 0) return BLK_INVALID;
    if (own.edits == NULL && own.edits_count > 0) return BLK_INVALID;
    if (numbers == NULL && max > 0) return BLK_INVALID;
    for (uint32_t index = 0; index < own.edits_count; index += 1) {
        const blk_server_edit *edit = &own.edits[index];
        if (edit->numbers == NULL && edit->count > 0) return BLK_INVALID;
        if (edit->reserved != 0) return BLK_UNSUPPORTED;
    }
    const bk_server_change inside = {.numbers = own.numbers,
        .count = own.count,
        .edits = (const bk_server_edit *)own.edits,
        .edits_count = own.edits_count};
    return bk_api_result(bk_server_tokens_change(&inside, numbers, max, count));
}
