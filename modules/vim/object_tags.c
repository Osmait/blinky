// `it` and `at`: what is between `<name>` and `</name>`, over many lines and one inside of another.
//
// It goes through the text once, by the pieces of the document, and stops at the pair that it was
// asked for. The room of the key has only the tags that are open there, 12 bytes each.
#define BLK_UNSTABLE
#include "vim/objects.h"

#include "base/assert.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TAGS_LISTS 256U
#define TAGS_OPEN_FIRST 256U

/// The last piece of the document that was read.
typedef struct tags_reader {
    const blk_text *text;
    const uint8_t *bytes;
    uint32_t start; // Of the piece.
    uint32_t end;
    uint32_t size; // Of the text.
} tags_reader;

typedef struct tags_tag {
    uint32_t start;
    uint32_t end;
    uint32_t name_bytes;
    uint32_t hash; // Of its name.
    bool closes;
} tags_tag;

typedef struct tags_open {
    uint32_t start;
    uint32_t hash;
    uint32_t before; // The one before in its list, from one. Zero if there is none.
} tags_open;

/// The tags that are open, one inside of another. A list has the ones whose hash ends the same, so
/// one that closes does not look at all of them: a page may have thousands of `<br>`.
typedef struct tags_stack {
    bk_vim_scratch *scratch;
    tags_reader names; // Apart from the one that goes on, as it goes back.
    tags_open *all;
    uint32_t count;
    uint32_t room;
    uint32_t lists[TAGS_LISTS]; // The last one of each list, from one.
} tags_stack;

static tags_reader tags_reader_open(const bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->buffer->document != NULL);
    return (tags_reader){
        .text = blk_document_text(window->buffer->document), .size = bk_vim_size(window)};
}

/// Reads the piece from a place on.
static void tags_reader_go(tags_reader *reader, uint32_t at) {
    BK_ASSERT(at < reader->size);
    uint64_t bytes = 0;
    const blk_result read = blk_text_chunk(reader->text, at, &reader->bytes, &bytes);
    BK_ASSERT(read == BLK_OK);
    BK_ASSERT(bytes > 0);
    reader->start = at;
    reader->end = at + (uint32_t)bytes;
}

static uint8_t tags_byte(tags_reader *reader, uint32_t at) {
    if (at < reader->start || at >= reader->end) tags_reader_go(reader, at);
    return reader->bytes[at - reader->start];
}

/// The next `<`, or the end of the text.
static uint32_t tags_next(tags_reader *reader, uint32_t at) {
    BK_ASSERT(at <= reader->size);
    while (at < reader->size) {
        if (at < reader->start || at >= reader->end) tags_reader_go(reader, at);
        const uint32_t left = reader->end - at;
        const uint64_t found = bk_utf8_find_byte(reader->bytes + (at - reader->start), left, '<');
        BK_ASSERT(found <= left);
        at += (uint32_t)found;
        if (found < left) return at;
    }
    return at;
}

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
static bool tags_read(tags_reader *reader, uint32_t at, tags_tag *tag) {
    const uint32_t size = reader->size;
    BK_ASSERT(tags_byte(reader, at) == '<');
    uint32_t end = at + 1U;
    const bool closes = end < size && tags_byte(reader, end) == '/';
    if (closes) end += 1;
    const uint32_t name = end;
    uint32_t hash = 2166136261U; // FNV-1a.
    uint8_t byte = 0;
    for (; end < size; end += 1) {
        byte = tags_byte(reader, end);
        if (!tags_is_name(byte)) break;
        hash = (hash ^ byte) * 16777619U;
    }
    const uint32_t name_bytes = end - name;
    if (name_bytes == 0) return false;
    uint8_t last = 0;
    for (; end < size; end += 1) {
        byte = tags_byte(reader, end);
        if (byte == '>' || byte == '<') break;
        last = byte;
    }
    if (end >= size || byte != '>') return false;
    if (!closes && last == '/') return false;
    *tag = (tags_tag){
        .start = at, .end = end + 1U, .name_bytes = name_bytes, .hash = hash, .closes = closes};
    return true;
}

/// Whether an open tag has the name of one that closes.
static bool tags_match(
    tags_stack *stack, const tags_open *open, tags_reader *reader, const tags_tag *closes) {
    BK_ASSERT(closes->closes);
    BK_ASSERT(open->start < closes->start);
    if (open->hash != closes->hash) return false;
    const uint32_t own = open->start + 1U;
    const uint32_t other = tags_name_start(closes);
    for (uint32_t index = 0; index < closes->name_bytes; index += 1) {
        if (tags_byte(&stack->names, own + index) != tags_byte(reader, other + index)) return false;
    }
    return !tags_is_name(tags_byte(&stack->names, own + closes->name_bytes));
}

/// False if there is no room.
static bool tags_push(tags_stack *stack, const tags_tag *tag) {
    BK_ASSERT(!tag->closes);
    BK_ASSERT(stack->count <= stack->room);
    if (stack->count == stack->room) {
        const uint32_t room = stack->room == 0 ? TAGS_OPEN_FIRST : stack->room * 2U;
        tags_open *all = bk_vim_scratch_grow(stack->scratch, stack->all,
            stack->room * (uint32_t)sizeof(tags_open), (uint64_t)room * sizeof(tags_open));
        if (all == NULL) return false;
        stack->all = all;
        stack->room = room;
    }
    uint32_t *list = &stack->lists[tag->hash % TAGS_LISTS];
    stack->all[stack->count] = (tags_open){.start = tag->start, .hash = tag->hash, .before = *list};
    stack->count += 1;
    *list = stack->count;
    return true;
}

