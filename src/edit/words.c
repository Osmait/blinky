#include "edit/words.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "edit/typing.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// `EditorOptions.wordSeparators.defaultValue`.
static const uint8_t words_usual[] = "`~!@#$%^&*()-=+[{]}\\|;:'\",.<>/?";

typedef enum words_class {
    WORDS_REGULAR,
    WORDS_BLANK,
    WORDS_SEPARATOR,
} words_class;

typedef enum words_kind {
    WORDS_NONE,
    WORDS_WORD,  // `WordType.Regular`.
    WORDS_SIGNS, // `WordType.Separator`: a run of separators.
} words_kind;

// `IFindWordResult`: a word of a line, in bytes from its start.
typedef struct words_found {
    uint32_t start;
    uint32_t end;
    words_kind kind;
    words_class next; // What ended it.
} words_found;

// A line, as the word finders read it.
typedef struct words_line {
    const bk_word_classes *words;
    bk_line line;
    uint32_t start; // Its first byte in the text.
    uint32_t size;
} words_line;

bk_name bk_words_separators(bk_name separators) {
    BK_ASSERT(separators.text != NULL || separators.size == 0);
    if (separators.text != NULL) return separators;
    BK_ASSERT(sizeof(words_usual) > 1);
    return (bk_name){.text = words_usual, .size = (uint32_t)sizeof(words_usual) - 1U};
}

bk_word_classes bk_words_of(const bk_moves *moves, bk_name separators) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(separators.text != NULL || separators.size == 0);
    bk_word_classes words = {
        .moves = moves, .separators = bk_words_separators(separators), .ascii = {0, 0}};
    for (uint32_t at = 0; at < words.separators.size; at += 1) {
        const uint8_t byte = words.separators.text[at];
        if (byte < 128U) words.ascii[byte >> 6U] |= (uint64_t)1 << (byte & 63U);
    }
    return words;
}

static words_class words_class_of(const bk_word_classes *words, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    // The blanks win, as `WordCharacterClassifier` sets them last.
    if (point == ' ' || point == '\t') return WORDS_BLANK;
    if (point < 128U) {
        const bool is_separator = ((words->ascii[point >> 6U] >> (point & 63U)) & 1U) != 0;
        return is_separator ? WORDS_SEPARATOR : WORDS_REGULAR;
    }
    const bk_name set = words->separators;
    for (uint32_t at = 0; at < set.size;) {
        const uint32_t bytes = bk_utf8_letter_bytes(&set.text[at], set.size - at);
        if (bytes == 0) break;
        if (bk_utf8_point(&set.text[at]) == point) return WORDS_SEPARATOR;
        at += bytes;
    }
    BK_ASSERT(point >= 128U);
    return WORDS_REGULAR;
}

static words_line words_line_of(const bk_word_classes *words, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(words->moves->reader));
    const uint64_t start = bk_line_start(words->moves->reader, line).of[BK_SUM_BYTES];
    BK_ASSERT(start <= UINT32_MAX);
    return (words_line){.words = words,
        .line = line,
        .start = (uint32_t)start,
        .size = bk_moves_line_bytes(words->moves, line)};
}

// Whether a letter of `sort` ends a word of `kind` that was read up to it.
static bool words_ends(words_kind kind, words_class sort) {
    BK_ASSERT(kind <= WORDS_SIGNS);
    BK_ASSERT(sort <= WORDS_SEPARATOR);
    if (sort == WORDS_BLANK) return kind != WORDS_NONE;
    if (sort == WORDS_REGULAR) return kind == WORDS_SIGNS;
    return kind == WORDS_WORD;
}

static words_kind words_kind_of(words_kind kind, words_class sort) {
    BK_ASSERT(kind <= WORDS_SIGNS);
    BK_ASSERT(sort <= WORDS_SEPARATOR);
    if (sort == WORDS_BLANK) return kind;
    return sort == WORDS_REGULAR ? WORDS_WORD : WORDS_SIGNS;
}

// Whether a letter of `sort` is outside a word of `kind`, as `_findEndOfWord` and
// `_findStartOfWord` ask.
static bool words_is_outside(words_kind kind, words_class sort) {
    BK_ASSERT(kind != WORDS_NONE);
    BK_ASSERT(sort <= WORDS_SEPARATOR);
    if (sort == WORDS_BLANK) return true;
    if (kind == WORDS_WORD) return sort == WORDS_SEPARATOR;
    return sort == WORDS_REGULAR;
}

