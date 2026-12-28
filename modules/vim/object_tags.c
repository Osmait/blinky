// `it` and `at`: what is between `<name>` and `</name>`, over many lines and one inside of another.
//
// It goes through the text by the pieces of the document, from near the cursor, and stops at the
// pair that it was asked for. If the pair opens before, it starts again from further back, and the
// last time from the start of the text. The room of the key has only the tags that are open there,
// 12 bytes each.
#define BLK_UNSTABLE
#include "vim/objects.h"

#include "base/assert.h"
#include "base/seen.h"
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
/// The longest tag that may have a `<` in a value. So each one after a quote that nobody closes
/// does not read all of the text, and only the ones so near may have a place inside.
#define TAGS_SIGN_BYTES 1024U
/// How far before the cursor it starts, and how many times further each time that it starts again.
#define TAGS_NEAR_BYTES 128U
#define TAGS_NEAR_TIMES 32U

/// Where so many edits were that a piece has only some letters, it is cheaper to copy many at once.
#define TAGS_PIECE_SMALL 64U
#define TAGS_PART_BYTES 256U

/// The last piece of the document that was read.
typedef struct tags_reader {
    const blk_text *text;
    const uint8_t *bytes;
    uint32_t start; // Of the piece.
    uint32_t end;
    uint32_t size; // Of the text.
    uint8_t part[TAGS_PART_BYTES];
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
    if (bytes < TAGS_PIECE_SMALL) {
        const blk_result copied = blk_text_read(
            reader->text, at, reader->part, sizeof(reader->part), &bytes);
        BK_ASSERT(copied == BLK_OK);
        reader->bytes = reader->part;
    }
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

/// The `>` that ends a tag, after its name, or BK_VIM_NOWHERE. With `has_values` the ones
/// that a quote has after a `=` are letters, and so is a `<`. Out of there it says that this was no
/// tag. After the quote that closes comes the next attribute or the end of the tag. If not, it is
/// the first one of another tag, and nobody closed the one before.
static uint32_t tags_end_with(tags_reader *reader, uint32_t start, uint32_t from, bool has_values) {
    uint32_t most = reader->size;
    uint8_t quote = 0;  // The one that the value ends with, or zero.
    uint8_t before = 0; // The last one that is not blank.
    BK_ASSERT(start < from);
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
        } else if (byte == '<' && most - start > TAGS_SIGN_BYTES) {
            most = start + TAGS_SIGN_BYTES;
        }
    }
    return BK_VIM_NOWHERE;
}

