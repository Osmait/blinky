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
/// A tag with a `<` in a value ends before so many bytes after it. If not, each of the tags after a
/// quote that nobody closes would read all of the text.
#define TAGS_SIGN_BYTES 1024U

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

/// The capitals of a name do not count.
static uint8_t tags_small(uint8_t byte) {
    return byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte | 0x20U) : byte;
}

static bool tags_is_blank(uint8_t byte) {
    return byte == ' ' || byte == '\t' || byte == '\n';
}

/// The `>` that ends a tag, from after its name on, or BK_VIM_NOWHERE. With `has_values` the ones
/// that a quote has after a `=` are letters, and so is a `<`. Out of there it says that this was no
/// tag. After the quote that closes comes the next attribute or the end of the tag. If not, it is
/// the first one of another tag, and nobody closed the one before.
static uint32_t tags_end_with(tags_reader *reader, uint32_t from, bool has_values) {
    uint32_t most = reader->size;
    uint8_t quote = 0;  // The one that the value ends with, or zero.
    uint8_t before = 0; // The last one that is not blank.
    BK_ASSERT(from <= most);
    for (uint32_t at = from; at < most; at += 1) {
        const uint8_t byte = tags_byte(reader, at);
        if (quote == 0) {
            if (byte == '>') return at;
            if (byte == '<') break;
            if (has_values && before == '=' && (byte == '"' || byte == '\'')) quote = byte;
            if (!tags_is_blank(byte)) before = byte;
        } else if (byte == quote) {
            const uint8_t after = at + 1U < most ? tags_byte(reader, at + 1U) : 0;
            if (!tags_is_blank(after) && after != '>' && after != '/') break;
            quote = 0;
        } else if (byte == '<' && most - at > TAGS_SIGN_BYTES) {
            most = at + TAGS_SIGN_BYTES; // Only the first one is so far from the end.
        }
    }
    return BK_VIM_NOWHERE;
}

static uint32_t tags_end(tags_reader *reader, uint32_t from) {
    const uint32_t end = tags_end_with(reader, from, true);
    BK_ASSERT(end == BK_VIM_NOWHERE || end >= from);
    return end == BK_VIM_NOWHERE ? tags_end_with(reader, from, false) : end;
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
        hash = (hash ^ tags_small(byte)) * 16777619U;
    }
    const uint32_t name_bytes = end - name;
    if (name_bytes == 0) return false;
    end = tags_end(reader, end);
    if (end == BK_VIM_NOWHERE) return false;
    if (!closes && tags_byte(reader, end - 1U) == '/') return false;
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
        const uint8_t open_byte = tags_small(tags_byte(&stack->names, own + index));
        if (open_byte != tags_small(tags_byte(reader, other + index))) return false;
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
    uint32_t place; // Where it looks from.
    uint32_t last;  // The last letter of the area. The pair closes after it.
    uint32_t count;
    bool has_area; // If not, the tag that has the place is open too.
} tags_wanted;

/// Whether a tag is after the place, so the ones that are open now are the ones around it.
static bool tags_is_after(const tags_wanted *wanted, const tags_tag *tag) {
    BK_ASSERT(tag->start < tag->end);
    BK_ASSERT(wanted->place <= wanted->last || !wanted->has_area);
    if (wanted->has_area) return tag->start >= wanted->place;
    return tag->closes ? tag->end > wanted->place : tag->start > wanted->place;
}

/// The pair around a place, as Vim finds it. It counts the tags that are open there, also a `<br>`
/// that nobody closes, from the last one. If that one does not close after the area, it is the
/// first one around it that does. False if there are not so many.
static bool tags_find(
    const bk_vim_window *window, const tags_wanted *wanted, tags_tag *opens, tags_tag *closes) {
    tags_reader reader = tags_reader_open(window);
    tags_stack stack = {.scratch = &window->vim->scratch, .names = reader};
    BK_ASSERT(wanted->count > 0);
    bool is_counted = false;
    uint32_t good = 0; // How many of the first ones that are open may be the one.
    uint32_t at = tags_next(&reader, 0);
    for (; at < reader.size; at = tags_next(&reader, at)) {
        if (!tags_read(&reader, at, closes)) {
            at += 1;
            continue;
        }
        if (!is_counted && tags_is_after(wanted, closes)) {
            if (stack.count < wanted->count) return false;
            good = stack.count - wanted->count + 1U;
            is_counted = true;
        }
        at = closes->end;
        if (!closes->closes) {
            if (!tags_push(&stack, closes)) return false;
            continue;
        }
        if (!tags_pop(&stack, &reader, closes, &opens->start)) continue;
        if (!is_counted || stack.count >= good) continue;
        if (!wanted->has_area || closes->start >= wanted->last) {
            const bool is_read = tags_read(&stack.names, opens->start, opens);
            BK_ASSERT(is_read);
            return true;
        }
        good = stack.count;
        if (good == 0) return false;
    }
    return false;
}

/// After the letter of a place, or after the line break if it is at the end of its line.
static uint32_t tags_after(const bk_vim_window *window, bk_vim_place place) {
    const uint32_t size = bk_vim_line_size(window, place.row);
    BK_ASSERT(place.column <= size);
    if (place.column == size) return bk_vim_line_next(window, place.row);
    const uint32_t after = bk_vim_letter_after(window, place);
    BK_ASSERT(after > place.column);
    return bk_vim_line_start(window, place.row) + after;
}

bool bk_vim_object_tag(bk_vim_object *object) {
    const bk_vim_window *window = object->window;
    const bk_vim_place other = object->is_visual ? object->other : object->cursor;
    const bool is_back = bk_vim_place_is_before(object->cursor, other);
    const bk_vim_place last = is_back ? other : object->cursor;
    const uint32_t low = bk_vim_byte_of(window, is_back ? object->cursor : other);
    tags_wanted wanted = {
        .place = low, .last = bk_vim_byte_of(window, last), .count = object->count};
    wanted.has_area = wanted.last != low;
    const uint32_t blanks = bk_vim_first_letter(window, last.row);
    if (!wanted.has_area && blanks > last.column) wanted.place += blanks - last.column;
    tags_tag opens = {0};
    tags_tag closes = {0};
    if (!tags_find(window, &wanted, &opens, &closes)) return false;
    uint32_t start = opens.end;
    uint32_t end = closes.start;
    BK_ASSERT(start <= end);
    // What is selected already goes with its tags.
    const bool is_same = start == low && (end == start || end == tags_after(window, last));
    if (object->is_around || (object->is_visual && is_same)) {
        start = opens.start;
        end = closes.end;
    }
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
