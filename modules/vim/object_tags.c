// `it` and `at`: what is between `<name>` and `</name>`, over many lines and one inside of another.
//
// It goes through the text once, with the tags that are open in the room of the key.
#define BLK_UNSTABLE
#include "vim/objects.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct tags_tag {
    uint32_t start;
    uint32_t end;
    uint32_t name_bytes;
    bool closes;
} tags_tag;

typedef struct tags_pair {
    tags_tag opens;
    tags_tag closes;
} tags_pair;

static bool tags_is_name(uint8_t byte) {
    return bk_vim_is_alpha(byte) || bk_vim_is_digit(byte) || byte == '-' || byte == ':' ||
           byte == '_' || byte == '.';
}

static uint32_t tags_name_start(const tags_tag *tag) {
    BK_ASSERT(tag->end > tag->start);
    BK_ASSERT(tag->name_bytes > 0);
    return tag->start + (tag->closes ? 2U : 1U);
}

/// The tag that starts at a `<`, or false. One that closes itself has nothing inside.
static bool tags_read(bk_vim_text text, uint32_t at, tags_tag *tag) {
    BK_ASSERT(text.bytes[at] == '<');
    uint32_t end = at + 1U;
    const bool closes = end < text.size && text.bytes[end] == '/';
    if (closes) end += 1;
    const uint32_t name = end;
    while (end < text.size && tags_is_name(text.bytes[end])) end += 1;
    const uint32_t name_bytes = end - name;
    if (name_bytes == 0) return false;
    while (end < text.size && text.bytes[end] != '>' && text.bytes[end] != '<') end += 1;
    if (end >= text.size || text.bytes[end] != '>') return false;
    if (!closes && text.bytes[end - 1U] == '/') return false;
    *tag = (tags_tag){.start = at, .end = end + 1U, .name_bytes = name_bytes, .closes = closes};
    BK_ASSERT(tag->end <= text.size);
    return true;
}

static bool tags_match(bk_vim_text text, const tags_tag *opens, const tags_tag *closes) {
    BK_ASSERT(!opens->closes);
    BK_ASSERT(closes->closes);
    return opens->name_bytes == closes->name_bytes &&
           bk_memory_is_equal(text.bytes + tags_name_start(opens),
               text.bytes + tags_name_start(closes), opens->name_bytes);
}

/// The pairs around a place, from the smallest one. A pair ends after the ones inside of it, so
/// they are already in order. `*count` is how many there are.
static const tags_pair *tags_around(
    bk_vim_scratch *scratch, bk_vim_text text, uint32_t place, uint32_t *count) {
    // At most one tag for each three letters: `<a>`.
    const uint32_t tags_max = (text.size / 3U) + 1U;
    tags_tag *open = bk_vim_scratch_take(scratch, (uint64_t)tags_max * sizeof(tags_tag));
    tags_pair *pairs = bk_vim_scratch_take(scratch, (uint64_t)tags_max * sizeof(tags_pair));
    *count = 0;
    if (open == NULL || pairs == NULL) return NULL;
    uint32_t depth = 0;
    uint32_t at = 0;
    while (at < text.size) {
        tags_tag tag = {0};
        if (text.bytes[at] != '<' || !tags_read(text, at, &tag)) {
            at += 1;
            continue;
        }
        at = tag.end;
        if (!tag.closes) {
            BK_ASSERT(depth < tags_max);
            open[depth] = tag;
            depth += 1;
            continue;
        }
        uint32_t found = depth;
        while (found > 0 && !tags_match(text, &open[found - 1U], &tag)) found -= 1;
        if (found == 0) continue;
        depth = found - 1U;
        if (open[depth].start <= place && place < tag.end) {
            pairs[*count] = (tags_pair){.opens = open[depth], .closes = tag};
            *count += 1;
        }
    }
    BK_ASSERT(*count <= tags_max);
    return pairs;
}

bool bk_vim_object_tag(bk_vim_object *object) {
    const bk_vim_window *window = object->window;
    const bk_vim_text text = bk_vim_copy(window, 0, bk_vim_size(window));
    const uint32_t cursor = bk_vim_byte_of(window, object->cursor);
    uint32_t count = 0;
    const tags_pair *pairs = tags_around(&window->vim->scratch, text, cursor, &count);
    if (count == 0) return false;
    BK_ASSERT(pairs != NULL);
    uint32_t chosen = (object->count < count ? object->count : count) - 1U;
    uint32_t start = 0;
    uint32_t end = 0;
    const uint32_t other = object->is_visual ? bk_vim_byte_of(window, object->other) : cursor;
    const uint32_t low = other < cursor ? other : cursor;
    const uint32_t high = (other < cursor ? cursor : other) + 1U;
    for (;; chosen += 1) {
        if (chosen == count) return false;
        const tags_pair *pair = &pairs[chosen];
        start = object->is_around ? pair->opens.start : pair->opens.end;
        end = object->is_around ? pair->closes.end : pair->closes.start;
        // If the area is already all of it, the one around.
        if (other == cursor || start < low || end > high) break;
    }
    BK_ASSERT(start <= end);
    object->start = bk_vim_place_of(window, start);
    object->cursor = bk_vim_place_of(window, end);
    if (object->is_visual) {
        object->other = object->start;
        object->mode = BK_VIM_VISUAL;
        bk_vim_walk walk = bk_vim_walk_open(window, object->cursor, false);
        if (end > start) (void)bk_vim_walk_back(&walk);
        object->cursor = walk.at;
    }
    return true;
}
