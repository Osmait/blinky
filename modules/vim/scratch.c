#include "vim/scratch.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ALIGNMENT 8U
#define ROOM_FIRST 64U
#define DIGITS_MAX 64U

static uint64_t scratch_round(uint64_t size) {
    BK_ASSERT(size <= UINT64_MAX - ALIGNMENT);
    const uint64_t rounded = (size + ALIGNMENT - 1U) & ~(uint64_t)(ALIGNMENT - 1U);
    BK_ASSERT(rounded >= size);
    return rounded;
}

void *bk_vim_scratch_take(bk_vim_scratch *scratch, uint64_t size_bytes) {
    BK_ASSERT(scratch->bytes != NULL);
    BK_ASSERT(scratch->used <= scratch->size);
    if (size_bytes > scratch->size - scratch->used ||
        scratch_round(size_bytes) > scratch->size - scratch->used) {
        scratch->is_full = true;
        return NULL;
    }
    uint8_t *piece = scratch->bytes + scratch->used;
    scratch->used += (uint32_t)scratch_round(size_bytes);
    bk_memory_allow(piece, size_bytes);
    bk_memory_undefined(piece, size_bytes);
    return piece;
}

void *bk_vim_scratch_grow(
    bk_vim_scratch *scratch, void *piece, uint32_t size_bytes, uint64_t wanted_bytes) {
    BK_ASSERT(wanted_bytes >= size_bytes);
    BK_ASSERT(piece != NULL || size_bytes == 0);
    if (piece == NULL) return bk_vim_scratch_take(scratch, wanted_bytes);
    const uint32_t start = (uint32_t)((uint8_t *)piece - scratch->bytes);
    if (start + scratch_round(size_bytes) == scratch->used) {
        if (scratch_round(wanted_bytes) <= scratch->size - start) {
            scratch->used = start + (uint32_t)scratch_round(wanted_bytes);
            bk_memory_allow(piece, wanted_bytes);
            bk_memory_undefined((uint8_t *)piece + size_bytes, wanted_bytes - size_bytes);
            return piece;
        }
        scratch->is_full = true;
        return NULL;
    }
    void *moved = bk_vim_scratch_take(scratch, wanted_bytes);
    if (moved != NULL) bk_memory_copy(moved, piece, size_bytes);
    return moved;
}

uint32_t bk_vim_scratch_most(
    const bk_vim_scratch *scratch, const void *piece, uint32_t size_bytes) {
    BK_ASSERT(scratch->used <= scratch->size);
    BK_ASSERT(piece != NULL || size_bytes == 0);
    const uint32_t left = (scratch->size - scratch->used) & ~(ALIGNMENT - 1U);
    if (piece == NULL) return left;
    const uint32_t start = (uint32_t)((const uint8_t *)piece - scratch->bytes);
    const bool is_last = start + scratch_round(size_bytes) == scratch->used;
    return is_last ? scratch->used - start + left : left;
}

void bk_vim_scratch_return(bk_vim_scratch *scratch, uint32_t used) {
    BK_ASSERT(used <= scratch->used);
    BK_ASSERT(scratch->used <= scratch->size);
    bk_memory_forbid(scratch->bytes + used, scratch->used - used);
    scratch->used = used;
    for (uint32_t index = 0; index < BK_VIM_COPIES; index += 1) {
        bk_vim_copied *copy = &scratch->copies[index];
        if (copy->document != NULL && copy->at + copy->size > used) *copy = (bk_vim_copied){0};
    }
}

void bk_vim_scratch_forget(bk_vim_scratch *scratch) {
    BK_ASSERT(scratch->bytes != NULL);
    BK_ASSERT(scratch->copy_next < BK_VIM_COPIES);
    for (uint32_t index = 0; index < BK_VIM_COPIES; index += 1) {
        scratch->copies[index] = (bk_vim_copied){0};
    }
}

