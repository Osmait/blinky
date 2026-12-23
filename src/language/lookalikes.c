#include "language/lookalikes.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "language/lookalike_tables.h"
#include "rules/pattern_set.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMMON_COUNT (sizeof(lookalike_pairs) / sizeof(lookalike_pairs[0]))
#define SOME_COUNT (sizeof(lookalike_somes) / sizeof(lookalike_somes[0]))
#define LANGUAGES_COUNT (sizeof(lookalike_languages) / sizeof(lookalike_languages[0]))
#define RANGES_COUNT (sizeof(invisible_ranges) / sizeof(invisible_ranges[0]))
#define LANGUAGE_DEFAULT 1U
#define WINDOW_BYTES (2U * BK_LOOKALIKE_WORD_BYTES)

static bool is_same_name(const char *name, uint32_t name_bytes, const char *known) {
    BK_ASSERT(name_bytes > 0);
    BK_ASSERT(known[0] != 0);
    for (uint32_t index = 0; index < name_bytes; index += 1) {
        if (known[index] == 0 || known[index] != name[index]) return false;
    }
    return known[name_bytes] == 0;
}

uint32_t bk_lookalike_language(const char *name, uint32_t name_bytes) {
    BK_ASSERT(name != NULL || name_bytes == 0);
    BK_ASSERT(LANGUAGES_COUNT <= 16U);
    if (name_bytes == 0) return 0;
    for (uint32_t index = 1; index < LANGUAGES_COUNT; index += 1) {
        if (is_same_name(name, name_bytes, lookalike_languages[index])) return 1U << index;
    }
    return 0;
}

uint32_t bk_lookalike_languages(void) {
    // The first one is not a language.
    const uint32_t all = (1U << LANGUAGES_COUNT) - 1U;
    BK_ASSERT(LANGUAGES_COUNT > 1U);
    BK_ASSERT(LANGUAGES_COUNT <= 16U);
    return all & ~1U;
}

const char *bk_lookalike_language_name(uint32_t language) {
    BK_ASSERT(language != 0);
    BK_ASSERT((language & bk_lookalike_languages()) == language);
    uint32_t index = 0;
    while ((language >> index) != 1U) index += 1;
    return lookalike_languages[index];
}

// The one of ASCII that a letter looks like in all of these languages, or zero.
static uint32_t like_of(uint32_t point, uint32_t languages) {
    BK_ASSERT(point <= 0x10FFFFU);
    const uint32_t needed = languages == 0 ? LANGUAGE_DEFAULT : languages;
    BK_ASSERT(needed < 1U << LANGUAGES_COUNT);
    if (point < 0x80U) return 0;
    uint32_t low = 0;
    uint32_t high = COMMON_COUNT;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (lookalike_pairs[middle] >> 8U < point) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    if (low < COMMON_COUNT && lookalike_pairs[low] >> 8U == point)
        return lookalike_pairs[low] & 0xFFU;
    for (uint32_t index = 0; index < SOME_COUNT; index += 1) {
        const lookalike_some *some = &lookalike_somes[index];
        if (some->pair >> 8U != point) continue;
        return (some->languages & needed) == needed ? some->pair & 0xFFU : 0;
    }
    return 0;
}

static bool is_invisible(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(invisible_ranges[0].first > '\n'); // The blanks of any text are not there.
    if (point < invisible_ranges[0].first) return false;
    for (uint32_t index = 0; index < RANGES_COUNT; index += 1) {
        if (point <= invisible_ranges[index].last) return point >= invisible_ranges[index].first;
    }
    return false;
}

static bool is_basic(uint32_t point) {
    return point == '\t' || point == '\n' || point == '\r' || (point >= ' ' && point <= '~');
}

static bool is_allowed(const bk_lookalike_options *options, uint32_t point) {
    BK_ASSERT(options->allowed_count <= BK_LOOKALIKE_ALLOWED_MAX);
    uint32_t low = 0;
    uint32_t high = options->allowed_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (options->allowed[middle] < point) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= options->allowed_count);
    return low < options->allowed_count && options->allowed[low] == point;
}

bk_lookalike_kind bk_lookalike_of(
    const bk_lookalike_options *options, uint32_t point, uint32_t *like) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(options->allowed != NULL || options->allowed_count == 0);
    *like = 0;
    if (is_allowed(options, point)) return BK_LOOKALIKE_NONE;
    if (options->has_foreign) return is_basic(point) ? BK_LOOKALIKE_NONE : BK_LOOKALIKE_FOREIGN;
    if (options->has_invisible && is_invisible(point)) return BK_LOOKALIKE_INVISIBLE;
    if (!options->has_ambiguous) return BK_LOOKALIKE_NONE;
    *like = like_of(point, options->languages);
    return *like == 0 ? BK_LOOKALIKE_NONE : BK_LOOKALIKE_AMBIGUOUS;
}

uint32_t bk_lookalike_usual_in(const bk_lookalike_options *options, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(options->languages < 1U << LANGUAGES_COUNT);
    uint32_t usual = 0;
    for (uint32_t index = 1; index < LANGUAGES_COUNT; index += 1) {
        const uint32_t bit = 1U << index;
        if (like_of(point, options->languages | bit) == 0) usual |= bit;
    }
    return usual;
}

static bool is_ascii_word(uint32_t point) {
    const bool is_letter = (point | 32U) >= 'a' && (point | 32U) <= 'z';
    return is_letter || (point >= '0' && point <= '9') || point == '_';
}

