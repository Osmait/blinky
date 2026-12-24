#include "api/pieces.h"

#include "api/convert.h"
#include "base/assert.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_api_piece_is_good(const blk_piece *piece) {
    BK_ASSERT(piece != NULL);
    if (piece->text_bytes > INT32_MAX) return false;
    BK_ASSERT(piece->text_bytes < UINT32_MAX);
    return bk_api_text_is_good(piece->text, piece->text_bytes);
}

bk_name bk_api_piece_name(const blk_piece *piece) {
    BK_ASSERT(piece->text != NULL || piece->text_bytes == 0);
    BK_ASSERT(piece->text_bytes <= INT32_MAX);
    return (bk_name){.text = piece->text, .size = (uint32_t)piece->text_bytes};
}