// `_findEndOfWord`: where a word of `kind` that starts at `from` ends.
static uint32_t words_end_of(const words_line *line, words_kind kind, uint32_t from) {
    BK_ASSERT(from <= line->size);
    bk_letters letters = bk_letters_open(line->words->moves->reader, (bk_byte){line->start + from});
    while (letters.place.at < line->start + line->size) {
        const uint32_t at = letters.place.at - line->start;
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        if (words_is_outside(kind, words_class_of(line->words, point))) return at;
    }
    return line->size;
}

// `_findStartOfWord`: where a word of `kind` that ends at `to` starts.
static uint32_t words_start_of(const words_line *line, words_kind kind, uint32_t to) {
    BK_ASSERT(to <= line->size);
    bk_letters letters = bk_letters_open(line->words->moves->reader, (bk_byte){line->start + to});
    while (letters.place.at > line->start) {
        const uint32_t after = letters.place.at - line->start;
        uint32_t point = 0;
        const bool has_point = bk_letters_back(&letters, &point);
        BK_ASSERT(has_point);
        if (words_is_outside(kind, words_class_of(line->words, point))) return after;
    }
    return 0;
}

// `_findPreviousWordOnLine`: the word that ends last before `column`, or that `column` is in.
static bool words_before(const words_line *line, uint32_t column, words_found *found) {
    BK_ASSERT(column <= line->size);
    words_kind kind = WORDS_NONE;
    bk_letters letters = bk_letters_open(
        line->words->moves->reader, (bk_byte){line->start + column});
    while (letters.place.at > line->start) {
        const uint32_t after = letters.place.at - line->start;
        uint32_t point = 0;
        const bool has_point = bk_letters_back(&letters, &point);
        BK_ASSERT(has_point);
        const words_class sort = words_class_of(line->words, point);
        if (words_ends(kind, sort)) {
            *found = (words_found){after, words_end_of(line, kind, after), kind, sort};
            return true;
        }
        kind = words_kind_of(kind, sort);
    }
    if (kind == WORDS_NONE) return false;
    *found = (words_found){0, words_end_of(line, kind, 0), kind, WORDS_BLANK};
    BK_ASSERT(found->start <= found->end);
    return true;
}

// `_findNextWordOnLine`: the word that starts first after `column`, or that `column` is in.
static bool words_after(const words_line *line, uint32_t column, words_found *found) {
    BK_ASSERT(column <= line->size);
    words_kind kind = WORDS_NONE;
    bk_letters letters = bk_letters_open(
        line->words->moves->reader, (bk_byte){line->start + column});
    while (letters.place.at < line->start + line->size) {
        const uint32_t at = letters.place.at - line->start;
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        const words_class sort = words_class_of(line->words, point);
        if (words_ends(kind, sort)) {
            *found = (words_found){words_start_of(line, kind, at), at, kind, sort};
            return true;
        }
        kind = words_kind_of(kind, sort);
    }
    if (kind == WORDS_NONE) return false;
    *found = (words_found){words_start_of(line, kind, line->size), line->size, kind, WORDS_BLANK};
    BK_ASSERT(found->start <= found->end);
    return true;
}

// A run of separators that is one unit of UTF-16 before a word: what a fast start goes over.
static bool words_is_lone_sign(const words_line *line, const words_found *found) {
    BK_ASSERT(found->start <= found->end);
    if (found->kind != WORDS_SIGNS || found->next != WORDS_REGULAR) return false;
    uint8_t bytes[4] = {0};
    const uint32_t size = found->end - found->start;
    if (size > 3U) return false; // One unit of UTF-16 is at most three bytes.
    const uint64_t copied = bk_reader_copy(
        line->words->moves->reader, (bk_byte){line->start + found->start}, bytes, size);
    BK_ASSERT(copied == size);
    return bk_utf8_letter_bytes(bytes, size) == size;
}

// Moves -------------------------------------------------------------------------------------------

static bk_spot words_left_of(
    const bk_word_classes *words, bk_spot spot, bk_word_way way, bool has_many) {
    BK_ASSERT(way != BK_WORD_PART);
    if (spot.column == 0 && spot.line.at > 0) {
        spot.line.at -= 1U;
        spot.column = bk_moves_line_bytes(words->moves, spot.line);
    }
    const words_line line = words_line_of(words, spot.line);
    words_found found;
    bool has = words_before(&line, spot.column, &found);
    if (way == BK_WORD_START_FAST && !has_many && has && words_is_lone_sign(&line, &found)) {
        has = words_before(&line, found.start, &found);
    }
    for (uint32_t step = 0; way == BK_WORD_ACCESSIBLE && has && found.kind == WORDS_SIGNS; step++) {
        BK_ASSERT(step <= line.size);
        has = words_before(&line, found.start, &found);
    }
    if (way == BK_WORD_END) {
        if (has && spot.column <= found.end) has = words_before(&line, found.start, &found);
        return (bk_spot){spot.line, has ? found.end : 0};
    }
    return (bk_spot){spot.line, has ? found.start : 0};
}

