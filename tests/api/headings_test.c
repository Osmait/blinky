// The headings of a text, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct page {
    app_memory memory;
    blk_document *document;
    blk_languages *languages;
    const char *text;
} page;

static void page_open(page *self, const char *text) {
    *self = (page){.memory = {.allocations = 0}, .text = text};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 4096};
    TEST_CHECK(blk_document_create(&options, &self->document) == BLK_OK);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
}

static void page_close(page *self) {
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

static blk_result headings_create(
    page *self, uint32_t flags, const char *pattern, blk_headings **headings) {
    const blk_headings_options options = {.size = sizeof(options),
        .flags = flags,
        .allocator = app_allocator(&self->memory),
        .pattern = {
            .text = (const uint8_t *)pattern, .text_bytes = pattern == NULL ? 0 : strlen(pattern)}};
    return blk_headings_create(&options, headings);
}

static void next_is(page *self, blk_headings *headings, const char *label, uint32_t is_mark) {
    blk_heading heading;
    blk_result result = BLK_BUSY;
    for (uint32_t call = 0; call < 10000U && result == BLK_BUSY; call += 1) {
        result = blk_headings_next(headings, 1, &heading);
    }
    if (label == NULL) {
        TEST_CHECK(result == BLK_NOTHING_TO_DO);
        return;
    }
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(heading.is_mark == is_mark);
    TEST_CHECK(heading.label.end - heading.label.start == strlen(label));
    TEST_CHECK(memcmp(&self->text[heading.label.start], label, strlen(label)) == 0);
}

static void regions_and_marks(void) {
    page self;
    page_open(&self, "// #region One\n/* MARK: - Two */\n// #endregion\n// MARK: Three\n");
    blk_headings *headings = NULL;
    TEST_CHECK(headings_create(&self, BLK_HEADINGS_REGIONS | BLK_HEADINGS_MARKS, NULL, &headings) ==
               BLK_OK);
    blk_heading heading;
    TEST_CHECK(blk_headings_next(headings, 1, &heading) == BLK_INVALID); // It has no text yet.
    const blk_text *text = blk_document_text(self.document);
    for (uint32_t turn = 0; turn < 2U; turn += 1) { // As many times as an app wants.
        TEST_CHECK(blk_headings_open(headings, text, self.languages, 0) == BLK_OK);
        next_is(&self, headings, "One", 0);
        next_is(&self, headings, "Two", 1);
        next_is(&self, headings, "Three", 1);
        next_is(&self, headings, NULL, 0);
    }
    // Without a language nobody knows what a region or a comment is.
    TEST_CHECK(blk_headings_open(headings, text, NULL, 0) == BLK_OK);
    next_is(&self, headings, "Two */", 1);
    TEST_CHECK(blk_headings_open(headings, text, self.languages, 1) == BLK_INVALID);
    blk_headings_destroy(headings);
    page_close(&self);
}

static void only_some_of_them(void) {
    page self;
    page_open(&self, "// #region One\n// MARK: Two\n// PART: Three\n");
    const blk_text *text = blk_document_text(self.document);
    blk_headings *headings = NULL;
    TEST_CHECK(headings_create(&self, BLK_HEADINGS_REGIONS, NULL, &headings) == BLK_OK);
    TEST_CHECK(blk_headings_open(headings, text, self.languages, 0) == BLK_OK);
    next_is(&self, headings, "One", 0);
    next_is(&self, headings, NULL, 0);
    blk_headings_destroy(headings);
    TEST_CHECK(
        headings_create(&self, BLK_HEADINGS_MARKS, "PART: (?<label>.*)", &headings) == BLK_OK);
    TEST_CHECK(blk_headings_open(headings, text, self.languages, 0) == BLK_OK);
    next_is(&self, headings, "Three", 1);
    next_is(&self, headings, NULL, 0);
    blk_headings_destroy(headings);
    page_close(&self);
}

static void what_makes_no_sense(void) {
    page self;
    page_open(&self, "text");
    blk_headings *headings = NULL;
    TEST_CHECK(headings_create(&self, 0, NULL, &headings) == BLK_INVALID);
    TEST_CHECK(headings_create(&self, 4, NULL, &headings) == BLK_UNSUPPORTED);
    TEST_CHECK(headings_create(&self, BLK_HEADINGS_MARKS, "(", &headings) == BLK_INVALID);
    TEST_CHECK(headings_create(&self, BLK_HEADINGS_MARKS, "a*", &headings) == BLK_INVALID);
    TEST_CHECK(headings == NULL);
    self.memory.fails_at = self.memory.allocations + 1U;
    TEST_CHECK(headings_create(&self, BLK_HEADINGS_MARKS, NULL, &headings) == BLK_OUT_OF_MEMORY);
    page_close(&self);
}

// A label that the pattern sees without taking it, after what it takes or before it (#113).
static void a_label_outside(void) {
    static const struct {
        const char *text;
        const char *pattern;
        const char *label;
        blk_range range;
    } both[] = {{"// MARK: Tests", "MARK(?=:\\s*(?<label>.*))", "Tests", {.start = 3, .end = 7}},
        {"// hello MARK", "(?<=(?<label>\\w+) )MARK", "hello", {.start = 9, .end = 13}}};
    for (uint32_t index = 0; index < 2U; index += 1) {
        page self;
        page_open(&self, both[index].text);
        blk_headings *headings = NULL;
        TEST_CHECK(
            headings_create(&self, BLK_HEADINGS_MARKS, both[index].pattern, &headings) == BLK_OK);
        const blk_text *text = blk_document_text(self.document);
        TEST_CHECK(blk_headings_open(headings, text, self.languages, 0) == BLK_OK);
        blk_heading heading;
        TEST_CHECK(blk_headings_next(headings, 4096, &heading) == BLK_OK);
        TEST_CHECK(heading.range.start == both[index].range.start);
        TEST_CHECK(heading.range.end == both[index].range.end);
        TEST_CHECK(blk_headings_open(headings, text, self.languages, 0) == BLK_OK);
        next_is(&self, headings, both[index].label, 1);
        blk_headings_destroy(headings);
        page_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(regions_and_marks),
        TEST_CASE(only_some_of_them),
        TEST_CASE(what_makes_no_sense),
        TEST_CASE(a_label_outside),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
