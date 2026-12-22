#include "text/spelled.h"

#include "base/utf8.h"
#include "test.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static const char *spelled;

static bk_chunk spelled_chunk(void *context, uint32_t text, uint32_t at, bool is_after) {
    TEST_CHECK(context == &spelled && text == 7);
    const uint8_t *bytes = (const uint8_t *)spelled;
    const uint32_t size = (uint32_t)strlen(spelled);
    TEST_CHECK(at <= size);
    if (at == (is_after ? size : 0)) return (bk_chunk){.text = NULL, .size_bytes = 0};
    uint32_t start = at;
    if (!is_after) {
        start -= 1;
        while (bk_utf8_is_tail(bytes[start])) start -= 1;
    }
    // Inside of a letter, the rest of it.
    uint32_t end = start + 1U;
    while (end < size && bk_utf8_is_tail(bytes[end])) end += 1;
    return (bk_chunk){.text = &bytes[start], .size_bytes = end - start};
}

const bk_letters_source *spelled_source(const char *text) {
    static const bk_letters_source source = {.context = &spelled, .chunk = spelled_chunk};
    spelled = text;
    return &source;
}