static bk_spot words_right_of(const bk_word_classes *words, bk_spot spot, bk_word_way way) {
    BK_ASSERT(way != BK_WORD_PART);
    const uint32_t lines = bk_line_count(words->moves->reader);
    bool is_down = false;
    if (spot.column == bk_moves_line_bytes(words->moves, spot.line) && spot.line.at + 1U < lines) {
        is_down = true;
        spot = (bk_spot){{spot.line.at + 1U}, 0};
    }
    const words_line line = words_line_of(words, spot.line);
    words_found found;
    bool has = words_after(&line, spot.column, &found);
    if (way == BK_WORD_END) {
        if (has && words_is_lone_sign(&line, &found)) has = words_after(&line, found.end, &found);
        return (bk_spot){spot.line, has ? found.end : line.size};
    }
    if (way == BK_WORD_ACCESSIBLE) {
        // On the next line, as if the cursor were before its first letter.
        const int64_t column = is_down ? -1 : (int64_t)spot.column;
        for (uint32_t step = 0; has && (found.kind == WORDS_SIGNS || found.start <= column);) {
            BK_ASSERT(step <= line.size);
            step += 1U;
            has = words_after(&line, found.end, &found);
        }
        return (bk_spot){spot.line, has ? found.start : line.size};
    }
    if (has && !is_down && spot.column >= found.start) has = words_after(&line, found.end, &found);
    return (bk_spot){spot.line, has ? found.start : line.size};
}

typedef enum words_ascii {
    WORDS_OTHER,
    WORDS_LOWER, // `isLowerAsciiLetter`.
    WORDS_UPPER, // `isUpperAsciiLetter`.
    WORDS_DIGIT, // `isAsciiDigit`.
} words_ascii;

static words_ascii words_ascii_of(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    words_ascii kind = WORDS_OTHER;
    if (point >= 'a' && point <= 'z') kind = WORDS_LOWER;
    if (point >= 'A' && point <= 'Z') kind = WORDS_UPPER;
    if (point >= '0' && point <= '9') kind = WORDS_DIGIT;
    BK_ASSERT(kind == WORDS_OTHER || point < 128U);
    return kind;
}

// Whether a part of a word starts at `at`, between `left` and `right`, as `_moveWordPartLeft` and
// `_moveWordPartRight` ask; `after` is the letter after `right`, or zero.
static bool words_part_at(uint32_t left, uint32_t right, uint32_t after, bool is_left) {
    BK_ASSERT(left <= 0x10FFFFU);
    BK_ASSERT(right <= 0x10FFFFU);
    const uint32_t mark = is_left ? left : right;
    const uint32_t other = is_left ? right : left;
    if (mark == '_' && other != '_') return true;
    if (mark == '-' && other != '-') return true;
    const words_ascii left_kind = words_ascii_of(left);
    const words_ascii right_kind = words_ascii_of(right);
    const words_ascii after_kind = words_ascii_of(after);
    const bool is_low_left = left_kind == WORDS_LOWER || left_kind == WORDS_DIGIT;
    if (is_low_left && right_kind == WORDS_UPPER) return true;
    return left_kind == WORDS_UPPER && right_kind == WORDS_UPPER &&
           (after_kind == WORDS_LOWER || after_kind == WORDS_DIGIT);
}

// The letters around a place of a line: before it, after it, and the one after that, or zero.
static bool words_around(
    const words_line *line, uint32_t column, uint32_t *left, uint32_t *right, uint32_t *after) {
    BK_ASSERT(column > 0);
    BK_ASSERT(column < line->size);
    const bk_reader *reader = line->words->moves->reader;
    bk_letters back = bk_letters_open(reader, (bk_byte){line->start + column});
    if (!bk_letters_back(&back, left)) return false;
    bk_letters ahead = bk_letters_open(reader, (bk_byte){line->start + column});
    if (!bk_letters_next(&ahead, right)) return false;
    *after = 0;
    if (ahead.place.at < line->start + line->size) (void)bk_letters_next(&ahead, after);
    return true;
}