const uint8_t *bk_vim_scratch_copy(const bk_vim_scratch *scratch, const bk_vim_copied *wanted) {
    BK_ASSERT(wanted->document != NULL);
    BK_ASSERT(wanted->size > 0);
    for (uint32_t index = 0; index < BK_VIM_COPIES; index += 1) {
        const bk_vim_copied *copy = &scratch->copies[index];
        if (copy->document != wanted->document || copy->version != wanted->version) continue;
        if (copy->start != wanted->start || copy->size != wanted->size) continue;
        BK_ASSERT(copy->at + copy->size <= scratch->used);
        return scratch->bytes + copy->at;
    }
    return NULL;
}

void bk_vim_scratch_copied(
    bk_vim_scratch *scratch, const bk_vim_copied *copied, const uint8_t *bytes) {
    BK_ASSERT(bytes >= scratch->bytes);
    BK_ASSERT(scratch->copy_next < BK_VIM_COPIES);
    bk_vim_copied *copy = &scratch->copies[scratch->copy_next];
    *copy = *copied;
    copy->at = (uint32_t)(bytes - scratch->bytes);
    BK_ASSERT(copy->at + copy->size <= scratch->used);
    scratch->copy_next = (scratch->copy_next + 1U) % BK_VIM_COPIES;
}

bk_vim_build bk_vim_build_open(bk_vim_scratch *scratch) {
    BK_ASSERT(scratch != NULL);
    BK_ASSERT(scratch->bytes != NULL);
    return (bk_vim_build){.scratch = scratch};
}

static bool scratch_make_room(bk_vim_build *build, uint32_t more) {
    BK_ASSERT(build->size <= build->room);
    if (more <= build->room - build->size) return true;
    uint64_t room = build->room == 0 ? ROOM_FIRST : (uint64_t)build->room * 2U;
    if (room < (uint64_t)build->size + more) room = (uint64_t)build->size + more;
    room = scratch_round(room);
    uint8_t *bytes = bk_vim_scratch_grow(build->scratch, build->bytes, build->room, room);
    if (bytes == NULL) return false;
    build->bytes = bytes;
    build->room = (uint32_t)room;
    BK_ASSERT(more <= build->room - build->size);
    return true;
}

void bk_vim_build_add(bk_vim_build *build, bk_vim_text text) {
    BK_ASSERT(build->scratch != NULL);
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (text.size == 0 || !scratch_make_room(build, text.size)) return;
    bk_memory_copy(build->bytes + build->size, text.bytes, text.size);
    build->size += text.size;
}

void bk_vim_build_fill(bk_vim_build *build, uint8_t byte, uint32_t count) {
    BK_ASSERT(build->scratch != NULL);
    if (!scratch_make_room(build, count)) return;
    for (uint32_t index = 0; index < count; index += 1) build->bytes[build->size + index] = byte;
    build->size += count;
    BK_ASSERT(build->size <= build->room);
}

void bk_vim_build_letter(bk_vim_build *build, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    uint8_t letter[4] = {0};
    const uint32_t size = bk_utf8_write(point, letter);
    BK_ASSERT(size >= 1);
    BK_ASSERT(size <= sizeof(letter));
    bk_vim_build_add(build, (bk_vim_text){.bytes = letter, .size = size});
}

void bk_vim_build_number(bk_vim_build *build, uint64_t number, uint32_t base) {
    BK_ASSERT(base >= 2);
    BK_ASSERT(base <= 16);
    uint8_t digits[DIGITS_MAX];
    uint32_t at = DIGITS_MAX;
    uint64_t rest = number;
    do {
        BK_ASSERT(at > 0);
        at -= 1;
        digits[at] = (uint8_t)"0123456789abcdef"[rest % base];
        rest /= base;
    } while (rest > 0);
    bk_vim_build_add(build, (bk_vim_text){.bytes = digits + at, .size = DIGITS_MAX - at});
}

bk_vim_text bk_vim_build_text(const bk_vim_build *build) {
    BK_ASSERT(build->size <= build->room);
    BK_ASSERT(build->bytes != NULL || build->size == 0);
    return (bk_vim_text){.bytes = build->bytes, .size = build->size};
}

