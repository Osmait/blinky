#define BLK_UNSTABLE
#include "lsp/glob.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "blinky.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The pattern becomes a list of parts, and all the places of the list where a path may be are
// followed at once. So nothing is tried twice, and a pattern with many stars costs what others do.
typedef enum glob_kind {
    GLOB_LETTER,    // `value` is the letter.
    GLOB_SEPARATOR, // `/` or `\`.
    GLOB_INSIDE,    // Any other one.
    GLOB_ANY,       // All but the ends of a line.
    GLOB_SET,       // `value` is where it starts in the pattern, after `[`.
    GLOB_BOTH,      // Goes on in the next part, and in `other`.
    GLOB_JUMP,      // Goes on in `other`.
    GLOB_END,
} glob_kind;

typedef struct glob_part {
    uint32_t value;
    uint16_t other;
    uint8_t kind;
    uint8_t reserved;
} glob_part;

#define GLOB_WORDS (BK_LSP_GLOB_PARTS_MAX / 32U)
#define GLOB_NONE UINT16_MAX

typedef struct glob_list {
    const uint8_t *pattern;
    uint32_t pattern_bytes;
    uint32_t count;
    bool is_wrong;
    uint8_t reserved[7];
    glob_part parts[BK_LSP_GLOB_PARTS_MAX];
} glob_list;

static uint32_t glob_letter_bytes(const uint8_t *text, uint64_t at, uint64_t end) {
    const uint32_t bytes = bk_utf8_letter_bytes(&text[at], end - at);
    BK_ASSERT(at < end);
    BK_ASSERT(bytes > 0);
    return bytes;
}

static uint32_t glob_add(glob_list *self, glob_kind kind, uint32_t value, uint32_t other) {
    BK_ASSERT(self->count <= BK_LSP_GLOB_PARTS_MAX);
    BK_ASSERT(other <= GLOB_NONE);
    if (self->count == BK_LSP_GLOB_PARTS_MAX) {
        self->is_wrong = true;
        return 0;
    }
    self->parts[self->count] = (glob_part){
        .value = value, .other = (uint16_t)other, .kind = (uint8_t)kind};
    self->count += 1;
    return self->count - 1U;
}

// `[^/]*`
static void glob_add_star(glob_list *self) {
    const uint32_t start = glob_add(self, GLOB_BOTH, 0, GLOB_NONE);
    (void)glob_add(self, GLOB_INSIDE, 0, 0);
    (void)glob_add(self, GLOB_JUMP, 0, start);
    BK_ASSERT(self->count > 0);
    BK_ASSERT(self->is_wrong || self->count == start + 3U);
    self->parts[start].other = (uint16_t)self->count;
}

// Any folders, each one with its separator. The last one of a pattern may also start with it, so
// `a/**` has `a` too: `([^/]*/|/[^/]+)*`, and `([^/]*/)*` for the others.
static void glob_add_folders(glob_list *self, bool is_last) {
    const uint32_t start = glob_add(self, GLOB_BOTH, 0, GLOB_NONE);
    BK_ASSERT(start < BK_LSP_GLOB_PARTS_MAX);
    if (is_last) {
        const uint32_t choice = glob_add(self, GLOB_BOTH, 0, GLOB_NONE);
        (void)glob_add(self, GLOB_SEPARATOR, 0, 0);
        const uint32_t inside = glob_add(self, GLOB_INSIDE, 0, 0);
        // One more of the same name, or what comes after it.
        (void)glob_add(self, GLOB_BOTH, 0, self->count + 2U);
        (void)glob_add(self, GLOB_JUMP, 0, inside);
        (void)glob_add(self, GLOB_JUMP, 0, start);
        self->parts[choice].other = (uint16_t)self->count;
    }
    glob_add_star(self);
    (void)glob_add(self, GLOB_SEPARATOR, 0, 0);
    (void)glob_add(self, GLOB_JUMP, 0, start);
    BK_ASSERT(self->count > 0);
    self->parts[start].other = (uint16_t)self->count;
}

// Where a sequence of folders ends: at the end of the pattern, or of a choice of `{}`.
static uint32_t glob_sequence_end(const glob_list *self, uint32_t at, bool is_choice) {
    bool is_set = false;
    BK_ASSERT(at <= self->pattern_bytes);
    for (; at < self->pattern_bytes; at += 1) {
        const uint8_t letter = self->pattern[at];
        if (is_choice && letter == '}') break;
        if (is_choice && letter == ',' && !is_set) break;
        if (letter == '[') is_set = true;
        if (letter == ']') is_set = false;
    }
    BK_ASSERT(at <= self->pattern_bytes);
    return at;
}

