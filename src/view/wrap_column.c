#include "view/wrap_column.h"

#include "base/assert.h"
#include "base/divide.h"

#include <stdbool.h>
#include <stdint.h>

// So the cursor has room after the last letter.
#define CURSOR_WIDTH 2U

static uint32_t columns_seen(const bk_wrap_options *options) {
    BK_ASSERT(options->narrow > 0);
    BK_ASSERT(options->units > 0);
    const uint64_t taken = (uint64_t)options->bar_width + CURSOR_WIDTH;
    if (options->width <= taken) return 1;
    const uint64_t units = (options->width - taken) * options->units;
    const uint64_t columns = bk_divide(units, options->narrow).whole;
    if (columns == 0) return 1;
    return columns < UINT32_MAX ? (uint32_t)columns : UINT32_MAX;
}

bk_wrap_found bk_wrap_find(const bk_wrap_options *options) {
    BK_ASSERT(options->wrap < BK_WRAP_INHERIT);
    BK_ASSERT(options->override_first <= BK_WRAP_INHERIT);
    BK_ASSERT(options->override_last <= BK_WRAP_INHERIT);
    const bk_wrap over = options->override_last == BK_WRAP_INHERIT ? options->override_first
                                                                   : options->override_last;
    const bk_wrap wrap = over == BK_WRAP_INHERIT ? options->wrap : over;
    bk_wrap_found found = {.columns_seen = columns_seen(options)};
    const uint32_t asked = options->column > 0 ? options->column : 1U;
    found.is_for_long_lines = options->is_for_long_lines && over == BK_WRAP_INHERIT;
    found.is_at_width = found.is_for_long_lines || wrap == BK_WRAP_ON || wrap == BK_WRAP_BOUNDED;
    if (!found.is_at_width) {
        found.column = wrap == BK_WRAP_COLUMN ? asked : 0;
        return found;
    }
    const uint32_t kept = options->has_indicator ? 1U : 0U;
    found.column = found.columns_seen > kept ? found.columns_seen - kept : 1U;
    if (wrap == BK_WRAP_BOUNDED && asked < found.column) found.column = asked;
    BK_ASSERT(found.column > 0);
    return found;
}
