#include "text/breaks.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BREAKS_FIRST 0xE2U // Then 0x80, and 0xA8 or 0xA9.

bool bk_breaks_next(const bk_reader *reader, uint64_t *at) {
    const uint64_t end = bk_reader_end(reader).of[BK_SUM_BYTES];
    BK_ASSERT(*at <= end);
    uint64_t place = *at;
    bk_reader_near near = {.start = 0};
    while (place < end) {
        const bk_chunk chunk = bk_reader_chunk_near(reader, (bk_byte){(uint32_t)place}, &near);
        BK_ASSERT(chunk.size_bytes > 0);
        uint64_t next = 0;
        while (next < chunk.size_bytes) {
            next += bk_utf8_find_byte(&chunk.text[next], chunk.size_bytes - next, BREAKS_FIRST);
            // A chunk has whole letters.
            if (next + BK_BREAKS_UNUSUAL_BYTES > chunk.size_bytes) break;
            const bool is_unusual = chunk.text[next + 1U] == 0x80U &&
                                    (chunk.text[next + 2U] | 1U) == 0xA9U;
            if (is_unusual) {
                *at = place + next;
                return true;
            }
            next += BK_BREAKS_UNUSUAL_BYTES;
        }
        place += chunk.size_bytes;
    }
    *at = end;
    return false;
}
