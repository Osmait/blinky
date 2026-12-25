#include "edit/snippet_parse.h"

#include "base/assert.h"
#include "base/result.h"
#include "edit/snippet.h"
#include "edit/snippet_change.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FILLS_MAX 64U
// Bytes of tokens, or placeholders looked at. A template that goes back again and again ends here.
#define STEPS_MAX 4000000U
// JavaScript loses the last digits of a number above this one, and nobody writes it.
#define NUMBER_MAX 1000000000000000U

typedef struct parser {
    bk_snippet_room *room;
    bk_name source; // In the text of the room, so a text can be a range of it.
    uint32_t source_start;
    uint32_t at; // After the token.
    bk_snippet_token token;
} parser;

// Tokens -----------------------------------------------------------------------------------------

static bk_snippet_token_kind scan_kind(uint8_t byte) {
    switch (byte) {
    case '$':
        return BK_SNIPPET_DOLLAR;
    case ':':
        return BK_SNIPPET_COLON;
    case ',':
        return BK_SNIPPET_COMMA;
    case '{':
        return BK_SNIPPET_CURLY_OPEN;
    case '}':
        return BK_SNIPPET_CURLY_CLOSE;
    case '\\':
        return BK_SNIPPET_BACKSLASH;
    case '/':
        return BK_SNIPPET_SLASH;
    case '|':
        return BK_SNIPPET_PIPE;
    case '+':
        return BK_SNIPPET_PLUS;
    case '-':
        return BK_SNIPPET_DASH;
    case '?':
        return BK_SNIPPET_QUESTION;
    default:
        break;
    }
    if (byte >= '0' && byte <= '9') return BK_SNIPPET_NUMBER;
    const uint8_t small = byte | 0x20U;
    BK_ASSERT(small >= byte);
    const bool is_word = byte == '_' || (small >= 'a' && small <= 'z');
    return is_word ? BK_SNIPPET_WORD : BK_SNIPPET_OTHER;
}

bk_snippet_token bk_snippet_scan(bk_name text, uint32_t at) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (at == text.size) return (bk_snippet_token){.kind = BK_SNIPPET_END, .start = at};
    const bk_snippet_token_kind kind = scan_kind(text.text[at]);
    uint32_t end = at + 1U;
    const bool is_long = kind == BK_SNIPPET_NUMBER || kind == BK_SNIPPET_WORD ||
                         kind == BK_SNIPPET_OTHER;
    while (is_long && end < text.size) {
        const bk_snippet_token_kind next = scan_kind(text.text[end]);
        // A name may have digits after its first letter.
        const bool is_same = next == kind || (kind == BK_SNIPPET_WORD && next == BK_SNIPPET_NUMBER);
        if (!is_same) break;
        end += 1U;
    }
    return (bk_snippet_token){.kind = kind, .start = at, .bytes = end - at};
}

static void parser_next(parser *self) {
    BK_ASSERT(self->at <= self->source.size);
    self->token = bk_snippet_scan(self->source, self->at);
    const uint32_t cost = self->token.bytes + 1U;
    if (cost > self->room->steps_left) bk_snippet_fail(self->room, BK_LIMIT_REACHED);
    if (self->room->result != BK_OK) {
        // Nothing else will be read, so everything that is open ends.
        self->token = (bk_snippet_token){.kind = BK_SNIPPET_END, .start = self->source.size};
        self->at = self->source.size;
        return;
    }
    self->room->steps_left -= cost;
    self->at = self->token.start + self->token.bytes;
    BK_ASSERT(self->at <= self->source.size);
}

static bool parser_accept(parser *self, bk_snippet_token_kind kind) {
    BK_ASSERT(kind != BK_SNIPPET_END);
    BK_ASSERT(self->at <= self->source.size);
    if (self->token.kind != kind) return false;
    parser_next(self);
    return true;
}

// The range of a token in the text of the room.
static bk_slice parser_slice(const parser *self, bk_snippet_token token) {
    BK_ASSERT(token.start + token.bytes <= self->source.size);
    BK_ASSERT(self->source_start + self->source.size <= self->room->text_count);
    return (bk_slice){.start = self->source_start + token.start, .bytes = token.bytes};
}