// `_moveWordPartLeft`. `best` is the nearest place that was found, and nothing is looked for past
// it.
static bk_spot words_part_left(const bk_word_classes *words, bk_spot spot, bk_spot best) {
    BK_ASSERT(spot.line.at < bk_line_count(words->moves->reader));
    if (spot.column == 0) {
        if (spot.line.at == 0) return spot;
        const bk_line above = {spot.line.at - 1U};
        return (bk_spot){above, bk_moves_line_bytes(words->moves, above)};
    }
    const words_line line = words_line_of(words, spot.line);
    BK_ASSERT(spot.column <= line.size);
    bk_letters letters = bk_letters_open(words->moves->reader, (bk_byte){line.start + spot.column});
    uint32_t point = 0;
    (void)bk_letters_back(&letters, &point);
    BK_ASSERT(best.line.at == spot.line.at);
    while (letters.place.at > line.start + best.column) {
        const uint32_t column = letters.place.at - line.start;
        BK_ASSERT(column < spot.column);
        uint32_t left = 0;
        uint32_t right = 0;
        uint32_t after = 0;
        if (words_around(&line, column, &left, &right, &after) &&
            words_part_at(left, right, after, true)) {
            return (bk_spot){spot.line, column};
        }
        (void)bk_letters_back(&letters, &point);
    }
    return best;
}

// `_moveWordPartRight`, up to `best`.
static bk_spot words_part_right(const bk_word_classes *words, bk_spot spot, bk_spot best) {
    const words_line line = words_line_of(words, spot.line);
    BK_ASSERT(spot.column <= line.size);
    if (spot.column == line.size) {
        if (spot.line.at + 1U >= bk_line_count(words->moves->reader)) return spot;
        return (bk_spot){{spot.line.at + 1U}, 0};
    }
    bk_letters letters = bk_letters_open(words->moves->reader, (bk_byte){line.start + spot.column});
    uint32_t point = 0;
    (void)bk_letters_next(&letters, &point);
    BK_ASSERT(best.line.at == spot.line.at);
    while (letters.place.at < line.start + best.column) {
        const uint32_t column = letters.place.at - line.start;
        uint32_t left = 0;
        uint32_t right = 0;
        uint32_t after = 0;
        if (words_around(&line, column, &left, &right, &after) &&
            words_part_at(left, right, after, false)) {
            return (bk_spot){spot.line, column};
        }
        (void)bk_letters_next(&letters, &point);
    }
    BK_ASSERT(spot.column < line.size);
    return best;
}

bk_spot bk_words_left(const bk_word_classes *words, bk_spot spot, bk_word_way way, bool has_many) {
    BK_ASSERT(way <= BK_WORD_PART);
    BK_ASSERT(spot.line.at < bk_line_count(words->moves->reader));
    if (way != BK_WORD_PART) return words_left_of(words, spot, way, has_many);
    // `moveWordPartLeft`: the nearest of the starts, the ends and the parts.
    bk_spot best = words_left_of(words, spot, BK_WORD_START, has_many);
    const bk_spot end = words_left_of(words, spot, BK_WORD_END, has_many);
    if (bk_spot_compare(end, best) > 0) best = end;
    const bk_spot part = words_part_left(words, spot, best);
    if (bk_spot_compare(part, best) > 0) best = part;
    return best;
}

bk_spot bk_words_right(const bk_word_classes *words, bk_spot spot, bk_word_way way) {
    BK_ASSERT(way <= BK_WORD_PART);
    BK_ASSERT(spot.line.at < bk_line_count(words->moves->reader));
    if (way != BK_WORD_PART) return words_right_of(words, spot, way);
    bk_spot best = words_right_of(words, spot, BK_WORD_START);
    const bk_spot end = words_right_of(words, spot, BK_WORD_END);
    if (bk_spot_compare(end, best) < 0) best = end;
    const bk_spot part = words_part_right(words, spot, best);
    if (bk_spot_compare(part, best) < 0) best = part;
    return best;
}

// Deletes ----------------------------------------------------------------------------------------

static uint8_t words_byte(const words_line *line, uint32_t column) {
    BK_ASSERT(column < line->size);
    uint8_t byte = 0;
    const uint64_t copied = bk_reader_copy(
        line->words->moves->reader, (bk_byte){line->start + column}, &byte, 1);
    BK_ASSERT(copied == 1U);
    return byte;
}

