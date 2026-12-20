#include "text/saving.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const uint8_t saving_mark[] = {0xEF, 0xBB, 0xBF};
#define MARK_BYTES ((uint64_t)sizeof(saving_mark))

uint64_t bk_saving_bytes(const bk_reader *reader, bool is_pair, bool has_mark) {
    const bk_tree_sums end = bk_reader_end(reader);
    BK_ASSERT(end.of[BK_SUM_BREAKS] <= end.of[BK_SUM_BYTES]);
    const uint64_t returns = is_pair ? end.of[BK_SUM_BREAKS] : 0;
    const uint64_t total = end.of[BK_SUM_BYTES] + returns + (has_mark ? MARK_BYTES : 0);
    BK_ASSERT(total >= end.of[BK_SUM_BYTES]);
    return total;
}

// Letters up to the next line break, and the break if it fits.
static uint64_t saving_write_some(
    bk_saving *saving, const bk_chunk *chunk, uint8_t *to, uint64_t to_bytes) {
    BK_ASSERT(chunk->size_bytes > 0);
    BK_ASSERT(to_bytes > 0);
    uint64_t run_bytes = chunk->size_bytes < to_bytes ? chunk->size_bytes : to_bytes;
    if (saving->is_pair && !saving->is_half) {
        run_bytes = bk_utf8_find_byte(chunk->text, run_bytes, '\n');
        if (run_bytes == 0) {
            to[0] = '\r';
            saving->is_half = true;
            return 1;
        }
    } else if (saving->is_half) {
        BK_ASSERT(chunk->text[0] == '\n');
        run_bytes = 1;
        saving->is_half = false;
    }
    bk_memory_copy(to, chunk->text, run_bytes);
    saving->at.at += (uint32_t)run_bytes;
    return run_bytes;
}

uint64_t bk_saving_write(
    bk_saving *saving, const bk_reader *reader, uint8_t *to, uint64_t to_bytes) {
    BK_ASSERT(to != NULL || to_bytes == 0);
    const uint32_t end = bk_reader_end(reader).of[BK_SUM_BYTES];
    BK_ASSERT(saving->at.at <= end);
    uint64_t written = 0;
    if (saving->has_mark) {
        if (to_bytes < MARK_BYTES) return 0;
        bk_memory_copy(to, saving_mark, MARK_BYTES);
        saving->has_mark = false;
        written = MARK_BYTES;
    }
    while (written < to_bytes && saving->at.at < end) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, saving->at);
        // The tree is asked once for each piece, and not for each line.
        bk_chunk rest = chunk;
        while (written < to_bytes && rest.size_bytes > 0) {
            const uint32_t before = saving->at.at;
            written += saving_write_some(saving, &rest, &to[written], to_bytes - written);
            const uint32_t done_bytes = saving->at.at - before;
            rest.text += done_bytes;
            rest.size_bytes -= done_bytes;
        }
    }
    BK_ASSERT(written <= to_bytes);
    return written;
}