// The same, and it goes to the next one.
static bk_slice parser_take(parser *self) {
    BK_ASSERT(self->token.kind != BK_SNIPPET_END);
    const bk_slice slice = parser_slice(self, self->token);
    BK_ASSERT(slice.bytes > 0);
    parser_next(self);
    return slice;
}

// Going back -------------------------------------------------------------------------------------

// Where the reading and the room were.
typedef struct parser_mark {
    bk_snippet_token token;
    uint32_t markers;
    uint32_t cells;
    uint32_t text;
} parser_mark;

static parser_mark parser_here(const parser *self) {
    const bk_snippet_room *room = self->room;
    BK_ASSERT(room->markers_count > 0);
    BK_ASSERT(self->at <= self->source.size);
    return (parser_mark){.token = self->token,
        .markers = room->markers_count,
        .cells = room->cells_count,
        .text = room->text_count};
}

// What was made since then is in no tree.
static void parser_back(parser *self, const parser_mark *mark) {
    bk_snippet_room *room = self->room;
    BK_ASSERT(mark->markers <= room->markers_count);
    BK_ASSERT(mark->text <= room->text_count);
    if (room->result != BK_OK) return;
    room->markers_count = mark->markers;
    room->cells_count = mark->cells;
    room->text_count = mark->text;
    self->token = mark->token;
    self->at = mark->token.start + mark->token.bytes;
}

static uint64_t parser_number(const parser *self, bk_snippet_token token) {
    BK_ASSERT(token.kind == BK_SNIPPET_NUMBER);
    BK_ASSERT(token.bytes > 0);
    uint64_t number = 0;
    for (uint32_t at = 0; at < token.bytes && number < NUMBER_MAX; at += 1) {
        number = number * 10U + (uint64_t)(self->source.text[token.start + at] - '0');
    }
    return number < NUMBER_MAX ? number : NUMBER_MAX;
}

// Transforms -------------------------------------------------------------------------------------

// What a backslash escapes, or the backslash itself.
static bk_slice parser_escaped(parser *self, uint32_t kinds) {
    BK_ASSERT(self->token.kind == BK_SNIPPET_BACKSLASH);
    BK_ASSERT(kinds != 0);
    const bk_slice backslash = parser_take(self);
    const bool is_escaped = (kinds & (1U << (uint32_t)self->token.kind)) != 0;
    return is_escaped ? parser_take(self) : backslash;
}

// `_until`: the text up to a token, which is taken. False if it is not there, if it is empty, or
// if something that needs no backslash has one.
static bool parser_until(parser *self, bk_snippet_token_kind kind, bk_slice *text) {
    BK_ASSERT(kind != BK_SNIPPET_BACKSLASH);
    BK_ASSERT(text != NULL);
    *text = (bk_slice){.start = 0, .bytes = 0};
    while (self->token.kind != kind) {
        if (self->token.kind == BK_SNIPPET_END) return false;
        const bool is_backslash = self->token.kind == BK_SNIPPET_BACKSLASH;
        if (is_backslash) parser_next(self);
        const bool is_good = !is_backslash || self->token.kind == BK_SNIPPET_DOLLAR ||
                             self->token.kind == BK_SNIPPET_CURLY_CLOSE ||
                             self->token.kind == BK_SNIPPET_BACKSLASH;
        if (!is_good) return false;
        bk_slice_join(self->room, text, parser_take(self));
    }
    parser_next(self);
    return text->bytes > 0;
}

// `${1:/upcase}`, `${1:+if}`, `${1:-else}`, `${1:?if:else}` or `${1:else}`, after the colon.
static bool parser_format_rest(parser *self, bk_marker *format) {
    BK_ASSERT(format->kind == BK_MARKER_FORMAT);
    BK_ASSERT(format->text.bytes == 0);
    if (parser_accept(self, BK_SNIPPET_SLASH)) {
        if (self->token.kind != BK_SNIPPET_WORD) return false;
        format->shape = BK_FORMAT_CASE;
        format->text = parser_take(self);
        return parser_accept(self, BK_SNIPPET_CURLY_CLOSE);
    }
    if (parser_accept(self, BK_SNIPPET_PLUS)) {
        format->shape = BK_FORMAT_IF;
        return parser_until(self, BK_SNIPPET_CURLY_CLOSE, &format->text);
    }
    if (parser_accept(self, BK_SNIPPET_QUESTION)) {
        format->shape = BK_FORMAT_IF_ELSE;
        if (!parser_until(self, BK_SNIPPET_COLON, &format->text)) return false;
        return parser_until(self, BK_SNIPPET_CURLY_CLOSE, &format->other);
    }
    format->shape = BK_FORMAT_ELSE;
    (void)parser_accept(self, BK_SNIPPET_DASH);
    return parser_until(self, BK_SNIPPET_CURLY_CLOSE, &format->other);
}