static bool words_is_blank_at(const words_line *line, uint32_t column) {
    BK_ASSERT(column < line->size);
    BK_ASSERT(line->words != NULL);
    const uint8_t byte = words_byte(line, column);
    return byte == ' ' || byte == '\t';
}

static bk_selection words_range(bk_line from_line, uint32_t from, bk_line to_line, uint32_t to) {
    BK_ASSERT(from_line.at <= to_line.at);
    BK_ASSERT(from_line.at < to_line.at || from <= to);
    return (bk_selection){.anchor = {from_line, from}, .place = {to_line, to}};
}

// Where a delete to the left goes when no word says: the start of the line, or the end of the one
// above.
static bk_spot words_left_end(const bk_word_classes *words, bk_spot place) {
    BK_ASSERT(place.column > 0 || place.line.at > 0);
    BK_ASSERT(place.line.at < bk_line_count(words->moves->reader));
    if (place.column > 0) return (bk_spot){place.line, 0};
    const bk_line above = {place.line.at - 1U};
    return (bk_spot){above, bk_moves_line_bytes(words->moves, above)};
}

bool bk_words_delete_left(const bk_word_classes *words, bk_spot place, bk_word_way way,
    bool is_spacing, bk_selection *range) {
    BK_ASSERT(way == BK_WORD_START || way == BK_WORD_END);
    if (place.line.at == 0 && place.column == 0) return false;
    const words_line line = words_line_of(words, place.line);
    BK_ASSERT(place.column <= line.size);
    if (is_spacing) {
        // `_deleteWordLeftWhitespace`: two blanks or more before the cursor go alone.
        uint32_t blank = place.column;
        while (blank > 0 && words_is_blank_at(&line, blank - 1U)) blank -= 1U;
        if (blank + 2U <= place.column) {
            *range = words_range(place.line, blank, place.line, place.column);
            return true;
        }
    }
    words_found found;
    bool has = words_before(&line, place.column, &found);
    if (way == BK_WORD_END && has && place.column <= found.end) {
        has = words_before(&line, found.start, &found);
    }
    bk_spot to = words_left_end(words, place);
    if (has) to = (bk_spot){place.line, way == BK_WORD_START ? found.start : found.end};
    BK_ASSERT(bk_spot_compare(to, place) <= 0);
    *range = words_range(to.line, to.column, place.line, place.column);
    return true;
}

// Where a delete to the right goes when no word says: the end of the line, or the first word of
// the next one.
static bk_spot words_right_end(
    const bk_word_classes *words, const words_line *line, bk_spot place) {
    const uint32_t lines = bk_line_count(words->moves->reader);
    BK_ASSERT(place.column <= line->size);
    if (place.column < line->size || place.line.at + 1U == lines) {
        return (bk_spot){place.line, line->size};
    }
    const words_line below = words_line_of(words, (bk_line){place.line.at + 1U});
    words_found found;
    BK_ASSERT(below.line.at == place.line.at + 1U);
    if (words_after(&below, 0, &found)) return (bk_spot){below.line, found.start};
    return (bk_spot){below.line, below.size};
}

bool bk_words_delete_right(const bk_word_classes *words, bk_spot place, bk_word_way way,
    bool is_spacing, bk_selection *range) {
    BK_ASSERT(way == BK_WORD_START || way == BK_WORD_END);
    const words_line line = words_line_of(words, place.line);
    const uint32_t lines = bk_line_count(words->moves->reader);
    BK_ASSERT(place.column <= line.size);
    if (place.line.at + 1U == lines && place.column == line.size) return false;
    if (is_spacing) {
        // `_deleteWordRightWhitespace`: the blanks after the cursor go alone.
        uint32_t blank = place.column;
        while (blank < line.size && words_is_blank_at(&line, blank)) blank += 1U;
        if (blank > place.column) {
            *range = words_range(place.line, place.column, place.line, blank);
            return true;
        }
    }
    words_found found;
    bool has = words_after(&line, place.column, &found);
    if (way == BK_WORD_START && has && place.column >= found.start) {
        has = words_after(&line, found.end, &found);
    }
    bk_spot to = words_right_end(words, &line, place);
    if (has) to = (bk_spot){place.line, way == BK_WORD_START ? found.start : found.end};
    BK_ASSERT(bk_spot_compare(place, to) <= 0);
    *range = words_range(place.line, place.column, to.line, to.column);
    return true;
}