// Whether the folder that starts at `at` is `**`.
static bool glob_is_folders(const glob_list *self, uint32_t at, uint32_t end) {
    BK_ASSERT(at <= end);
    BK_ASSERT(end <= self->pattern_bytes);
    if (end - at < 2 || self->pattern[at] != '*' || self->pattern[at + 1U] != '*') return false;
    return end - at == 2 || self->pattern[at + 2U] == '/';
}

// Only `**`, any times: everything.
static bool glob_is_all(const glob_list *self, uint32_t at, uint32_t end) {
    BK_ASSERT(at <= end);
    BK_ASSERT(end <= self->pattern_bytes);
    if (at == end) return false;
    while (at < end) {
        if (!glob_is_folders(self, at, end)) return false;
        at += end - at == 2 ? 2U : 3U;
    }
    return true;
}

// The end of `[abc]`, where its `]` is, or the end of the pattern. The first letter may be a `]`.
static uint32_t glob_set_end(const glob_list *self, uint32_t start) {
    uint32_t at = start;
    BK_ASSERT(start <= self->pattern_bytes);
    if (at < self->pattern_bytes) at += 1;
    while (at < self->pattern_bytes && self->pattern[at] != ']') at += 1;
    BK_ASSERT(at <= self->pattern_bytes);
    return at;
}

typedef struct glob_walk {
    uint32_t at;
    uint32_t end; // Of the sequence.
    bool is_choice;
    bool was_star;
    uint8_t reserved[2];
    uint32_t choice; // The part before this choice, or GLOB_NONE.
    uint32_t ends;   // The end of the last choice, which is a chain to the ones before.
} glob_walk;

static void glob_sequence_start(glob_list *self, glob_walk *walk) {
    walk->end = glob_sequence_end(self, walk->at, walk->is_choice);
    walk->was_star = false;
    BK_ASSERT(walk->at <= walk->end);
    if (!glob_is_all(self, walk->at, walk->end)) return;
    const uint32_t start = glob_add(self, GLOB_BOTH, 0, GLOB_NONE);
    (void)glob_add(self, GLOB_ANY, 0, 0);
    (void)glob_add(self, GLOB_JUMP, 0, start);
    self->parts[start].other = (uint16_t)self->count;
    walk->at = walk->end;
    BK_ASSERT(self->count > 0);
}

static void glob_choice_start(glob_list *self, glob_walk *walk) {
    BK_ASSERT(walk->is_choice);
    BK_ASSERT(walk->at <= self->pattern_bytes);
    walk->choice = glob_add(self, GLOB_BOTH, 0, GLOB_NONE);
    glob_sequence_start(self, walk);
}

// After a choice, at its `,` or its `}`.
static void glob_choice_end(glob_list *self, glob_walk *walk) {
    BK_ASSERT(walk->is_choice);
    BK_ASSERT(walk->at < self->pattern_bytes);
    const bool is_last = self->pattern[walk->at] == '}';
    walk->ends = glob_add(self, GLOB_JUMP, 0, walk->ends);
    self->parts[walk->choice].other = (uint16_t)self->count;
    walk->at += 1;
    if (!is_last) {
        // `{a,}` has one choice, and `{,a}` has two.
        if (walk->at == self->pattern_bytes || self->pattern[walk->at] != '}') {
            glob_choice_start(self, walk);
            return;
        }
        walk->at += 1;
    }
    // Nobody is in the last one: each choice started before going to the next one.
    (void)glob_add(self, GLOB_SET, self->pattern_bytes, 0);
    uint32_t one = walk->ends;
    while (one != GLOB_NONE && !self->is_wrong) {
        const uint32_t before = self->parts[one].other;
        self->parts[one].other = (uint16_t)self->count;
        BK_ASSERT(before == GLOB_NONE || before < one);
        one = before;
    }
    walk->is_choice = false;
    walk->ends = GLOB_NONE;
    walk->was_star = false;
    walk->end = self->pattern_bytes;
}

// At the start of a folder.
static bool glob_folders(glob_list *self, glob_walk *walk) {
    BK_ASSERT(walk->at <= walk->end);
    BK_ASSERT(walk->end <= self->pattern_bytes);
    if (!glob_is_folders(self, walk->at, walk->end)) return false;
    // Several of them are one, which is not the last one of Monaco: `a/**/**` does not have `a`.
    const bool is_last = walk->end - walk->at <= 3;
    while (glob_is_folders(self, walk->at, walk->end)) {
        walk->at += walk->end - walk->at == 2 ? 2U : 3U;
    }
    glob_add_folders(self, is_last);
    return true;
}

