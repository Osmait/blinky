// What is written in a text: links, colours and letters that look like others, with only
// `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct page {
    app_memory memory;
    blk_document *document;
    const blk_text *text;
    uint64_t bytes;
} page;

static void page_open(page *self, const char *text) {
    *self = (page){.memory = {.allocations = 0}, .bytes = strlen(text)};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = self->bytes,
        .text_bytes_max = 4096};
    TEST_CHECK(blk_document_create(&options, &self->document) == BLK_OK);
    self->text = blk_document_text(self->document);
}

static void page_close(page *self) {
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static blk_scan scan_open(const page *self, uint32_t what, uint32_t line) {
    blk_scan scan = {.size = sizeof(scan)};
    TEST_CHECK(blk_scan_open(self->text, what, line, &scan) == BLK_OK);
    TEST_CHECK(scan.what == what);
    return scan;
}

// The next one, reading a few bytes in each call.
static blk_result scan_next(
    const page *self, blk_scan *scan, const blk_lookalike_options *options, blk_scan_found *found) {
    for (uint32_t call = 0; call < 10000U; call += 1) {
        uint64_t bytes = 8;
        const blk_result result = blk_scan_next(
            self->text, scan, options, self->bytes, &bytes, found);
        TEST_CHECK(bytes <= 8);
        if (result != BLK_BUSY) return result;
    }
    return BLK_BUSY;
}

static void range_is(const blk_scan_found *found, uint64_t start, uint64_t end) {
    TEST_CHECK(found->range.start == start);
    TEST_CHECK(found->range.end == end);
}

static void the_links_of_a_text(void) {
    page self;
    page_open(&self, "see (https://a.b/c).\nnothing\nhttp://d.e");
    blk_scan scan = scan_open(&self, BLK_SCAN_ADDRESSES, 0);
    blk_scan_found found;
    TEST_CHECK(scan_next(&self, &scan, NULL, &found) == BLK_OK);
    range_is(&found, 5, 18);
    TEST_CHECK(scan_next(&self, &scan, NULL, &found) == BLK_OK);
    range_is(&found, 29, 39);
    TEST_CHECK(scan_next(&self, &scan, NULL, &found) == BLK_NOTHING_TO_DO);
    // Only some lines: from the second one to the end of it.
    scan = scan_open(&self, BLK_SCAN_ADDRESSES, 1);
    uint64_t bytes = 4096;
    TEST_CHECK(blk_scan_next(self.text, &scan, NULL, 29, &bytes, &found) == BLK_NOTHING_TO_DO);
    TEST_CHECK(bytes < 4096);
    page_close(&self);
}

static void the_colours_of_a_text(void) {
    page self;
    page_open(&self, "a: #ff8800;\nb: rgba(1, 2, 3, 0.5)");
    blk_scan scan = scan_open(&self, BLK_SCAN_TINTS, 0);
    blk_scan_found found;
    TEST_CHECK(scan_next(&self, &scan, NULL, &found) == BLK_OK);
    range_is(&found, 3, 10);
    TEST_CHECK(found.tint.red == 255);
    TEST_CHECK(found.tint.green == 136);
    TEST_CHECK(found.tint.blue == 0);
    TEST_CHECK(found.tint.alpha == 1000);
    TEST_CHECK(scan_next(&self, &scan, NULL, &found) == BLK_OK);
    TEST_CHECK(found.tint.blue == 3);
    TEST_CHECK(found.tint.alpha == 500);
    uint8_t text[BLK_TINT_TEXT_MAX];
    uint32_t size = 0;
    TEST_CHECK(blk_tint_write(&found.tint, BLK_TINT_RGB, text, &size) == BLK_OK);
    TEST_CHECK(size == strlen("rgba(1, 2, 3, 0.5)"));
    TEST_CHECK(memcmp(text, "rgba(1, 2, 3, 0.5)", size) == 0);
    TEST_CHECK(blk_tint_write(&found.tint, BLK_TINT_HEX + 1U, text, &size) == BLK_UNSUPPORTED);
    found.tint.reserved = 1;
    TEST_CHECK(blk_tint_write(&found.tint, BLK_TINT_HEX, text, &size) == BLK_UNSUPPORTED);
    found.tint.reserved = 0;
    found.tint.alpha = 1001;
    TEST_CHECK(blk_tint_write(&found.tint, BLK_TINT_HEX, text, &size) == BLK_INVALID);
    TEST_CHECK(scan_next(&self, &scan, NULL, &found) == BLK_NOTHING_TO_DO);
    page_close(&self);
}

static void letters_that_look_like_others(void) {
    page self;
    page_open(&self, "a\xD0\xB0 \xC2\xAD"); // A Cyrillic letter as `a`, and a soft hyphen.
    blk_lookalike_options options = {
        .size = sizeof(options), .kinds = BLK_LOOKALIKE_INVISIBLE | BLK_LOOKALIKE_AMBIGUOUS};
    blk_scan scan = scan_open(&self, BLK_SCAN_LOOKALIKES, 0);
    blk_scan_found found;
    TEST_CHECK(scan_next(&self, &scan, &options, &found) == BLK_OK);
    range_is(&found, 1, 3);
    TEST_CHECK(found.lookalike == BLK_LOOKALIKE_AMBIGUOUS);
    TEST_CHECK(found.looks_like == 'a');
    TEST_CHECK(scan_next(&self, &scan, &options, &found) == BLK_OK);
    range_is(&found, 4, 6);
    TEST_CHECK(found.lookalike == BLK_LOOKALIKE_INVISIBLE);
    TEST_CHECK(scan_next(&self, &scan, &options, &found) == BLK_NOTHING_TO_DO);
    // In Russian it is a usual letter.
    const uint32_t russian = blk_lookalike_language("ru", 2);
    TEST_CHECK(russian != 0);
    TEST_CHECK(strcmp(blk_lookalike_language_name(russian), "ru") == 0);
    TEST_CHECK((blk_lookalike_usual_in(&options, 0x430) & russian) != 0);
    options.languages = russian;
    scan = scan_open(&self, BLK_SCAN_LOOKALIKES, 0);
    TEST_CHECK(scan_next(&self, &scan, &options, &found) == BLK_OK);
    range_is(&found, 4, 6);
    // And this one is allowed.
    static const uint32_t allowed[] = {0xAD};
    options.allowed = allowed;
    options.allowed_count = 1;
    scan = scan_open(&self, BLK_SCAN_LOOKALIKES, 0);
    TEST_CHECK(scan_next(&self, &scan, &options, &found) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_lookalike_language("nothing", 7) == 0);
    TEST_CHECK(blk_lookalike_language_name(0) == NULL);
    TEST_CHECK(blk_lookalike_language_name(russian | 1U) == NULL);
    page_close(&self);
}

// Starts one that is not over in the address of the first line, and goes on with it in `other`.
static blk_result scan_in_another(const page *self, const blk_text *other, uint32_t what) {
    static const blk_lookalike_options options = {
        .size = sizeof(options), .kinds = BLK_LOOKALIKE_AMBIGUOUS};
    blk_scan scan = scan_open(self, what, 0);
    const blk_scan before = scan;
    blk_scan_found found;
    uint64_t bytes = 9;
    TEST_CHECK(blk_scan_next(self->text, &scan, &options, self->bytes, &bytes, &found) == BLK_BUSY);
    TEST_CHECK(memcmp(&scan, &before, sizeof(scan)) != 0);
    bytes = 100;
    const blk_result result = blk_scan_next(other, &scan, &options, self->bytes, &bytes, &found);
    TEST_CHECK((bytes == 100) == (result == BLK_INVALID));
    if (result != BLK_OK) return result;
    blk_place place;
    TEST_CHECK(blk_text_place(other, found.range.start, &place) == BLK_OK);
    TEST_CHECK(blk_text_place(other, found.range.end, &place) == BLK_OK);
    return result;
}

// The place where a scan is may also be one of another text, with as many bytes (#606).
static void a_scan_is_of_one_text(void) {
    for (uint32_t what = BLK_SCAN_ADDRESSES; what <= BLK_SCAN_LOOKALIKES; what += 1) {
        page self;
        page other;
        page_open(&self, " https://x");
        page_open(&other, "\xC3\xA9"
                          "12345678");
        const blk_result found = what == BLK_SCAN_ADDRESSES ? BLK_OK : BLK_NOTHING_TO_DO;
        TEST_CHECK(scan_in_another(&self, self.text, what) == found);
        TEST_CHECK(scan_in_another(&self, other.text, what) == BLK_INVALID);
        page_close(&other);
        // The same text in another document, and then the same document with as many bytes.
        page_open(&other, " https://x");
        TEST_CHECK(scan_in_another(&self, other.text, what) == BLK_INVALID);
        blk_snapshot *snapshot = NULL;
        TEST_CHECK(blk_snapshot_take(self.document, &snapshot) == BLK_OK);
        TEST_CHECK(scan_in_another(&self, blk_snapshot_text(snapshot), what) == found);
        blk_scan scan = scan_open(&self, what, 0);
        const blk_edit edit = {.end = 2, .text = (const uint8_t *)"\xC3\xA9", .text_bytes = 2};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
        const blk_text *now = blk_document_text(self.document);
        const blk_lookalike_options options = {.size = sizeof(options)};
        blk_scan_found any;
        uint64_t bytes = 100;
        TEST_CHECK(blk_scan_next(now, &scan, &options, 10, &bytes, &any) == BLK_INVALID);
        TEST_CHECK(bytes == 100);
        // The snapshot is still the text that it was of.
        TEST_CHECK(
            blk_scan_next(blk_snapshot_text(snapshot), &scan, &options, 10, &bytes, &any) == found);
        blk_snapshot_release(snapshot);
        page_close(&other);
        page_close(&self);
    }
}

static void what_is_asked_is_checked(void) {
    page self;
    page_open(&self, "\xC3\xB1 #123\nb");
    blk_scan scan = {.size = sizeof(scan) - 1U};
    TEST_CHECK(blk_scan_open(self.text, BLK_SCAN_TINTS, 0, &scan) == BLK_INVALID);
    scan.size = sizeof(scan);
    TEST_CHECK(blk_scan_open(self.text, 3, 0, &scan) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_scan_open(self.text, BLK_SCAN_TINTS, 2, &scan) == BLK_INVALID);
    TEST_CHECK(blk_scan_open(self.text, BLK_SCAN_LOOKALIKES, 0, &scan) == BLK_OK);
    blk_scan_found found;
    uint64_t bytes = 100;
    TEST_CHECK(blk_scan_next(self.text, &scan, NULL, 9, &bytes, &found) == BLK_INVALID);
    static const uint32_t turned[] = {2, 1};
    const blk_lookalike_options options = {
        .size = sizeof(options), .allowed = turned, .allowed_count = 2};
    TEST_CHECK(blk_scan_next(self.text, &scan, &options, 9, &bytes, &found) == BLK_INVALID);
    // The end has to be where a line starts, or the end of the text.
    TEST_CHECK(blk_scan_open(self.text, BLK_SCAN_TINTS, 0, &scan) == BLK_OK);
    static const uint64_t ends[] = {1, 3, 10, UINT64_MAX};
    for (uint32_t index = 0; index < 4U; index += 1) {
        TEST_CHECK(
            blk_scan_next(self.text, &scan, NULL, ends[index], &bytes, &found) == BLK_INVALID);
    }
    TEST_CHECK(blk_scan_next(self.text, &scan, NULL, 8, &bytes, &found) == BLK_OK);
    // One that went past it.
    TEST_CHECK(blk_scan_next(self.text, &scan, NULL, 0, &bytes, &found) == BLK_INVALID);
    page_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_links_of_a_text),
        TEST_CASE(the_colours_of_a_text),
        TEST_CASE(letters_that_look_like_others),
        TEST_CASE(a_scan_is_of_one_text),
        TEST_CASE(what_is_asked_is_checked),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