// `_deleteInsideWordWhitespace`: a cursor between blanks deletes all of them.
static bool words_inside_blanks(const words_line *line, uint32_t column, bk_selection *range) {
    BK_ASSERT(column <= line->size);
    if (line->size == 0) return false;
    uint32_t left = column > 0 ? column - 1U : 0;
    if (!words_is_blank_at(line, left)) return false;
    uint32_t right = column < line->size - 1U ? column : line->size - 1U;
    if (!words_is_blank_at(line, right)) return false;
    while (left > 0 && words_is_blank_at(line, left - 1U)) left -= 1U;
    while (right + 1U < line->size && words_is_blank_at(line, right + 1U)) right += 1U;
    BK_ASSERT(left <= right);
    *range = words_range(line->line, left, line->line, right + 1U);
    return true;
}

static bk_selection words_with_place(
    const words_line *line, uint32_t column, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= line->size);
    if (column < start) start = column;
    if (column > end) end = column;
    return words_range(line->line, start, line->line, end);
}

// A word and the blanks after it, or those before it when there are none after.
static bk_selection words_with_blanks(
    const words_line *line, uint32_t column, const words_found *found, bool is_word_only) {
    BK_ASSERT(found->end <= line->size);
    uint32_t start = found->start;
    uint32_t end = found->end;
    if (!is_word_only) {
        const uint32_t was = end;
        while (end < line->size && words_is_blank_at(line, end)) end += 1U;
        while (end == was && start > 0 && words_is_blank_at(line, start - 1U)) start -= 1U;
    }
    BK_ASSERT(start <= end);
    return words_with_place(line, column, start, end);
}

// `_deleteInsideWordDetermineDeleteRange` on a line that has letters.
static bk_selection words_inside(const words_line *line, uint32_t column, bool is_word_only) {
    BK_ASSERT(line->size > 0);
    BK_ASSERT(column <= line->size);
    words_found before;
    words_found after;
    const bool has_before = words_before(line, column, &before);
    if (has_before && before.start <= column && column <= before.end) {
        return words_with_blanks(line, column, &before, is_word_only);
    }
    const bool has_after = words_after(line, column, &after);
    if (has_after && after.start <= column && column <= after.end) {
        return words_with_blanks(line, column, &after, is_word_only);
    }
    if (has_before && has_after) return words_with_place(line, column, before.end, after.start);
    if (has_before) return words_with_place(line, column, before.start, before.end);
    if (has_after) return words_with_place(line, column, after.start, after.end);
    return words_with_place(line, column, 0, line->size);
}

bk_selection bk_words_delete_inside(
    const bk_word_classes *words, bk_spot place, bool is_word_only) {
    const words_line line = words_line_of(words, place.line);
    BK_ASSERT(place.column <= line.size);
    BK_ASSERT(line.line.at == place.line.at);
    bk_selection range = words_range(place.line, 0, place.line, 0);
    if (words_inside_blanks(&line, place.column, &range)) {
        // The blanks around the cursor.
    } else if (line.size > 0) {
        range = words_inside(&line, place.column, is_word_only);
    } else if (place.line.at > 0) {
        // An empty line joins the one above, or the one below.
        const bk_line above = {place.line.at - 1U};
        range = words_range(above, bk_moves_line_bytes(words->moves, above), place.line, 0);
    } else if (place.line.at + 1U < bk_line_count(words->moves->reader)) {
        range = words_range(place.line, 0, (bk_line){place.line.at + 1U}, 0);
    }
    return range;
}

// Selecting ---------------------------------------------------------------------------------------

// A first click: the word that the spot touches, or the blanks between two words.
static bk_cursor words_select_first(const words_line *line, uint32_t column) {
    BK_ASSERT(column <= line->size);
    words_found before;
    words_found after;
    const bool has_before = words_before(line, column, &before);
    const bool has_after = words_after(line, column, &after);
    // A word touches the spot at either end; a run of separators only from inside or its start.
    const bool is_before = has_before && before.start <= column &&
                           (column < before.end ||
                               (column == before.end && before.kind == WORDS_WORD));
    const bool is_after = has_after && after.start <= column &&
                          (column < after.end || (column == after.end && after.kind == WORDS_WORD));
    uint32_t start = has_before ? before.end : 0;
    uint32_t end = has_after ? after.start : line->size;
    if (is_before) {
        start = before.start;
        end = before.end;
    } else if (is_after) {
        start = after.start;
        end = after.end;
    }
    BK_ASSERT(start <= end);
    return (bk_cursor){.start_first = {line->line, start},
        .start_last = {line->line, end},
        .place = {line->line, end},
        .start_leftover = 0,
        .leftover = 0,
        .start_kind = BK_START_WORD};
}