// `_parseFormatString`. If it is none, nothing was read.
static bool parser_format(parser *self, uint32_t transform) {
    BK_ASSERT(self->room->markers[transform].kind == BK_MARKER_TRANSFORM);
    BK_ASSERT(self->at <= self->source.size);
    if (self->token.kind != BK_SNIPPET_DOLLAR) return false;
    const parser_mark mark = parser_here(self);
    parser_next(self);
    const bool is_complex = parser_accept(self, BK_SNIPPET_CURLY_OPEN);
    bk_marker format = {.kind = BK_MARKER_FORMAT, .shape = BK_FORMAT_GROUP};
    bool is_good = self->token.kind == BK_SNIPPET_NUMBER;
    if (is_good) {
        format.index = parser_number(self, self->token);
        parser_next(self);
        if (is_complex && !parser_accept(self, BK_SNIPPET_CURLY_CLOSE)) {
            is_good = parser_accept(self, BK_SNIPPET_COLON) && parser_format_rest(self, &format);
        }
    }
    if (!is_good) {
        parser_back(self, &mark);
        return false;
    }
    const uint32_t child = bk_marker_add(self->room, BK_MARKER_FORMAT);
    self->room->markers[child].index = format.index;
    self->room->markers[child].shape = format.shape;
    self->room->markers[child].text = format.text;
    self->room->markers[child].other = format.other;
    bk_marker_append(self->room, transform, child);
    return true;
}

// The flags of `new RegExp`, or false if JavaScript does not take them.
static bool parser_flags(const parser *self, bk_slice options, uint8_t *flags) {
    static const uint8_t names[] = {'d', 'g', 'i', 'm', 's', 'u', 'v', 'y'};
    BK_ASSERT(flags != NULL);
    const bk_name text = bk_slice_name(self->room, options);
    uint32_t found = 0;
    for (uint32_t at = 0; at < text.size; at += 1) {
        uint32_t bit = 0;
        for (uint32_t index = 0; index < sizeof(names); index += 1) {
            if (names[index] == text.text[at]) bit = 1U << index;
        }
        if (bit == 0 || (found & bit) != 0) return false;
        found |= bit;
    }
    *flags = (uint8_t)found;
    BK_ASSERT(found <= UINT8_MAX);
    return (found & (BK_REGEX_UNICODE | BK_REGEX_SETS)) != (BK_REGEX_UNICODE | BK_REGEX_SETS);
}

// Whether JavaScript takes the regular expression. One that it takes and the engine does not is a
// reason to stop, as the text would not be the one of Monaco. So is one without room.
static bool parser_regex(parser *self, bk_slice source, uint8_t flags) {
    BK_ASSERT(self->room->shop.nodes != NULL);
    BK_ASSERT(source.start + source.bytes <= self->room->text_count);
    if (self->room->result != BK_OK) return false;
    bk_pattern made;
    const bk_name text = bk_slice_name(self->room, source);
    const bk_pattern_error error = bk_pattern_compile(
        &self->room->shop, text.text, text.size, bk_snippet_regex_flags(flags), &made);
    // With `v`, what is wrong here may be good for JavaScript.
    const bool has_sets = (flags & BK_REGEX_SETS) != 0;
    if (error == BK_PATTERN_WRONG && !has_sets) return false;
    if (error == BK_PATTERN_TOO_LARGE) {
        bk_snippet_fail(self->room, BK_LIMIT_REACHED);
    } else if (error != BK_PATTERN_GOOD || has_sets) {
        bk_snippet_fail(self->room, BK_UNSUPPORTED);
    }
    return self->room->result == BK_OK;
}