static void glob_letter(glob_list *self, glob_walk *walk) {
    const uint8_t letter = self->pattern[walk->at];
    BK_ASSERT(walk->at < walk->end);
    if (letter == '*') {
        if (!walk->was_star) glob_add_star(self);
        walk->was_star = true;
        walk->at += 1;
        return;
    }
    walk->was_star = false;
    if (letter == '?') {
        (void)glob_add(self, GLOB_INSIDE, 0, 0);
        walk->at += 1;
    } else if (letter == '[') {
        const uint32_t end = glob_set_end(self, walk->at + 1U);
        // It ends in its sequence, which may be a choice.
        if (end >= walk->end) self->is_wrong = true;
        (void)glob_add(self, GLOB_SET, walk->at + 1U, 0);
        walk->at = end + 1U;
    } else {
        (void)glob_add(self, GLOB_LETTER, bk_utf8_point(&self->pattern[walk->at]), 0);
        walk->at += glob_letter_bytes(self->pattern, walk->at, walk->end);
    }
    BK_ASSERT(self->is_wrong || walk->at <= walk->end);
}

// The separator after a folder. `a/**` has `a` too, so it has none when that is all that is left.
static void glob_separator(glob_list *self, glob_walk *walk) {
    BK_ASSERT(walk->at < walk->end);
    BK_ASSERT(self->pattern[walk->at] == '/');
    walk->at += 1;
    walk->was_star = false;
    if (walk->at == walk->end) return; // One at the end says nothing.
    uint32_t next = walk->at;
    bool is_folders = false;
    if (glob_is_folders(self, next, walk->end)) {
        is_folders = true;
        next += walk->end - next == 2 ? 2U : 3U;
    }
    if (!is_folders || next < walk->end) (void)glob_add(self, GLOB_SEPARATOR, 0, 0);
}

static void glob_read(glob_list *self) {
    glob_walk walk = {.at = 0, .choice = GLOB_NONE, .ends = GLOB_NONE};
    glob_sequence_start(self, &walk);
    bool is_start = true; // Of a folder.
    // Each turn goes on in the pattern.
    while (!self->is_wrong && (walk.at < self->pattern_bytes || walk.is_choice)) {
        if (walk.is_choice && walk.at == walk.end) {
            // One that does not end.
            if (walk.at == self->pattern_bytes) {
                self->is_wrong = true;
                break;
            }
            glob_choice_end(self, &walk);
            is_start = walk.is_choice;
            continue;
        }
        if (is_start && glob_folders(self, &walk)) continue;
        is_start = false;
        if (self->pattern[walk.at] == '/') {
            glob_separator(self, &walk);
            is_start = true;
        } else if (self->pattern[walk.at] == '{' && !walk.is_choice) {
            walk.is_choice = true;
            walk.at += 1;
            glob_choice_start(self, &walk);
            is_start = true;
        } else {
            glob_letter(self, &walk);
        }
        BK_ASSERT(self->is_wrong || walk.at <= self->pattern_bytes);
    }
    (void)glob_add(self, GLOB_END, 0, 0);
    BK_ASSERT(self->count > 0);
}

// Whether a letter is in `[a-z_]`, or is not in `[!a-z_]`.
static bool glob_set_has(const glob_list *self, uint32_t start, uint32_t letter) {
    BK_ASSERT(start <= self->pattern_bytes);
    if (start == self->pattern_bytes) return false; // The end of the choices.
    const uint32_t end = glob_set_end(self, start);
    uint32_t at = start;
    BK_ASSERT(end < self->pattern_bytes);
    const bool is_not = self->pattern[at] == '!' || self->pattern[at] == '^';
    if (is_not) at += 1;
    bool has = false;
    while (at < end) {
        const uint32_t first = bk_utf8_point(&self->pattern[at]);
        at += glob_letter_bytes(self->pattern, at, end);
        // One that is written there says nothing. A range, or all but some letters, may have it, as
        // in Monaco: `[!a]` has `/`.
        if (first == '/') continue;
        uint32_t last = first;
        if (at + 1U < end && self->pattern[at] == '-') {
            last = bk_utf8_point(&self->pattern[at + 1U]);
            at += 1U + glob_letter_bytes(self->pattern, at + 1U, end);
        }
        has = has || (letter >= first && letter <= last);
    }
    return has != is_not;
}

