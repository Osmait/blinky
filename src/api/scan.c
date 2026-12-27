// The part of `blinky.h` about what is written in a text. `docs/budgets/written.md` has its shape.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "language/addresses.h"
#include "language/lookalikes.h"
#include "language/tint_write.h"
#include "language/tints.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LOOKALIKES_ALL (BLK_LOOKALIKE_FOREIGN | BLK_LOOKALIKE_INVISIBLE | BLK_LOOKALIKE_AMBIGUOUS)
#define NAME_BYTES_MAX 64U
#define WORDS (sizeof(((blk_scan *)NULL)->inside) / sizeof(uint32_t))

_Static_assert(BLK_TINT_RGB == (uint32_t)BK_TINT_RGB, "the same number");
_Static_assert(BLK_TINT_HSL == (uint32_t)BK_TINT_HSL, "the same number");
_Static_assert(BLK_TINT_HEX == (uint32_t)BK_TINT_HEX, "the same number");
_Static_assert(BLK_TINT_TEXT_MAX == BK_TINT_TEXT_MAX, "the same number");
_Static_assert(BLK_LOOKALIKE_ALLOWED_MAX == BK_LOOKALIKE_ALLOWED_MAX, "the same number");

// Where one of the three is. `at` is the first field of all of them.
typedef union scan_place {
    uint32_t at;
    bk_addresses addresses;
    bk_tints tints;
    bk_lookalikes lookalikes;
} scan_place;

_Static_assert(
    sizeof(scan_place) <= (WORDS - 1U) * sizeof(uint32_t), "the last one is of the text");
_Static_assert(alignof(scan_place) == alignof(uint32_t), "it starts where the numbers do");
_Static_assert(offsetof(bk_addresses, at) == 0, "the first one");
_Static_assert(offsetof(bk_tints, at) == 0, "the first one");
_Static_assert(offsetof(bk_lookalikes, at) == 0, "the first one");

static blk_result scan_options_check(const blk_lookalike_options *options) {
    BK_ASSERT(options != NULL);
    if (options->kinds > LOOKALIKES_ALL) return BLK_UNSUPPORTED;
    if ((options->languages & ~bk_lookalike_languages()) != 0) return BLK_UNSUPPORTED;
    if (options->allowed_count > BLK_LOOKALIKE_ALLOWED_MAX) return BLK_INVALID;
    if (options->allowed == NULL && options->allowed_count > 0) return BLK_INVALID;
    for (uint32_t index = 1; index < options->allowed_count; index += 1) {
        if (options->allowed[index - 1U] >= options->allowed[index]) return BLK_INVALID;
    }
    BK_ASSERT(options->allowed_count <= BK_LOOKALIKE_ALLOWED_MAX);
    BK_ASSERT(options->kinds <= LOOKALIKES_ALL);
    return BLK_OK;
}

static blk_result scan_options_read(
    blk_lookalike_options *own, const blk_lookalike_options *options) {
    BK_ASSERT(own != NULL);
    if (options == NULL) return BLK_INVALID;
    const blk_result known = bk_app_lookalike_options_read(own, options);
    return known == BLK_OK ? scan_options_check(own) : known;
}

static bk_lookalike_options scan_options(const blk_lookalike_options *options) {
    BK_ASSERT(scan_options_check(options) == BLK_OK);
    BK_ASSERT(options->allowed != NULL || options->allowed_count == 0);
    return (bk_lookalike_options){.allowed = options->allowed,
        .allowed_count = options->allowed_count,
        .languages = options->languages,
        .has_foreign = (options->kinds & BLK_LOOKALIKE_FOREIGN) != 0,
        .has_invisible = (options->kinds & BLK_LOOKALIKE_INVISIBLE) != 0,
        .has_ambiguous = (options->kinds & BLK_LOOKALIKE_AMBIGUOUS) != 0};
}

// A number of the text as it is now, which a scan keeps in its last word. Two versions of a
// document with as many bytes and lines never have the same one. The bytes and the lines are for a
// document that was made where there was another one.
static uint32_t scan_text(const bk_reader *reader) {
    const bk_tree_sums end = bk_reader_end(reader);
    const uint64_t odd = UINT64_C(0x9E3779B97F4A7C15);
    BK_ASSERT(end.of[BK_SUM_BREAKS] <= end.of[BK_SUM_BYTES]);
    BK_ASSERT(WORDS > 1U);
    uint64_t hash = end.of[BK_SUM_BYTES] * odd;
    hash = (hash ^ (hash >> 32U) ^ end.of[BK_SUM_BREAKS]) * odd;
    return (uint32_t)(hash >> 32U) + reader->number;
}

