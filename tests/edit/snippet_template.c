#include "edit/snippet_template.h"

#include "base/assert.h"
#include "base/result.h"
#include "edit/snippet.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIGITS_MAX 20U

// Where the template goes. While `to` is NULL it is only counted.
typedef struct template_out {
    uint8_t *to;
    uint32_t size;
} template_out;

static void template_byte(template_out *out, uint8_t byte) {
    BK_ASSERT(out != NULL);
    BK_ASSERT(out->size < UINT32_MAX);
    if (out->to != NULL) out->to[out->size] = byte;
    out->size += 1U;
}

static void template_text(template_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    const uint32_t before = out->size;
    for (uint32_t at = 0; at < text.size; at += 1) template_byte(out, text.text[at]);
    BK_ASSERT(out->size - before == text.size);
}

static void template_letters(template_out *out, const char *letters) {
    BK_ASSERT(out != NULL);
    BK_ASSERT(letters != NULL);
    for (uint32_t at = 0; letters[at] != 0; at += 1) template_byte(out, (uint8_t)letters[at]);
}

static void template_number(template_out *out, uint64_t number) {
    uint8_t digits[DIGITS_MAX];
    uint32_t count = 0;
    do {
        BK_ASSERT(count < DIGITS_MAX);
        digits[count] = (uint8_t)('0' + (number % 10U));
        count += 1U;
        number /= 10U;
    } while (number > 0);
    BK_ASSERT(count > 0);
    while (count > 0) {
        count -= 1U;
        template_byte(out, digits[count]);
    }
}

// A text with a backslash before some letters.
static void template_escaped(template_out *out, bk_name text, const char escaped[3]) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(escaped != NULL);
    for (uint32_t at = 0; at < text.size; at += 1) {
        const uint8_t byte = text.text[at];
        const bool is_escaped = byte == (uint8_t)escaped[0] || byte == (uint8_t)escaped[1] ||
                                byte == (uint8_t)escaped[2];
        if (is_escaped) template_byte(out, '\\');
        template_byte(out, byte);
    }
}

// Transforms -------------------------------------------------------------------------------------

// The letter after `\` for a line break at `at`, or NULL. `bytes` is how many the break has.
static const char *template_break(bk_name text, uint32_t at, uint32_t *bytes) {
    BK_ASSERT(at < text.size);
    BK_ASSERT(bytes != NULL);
    *bytes = 1;
    if (text.text[at] == '\n') return "n";
    if (text.text[at] == '\r') return "r";
    const bool is_wide = text.size - at >= 3U && text.text[at] == 0xE2U &&
                         text.text[at + 1U] == 0x80U;
    if (!is_wide) return NULL;
    *bytes = 3;
    if (text.text[at + 2U] == 0xA8U) return "u2028";
    if (text.text[at + 2U] == 0xA9U) return "u2029";
    *bytes = 1;
    return NULL;
}

// `RegExp.source`: what could be written between two slashes.
static void template_regex(template_out *out, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(out != NULL);
    if (text.size == 0) template_letters(out, "(?:)");
    bool is_escaped = false;
    bool is_in_class = false;
    uint32_t bytes = 1;
    for (uint32_t at = 0; at < text.size; at += bytes) {
        const uint8_t byte = text.text[at];
        const char *line_break = template_break(text, at, &bytes);
        const bool is_slash = byte == '/' && !is_in_class;
        if (!is_escaped && (is_slash || line_break != NULL)) template_byte(out, '\\');
        if (line_break != NULL) {
            template_letters(out, line_break);
        } else {
            template_byte(out, byte);
        }
        if (!is_escaped && byte == '[') is_in_class = true;
        if (!is_escaped && byte == ']') is_in_class = false;
        is_escaped = !is_escaped && byte == '\\';
    }
}

static const char *template_start(uint8_t shape) {
    BK_ASSERT(shape <= BK_FORMAT_IF_ELSE);
    if (shape == BK_FORMAT_CASE) return ":/";
    if (shape == BK_FORMAT_IF) return ":+";
    if (shape == BK_FORMAT_ELSE) return ":-";
    return shape == BK_FORMAT_IF_ELSE ? ":?" : "";
}

static void template_format(template_out *out, const bk_snippet_room *room, const bk_marker *self) {
    BK_ASSERT(self->kind == BK_MARKER_FORMAT);
    BK_ASSERT(self->shape <= BK_FORMAT_IF_ELSE);
    template_letters(out, "${");
    template_number(out, self->index);
    template_letters(out, template_start(self->shape));
    template_text(out, bk_slice_name(room, self->text));
    if (self->shape == BK_FORMAT_IF_ELSE) template_byte(out, ':');
    template_text(out, bk_slice_name(room, self->other));
    template_byte(out, '}');
}