// The format, up to its slash. False at the end of the template.
static bool parser_formats(parser *self, uint32_t transform) {
    BK_ASSERT(transform < self->room->markers_count);
    BK_ASSERT(self->room->result != BK_OK || transform > 0);
    while (!parser_accept(self, BK_SNIPPET_SLASH)) {
        if (self->token.kind == BK_SNIPPET_BACKSLASH) {
            const uint32_t kinds = (1U << (uint32_t)BK_SNIPPET_BACKSLASH) |
                                   (1U << (uint32_t)BK_SNIPPET_SLASH);
            bk_marker_append_text(self->room, transform, parser_escaped(self, kinds));
        } else if (!parser_format(self, transform)) {
            if (self->token.kind == BK_SNIPPET_END) return false;
            bk_marker_append_text(self->room, transform, parser_take(self));
        }
    }
    return true;
}

// `_parseTransform`: `regex/format/options}`, after the first slash. `BK_MARKER_NONE` if it is
// none, and then the caller goes back.
static uint32_t parser_transform(parser *self) {
    BK_ASSERT(self->at <= self->source.size);
    bk_slice source = {.start = 0, .bytes = 0};
    while (!parser_accept(self, BK_SNIPPET_SLASH)) {
        if (self->token.kind == BK_SNIPPET_END) return BK_MARKER_NONE;
        const bool is_escape = self->token.kind == BK_SNIPPET_BACKSLASH;
        const bk_slice part = is_escape ? parser_escaped(self, 1U << (uint32_t)BK_SNIPPET_SLASH)
                                        : parser_take(self);
        bk_slice_join(self->room, &source, part);
    }
    const uint32_t transform = bk_marker_add(self->room, BK_MARKER_TRANSFORM);
    if (self->room->result != BK_OK) return BK_MARKER_NONE;
    if (!parser_formats(self, transform)) return BK_MARKER_NONE;
    bk_slice options = {.start = 0, .bytes = 0};
    while (!parser_accept(self, BK_SNIPPET_CURLY_CLOSE)) {
        if (self->token.kind == BK_SNIPPET_END) return BK_MARKER_NONE;
        bk_slice_join(self->room, &options, parser_take(self));
    }
    uint8_t flags = 0;
    if (!parser_flags(self, options, &flags)) return BK_MARKER_NONE;
    if (!parser_regex(self, source, flags)) return BK_MARKER_NONE;
    self->room->markers[transform].text = source;
    self->room->markers[transform].shape = flags;
    BK_ASSERT(self->room->markers[transform].kind == BK_MARKER_TRANSFORM);
    return transform;
}

// Placeholders and variables ---------------------------------------------------------------------

// `_parseChoiceElement`. False if it is empty or does not end.
static bool parser_option(parser *self, uint32_t choice) {
    BK_ASSERT(choice < self->room->markers_count);
    BK_ASSERT(self->at <= self->source.size);
    const uint32_t kinds = (1U << (uint32_t)BK_SNIPPET_COMMA) | (1U << (uint32_t)BK_SNIPPET_PIPE) |
                           (1U << (uint32_t)BK_SNIPPET_BACKSLASH);
    bk_slice text = {.start = 0, .bytes = 0};
    while (self->token.kind != BK_SNIPPET_COMMA && self->token.kind != BK_SNIPPET_PIPE) {
        if (self->token.kind == BK_SNIPPET_END) return false;
        const bool is_escape = self->token.kind == BK_SNIPPET_BACKSLASH;
        bk_slice_join(
            self->room, &text, is_escape ? parser_escaped(self, kinds) : parser_take(self));
    }
    if (text.bytes == 0) return false;
    bk_marker_option_add(self->room, choice, text);
    return true;
}

// `one,two|}`, after the first bar.
static bool parser_choice(parser *self, uint32_t placeholder) {
    BK_ASSERT(placeholder < self->room->markers_count);
    BK_ASSERT(self->at <= self->source.size);
    const uint32_t choice = bk_marker_add(self->room, BK_MARKER_CHOICE);
    bool has_more = true;
    while (has_more) {
        if (!parser_option(self, choice)) return false;
        has_more = parser_accept(self, BK_SNIPPET_COMMA);
    }
    if (!parser_accept(self, BK_SNIPPET_PIPE)) return false;
    bk_marker_append(self->room, placeholder, choice);
    return parser_accept(self, BK_SNIPPET_CURLY_CLOSE);
}

// What comes after `${1` or `${name`. The marker is whole, or it is open, or it is none.
typedef enum parser_state { PARSER_NONE, PARSER_WHOLE, PARSER_OPEN } parser_state;

