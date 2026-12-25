// What is known of a page when its bytes are read: where it starts and ends exactly, how many
// lines it has, and whether it can be edited. Nothing here has a state, so any thread may do it.
//
// A page is some bytes of the file. The place where it starts was chosen without reading, so it may
// be inside of a letter or of a `\r\n`. Then it moves forward, to the end of that letter or of that
// line break. Both pages see the same bytes around the cut, so they agree. The first page starts
// after the byte order mark, if the file has one.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// How many bytes around a cut say where it goes.
#define BK_LARGE_MARGIN_BYTES 4U

/// What a page is, once it was read.
#define BK_LARGE_KNOWN 1U     // Its lines are counted, and its sum.
#define BK_LARGE_SETTLED 2U   // Its start does not move any more. The first page has it too.
#define BK_LARGE_INVALID 4U   // It has something that is not UTF-8.
#define BK_LARGE_MIXED 8U     // Its lines do not end all in the same way, or some with `\r` alone.
#define BK_LARGE_PAIRS 16U    // All of its lines end with `\r\n`, and it has one at least.
#define BK_LARGE_AFTER_CR 32U // A `\r` alone is just before it.
#define BK_LARGE_EDITED 64U   // Its text is not the one of the file.
#define BK_LARGE_GONE 128U    // Somebody deleted it whole, and undo may bring it back.
// It ends with a `\r` alone, and what comes after it is not the one of the file any more. It is
// saved with a `\n` after it, or both together could be one line break where there were two.
#define BK_LARGE_PLUS 256U
#define BK_LARGE_FLAGS 511U
/// The ones that the bytes say.
#define BK_LARGE_OF_BYTES (BK_LARGE_INVALID | BK_LARGE_MIXED | BK_LARGE_PAIRS | BK_LARGE_AFTER_CR)
/// Only in an answer: most of its lines end with `\r\n`.
#define BK_LARGE_MOST_PAIRS 512U
/// The same: its last byte is a `\r`, and the next one is not its `\n`.
#define BK_LARGE_ENDS_CR 1024U

/// What has to be read. The places are bytes of the file.
typedef struct bk_large_question {
    uint64_t from; // Where the page starts, and where it ends, as far as is known.
    uint64_t to;
    uint64_t read_from; // What to read, with what goes around.
    uint64_t read_to;
    bool is_settled;     // Its start does not move.
    bool is_end_settled; // Its end does not either.
} bk_large_question;

typedef struct bk_large_counted {
    uint64_t from;
    uint64_t to;
    uint32_t breaks;
    uint32_t sum;   // Of its bytes, to know if they are others later. Never zero.
    uint32_t flags; // Without the ones that are of the table and not of the bytes.
} bk_large_counted;

/// `bytes` are the ones from `read_from` to `read_to`.
bk_large_counted bk_large_count(const bk_large_question *question, const uint8_t *bytes);

/// How far a page was read, in the bytes of the file and in the ones of its text: inside there is
/// only `\n`, and U+FFFD where there is no letter.
typedef struct bk_large_walked {
    uint32_t raw;
    uint32_t text;
} bk_large_walked;

/// Writes the text of a page, and stops at the first letter that starts at `max.raw` or after it,
/// or whose text would end after `max.text`. No page has a text longer than three times its bytes.
/// With `to` NULL it only counts.
bk_large_walked bk_large_text_write(
    const uint8_t *raw, uint32_t raw_bytes, bk_large_walked max, uint8_t *to);
