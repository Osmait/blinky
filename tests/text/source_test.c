#include "text/source.h"

#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct sample {
    const char *outside;
    const char *inside;
    uint32_t returns;
    uint32_t pairs;
} sample;

static const sample samples[] = {
    {"", "", 0, 0},
    {"plain\ntext", "plain\ntext", 0, 0},
    {"a\r\nb\rc\n", "a\nb\nc\n", 1, 1},
    {"\r\r\n\r", "\n\n\n", 2, 1},
    {"\r\n\n", "\n\n", 0, 1},
    {"\r", "\n", 1, 0}, // Two line breaks in Monaco.
    {"\xF0\x9F\x98\x80\r\n\xC3\xB1", "\xF0\x9F\x98\x80\n\xC3\xB1", 0, 1},
    // One U+FFFD for each start of a letter that was cut, as browsers do.
    {"a\xFF"
     "b",
        "a\xEF\xBF\xBD"
        "b",
        0, 0},
    {"\xE4\xBD", "\xEF\xBF\xBD", 0, 0},
    {"\xE4\xBD\r\n", "\xEF\xBF\xBD\n", 0, 1},
    {"\xF0\x9F\x98"
     "a",
        "\xEF\xBF\xBD"
        "a",
        0, 0},
    {"\xED\xA0\x80", "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD", 0, 0},
    {"\xC0\x80", "\xEF\xBF\xBD\xEF\xBF\xBD", 0, 0},
    {"\xF4\x90\x80\x80", "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD", 0, 0},
};

// With any room, what is written in parts is the same.
static void every_sample_is_the_same_in_parts(void) {
    for (uint32_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index += 1) {
        const sample *one = &samples[index];
        const uint32_t size = (uint32_t)strlen(one->inside);
        for (uint32_t room = 4; room < 20; room += 1) {
            blk_source source = blk_source_open(
                (const uint8_t *)one->outside, strlen(one->outside));
            TEST_CHECK(blk_source_count(&source) == size);
            uint8_t inside[64];
            uint32_t written = 0;
            while (!blk_source_is_done(&source)) {
                const uint32_t part = blk_source_write(&source, &inside[written], room);
                TEST_CHECK(part > 0);
                TEST_CHECK(part <= room);
                written += part;
            }
            TEST_CHECK(written == size);
            TEST_CHECK(memcmp(inside, one->inside, size) == 0);
            TEST_CHECK(source.returns == one->returns);
            TEST_CHECK(source.pairs == one->pairs);
        }
    }
}

static void a_letter_that_does_not_fit_waits(void) {
    blk_source source = blk_source_open((const uint8_t *)"ab\xE4\xBD\xA0", 5);
    uint8_t inside[8];
    TEST_CHECK(blk_source_write(&source, inside, 4) == 2);
    TEST_CHECK(blk_source_write(&source, inside, 2) == 0);
    TEST_CHECK(blk_source_write(&source, inside, 3) == 3);
    TEST_CHECK(blk_source_is_done(&source));
}

static void open_nothing(void) {
    (void)blk_source_open(NULL, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(open_nothing, "text != NULL || size_bytes == 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_sample_is_the_same_in_parts),
        TEST_CASE(a_letter_that_does_not_fit_waits),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