static parser_state parser_complex(parser *self, uint32_t marker, uint32_t start) {
    bk_snippet_room *room = self->room;
    BK_ASSERT(marker < room->markers_count);
    BK_ASSERT(start <= self->token.start);
    const bool may_choose = room->markers[marker].kind == BK_MARKER_PLACEHOLDER &&
                            room->markers[marker].index > 0;
    if (parser_accept(self, BK_SNIPPET_CURLY_CLOSE)) return PARSER_WHOLE;
    if (self->token.kind == BK_SNIPPET_COLON) {
        const uint32_t end = self->token.start + self->token.bytes;
        parser_next(self);
        // If it never closes, this is text.
        room->markers[marker].other = (bk_slice){
            .start = self->source_start + start, .bytes = end - start};
        return PARSER_OPEN;
    }
    if (may_choose && parser_accept(self, BK_SNIPPET_PIPE)) {
        return parser_choice(self, marker) ? PARSER_WHOLE : PARSER_NONE;
    }
    if (!parser_accept(self, BK_SNIPPET_SLASH)) return PARSER_NONE;
    const uint32_t transform = parser_transform(self);
    if (transform == BK_MARKER_NONE) return PARSER_NONE;
    room->markers[marker].transform = transform;
    return PARSER_WHOLE;
}

// `$1`, `$name`, or what starts with `${1` or `${name`. If it is none, nothing was read. An open
// one is not in the tree yet: it goes there when it closes.
static parser_state parser_dollar(parser *self, uint32_t parent, uint32_t *open) {
    BK_ASSERT(self->token.kind == BK_SNIPPET_DOLLAR);
    BK_ASSERT(open != NULL);
    const parser_mark mark = parser_here(self);
    parser_next(self);
    const bool is_complex = parser_accept(self, BK_SNIPPET_CURLY_OPEN);
    const bk_snippet_token name = self->token;
    parser_state state = PARSER_NONE;
    uint32_t marker = BK_MARKER_NONE;
    if (name.kind == BK_SNIPPET_NUMBER || name.kind == BK_SNIPPET_WORD) {
        const bool is_number = name.kind == BK_SNIPPET_NUMBER;
        marker = bk_marker_add(self->room, is_number ? BK_MARKER_PLACEHOLDER : BK_MARKER_VARIABLE);
        self->room->markers[marker].index = is_number ? parser_number(self, name) : 0;
        self->room->markers[marker].text = parser_slice(self, name);
        parser_next(self);
        state = is_complex ? parser_complex(self, marker, mark.token.start) : PARSER_WHOLE;
    }
    if (state == PARSER_NONE) parser_back(self, &mark);
    if (state == PARSER_WHOLE) bk_marker_append(self->room, parent, marker);
    if (state == PARSER_OPEN) {
        self->room->markers[marker].parent = parent;
        *open = marker;
    }
    return state;
}

// `_parse`: one thing more. False at the end.
static bool parser_step(parser *self, uint32_t *open) {
    BK_ASSERT(*open < self->room->markers_count);
    BK_ASSERT(self->at <= self->source.size);
    if (self->token.kind == BK_SNIPPET_END) return false;
    if (self->token.kind == BK_SNIPPET_BACKSLASH) {
        const uint32_t kinds = (1U << (uint32_t)BK_SNIPPET_DOLLAR) |
                               (1U << (uint32_t)BK_SNIPPET_CURLY_CLOSE) |
                               (1U << (uint32_t)BK_SNIPPET_BACKSLASH);
        bk_marker_append_text(self->room, *open, parser_escaped(self, kinds));
        return true;
    }
    if (self->token.kind == BK_SNIPPET_DOLLAR) {
        const uint32_t parent = *open;
        if (parser_dollar(self, parent, open) != PARSER_NONE) return true;
        if (self->token.kind == BK_SNIPPET_END) return false; // The room is full.
    }
    bk_marker_append_text(self->room, *open, parser_take(self));
    return true;
}

