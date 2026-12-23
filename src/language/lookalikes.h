// The letters of a text that may not be what they seem: the ones that are not seen, the ones that
// look like one of ASCII, or any that is not of ASCII. `UnicodeTextModelHighlighter` of Monaco.
//
// It reads the text once, in steps, and keeps nothing but where it is.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// What is known of a word looks at up to so many bytes to each side of a letter.
#define BK_LOOKALIKE_WORD_BYTES 512U
/// How many letters may be always allowed.
#define BK_LOOKALIKE_ALLOWED_MAX 256U

typedef enum bk_lookalike_kind {
    BK_LOOKALIKE_NONE,
    BK_LOOKALIKE_FOREIGN, // Any that is not of ASCII.
    BK_LOOKALIKE_INVISIBLE,
    BK_LOOKALIKE_AMBIGUOUS,
} bk_lookalike_kind;

typedef struct bk_lookalike_options {
    const uint32_t *allowed; // `allowedCharacters`, in order. They live as long as the search.
    uint32_t allowed_count;  // Up to `BK_LOOKALIKE_ALLOWED_MAX`.
    uint32_t languages;      // `allowedLocales`: bits of `bk_lookalike_language`, or zero.
    bool has_foreign;        // `nonBasicASCII`. The other two say nothing then.
    bool has_invisible;      // `invisibleCharacters`.
    bool has_ambiguous;      // `ambiguousCharacters`.
} bk_lookalike_options;

typedef struct bk_lookalike {
    uint32_t start; // Bytes of the text.
    uint32_t end;
    bk_lookalike_kind kind;
    uint32_t like; // The letter of ASCII, if it is an ambiguous one.
} bk_lookalike;

/// What is known of the word around the last letter that was looked at.
typedef struct bk_lookalike_word {
    uint32_t start;
    uint32_t end;  // Zero if there is none.
    bool is_plain; // It has no letter of ASCII, and has one that is clearly of another alphabet.
} bk_lookalike_word;

/// Where the reading is. The text is the same until it ends: after an edit, it starts again from
/// the line that changed.
typedef struct bk_lookalikes {
    uint32_t at; // The next byte to read.
    bk_lookalike_word word;
} bk_lookalikes;

typedef enum bk_lookalikes_state {
    BK_LOOKALIKES_FOUND,
    BK_LOOKALIKES_MORE, // It read `bytes` and there is more text.
    BK_LOOKALIKES_DONE, // There are no more up to `to`.
} bk_lookalikes_state;

/// The bit of a language, as `es` or `pt-BR`, or zero if there is nothing special for it.
uint32_t bk_lookalike_language(const char *name, uint32_t name_bytes);
/// The bits of all of them.
uint32_t bk_lookalike_languages(void);
/// The name of a language, by its bit.
const char *bk_lookalike_language_name(uint32_t language);

/// What one letter is by itself: `computeUnicodeHighlightReason`. `like` is zero if it is not an
/// ambiguous one.
bk_lookalike_kind bk_lookalike_of(
    const bk_lookalike_options *options, uint32_t point, uint32_t *like);

/// In how many of the languages it would not be an ambiguous one, besides the ones that are
/// allowed: their bits.
uint32_t bk_lookalike_usual_in(const bk_lookalike_options *options, uint32_t point);

/// From the start of a line.
bk_lookalikes bk_lookalikes_open(const bk_reader *reader, bk_line line);

/// The next one before `to`, which is the start of a line or the end of the text. `bytes` is how
/// many it may read, and it goes down with what was read.
bk_lookalikes_state bk_lookalikes_next(const bk_reader *reader, const bk_lookalike_options *options,
    bk_lookalikes *lookalikes, uint32_t to, uint32_t *bytes, bk_lookalike *found);
