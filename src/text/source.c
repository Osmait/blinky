#include "text/source.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const uint8_t source_replacement[] = {0xEF, 0xBF, 0xBD};
#define REPLACEMENT_BYTES ((uint32_t)sizeof(source_replacement))

static void source_find_return(blk_source *source) {
    BLK_ASSERT(source->at <= source->size_bytes);
    const uint64_t rest_bytes = source->size_bytes - source->at;
    const uint8_t *rest = rest_bytes > 0 ? &source->text[source->at] : NULL;
    source->return_at = source->at + blk_utf8_find_byte(rest, rest_bytes, '\r');
    BLK_ASSERT(source->return_at <= source->size_bytes);
}

blk_source blk_source_open(const uint8_t *text, uint64_t size_bytes) {
    BLK_ASSERT(text != NULL || size_bytes == 0);
    BLK_ASSERT(size_bytes <= UINT64_MAX / 4);
    blk_source source = {
        .text = text, .size_bytes = size_bytes, .is_valid = blk_utf8_is_valid(text, size_bytes)};
    source_find_return(&source);
    return source;
}

bool blk_source_is_done(const blk_source *source) {
    BLK_ASSERT(source->at <= source->size_bytes);
    BLK_ASSERT(source->at <= source->return_at);
    return source->at == source->size_bytes;
}

// Letters that are copied as they are, up to a number of bytes.
static uint32_t source_run_bytes(const blk_source *source, uint32_t bytes_max) {
    BLK_ASSERT(source->at < source->return_at);
    BLK_ASSERT(bytes_max > 0);
    const uint8_t *text = &source->text[source->at];
    const uint64_t rest_bytes = source->return_at - source->at;
    uint32_t run_bytes = rest_bytes < bytes_max ? (uint32_t)rest_bytes : bytes_max;
    if (source->is_valid) {
        if (run_bytes == rest_bytes) return run_bytes;
        while (run_bytes > 0 && blk_utf8_is_tail(text[run_bytes])) run_bytes -= 1;
        return run_bytes;
    }
    uint32_t good_bytes = 0;
    while (good_bytes < run_bytes) {
        const uint32_t letter_bytes = blk_utf8_letter_bytes(
            &text[good_bytes], run_bytes - good_bytes);
        if (letter_bytes == 0) break;
        good_bytes += letter_bytes;
    }
    return good_bytes;
}

static void source_skip_return(blk_source *source) {
    BLK_ASSERT(source->at == source->return_at);
    BLK_ASSERT(source->at < source->size_bytes);
    const uint64_t next = source->at + 1U;
    const bool is_pair = next < source->size_bytes && source->text[next] == '\n';
    source->at += is_pair ? 2U : 1U;
    source->pairs += is_pair ? 1U : 0U;
    source->returns += is_pair ? 0U : 1U;
    source_find_return(source);
}

uint32_t blk_source_write(blk_source *source, uint8_t *to, uint32_t to_bytes) {
    BLK_ASSERT(source->at <= source->return_at);
    uint32_t written = 0;
    while (written < to_bytes && !blk_source_is_done(source)) {
        if (source->at == source->return_at) {
            if (to != NULL) to[written] = '\n';
            written += 1;
            source_skip_return(source);
            continue;
        }
        const uint8_t *text = &source->text[source->at];
        const uint32_t run_bytes = source_run_bytes(source, to_bytes - written);
        if (run_bytes > 0) {
            if (to != NULL) blk_memory_copy(&to[written], text, run_bytes);
            written += run_bytes;
            source->at += run_bytes;
            continue;
        }
        const uint64_t rest_bytes = source->return_at - source->at;
        const bool is_letter = blk_utf8_letter_bytes(text, rest_bytes) > 0;
        if (is_letter || to_bytes - written < REPLACEMENT_BYTES) break;
        if (to != NULL) blk_memory_copy(&to[written], source_replacement, REPLACEMENT_BYTES);
        written += REPLACEMENT_BYTES;
        source->at += blk_utf8_error_bytes(text, rest_bytes);
    }
    BLK_ASSERT(written <= to_bytes);
    return written;
}

uint64_t blk_source_count(const blk_source *source) {
    BLK_ASSERT(source->at == 0);
    if (source->is_valid && source->return_at == source->size_bytes) return source->size_bytes;
    blk_source copy = *source;
    uint64_t count = 0;
    while (!blk_source_is_done(&copy)) count += blk_source_write(&copy, NULL, UINT32_MAX);
    BLK_ASSERT(count <= source->size_bytes * REPLACEMENT_BYTES);
    return count;
}
