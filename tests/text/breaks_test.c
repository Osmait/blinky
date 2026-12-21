#include "text/breaks.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ROUNDS 2000U
#define TEXT_MAX 512U

// The model looks at every byte of a string. The text is made of edits, so that it has many chunks.
static void they_are_the_ones_of_the_model(void) {
    static const char *const pieces[] = {"a", "\n", "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xA7",
        "\xE2\x82\xA8", "\xE2\x80\xB9", "\xF0\x9F\x98\x80"};
    test_random random = {.state = 3};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "", TEXT_MAX);
        char text[TEXT_MAX] = "";
        uint32_t size = 0;
        for (uint32_t count = test_random_next(&random) % 40U; count > 0; count -= 1) {
            const char *piece = pieces[test_random_next(&random) % 8U];
            const uint32_t bytes = (uint32_t)strlen(piece);
            const uint32_t place = test_random_next(&random) % 3U == 0 ? 0U : size;
            app_edit(document, place, place, piece);
            (void)memmove(&text[place + bytes], &text[place], size - place + 1U);
            (void)memcpy(&text[place], piece, bytes);
            size += bytes;
        }
        const bk_reader reader = bk_document_reader(document);
        uint64_t at = 0;
        for (uint32_t place = 0; place < size; place += 1) {
            const bool is_unusual = memcmp(&text[place], "\xE2\x80\xA8", 3) == 0 ||
                                    memcmp(&text[place], "\xE2\x80\xA9", 3) == 0;
            if (!is_unusual) continue;
            TEST_CHECK(bk_breaks_next(&reader, &at));
            TEST_CHECK(at == place);
            at += BK_BREAKS_UNUSUAL_BYTES;
        }
        TEST_CHECK(!bk_breaks_next(&reader, &at));
        TEST_CHECK(at == size);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(they_are_the_ones_of_the_model),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