bk_vim_text bk_vim_build_close(const bk_vim_build *build, uint32_t used) {
    bk_vim_scratch *scratch = build->scratch;
    BK_ASSERT(used <= scratch->used);
    BK_ASSERT(build->bytes == NULL || build->bytes >= scratch->bytes + used);
    if (scratch->is_full || build->size == 0) return bk_vim_build_text(build);
    // The text goes to the start of all that goes back, and then only it is taken again.
    uint8_t *bytes = scratch->bytes + used;
    bk_memory_allow(bytes, scratch->used - used);
    bk_memory_move(bytes, build->bytes, build->size);
    bk_vim_scratch_return(scratch, used);
    scratch->used += (uint32_t)scratch_round(build->size);
    bk_memory_allow(bytes, build->size);
    return (bk_vim_text){.bytes = bytes, .size = build->size};
}

bk_vim_text bk_vim_text_keep(bk_vim_scratch *scratch, bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    uint8_t *copy = bk_vim_scratch_take(scratch, text.size);
    if (copy == NULL) return (bk_vim_text){0};
    bk_memory_copy(copy, text.bytes, text.size);
    BK_ASSERT(scratch->used <= scratch->size);
    return (bk_vim_text){.bytes = copy, .size = text.size};
}

bk_vim_text bk_vim_text_part(bk_vim_text text, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    const uint32_t last = end < text.size ? end : text.size;
    const uint32_t first = start < last ? start : last;
    BK_ASSERT(first <= last);
    if (text.bytes == NULL) return text;
    return (bk_vim_text){.bytes = text.bytes + first, .size = last - first};
}

bool bk_vim_text_is(bk_vim_text text, bk_vim_text other) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(other.bytes != NULL || other.size == 0);
    return text.size == other.size && bk_memory_is_equal(text.bytes, other.bytes, text.size);
}

bool bk_vim_text_starts(bk_vim_text text, bk_vim_text start) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    BK_ASSERT(start.bytes != NULL || start.size == 0);
    return text.size >= start.size && bk_memory_is_equal(text.bytes, start.bytes, start.size);
}

uint32_t bk_vim_text_find(bk_vim_text text, uint32_t from, uint8_t byte) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    for (uint32_t at = from; at < text.size; at += 1) {
        if (text.bytes[at] == byte) return at;
    }
    BK_ASSERT(byte != 0 || from <= text.size);
    return text.size;
}

uint32_t bk_vim_text_count(bk_vim_text text, uint8_t byte) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    uint32_t count = 0;
    for (uint32_t at = 0; at < text.size; at += 1) count += text.bytes[at] == byte ? 1U : 0U;
    BK_ASSERT(count <= text.size);
    return count;
}

bk_vim_text bk_vim_text_breaks(bk_vim_scratch *scratch, bk_vim_text text, bool alone) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    if (bk_vim_text_count(text, '\r') == 0) return text;
    uint8_t *bytes = bk_vim_scratch_take(scratch, text.size);
    if (bytes == NULL) return (bk_vim_text){0};
    uint32_t size = 0;
    for (uint32_t at = 0; at < text.size; at += 1) {
        const bool is_return = text.bytes[at] == '\r';
        const bool is_pair = is_return && at + 1U < text.size && text.bytes[at + 1U] == '\n';
        if (is_pair) continue;
        bytes[size] = is_return && alone ? (uint8_t)'\n' : text.bytes[at];
        size += 1;
    }
    BK_ASSERT(size > 0);
    return (bk_vim_text){.bytes = bytes, .size = size};
}

static bool scratch_is_blank(uint8_t byte) {
    return byte == ' ' || byte == '\t';
}

bk_vim_text bk_vim_text_trim_start(bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    uint32_t start = 0;
    while (start < text.size && scratch_is_blank(text.bytes[start])) start += 1;
    BK_ASSERT(start <= text.size);
    return bk_vim_text_part(text, start, text.size);
}

bk_vim_text bk_vim_text_trim(bk_vim_text text) {
    const bk_vim_text rest = bk_vim_text_trim_start(text);
    BK_ASSERT(rest.size <= text.size);
    uint32_t end = rest.size;
    while (end > 0 && scratch_is_blank(rest.bytes[end - 1])) end -= 1;
    BK_ASSERT(end <= rest.size);
    return bk_vim_text_part(rest, 0, end);
}
