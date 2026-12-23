#include "language/server_tokens.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "language/given_tokens.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UNITS_ASTRAL_POINT 0x10000U // From this one on, a letter is two units of UTF-16.

// Goes along a line, and never back.
typedef struct server_walk {
    const bk_reader *reader;
    bk_encoding encoding;
    uint32_t byte;
    uint32_t end; // Of the line, without its break.
    uint32_t column;
    bk_chunk chunk; // From `byte` on, or nothing if it has to be asked for.
} server_walk;

static void walk_start(server_walk *walk, uint32_t line) {
    BK_ASSERT(line < bk_line_count(walk->reader));
    const bk_line_bytes bytes = bk_reader_line(walk->reader, (bk_line){line});
    BK_ASSERT(bytes.start <= bytes.end);
    walk->byte = bytes.start;
    walk->end = bytes.end;
    walk->column = 0;
    walk->chunk = (bk_chunk){.text = NULL, .size_bytes = 0};
}

static uint32_t walk_columns(const server_walk *walk, const uint8_t *letter, uint32_t bytes) {
    BK_ASSERT(bytes > 0);
    BK_ASSERT(bytes <= BK_UTF8_LETTER_BYTES_MAX);
    if (walk->encoding == BK_ENCODING_UTF8) return bytes;
    if (walk->encoding == BK_ENCODING_UTF32) return 1;
    return bk_utf8_point(letter) >= UNITS_ASTRAL_POINT ? 2U : 1U;
}

// Goes to a column, or to the end of the line if it has less. A column inside of a letter is before
// it, or after it if `is_end`.
static void walk_to(server_walk *walk, uint32_t column, bool is_end) {
    BK_ASSERT(walk->byte <= walk->end);
    BK_ASSERT(walk->reader != NULL);
    while (walk->column < column && walk->byte < walk->end) {
        if (walk->chunk.size_bytes == 0) {
            walk->chunk = bk_reader_chunk_after(walk->reader, (bk_byte){walk->byte});
            BK_ASSERT(walk->chunk.size_bytes > 0);
        }
        const uint32_t bytes = bk_utf8_letter_bytes(walk->chunk.text, walk->chunk.size_bytes);
        const uint32_t columns = walk_columns(walk, walk->chunk.text, bytes);
        if (!is_end && columns > column - walk->column) return;
        walk->column += columns;
        walk->byte += bytes;
        walk->chunk.text += bytes;
        walk->chunk.size_bytes -= bytes;
    }
}

// The last token that made sense, and where the next one starts to count from.
typedef struct server_place {
    uint32_t line;
    uint32_t column;
    uint32_t kept_line;
    uint32_t kept_end;
} server_place;

// The next token, by its columns.
typedef struct server_token {
    uint32_t line;
    uint32_t start;
    uint32_t end;
    bool is_good;
} server_token;

// A server that goes back writes a negative number, which here is a huge one. The sums wrap as in
// Monaco, so that what comes after it is where the server meant.
static server_token server_next(server_place *place, const uint32_t *numbers) {
    BK_ASSERT(place != NULL);
    BK_ASSERT(numbers != NULL);
    server_token token = {.line = place->line + numbers[0]};
    token.start = numbers[0] == 0 ? place->column + numbers[1] : numbers[1];
    token.end = token.start + numbers[2];
    place->line = token.line;
    place->column = token.start;
    token.is_good = token.start < token.end && token.end <= INT32_MAX && token.line <= INT32_MAX;
    if (token.line < place->kept_line) token.is_good = false;
    if (token.line == place->kept_line && token.start < place->kept_end) token.is_good = false;
    return token;
}

uint32_t bk_server_tokens_read(const bk_reader *reader, const bk_server_tokens *said,
    bk_given_token *tokens, uint32_t *wrong) {
    BK_ASSERT(said->numbers != NULL || said->count == 0);
    BK_ASSERT(said->value_of != NULL);
    const uint32_t lines = bk_line_count(reader);
    server_walk walk = {.reader = reader, .encoding = said->encoding};
    server_place place = {.line = 0};
    uint32_t line = UINT32_MAX; // Of the walk.
    uint32_t count = 0;
    *wrong = 0;
    for (uint32_t index = 0; index < said->count / BK_SERVER_TOKEN_NUMBERS; index += 1) {
        const uint32_t *numbers = &said->numbers[(uint64_t)index * BK_SERVER_TOKEN_NUMBERS];
        const server_token token = server_next(&place, numbers);
        if (!token.is_good) {
            *wrong += 1;
            continue;
        }
        const uint32_t value = said->value_of(said->context, numbers[3], numbers[4]);
        if (value == BK_GIVEN_NONE) continue;
        place.kept_line = token.line;
        place.kept_end = token.end;
        if (token.line >= lines) {
            *wrong += 1;
            continue;
        }
        if (token.line != line) {
            line = token.line;
            walk_start(&walk, line);
        }
        walk_to(&walk, token.start, false);
        const uint32_t start = walk.byte;
        walk_to(&walk, token.end, true);
        if (walk.byte == start) {
            *wrong += 1;
            continue;
        }
        BK_ASSERT(count == 0 || tokens[count - 1U].end <= start);
        tokens[count] = (bk_given_token){.start = start, .end = walk.byte, .value = value};
        count += 1;
    }
    BK_ASSERT(count <= said->count / BK_SERVER_TOKEN_NUMBERS);
    return count;
}

bk_result bk_server_tokens_change(
    const bk_server_change *change, uint32_t *numbers, uint32_t max, uint32_t *count) {
    BK_ASSERT(change->numbers != NULL || change->count == 0);
    BK_ASSERT(change->edits != NULL || change->edits_count == 0);
    // First how many there will be, so that nothing is written if they are wrong.
    uint32_t before = 0; // The end of the last edit, in the old ones.
    uint64_t total = change->count;
    for (uint32_t index = 0; index < change->edits_count; index += 1) {
        const bk_server_edit *edit = &change->edits[index];
        if (edit->start < before || edit->start > change->count) return BK_INVALID;
        if (edit->removed > change->count - edit->start) return BK_INVALID;
        before = edit->start + edit->removed;
        total = total - edit->removed + edit->count;
    }
    if (total > max) return BK_LIMIT_REACHED;
    uint32_t from = 0;
    uint32_t to = 0;
    for (uint32_t index = 0; index <= change->edits_count; index += 1) {
        const bool is_last = index == change->edits_count;
        const uint32_t end = is_last ? change->count : change->edits[index].start;
        for (; from < end; from += 1, to += 1) numbers[to] = change->numbers[from];
        if (is_last) break;
        const bk_server_edit *edit = &change->edits[index];
        for (uint32_t at = 0; at < edit->count; at += 1, to += 1) numbers[to] = edit->numbers[at];
        from += edit->removed;
    }
    BK_ASSERT(to == total);
    *count = to;
    return BK_OK;
}