// The letters that no word has, by the usual pattern of Monaco.
static bool is_between_words(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    if (point >= 0x80U) return bk_letter_is_space(point);
    BK_ASSERT(point < 0x80U);
    // The ones that are neither seen nor a space are part of words.
    return !is_ascii_word(point) && (is_basic(point) || bk_letter_is_space(point));
}

typedef struct word_window {
    uint8_t text[WINDOW_BYTES];
    uint32_t start; // Bytes of the text.
    uint32_t size;
} word_window;

// Some text around a letter, without cutting any.
static void window_read(const bk_reader *reader, uint32_t at, word_window *window) {
    const uint32_t before = at < BK_LOOKALIKE_WORD_BYTES ? at : BK_LOOKALIKE_WORD_BYTES;
    window->start = at - before;
    const bk_byte start = {window->start};
    window->size = (uint32_t)bk_reader_copy(reader, start, window->text, sizeof(window->text));
    BK_ASSERT(window->size > before);
    BK_ASSERT(window->size <= WINDOW_BYTES);
}

// Where the word that has a letter starts, in the window. After a number with a point, as `.5a`,
// what is not of ASCII is another word.
static uint32_t word_start(const word_window *window, uint32_t at) {
    BK_ASSERT(at < window->size);
    BK_ASSERT(window->size <= WINDOW_BYTES);
    uint32_t start = at;
    while (start > 0) {
        uint32_t before = start - 1U;
        while (before > 0 && bk_utf8_is_tail(window->text[before])) before -= 1;
        // The window may start inside of a letter.
        if (bk_utf8_is_tail(window->text[before])) break;
        if (is_between_words(bk_utf8_point(window->text + before))) break;
        start = before;
    }
    if (start == 0 || window->text[start - 1U] != '.') return start;
    if (window->text[start] < '0' || window->text[start] > '9') return start;
    while (start < at && is_ascii_word(window->text[start])) {
        start += 1;
    }
    BK_ASSERT(start <= at);
    return start;
}

// What is known of the word that has a letter, or of nothing if it is not in one.
static bk_lookalike_word word_read(
    const bk_reader *reader, const bk_lookalike_options *options, uint32_t at, uint32_t point) {
    if (is_between_words(point)) return (bk_lookalike_word){.end = 0};
    word_window window;
    window_read(reader, at, &window);
    BK_ASSERT(at >= window.start);
    const uint32_t start = word_start(&window, at - window.start);
    // As in Monaco: the first letter after a number does not know its word.
    const bool is_after_number = start > 0 && start == at - window.start &&
                                 window.text[start - 1U] < 0x80U &&
                                 !is_between_words(window.text[start - 1U]);
    bool has_basic = false;
    bool has_other = false;
    uint32_t end = start;
    while (end < window.size) {
        const uint32_t bytes = bk_utf8_letter_bytes(window.text + end, window.size - end);
        if (bytes == 0) break; // The window cuts it.
        const uint32_t letter = bk_utf8_point(window.text + end);
        if (is_between_words(letter)) break;
        if (is_basic(letter)) {
            has_basic = true;
        } else if (like_of(letter, options->languages) == 0 && !is_invisible(letter)) {
            has_other = true;
        }
        end += bytes;
        if (is_after_number) break;
    }
    BK_ASSERT(window.start + end > at);
    BK_ASSERT(end <= window.size);
    return (bk_lookalike_word){.start = window.start + start,
        .end = window.start + end,
        .is_plain = !is_after_number && !has_basic && has_other};
}

bk_lookalikes bk_lookalikes_open(const bk_reader *reader, bk_line line) {
    const uint32_t at = bk_reader_line(reader, line).start;
    BK_ASSERT(at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    BK_ASSERT(bk_reader_is_place(reader, at));
    return (bk_lookalikes){.at = at};
}

bk_lookalikes_state bk_lookalikes_next(const bk_reader *reader, const bk_lookalike_options *options,
    bk_lookalikes *lookalikes, uint32_t to, uint32_t *bytes, bk_lookalike *found) {
    BK_ASSERT(lookalikes->at <= to);
    BK_ASSERT(to <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    while (lookalikes->at < to && *bytes > 0) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){lookalikes->at});
        uint32_t size = chunk.size_bytes < to - lookalikes->at ? chunk.size_bytes
                                                               : to - lookalikes->at;
        if (size > *bytes) size = *bytes;
        BK_ASSERT(size > 0);
        const uint32_t plain = bk_utf8_plain_bytes(chunk.text, size, ' ');
        lookalikes->at += plain;
        *bytes -= plain;
        if (plain == size) continue;
        const uint8_t *letter = chunk.text + plain;
        const uint32_t point = bk_utf8_point(letter);
        const uint32_t start = lookalikes->at;
        const uint32_t letter_bytes = bk_utf8_letter_bytes(letter, chunk.size_bytes - plain);
        BK_ASSERT(letter_bytes > 0);
        lookalikes->at += letter_bytes;
        *bytes -= letter_bytes < *bytes ? letter_bytes : *bytes;
        uint32_t like = 0;
        const bk_lookalike_kind kind = bk_lookalike_of(options, point, &like);
        if (kind == BK_LOOKALIKE_NONE) continue;
        if (kind != BK_LOOKALIKE_FOREIGN) {
            if (start >= lookalikes->word.end) {
                lookalikes->word = word_read(reader, options, start, point);
            }
            if (start < lookalikes->word.end && lookalikes->word.is_plain) continue;
        }
        *found = (bk_lookalike){
            .start = start, .end = start + letter_bytes, .kind = kind, .like = like};
        return BK_LOOKALIKES_FOUND;
    }
    return lookalikes->at < to ? BK_LOOKALIKES_MORE : BK_LOOKALIKES_DONE;
}