typedef struct glob_places {
    uint32_t words[GLOB_WORDS];
} glob_places;

// Adds a part, and the ones that it goes on to without a letter.
static void glob_enter(const glob_list *self, glob_places *places, uint32_t first) {
    uint16_t left[BK_LSP_GLOB_PARTS_MAX]; // Each part gets in once.
    uint32_t left_count = 0;
    uint32_t next = first;
    for (;;) {
        BK_ASSERT(next < self->count);
        const uint32_t bit = 1U << (next % 32U);
        const bool is_new = (places->words[next / 32U] & bit) == 0;
        places->words[next / 32U] |= bit;
        const glob_part *part = &self->parts[next];
        if (is_new && part->kind == GLOB_JUMP) {
            next = part->other;
            continue;
        }
        if (is_new && part->kind == GLOB_BOTH) {
            BK_ASSERT(left_count < BK_LSP_GLOB_PARTS_MAX);
            left[left_count] = part->other;
            left_count += 1;
            next += 1;
            continue;
        }
        if (left_count == 0) return;
        left_count -= 1;
        next = left[left_count];
    }
}

static bool glob_takes(const glob_list *self, const glob_part *part, uint32_t letter) {
    const bool is_separator = letter == '/' || letter == '\\';
    BK_ASSERT(part->kind <= GLOB_END);
    BK_ASSERT(self->count > 0);
    switch ((glob_kind)part->kind) {
    case GLOB_LETTER:
        return letter == part->value;
    case GLOB_SEPARATOR:
        return is_separator;
    case GLOB_INSIDE:
        return !is_separator;
    case GLOB_ANY:
        return letter != '\n' && letter != '\r' && letter != 0x2028 && letter != 0x2029;
    case GLOB_SET:
        return glob_set_has(self, part->value, letter);
    case GLOB_BOTH:
    case GLOB_JUMP:
    case GLOB_END:
        break;
    }
    return false;
}

static bool glob_run(const glob_list *self, blk_piece path) {
    glob_places now = {.words = {0}};
    BK_ASSERT(!self->is_wrong);
    BK_ASSERT(self->parts[self->count - 1U].kind == GLOB_END);
    glob_enter(self, &now, 0);
    for (uint64_t at = 0; at < path.text_bytes;
        at += glob_letter_bytes(path.text, at, path.text_bytes)) {
        const uint32_t letter = bk_utf8_point(&path.text[at]);
        glob_places next = {.words = {0}};
        bool is_alive = false;
        for (uint32_t index = 0; index < self->count; index += 1) {
            if ((now.words[index / 32U] & (1U << (index % 32U))) == 0) continue;
            if (!glob_takes(self, &self->parts[index], letter)) continue;
            glob_enter(self, &next, index + 1U);
            is_alive = true;
        }
        if (!is_alive) return false;
        now = next;
    }
    const uint32_t last = self->count - 1U;
    return (now.words[last / 32U] & (1U << (last % 32U))) != 0;
}

static bool glob_is_blank(uint8_t letter) {
    // A blank out of these does not start nor end a pattern of anybody.
    return letter == ' ' || (letter >= '\t' && letter <= '\r');
}

bool bk_lsp_glob_matches(blk_piece pattern, blk_piece path) {
    BK_ASSERT(pattern.text != NULL || pattern.text_bytes == 0);
    BK_ASSERT(path.text != NULL || path.text_bytes == 0);
    while (pattern.text_bytes > 0 && glob_is_blank(pattern.text[0])) {
        pattern.text += 1;
        pattern.text_bytes -= 1;
    }
    while (pattern.text_bytes > 0 && glob_is_blank(pattern.text[pattern.text_bytes - 1U])) {
        pattern.text_bytes -= 1;
    }
    if (pattern.text_bytes == 0 || pattern.text_bytes > BK_LSP_GLOB_PARTS_MAX) return false;
    if (!bk_utf8_is_valid(pattern.text, pattern.text_bytes)) return false;
    if (!bk_utf8_is_valid(path.text, path.text_bytes)) return false;
    glob_list self;
    self.pattern = pattern.text;
    self.pattern_bytes = (uint32_t)pattern.text_bytes;
    self.count = 0;
    self.is_wrong = false;
    glob_read(&self);
    return !self.is_wrong && glob_run(&self, path);
}