static void scan_keep(blk_scan *scan, const scan_place *place) {
    BK_ASSERT(scan->what <= BLK_SCAN_LOOKALIKES);
    BK_ASSERT(sizeof(*place) < sizeof(scan->inside));
    bk_memory_copy(scan->inside, place, sizeof(*place));
}

blk_result blk_scan_open(const blk_text *text, uint32_t what, uint32_t line, blk_scan *scan) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(scan != NULL);
    const bk_reader *reader = bk_api_reader(text);
    const blk_result known = bk_app_scan_fits(scan);
    if (known != BLK_OK) return known;
    if (what > BLK_SCAN_LOOKALIKES) return BLK_UNSUPPORTED;
    if (line > bk_reader_end(reader).of[BK_SUM_BREAKS]) return BLK_INVALID;
    const bk_line start = {line};
    scan_place place = {.addresses = {.at = 0}};
    if (what == BLK_SCAN_ADDRESSES) place.addresses = bk_addresses_open(reader, start);
    if (what == BLK_SCAN_TINTS) place.tints = bk_tints_open(reader, start);
    if (what == BLK_SCAN_LOOKALIKES) place.lookalikes = bk_lookalikes_open(reader, start);
    blk_scan own = {.what = what};
    own.inside[WORDS - 1U] = scan_text(reader);
    scan_keep(&own, &place);
    bk_app_scan_write(scan, &own);
    return BLK_OK;
}

// What each of the three answers, with the same numbers.
_Static_assert((uint32_t)BK_ADDRESSES_FOUND == (uint32_t)BK_TINTS_FOUND, "the same number");
_Static_assert((uint32_t)BK_ADDRESSES_FOUND == (uint32_t)BK_LOOKALIKES_FOUND, "the same number");
_Static_assert((uint32_t)BK_ADDRESSES_MORE == (uint32_t)BK_TINTS_MORE, "the same number");
_Static_assert((uint32_t)BK_ADDRESSES_MORE == (uint32_t)BK_LOOKALIKES_MORE, "the same number");

static blk_result scan_answer(uint32_t state) {
    BK_ASSERT(state <= (uint32_t)BK_ADDRESSES_DONE);
    BK_ASSERT((uint32_t)BK_ADDRESSES_DONE == (uint32_t)BK_TINTS_DONE);
    if (state == (uint32_t)BK_ADDRESSES_FOUND) return BLK_OK;
    return state == (uint32_t)BK_ADDRESSES_MORE ? BLK_BUSY : BLK_NOTHING_TO_DO;
}

static uint32_t scan_address(const bk_reader *reader, bk_addresses *addresses, uint32_t to,
    uint32_t *bytes, blk_scan_found *found) {
    bk_address address = {.start = 0};
    const bk_addresses_state state = bk_addresses_next(reader, addresses, to, bytes, &address);
    BK_ASSERT(address.start <= address.end);
    BK_ASSERT(address.end <= to);
    *found = (blk_scan_found){.range = {.start = address.start, .end = address.end}};
    return (uint32_t)state;
}

static uint32_t scan_tint(
    const bk_reader *reader, bk_tints *tints, uint32_t to, uint32_t *bytes, blk_scan_found *found) {
    bk_tint_found tint = {.start = 0};
    const bk_tints_state state = bk_tints_next(reader, tints, to, bytes, &tint);
    BK_ASSERT(tint.start <= tint.end);
    BK_ASSERT(tint.end <= to);
    *found = (blk_scan_found){.range = {.start = tint.start, .end = tint.end},
        .tint = {.red = tint.tint.red,
            .green = tint.tint.green,
            .blue = tint.tint.blue,
            .alpha = tint.tint.alpha}};
    return (uint32_t)state;
}

static uint32_t scan_lookalike(const bk_reader *reader, const blk_lookalike_options *options,
    bk_lookalikes *lookalikes, uint32_t to, uint32_t *bytes, blk_scan_found *found) {
    static const uint32_t bits[] = {
        0, BLK_LOOKALIKE_FOREIGN, BLK_LOOKALIKE_INVISIBLE, BLK_LOOKALIKE_AMBIGUOUS};
    const bk_lookalike_options inside = scan_options(options);
    bk_lookalike letter = {.start = 0};
    const bk_lookalikes_state state = bk_lookalikes_next(
        reader, &inside, lookalikes, to, bytes, &letter);
    BK_ASSERT(letter.start <= letter.end);
    BK_ASSERT(letter.kind <= BK_LOOKALIKE_AMBIGUOUS);
    *found = (blk_scan_found){.range = {.start = letter.start, .end = letter.end},
        .lookalike = bits[letter.kind],
        .looks_like = letter.like};
    return (uint32_t)state;
}