/// Closes the last tag of a name, with the ones that were open inside of it. False if there is
/// none.
static bool tags_pop(
    tags_stack *stack, tags_reader *reader, const tags_tag *closes, uint32_t *start) {
    BK_ASSERT(closes->closes);
    uint32_t found = stack->lists[closes->hash % TAGS_LISTS];
    BK_ASSERT(found <= stack->count);
    while (found > 0 && !tags_match(stack, &stack->all[found - 1U], reader, closes)) {
        found = stack->all[found - 1U].before;
    }
    if (found == 0) return false;
    *start = stack->all[found - 1U].start;
    while (stack->count >= found) {
        const tags_open *last = &stack->all[stack->count - 1U];
        stack->lists[last->hash % TAGS_LISTS] = last->before;
        stack->count -= 1;
    }
    return true;
}

typedef struct tags_wanted {
    uint32_t place; // The pairs that have it are the ones that count.
    uint32_t low;   // An area that there is already. The pairs start before it.
    uint32_t high;
    uint32_t count;
    bool has_area;
    bool is_visual;
    bool is_around;
} tags_wanted;

typedef struct tags_found {
    uint32_t start;
    uint32_t end;
    uint32_t count; // How many pairs there were until this one.
    bool is_good;
} tags_found;

/// Whether the area is what a pair has inside already. The place is on the end of the pair if there
/// is nothing inside.
static bool tags_is_all(const tags_wanted *wanted, const tags_tag *opens, const tags_tag *closes) {
    BK_ASSERT(opens->end <= closes->start);
    BK_ASSERT(wanted->low < wanted->high);
    if (!wanted->is_visual || wanted->low != opens->end) return false;
    if (opens->end == closes->start) return !wanted->has_area;
    return wanted->high == closes->start;
}

static void tags_found_next(
    tags_found *found, const tags_wanted *wanted, const tags_tag *opens, const tags_tag *closes) {
    BK_ASSERT(opens->end <= closes->start);
    BK_ASSERT(wanted->count > 0);
    // The second `it` over the same text takes the tags too.
    const bool is_around = wanted->is_around || tags_is_all(wanted, opens, closes);
    found->start = is_around ? opens->start : opens->end;
    found->end = is_around ? closes->end : closes->start;
    found->count += 1;
    const bool has_area = !wanted->has_area || closes->start + 1U >= wanted->high;
    found->is_good = has_area && found->count >= wanted->count;
}

/// The pairs around a place come from the smallest one, for a pair ends after the ones inside of
/// it. If there are not as many as `wanted` says, there is none.
static void tags_find(const bk_vim_window *window, const tags_wanted *wanted, tags_found *found) {
    tags_reader reader = tags_reader_open(window);
    tags_stack stack = {.scratch = &window->vim->scratch, .names = reader};
    *found = (tags_found){0};
    BK_ASSERT(wanted->low <= wanted->high);
    uint32_t at = tags_next(&reader, 0);
    for (; at < reader.size; at = tags_next(&reader, at)) {
        tags_tag tag = {0};
        tags_tag opens = {0};
        // Nothing that is open has the place any more.
        const bool is_outside = stack.count == 0 || stack.all[0].start > wanted->place;
        if (at > wanted->place && is_outside) break;
        if (!tags_read(&reader, at, &tag)) {
            at += 1;
            continue;
        }
        at = tag.end;
        if (!tag.closes) {
            if (tags_push(&stack, &tag)) continue;
            found->is_good = false;
            return;
        }
        if (!tags_pop(&stack, &reader, &tag, &opens.start)) continue;
        if (opens.start > wanted->place || wanted->place >= tag.end) continue;
        if (wanted->has_area && opens.start == wanted->low) continue;
        const bool is_read = tags_read(&stack.names, opens.start, &opens);
        BK_ASSERT(is_read);
        tags_found_next(found, wanted, &opens, &tag);
        if (found->is_good) return;
    }
}

bool bk_vim_object_tag(bk_vim_object *object) {
    const bk_vim_window *window = object->window;
    const uint32_t cursor = bk_vim_byte_of(window, object->cursor);
    const uint32_t other = object->is_visual ? bk_vim_byte_of(window, object->other) : cursor;
    const tags_wanted wanted = {.place = other < cursor ? other : cursor,
        .low = other < cursor ? other : cursor,
        .high = (other < cursor ? cursor : other) + 1U,
        .count = object->count,
        .has_area = other != cursor,
        .is_visual = object->is_visual,
        .is_around = object->is_around};
    BK_ASSERT(object->count > 0);
    tags_found found = {0};
    tags_find(window, &wanted, &found);
    if (!found.is_good) return false;
    BK_ASSERT(found.start <= found.end);
    object->start = bk_vim_place_of(window, found.start);
    object->cursor = bk_vim_place_of(window, found.end);
    if (object->is_visual) {
        object->other = object->start;
        object->mode = BK_VIM_VISUAL;
        bk_vim_walk walk = bk_vim_walk_open(window, object->cursor, false);
        if (found.end > found.start) (void)bk_vim_walk_back(&walk);
        object->cursor = walk.at;
    }
    return true;
}