// All of the template. What is open is a list, through the parents, that ends in the root.
static void parser_run(parser *self, uint32_t root) {
    bk_snippet_room *room = self->room;
    BK_ASSERT(room->markers[root].kind == BK_MARKER_ROOT);
    uint32_t open = root;
    parser_next(self);
    while (room->result == BK_OK) {
        const uint32_t parent = room->markers[open].parent;
        if (open != root && parser_accept(self, BK_SNIPPET_CURLY_CLOSE)) {
            bk_marker_append(room, parent, open);
            open = parent;
            continue;
        }
        if (parser_step(self, &open)) continue;
        if (open == root) break;
        // It never closed, so how it started is text, and what it has goes after.
        const uint32_t moved = room->markers[open].count;
        if (moved > room->steps_left) {
            bk_snippet_fail(room, BK_LIMIT_REACHED);
            break;
        }
        room->steps_left -= moved;
        bk_marker_append_text(room, parent, room->markers[open].other);
        bk_marker_append_all(room, parent, open);
        open = parent;
    }
    BK_ASSERT(room->result != BK_OK || self->token.kind == BK_SNIPPET_END);
}

// Placeholders that take the text of another -----------------------------------------------------

// Among the ones from `first` on.
static bk_snippet_default *default_find_from(
    bk_snippet_room *room, uint32_t first, uint64_t index) {
    BK_ASSERT(room->defaults_count <= BK_SNIPPET_DEFAULTS_MAX);
    BK_ASSERT(first <= room->defaults_count);
    const uint32_t cost = room->defaults_count - first + 1U;
    if (cost > room->steps_left) bk_snippet_fail(room, BK_LIMIT_REACHED);
    if (room->result != BK_OK) return NULL;
    room->steps_left -= cost;
    for (uint32_t at = first; at < room->defaults_count; at += 1) {
        if (room->defaults[at].index == index) return &room->defaults[at];
    }
    return NULL;
}

static bk_snippet_default *default_find(bk_snippet_room *room, uint64_t index) {
    BK_ASSERT(room->defaults != NULL);
    BK_ASSERT(room->markers != NULL);
    return default_find_from(room, 0, index);
}

// Finds the first text of each number, and makes a chain of the placeholders without their own. The
// ones from before `old` that have a text keep it: Monaco copies it again, and gives other values
// to the variables of a text that was written already.
static void front_collect(
    bk_snippet_front *self, bk_snippet_room *room, uint32_t at, uint32_t old) {
    bk_marker *marker = &room->markers[at];
    marker->is_default = false;
    marker->is_split = false;
    marker->chain = BK_MARKER_NONE;
    BK_ASSERT(self->defaults == room->defaults_count);
    // The final place never has the text of another.
    if (marker->kind != BK_MARKER_PLACEHOLDER || marker->index == 0) return;
    if (marker->count > 0 && default_find(room, marker->index) == NULL) {
        if (room->defaults_count == BK_SNIPPET_DEFAULTS_MAX)
            bk_snippet_fail(room, BK_LIMIT_REACHED);
        if (room->result != BK_OK) return;
        marker->is_default = true;
        room->defaults[room->defaults_count] = (bk_snippet_default){
            .index = marker->index, .first = marker->first};
        room->defaults_count += 1U;
        self->defaults = room->defaults_count;
        return;
    }
    if (at < old && marker->count > 0) return;
    if (self->waiting_last == BK_MARKER_NONE) {
        self->waiting_first = at;
    } else {
        room->markers[self->waiting_last].chain = at;
    }
    self->waiting_last = at;
    BK_ASSERT(self->waiting_first != BK_MARKER_NONE);
}

bk_snippet_front bk_snippet_front_open(void) {
    return (bk_snippet_front){
        .cell = BK_MARKER_NONE, .waiting_first = BK_MARKER_NONE, .waiting_last = BK_MARKER_NONE};
}

uint32_t bk_snippet_front_next(
    const bk_snippet_front *front, const bk_snippet_room *room, uint32_t root) {
    BK_ASSERT(root < room->markers_count);
    BK_ASSERT(front->children <= room->markers[root].count);
    const uint32_t cell = front->cell == BK_MARKER_NONE ? room->markers[root].first
                                                        : room->cells[front->cell].next;
    return cell == BK_MARKER_NONE ? BK_MARKER_NONE : room->cells[cell].marker;
}