static uint32_t tags_end(tags_reader *reader, uint32_t start, uint32_t from) {
    const uint32_t end = tags_end_with(reader, start, from, true);
    BK_ASSERT(end == BK_VIM_NOWHERE || end >= from);
    return end == BK_VIM_NOWHERE ? tags_end_with(reader, start, from, false) : end;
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
    end = tags_end(reader, at, end);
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

/// Leaves the first ones.
static void tags_keep(tags_stack *stack, uint32_t count) {
    BK_ASSERT(count <= stack->count);
    BK_ASSERT(stack->count <= stack->room);
    while (stack->count > count) {
        const tags_open *last = &stack->all[stack->count - 1U];
        stack->lists[last->hash % TAGS_LISTS] = last->before;
        stack->count -= 1;
    }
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
    tags_keep(stack, found - 1U);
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

/// The first `<` from a place on that is not in the value of a tag, or BK_VIM_NOWHERE if there is
/// none up to `last`. What is read from it on is the same as from the start of the text.
static uint32_t tags_sure(tags_reader *reader, uint32_t from, uint32_t last) {
    BK_ASSERT(from <= last);
    BK_ASSERT(last <= reader->size);
    if (from == 0) return 0;
    BK_SEEN(VIM_TAG_CUT);
    uint32_t ends = from; // The last end of the tags before.
    // One that starts before these is too long to have a `<`.
    uint32_t at = tags_next(reader, from > TAGS_SIGN_BYTES ? from - TAGS_SIGN_BYTES : 0);
    for (; at < reader->size && at <= last; at = tags_next(reader, at + 1U)) {
        if (at >= ends) return at;
        tags_tag tag;
        if (tags_read(reader, at, &tag) && tag.end > ends) ends = tag.end;
    }
    return BK_VIM_NOWHERE;
}

typedef enum tags_answer { TAGS_FOUND, TAGS_NONE, TAGS_UNSURE } tags_answer;

/// The pair around a place, as Vim finds it, from a `<` on. It counts the tags that are open there,
/// also a `<br>` that nobody closes, from the last one. If that one does not close after the area,
/// it is the first one around it that does. It is not sure if a tag that opens before `from` may
/// change the answer.
static tags_answer tags_find_from(tags_stack *stack, tags_reader *reader, uint32_t from,
    const tags_wanted *wanted, tags_tag *pair) {
    const tags_answer none = from == 0 ? TAGS_NONE : TAGS_UNSURE;
    tags_tag *opens = &pair[0];
    tags_tag *closes = &pair[1];
    bool is_counted = false;
    uint32_t good = 0; // How many of the first ones that are open may be the one.
    BK_ASSERT(wanted->count > 0);
    for (uint32_t at = tags_next(reader, from); at < reader->size; at = tags_next(reader, at)) {
        if (!tags_read(reader, at, closes)) {
            at += 1;
            continue;
        }
        if (!is_counted && tags_is_after(wanted, closes)) {
            if (stack->count < wanted->count) return none;
            good = stack->count - wanted->count + 1U;
            is_counted = true;
        }
        at = closes->end;
        if (!closes->closes) {
            if (!tags_push(stack, closes)) return TAGS_NONE;
            continue;
        }
        if (!tags_pop(stack, reader, closes, &opens->start)) {
            if (from == 0) continue;
            if (is_counted) return TAGS_UNSURE;
            // It may close one from before, and with it the ones that are open here.
            tags_keep(stack, 0);
            continue;
        }
        if (!is_counted || stack->count >= good) continue;
        if (!wanted->has_area || closes->start >= wanted->last) return TAGS_FOUND;
        good = stack->count;
        if (good == 0) return none;
    }
    return TAGS_NONE;
}

/// False if there are not so many.
static bool tags_find(const bk_vim_window *window, const tags_wanted *wanted, tags_tag *pair) {
    tags_reader reader = tags_reader_open(window);
    tags_stack stack = {.scratch = &window->vim->scratch, .names = reader};
    tags_answer answer = TAGS_UNSURE;
    BK_ASSERT(wanted->place <= reader.size);
    for (uint64_t near = TAGS_NEAR_BYTES; answer == TAGS_UNSURE; near *= TAGS_NEAR_TIMES) {
        const uint32_t back = near < wanted->place / 2U ? wanted->place - (uint32_t)near : 0;
        const uint32_t from = tags_sure(&reader, back, wanted->place);
        if (from == BK_VIM_NOWHERE) continue;
        tags_keep(&stack, 0);
        answer = tags_find_from(&stack, &reader, from, wanted, pair);
        BK_ASSERT(from > 0 || answer != TAGS_UNSURE);
    }
    if (answer != TAGS_FOUND) return false;
    const bool is_read = tags_read(&stack.names, pair[0].start, &pair[0]);
    BK_ASSERT(is_read);
    return true;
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
    tags_tag pair[2] = {0}; // The one that opens, and the one that closes.
    if (!tags_find(window, &wanted, pair)) return false;
    uint32_t start = pair[0].end;
    uint32_t end = pair[1].start;
    BK_ASSERT(start <= end);
    // What is selected already goes with its tags.
    const bool is_same = start == low && (end == start || end == tags_after(window, last));
    if (object->is_around || (object->is_visual && is_same)) {
        start = pair[0].start;
        end = pair[1].end;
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
