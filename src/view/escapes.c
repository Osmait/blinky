#include "view/escapes.h"

#include "base/assert.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ESCAPES_NONE UINT32_MAX
#define ESCAPE_BYTES 2U
#define SHORT_BYTES 4096U // It takes less to read it than to know it.

static bool escapes_is_done(const bk_escapes_line *own) {
    BK_ASSERT(own->is_used);
    BK_ASSERT(own->from <= own->to);
    return own->from == own->to || (own->quote != ESCAPES_NONE && own->escape != ESCAPES_NONE);
}

// Reads what nobody read, until there is one of each.
static void escapes_read(bk_escapes_line *own, const bk_reader *reader, bk_line_bytes bytes) {
    const uint32_t size = bytes.end - bytes.start;
    if (own->to > size) own->to = size;
    if (own->from > own->to) own->from = own->to;
    uint32_t at = own->from;
    BK_ASSERT(own->is_used);
    BK_ASSERT(own->to <= size);
    uint8_t last = 0;
    while (at < own->to && !escapes_is_done(own)) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){bytes.start + at});
        BK_ASSERT(chunk.size_bytes > 0);
        for (uint32_t index = 0; index < chunk.size_bytes && at < own->to; index += 1) {
            const uint8_t byte = chunk.text[index];
            if (byte == '"' && own->quote == ESCAPES_NONE) own->quote = at;
            if (byte == 'n' && last == '\\' && own->escape == ESCAPES_NONE) own->escape = at - 1U;
            last = byte;
            at += 1;
        }
    }
    BK_ASSERT(at <= size);
    own->from = 0;
    own->to = 0;
}

static bk_escapes_line escapes_new(uint32_t line) {
    BK_ASSERT(line < UINT32_MAX);
    BK_ASSERT(ESCAPES_NONE == UINT32_MAX);
    return (bk_escapes_line){.line = line,
        .quote = ESCAPES_NONE,
        .escape = ESCAPES_NONE,
        .to = UINT32_MAX,
        .is_used = true};
}

bool bk_escapes_has(
    bk_escapes *escapes, const bk_reader *reader, uint32_t line, bk_line_bytes bytes) {
    BK_ASSERT(bytes.start <= bytes.end);
    BK_ASSERT(bytes.end <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    bk_escapes_line fresh = escapes_new(line);
    bk_escapes_line *own = &fresh;
    if (escapes != NULL && bytes.end - bytes.start > SHORT_BYTES) {
        own = NULL;
        for (uint32_t index = 0; index < BK_ESCAPES_LINES; index += 1) {
            bk_escapes_line *kept = &escapes->lines[index];
            if (kept->is_used && kept->line == line) own = kept;
        }
        if (own == NULL) {
            own = &escapes->lines[escapes->next];
            escapes->next = (escapes->next + 1U) % BK_ESCAPES_LINES;
            *own = fresh;
        }
    }
    if (!escapes_is_done(own)) escapes_read(own, reader, bytes);
    return own->quote != ESCAPES_NONE && own->escape != ESCAPES_NONE;
}

// Where something is after an edit, or that nobody knows if the edit touches it.
static uint32_t escapes_place(uint32_t place, uint32_t bytes, const bk_escapes_edit *edit) {
    BK_ASSERT(edit->start <= edit->end_old);
    BK_ASSERT(edit->start <= edit->end_new);
    if (place == ESCAPES_NONE || edit->start >= place + bytes) return place;
    return edit->end_old > place ? ESCAPES_NONE : place - edit->end_old + edit->end_new;
}

static void escapes_edit(bk_escapes_line *own, const bk_escapes_edit *edit) {
    const uint32_t quote = escapes_place(own->quote, 1, edit);
    const uint32_t escape = escapes_place(own->escape, ESCAPE_BYTES, edit);
    BK_ASSERT(own->from <= own->to);
    // One that went away may have been the first of many: all of the line is new.
    if ((quote == ESCAPES_NONE && own->quote != ESCAPES_NONE) ||
        (escape == ESCAPES_NONE && own->escape != ESCAPES_NONE)) {
        *own = escapes_new(own->line);
        return;
    }
    own->quote = quote;
    own->escape = escape;
    // The letters at both sides may make one with what is new.
    const uint32_t from = edit->start > 0 ? edit->start - 1U : 0;
    const uint32_t to = edit->end_new + 1U;
    if (own->from == own->to) {
        own->from = from;
        own->to = to;
        return;
    }
    if (own->to != UINT32_MAX && own->to > edit->end_old) {
        own->to = own->to - edit->end_old + edit->end_new;
    }
    if (from < own->from) own->from = from;
    if (to > own->to) own->to = to;
    BK_ASSERT(own->from < own->to);
}

bool bk_escapes_has_line(const bk_escapes *escapes, uint32_t line) {
    BK_ASSERT(escapes != NULL);
    BK_ASSERT(line < UINT32_MAX);
    for (uint32_t index = 0; index < BK_ESCAPES_LINES; index += 1) {
        const bk_escapes_line *own = &escapes->lines[index];
        if (own->is_used && own->line == line) return true;
    }
    return false;
}

void bk_escapes_change(bk_escapes *escapes, const bk_escapes_edit *edit) {
    BK_ASSERT(edit->start <= edit->end_old);
    BK_ASSERT(edit->start <= edit->end_new);
    for (uint32_t index = 0; index < BK_ESCAPES_LINES; index += 1) {
        bk_escapes_line *own = &escapes->lines[index];
        if (own->is_used && own->line == edit->line) escapes_edit(own, edit);
    }
}

void bk_escapes_lines_change(bk_escapes *escapes, uint32_t line, uint32_t removed, uint32_t added) {
    BK_ASSERT(removed > 0 || added > 0);
    BK_ASSERT(removed <= UINT32_MAX - line);
    BK_ASSERT(added <= UINT32_MAX - line);
    for (uint32_t index = 0; index < BK_ESCAPES_LINES; index += 1) {
        bk_escapes_line *own = &escapes->lines[index];
        if (!own->is_used || own->line < line) continue;
        if (own->line > line + removed) {
            own->line = own->line - removed + added;
        } else {
            own->is_used = false;
        }
    }
}

void bk_escapes_clear(bk_escapes *escapes) {
    BK_ASSERT(escapes != NULL);
    BK_ASSERT(escapes->next < BK_ESCAPES_LINES);
    *escapes = (bk_escapes){.next = 0};
}