static bool words_range_has(const bk_cursor *cursor, bk_spot spot) {
    BK_ASSERT(bk_spot_compare(cursor->start_first, cursor->start_last) <= 0);
    return bk_spot_compare(cursor->start_first, spot) <= 0 &&
           bk_spot_compare(spot, cursor->start_last) <= 0;
}

// A drag: the selection grows to the word under the spot, and keeps the one it started with.
static bk_cursor words_select_drag(const words_line *line, const bk_cursor *cursor, bk_spot spot) {
    BK_ASSERT(spot.line.at == line->line.at);
    words_found before;
    words_found after;
    uint32_t start = spot.column;
    uint32_t end = spot.column;
    const bool has_before = words_before(line, spot.column, &before);
    const bool has_after = words_after(line, spot.column, &after);
    if (has_before && before.kind == WORDS_WORD && before.start < spot.column &&
        spot.column < before.end) {
        start = before.start;
        end = before.end;
    } else if (has_after && after.kind == WORDS_WORD && after.start < spot.column &&
               spot.column < after.end) {
        start = after.start;
        end = after.end;
    }
    uint32_t column = cursor->start_last.column;
    if (!words_range_has(cursor, spot)) {
        const bool is_before = bk_spot_compare(spot, cursor->start_first) <= 0;
        column = is_before ? start : end;
        if (words_range_has(cursor, (bk_spot){spot.line, column})) {
            column = is_before ? cursor->start_last.column : cursor->start_first.column;
        }
    }
    return bk_cursor_moved(cursor, true, (bk_spot){spot.line, column}, 0);
}

bool bk_words_at(const bk_word_classes *words, bk_spot spot, bk_selection *word) {
    BK_ASSERT(spot.line.at < bk_line_count(words->moves->reader));
    BK_ASSERT(word != NULL);
    const words_line line = words_line_of(words, spot.line);
    BK_ASSERT(spot.column <= line.size);
    words_found found;
    bool has = words_before(&line, spot.column, &found) && found.kind == WORDS_WORD &&
               found.start <= spot.column && spot.column <= found.end;
    if (!has) {
        has = words_after(&line, spot.column, &found) && found.kind == WORDS_WORD &&
              found.start <= spot.column && spot.column <= found.end;
    }
    if (has) {
        *word = (bk_selection){.anchor = {spot.line, found.start}, .place = {spot.line, found.end}};
    }
    return has;
}

bk_cursor bk_words_select(
    const bk_word_classes *words, const bk_cursor *cursor, bool is_selecting, bk_spot spot) {
    BK_ASSERT(cursor != NULL);
    BK_ASSERT(spot.line.at < bk_line_count(words->moves->reader));
    const words_line line = words_line_of(words, spot.line);
    if (!is_selecting) return words_select_first(&line, spot.column);
    return words_select_drag(&line, cursor, spot);
}

// Commands ---------------------------------------------------------------------------------------

// `cursorWordAccessibility*` take the usual separators, whatever the settings say.
static bk_name words_separators_for(const bk_editor *editor, bk_word_way way) {
    BK_ASSERT(way <= BK_WORD_PART);
    BK_ASSERT(editor->cursors.count > 0);
    if (way == BK_WORD_ACCESSIBLE) return (bk_name){.text = NULL, .size = 0};
    return editor->settings.word_separators;
}

bk_done bk_words_move(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_WORD_LEFT || command->kind == BK_DO_WORD_RIGHT);
    bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    const bk_word_classes words = bk_words_of(moves, words_separators_for(editor, command->word));
    const bool has_many = cursors->count > 1U;
    bk_cursors_next_start(cursors);
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        const bk_spot place = command->kind == BK_DO_WORD_LEFT
                                  ? bk_words_left(&words, selection.place, command->word, has_many)
                                  : bk_words_right(&words, selection.place, command->word);
        // As `CursorState.fromModelSelection`: a selection of letters, without leftovers.
        const bk_spot anchor = command->is_selecting ? selection.anchor : place;
        bk_cursors_next_add(
            cursors, bk_cursor_of((bk_selection){.anchor = anchor, .place = place}));
    }
    return bk_editor_take(editor);
}