// Whether a placeholder without a text has one to take, now that all were filled: the one that was
// just collected, or one that waits for it.
static bool front_has_circle(const bk_snippet_front *self, bk_snippet_room *room, uint32_t at) {
    const bk_marker *marker = &room->markers[at];
    BK_ASSERT(self->defaults == room->defaults_count || room->result != BK_OK);
    BK_ASSERT(marker->chain == BK_MARKER_NONE);
    if (marker->kind != BK_MARKER_PLACEHOLDER || marker->index == 0) return false;
    if (marker->count == 0) return default_find(room, marker->index) != NULL;
    if (!marker->is_default) return false;
    uint32_t waiting = self->waiting_first;
    while (waiting != BK_MARKER_NONE && room->markers[waiting].index != marker->index) {
        waiting = room->markers[waiting].chain;
    }
    return waiting != BK_MARKER_NONE;
}

void bk_snippet_front_advance(bk_snippet_front *front, bk_snippet_room *room, uint32_t root) {
    BK_ASSERT(front->defaults <= room->defaults_count);
    BK_ASSERT(room->markers[root].kind == BK_MARKER_ROOT || room->result != BK_OK);
    BK_ASSERT(!front->is_circular || front->cell == BK_MARKER_NONE);
    if (room->result != BK_OK || room->markers[root].count == 0 || front->is_circular) return;
    const uint32_t last = room->cells[room->markers[root].last].marker;
    room->defaults_count = front->defaults;
    room->steps_left = STEPS_MAX;
    uint32_t at = bk_snippet_front_next(front, room, root);
    for (; at != last; at = bk_marker_next(room, root, at)) {
        const bk_marker *marker = &room->markers[at];
        if (marker->parent == root) {
            front->cell = marker->cell;
            front->children += 1U;
        }
        front_collect(front, room, at, BK_MARKER_NONE);
        if (front_has_circle(front, room, at)) {
            *front = bk_snippet_front_open();
            front->is_circular = true;
            return;
        }
        if (room->result != BK_OK) return;
        if (marker->kind == BK_MARKER_TEXT) {
            front->text = marker->text;
            front->has_text = true;
        }
        const bk_slice own = bk_marker_own_text(room, at);
        if (own.bytes > 0) front->written = own;
    }
    BK_ASSERT(front->children + 1U == room->markers[root].count);
}

// A placeholder that is getting its text.
typedef struct fill {
    uint32_t old;
    uint32_t made;
    uint32_t cell; // Of the text, the next one to copy.
    bk_snippet_default *from;
} fill;

static bool fill_start(bk_snippet_room *room, uint32_t placeholder, fill *self) {
    BK_ASSERT(room->markers[placeholder].kind == BK_MARKER_PLACEHOLDER);
    BK_ASSERT(self != NULL);
    bk_snippet_default *from = default_find(room, room->markers[placeholder].index);
    if (from == NULL) return false;
    const uint32_t made = bk_marker_add(room, BK_MARKER_PLACEHOLDER);
    if (room->result != BK_OK) return false;
    room->markers[made].index = room->markers[placeholder].index;
    room->markers[made].text = room->markers[placeholder].text;
    room->markers[made].transform = room->markers[placeholder].transform;
    *self = (fill){.old = placeholder, .made = made, .cell = from->first, .from = from};
    return true;
}

// `fillInIncompletePlaceholder`. A placeholder inside the text gets its own, unless it is inside
// of itself: the ones that are open say so, but for the first, as in Monaco.
static void fill_run(bk_snippet_room *room, uint32_t placeholder) {
    fill fills[FILLS_MAX];
    BK_ASSERT(room->markers[placeholder].kind == BK_MARKER_PLACEHOLDER);
    uint32_t count = fill_start(room, placeholder, &fills[0]) ? 1U : 0U;
    while (count > 0 && room->result == BK_OK) {
        fill *self = &fills[count - 1U];
        if (self->cell == BK_MARKER_NONE) {
            bk_marker_replace(room, self->old, self->made);
            self->from->is_open = false;
            count -= 1U;
            continue;
        }
        const bk_cell cell = room->cells[self->cell];
        self->cell = cell.next;
        const uint32_t child = bk_marker_clone(room, cell.marker);
        bk_marker_append(room, self->made, child);
        if (room->result != BK_OK) break;
        if (room->markers[child].kind != BK_MARKER_PLACEHOLDER) continue;
        const bk_snippet_default *own = default_find(room, room->markers[child].index);
        if (own == NULL || own->is_open) continue;
        if (count == FILLS_MAX) bk_snippet_fail(room, BK_LIMIT_REACHED);
        if (room->result != BK_OK) break;
        if (!fill_start(room, child, &fills[count])) break;
        fills[count].from->is_open = true;
        count += 1U;
    }
    BK_ASSERT(count == 0 || room->result != BK_OK);
}