// Where a line starts, or the end of the text.
static bool scan_end_is_good(const bk_reader *reader, uint64_t to) {
    const bk_tree_sums end = bk_reader_end(reader);
    BK_ASSERT(end.of[BK_SUM_BREAKS] <= end.of[BK_SUM_BYTES]);
    if (to >= end.of[BK_SUM_BYTES]) return to == end.of[BK_SUM_BYTES];
    if (!bk_reader_is_place(reader, (uint32_t)to)) return false;
    const bk_line line = {bk_reader_place(reader, (bk_byte){(uint32_t)to}).of[BK_SUM_BREAKS]};
    BK_ASSERT(line.at <= end.of[BK_SUM_BREAKS]);
    return bk_reader_line(reader, line).start == to;
}

blk_result blk_scan_next(const blk_text *text, blk_scan *scan, const blk_lookalike_options *options,
    uint64_t to, uint64_t *bytes, blk_scan_found *found) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(scan != NULL);
    BK_ASSERT(bytes != NULL);
    BK_ASSERT(found != NULL);
    const bk_reader *reader = bk_api_reader(text);
    blk_scan own;
    const blk_result known = bk_app_scan_read(&own, scan);
    if (known != BLK_OK) return known;
    if (own.what > BLK_SCAN_LOOKALIKES) return BLK_UNSUPPORTED;
    if (own.inside[WORDS - 1U] != scan_text(reader)) return BLK_INVALID;
    blk_lookalike_options asked = {.kinds = 0};
    const bool is_asked = own.what == BLK_SCAN_LOOKALIKES;
    if (is_asked) {
        const blk_result read = scan_options_read(&asked, options);
        if (read != BLK_OK) return read;
    }
    if (!scan_end_is_good(reader, to)) return BLK_INVALID;
    scan_place place;
    bk_memory_copy(&place, own.inside, sizeof(place));
    if (place.at > to || !bk_reader_is_place(reader, place.at)) return BLK_INVALID;
    const uint32_t end = (uint32_t)to;
    const uint32_t most = *bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)*bytes;
    uint32_t left = most;
    uint32_t state = 0;
    if (own.what == BLK_SCAN_ADDRESSES) {
        state = scan_address(reader, &place.addresses, end, &left, found);
    } else if (own.what == BLK_SCAN_TINTS) {
        state = scan_tint(reader, &place.tints, end, &left, found);
    } else {
        state = scan_lookalike(reader, &asked, &place.lookalikes, end, &left, found);
    }
    *bytes -= most - left;
    scan_keep(&own, &place);
    bk_app_scan_write(scan, &own);
    return scan_answer(state);
}

blk_result blk_tint_write(
    const blk_tint *tint, uint32_t form, uint8_t text[BLK_TINT_TEXT_MAX], uint32_t *text_bytes) {
    BK_ASSERT(tint != NULL);
    BK_ASSERT(text_bytes != NULL);
    if (form > BLK_TINT_HEX || tint->reserved != 0) return BLK_UNSUPPORTED;
    if (tint->alpha > BK_TINT_ALPHA_MAX) return BLK_INVALID;
    const bk_tint inside = {
        .red = tint->red, .green = tint->green, .blue = tint->blue, .alpha = (uint16_t)tint->alpha};
    *text_bytes = bk_tint_write(&inside, (bk_tint_form)form, (char *)text);
    return BLK_OK;
}

uint32_t blk_lookalike_language(const char *name, uint64_t name_bytes) {
    BK_ASSERT(name != NULL || name_bytes == 0);
    BK_ASSERT(NAME_BYTES_MAX > 0);
    if (name_bytes > NAME_BYTES_MAX) return 0;
    return bk_lookalike_language(name, (uint32_t)name_bytes);
}

const char *blk_lookalike_language_name(uint32_t language) {
    BK_ASSERT(bk_lookalike_languages() != 0);
    if (language == 0 || (language & (language - 1U)) != 0) return NULL;
    if ((language & bk_lookalike_languages()) == 0) return NULL;
    const char *name = bk_lookalike_language_name(language);
    BK_ASSERT(name[0] != 0);
    return name;
}

uint32_t blk_lookalike_usual_in(const blk_lookalike_options *options, uint32_t letter) {
    BK_ASSERT(options != NULL);
    blk_lookalike_options own;
    if (scan_options_read(&own, options) != BLK_OK || letter > 0x10FFFFU) return 0;
    const bk_lookalike_options inside = scan_options(&own);
    const uint32_t usual = bk_lookalike_usual_in(&inside, letter);
    BK_ASSERT((usual & ~bk_lookalike_languages()) == 0);
    return usual;
}