static void template_transform(template_out *out, const bk_snippet_room *room, uint32_t marker) {
    if (marker == BK_MARKER_NONE) return;
    BK_ASSERT(marker < room->markers_count);
    const bk_marker *self = &room->markers[marker];
    BK_ASSERT(self->kind == BK_MARKER_TRANSFORM);
    template_byte(out, '/');
    template_regex(out, bk_slice_name(room, self->text));
    template_byte(out, '/');
    for (uint32_t cell = self->first; cell != BK_MARKER_NONE; cell = room->cells[cell].next) {
        BK_ASSERT(cell < room->cells_count);
        const bk_marker *child = &room->markers[room->cells[cell].marker];
        if (child->kind == BK_MARKER_FORMAT) template_format(out, room, child);
        if (child->kind != BK_MARKER_FORMAT) {
            template_escaped(out, bk_slice_name(room, child->text), "$}\\");
        }
    }
    template_byte(out, '/');
    if ((self->shape & BK_REGEX_IGNORES_CASE) != 0) template_byte(out, 'i');
    if ((self->shape & BK_REGEX_GLOBAL) != 0) template_byte(out, 'g');
}

// The tree ---------------------------------------------------------------------------------------

static void template_choice(template_out *out, const bk_snippet_room *room, const bk_marker *self) {
    BK_ASSERT(self->kind == BK_MARKER_CHOICE);
    BK_ASSERT(self->count > 0);
    for (uint32_t cell = self->first; cell != BK_MARKER_NONE; cell = room->cells[cell].next) {
        if (cell != self->first) template_byte(out, ',');
        const bk_marker *option = &room->markers[room->cells[cell].marker];
        template_escaped(out, bk_slice_name(room, option->text), "|,\\");
    }
}

// What goes before the children of a marker.
static void template_enter(template_out *out, const bk_snippet_room *room, uint32_t marker) {
    const bk_marker *self = &room->markers[marker];
    BK_ASSERT(self->kind != BK_MARKER_TRANSFORM);
    BK_ASSERT(self->kind != BK_MARKER_FORMAT);
    if (self->kind == BK_MARKER_TEXT) {
        template_escaped(out, bk_slice_name(room, self->text), "$}\\");
    }
    if (self->kind == BK_MARKER_CHOICE) template_choice(out, room, self);
    const bool is_place = self->kind == BK_MARKER_PLACEHOLDER;
    if (!is_place && self->kind != BK_MARKER_VARIABLE) return;
    const bool is_simple = is_place && self->count == 0 && self->transform == BK_MARKER_NONE;
    template_letters(out, is_simple ? "$" : "${");
    if (is_place) template_number(out, self->index);
    if (!is_place) template_text(out, bk_slice_name(room, self->text));
    if (self->count == 0) return;
    const bool is_choice = is_place && bk_marker_choice(room, marker) != BK_MARKER_NONE;
    template_byte(out, is_choice ? '|' : ':');
}

// What goes after them.
static void template_leave(template_out *out, const bk_snippet_room *room, uint32_t marker) {
    const bk_marker *self = &room->markers[marker];
    BK_ASSERT(self->kind != BK_MARKER_TRANSFORM);
    BK_ASSERT(self->kind != BK_MARKER_FORMAT);
    const bool is_place = self->kind == BK_MARKER_PLACEHOLDER;
    if (!is_place && self->kind != BK_MARKER_VARIABLE) return;
    if (is_place && self->count == 0 && self->transform == BK_MARKER_NONE) return;
    if (is_place && bk_marker_choice(room, marker) != BK_MARKER_NONE) template_byte(out, '|');
    template_transform(out, room, self->transform);
    template_byte(out, '}');
}

uint32_t snippet_template(const bk_snippet_room *room, uint32_t root, uint8_t *to) {
    BK_ASSERT(root < room->markers_count);
    BK_ASSERT(room->result == BK_OK);
    template_out out = {.to = to, .size = 0};
    uint32_t at = root;
    template_enter(&out, room, at);
    // The order of `bk_marker_next`, but the end of each marker is also seen.
    for (;;) {
        const bk_marker *self = &room->markers[at];
        uint32_t cell = self->kind == BK_MARKER_CHOICE ? BK_MARKER_NONE : self->first;
        while (cell == BK_MARKER_NONE) {
            template_leave(&out, room, at);
            if (at == root) return out.size;
            cell = room->cells[room->markers[at].cell].next;
            at = room->markers[at].parent;
        }
        at = room->cells[cell].marker;
        template_enter(&out, room, at);
    }
}

uint32_t snippet_escape(bk_name text, uint8_t *to) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    template_out out = {.to = to, .size = 0};
    template_escaped(&out, text, "$}\\");
    BK_ASSERT(out.size >= text.size);
    return out.size;
}

uint32_t snippet_offset(const bk_snippet_room *room, uint32_t root, uint32_t marker) {
    BK_ASSERT(root < room->markers_count);
    BK_ASSERT(marker < room->markers_count);
    uint32_t bytes = 0;
    uint32_t at = root;
    while (at != marker) {
        bytes += bk_marker_own_text(room, at).bytes;
        at = bk_marker_next(room, root, at);
        BK_ASSERT(at != BK_MARKER_NONE); // The marker is inside of the root.
    }
    return bytes;
}