// What the parser gives ---------------------------------------------------------------------------

// The placeholders of the front that wait for one of the new texts.
static void front_fill(bk_snippet_front *front, bk_snippet_room *room) {
    BK_ASSERT(front->defaults <= room->defaults_count);
    BK_ASSERT((front->waiting_first == BK_MARKER_NONE) == (front->waiting_last == BK_MARKER_NONE));
    if (front->waiting_last == BK_MARKER_NONE) return;
    room->markers[front->waiting_last].chain = BK_MARKER_NONE;
    if (front->defaults == room->defaults_count) return;
    bool has_changed = false;
    uint32_t at = front->waiting_first;
    while (at != BK_MARKER_NONE && room->result == BK_OK) {
        const uint32_t next = room->markers[at].chain;
        if (default_find_from(room, front->defaults, room->markers[at].index) != NULL) {
            fill_run(room, at);
            has_changed = true;
        }
        at = next;
    }
    if (has_changed) *front = bk_snippet_front_open();
}

uint32_t bk_snippet_parse_after(
    bk_snippet_room *room, uint32_t root, bk_name source, bk_snippet_front *front) {
    BK_ASSERT(room->markers[root].kind == BK_MARKER_ROOT || room->result != BK_OK);
    BK_ASSERT(source.text != NULL || source.size == 0);
    const uint32_t before = room->markers[root].count;
    const uint32_t old = room->markers_count;
    BK_ASSERT(room->markers[root].parent == BK_MARKER_NONE);
    const bk_slice kept = bk_snippet_put(room, source);
    if (room->result != BK_OK) return before;
    room->steps_left = STEPS_MAX;
    parser self = {.room = room, .source = bk_slice_name(room, kept), .source_start = kept.start};
    parser_run(&self, root);
    if (room->result != BK_OK) return before;
    room->defaults_count = front->defaults;
    bk_snippet_front all = *front;
    uint32_t at = bk_snippet_front_next(front, room, root);
    for (; at != BK_MARKER_NONE && room->result == BK_OK; at = bk_marker_next(room, root, at)) {
        front_collect(&all, room, at, old);
    }
    if (room->result != BK_OK) return before;
    // The ones after the front go on from the last one of the front.
    uint32_t waiting = front->waiting_last == BK_MARKER_NONE
                           ? all.waiting_first
                           : room->markers[front->waiting_last].chain;
    front_fill(front, room);
    while (waiting != BK_MARKER_NONE && room->result == BK_OK) {
        const uint32_t next = room->markers[waiting].chain;
        fill_run(room, waiting);
        waiting = next;
    }
    return before;
}

void bk_snippet_finish(bk_snippet_room *room, uint32_t root, bk_snippet_final final) {
    BK_ASSERT(root < room->markers_count);
    BK_ASSERT(room->markers[root].kind == BK_MARKER_ROOT || room->result != BK_OK);
    if (room->result != BK_OK) return;
    bool has_places = false;
    bool has_final = false;
    uint32_t at = bk_marker_next(room, root, root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        if (room->markers[at].kind != BK_MARKER_PLACEHOLDER) continue;
        has_places = true;
        has_final = has_final || room->markers[at].index == 0;
    }
    if (has_final) return;
    if (final.is_enforced || (final.is_inserted && has_places)) {
        const uint32_t made = bk_marker_add(room, BK_MARKER_PLACEHOLDER);
        bk_marker_append(room, root, made);
    }
}

uint32_t bk_snippet_parse(bk_snippet_room *room, bk_name source, bk_snippet_final final) {
    BK_ASSERT(room->markers != NULL);
    BK_ASSERT(source.text != NULL || source.size == 0);
    const uint32_t root = bk_marker_add(room, BK_MARKER_ROOT);
    if (room->result != BK_OK) return root;
    bk_snippet_front front = bk_snippet_front_open();
    (void)bk_snippet_parse_after(room, root, source, &front);
    bk_snippet_finish(room, root, final);
    return root;
}