// The range that one delete of a word takes from an empty selection, or false for none.
static bool words_delete_one(const bk_editor *editor, const bk_word_classes *words,
    const bk_do *command, bk_selection selection, bk_selection *range) {
    BK_ASSERT(bk_selection_is_empty(&selection));
    const bk_spot place = selection.place;
    BK_ASSERT(command->kind == BK_DO_WORD_DELETE_LEFT || command->kind == BK_DO_WORD_DELETE_RIGHT);
    const bk_word_way way = command->word == BK_WORD_END ? BK_WORD_END : BK_WORD_START;
    if (command->kind == BK_DO_WORD_DELETE_LEFT) {
        // The pair that the editor has just closed goes, only to this side.
        if (bk_closing_deletes_one(editor, words->moves, selection)) {
            *range = bk_closing_delete_range(editor, words->moves, place);
            return true;
        }
        return bk_words_delete_left(words, place, way, command->is_spacing, range);
    }
    return bk_words_delete_right(words, place, way, command->is_spacing, range);
}

// `Range.compareRangesUsingEnds`, or `compareRangesUsingStarts`.
static int32_t words_compare(bk_selection a, bk_selection b, bool by_ends) {
    const bk_spot a_first = bk_selection_first(&a);
    const bk_spot b_first = bk_selection_first(&b);
    const bk_spot a_last = bk_selection_last(&a);
    const bk_spot b_last = bk_selection_last(&b);
    BK_ASSERT(bk_spot_compare(a_first, a_last) <= 0);
    BK_ASSERT(bk_spot_compare(b_first, b_last) <= 0);
    const int32_t firsts = bk_spot_compare(a_first, b_first);
    const int32_t lasts = bk_spot_compare(a_last, b_last);
    if (by_ends) return lasts != 0 ? lasts : firsts;
    return firsts != 0 ? firsts : lasts;
}

// `deleteWordPartLeft` and `deleteWordPartRight`: of the deletes to the start and to the end of a
// word, and to a part, the one that takes least.
static bk_selection words_delete_part(const bk_editor *editor, const bk_word_classes *words,
    const bk_do *command, bk_selection selection) {
    BK_ASSERT(bk_selection_is_empty(&selection));
    const bool is_left = command->kind == BK_DO_WORD_DELETE_LEFT;
    bk_do start = *command;
    start.word = BK_WORD_START;
    bk_do end = *command;
    end.word = BK_WORD_END;
    bk_selection found[3];
    uint32_t count = 0;
    if (words_delete_one(editor, words, &start, selection, &found[count])) count += 1U;
    if (words_delete_one(editor, words, &end, selection, &found[count])) count += 1U;
    const bk_spot place = selection.place;
    const bk_spot part = is_left ? bk_words_left(words, place, BK_WORD_PART, false)
                                 : bk_words_right(words, place, BK_WORD_PART);
    found[count] = (bk_selection){.anchor = place, .place = part};
    count += 1U;
    BK_ASSERT(count <= 3U);
    // With fewer than three to the left Monaco has none, but then the cursor is at the start of the
    // text and every one of them is empty.
    bk_selection range = found[0];
    for (uint32_t index = 1; index < count; index += 1) {
        const int32_t order = words_compare(found[index], range, is_left);
        if (is_left ? order > 0 : order < 0) range = found[index];
    }
    return range;
}

// `ReplaceCommand` with an empty text over the range of each cursor.
static void words_delete(bk_editor *editor, const bk_moves *moves, const bk_do *command) {
    const bk_word_classes words = bk_words_of(moves, editor->settings.word_separators);
    BK_ASSERT(editor->executor.commands_count == 0);
    BK_ASSERT(editor->cursors.count > 0);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        bk_executor_command(&editor->executor, selection, BK_AFTER_END);
        bk_selection range = selection;
        bool has_range = true;
        if (!bk_selection_is_empty(&selection)) {
            range = selection;
        } else if (command->kind == BK_DO_DELETE_WORD) {
            range = bk_words_delete_inside(&words, selection.place, command->is_word_only);
        } else if (command->word == BK_WORD_PART) {
            range = words_delete_part(editor, &words, command, selection);
        } else {
            has_range = words_delete_one(editor, &words, command, selection, &range);
        }
        if (!has_range) continue;
        const bk_selection ordered = {
            .anchor = bk_selection_first(&range), .place = bk_selection_last(&range)};
        bk_executor_add(&editor->executor, moves->reader, ordered, NULL, 0, false);
    }
}

bk_done bk_words_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_WORD_DELETE_LEFT);
    BK_ASSERT(command->kind <= BK_DO_DELETE_WORD);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    bk_document_group_close(editor->document);
    bk_executor_start(&editor->executor);
    words_delete(editor, &moves, command);
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}
