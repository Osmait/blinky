// Finds a literal text, a part in each call. `docs/budgets/search.md` has the rules.
#pragma once

#include "base/bytes.h"
#include "base/result.h"
#include "base/units.h"
#include "text/reader.h"
#include "text/search_repeat.h"

#include <stdbool.h>
#include <stdint.h>

/// Everything here belongs to the app, and has to last as long as the search.
typedef struct bk_search_options {
    const uint8_t *pattern; // With `\n` in each line break, as the document has them.
    uint32_t pattern_bytes;
    bool ignores_case; // `bk_fold` says which letters are the same.
    // Only whole words: the letters that end one, besides spaces and line breaks. NULL for any.
    const uint8_t *separators;
    uint32_t separators_bytes;
    bk_byte start; // Both ends are places of the text.
    bk_byte end;
    // A word also starts where the range does, or ends there. If not, what is out of the range
    // says.
    bool is_start_apart;
    bool is_end_apart;
} bk_search_options;

/// The letters that end a word. The ones of ASCII are also bits, because each match asks for them.
typedef struct bk_word_ends {
    const uint8_t *separators; // Of the app.
    uint32_t separators_bytes;
    uint64_t ascii[2];
} bk_word_ends;

/// Besides the separators, the blanks and the line breaks. The separators are UTF-8.
bk_word_ends bk_word_ends_of(const uint8_t *separators, uint32_t separators_bytes);
bool bk_word_ends_has(const bk_word_ends *ends, uint32_t point);

typedef struct bk_search {
    bk_reader reader; // Of a snapshot, or of a document until its next change or question of room.
    bk_reader_near near;
    bk_search_options options;
    bk_word_ends ends;
    bk_byte_pair pair;  // What every match has. The first byte is in its first letter.
    uint32_t bytes_min; // Of a match. Ignoring the case, a letter may have another size.
    uint32_t bytes_max;
    uint32_t at;
    // What it may still compare at places that are not a match before it goes letter by letter, and
    // for how many bytes it goes so.
    uint64_t spare_bytes;
    uint32_t careful_bytes;
    bk_search_walk walk;
    bk_search_repeat repeat; // Without letters until it is needed.
    uint64_t done_bytes;     // Of all the calls: what they looked at, and as many as the rest took.
} bk_search;

typedef struct bk_match {
    bk_byte start;
    bk_byte end;
} bk_match;

typedef enum bk_search_state {
    BK_SEARCH_END,   // There are no more.
    BK_SEARCH_FOUND, // The next call looks for the one after it.
    BK_SEARCH_MORE,  // It did its work, and there is text left.
} bk_search_state;

/// BK_LIMIT_REACHED if the pattern has more than 256 MiB. BK_INVALID if the pattern is empty or
/// is not UTF-8, or if the range is not one of the text.
bk_result bk_search_open(
    const bk_reader *reader, const bk_search_options *options, bk_search *opened);

/// The same search in another range of the same text, whose ends are places of it. What was
/// prepared for the pattern stays. With `is_apart`, words start and end where the range does.
void bk_search_range_set(bk_search *search, bk_byte start, bk_byte end, bool is_apart);

/// It goes letter by letter from now on, as it does by itself when many places are nearly a match.
/// What it finds is the same.
void bk_search_careful(bk_search *search);

/// The same text is in another place: a document that is asked for room may move its letters.
void bk_search_reader_set(bk_search *search, const bk_reader *reader);

/// Looks at `work_bytes` more or less, and at one place at least.
bk_search_state bk_search_next(bk_search *search, uint32_t work_bytes, bk_match *match);
