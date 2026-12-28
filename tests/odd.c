#include "odd.h"

#include "test.h"

#include <stdint.h>
#include <string.h>

#define ODD(name_, text_) {.name = (name_), .text = (text_), .bytes = sizeof(text_) - 1U},
const odd_text odd_texts[] = {
#include "odd_texts.h" // IWYU pragma: keep. It is the rows of this table, and declares nothing.
};
#undef ODD

const uint32_t odd_texts_count = sizeof(odd_texts) / sizeof(odd_texts[0]);

const char *odd_word(const char *const *words, uint32_t count, uint32_t choice) {
    const uint32_t index = choice % (count + odd_texts_count);
    return index < count ? words[index] : odd_texts[index - count].text;
}

uint32_t odd_make(test_random *random, uint32_t pieces, uint8_t *text, uint32_t bytes_max) {
    uint32_t size = 0;
    for (uint32_t piece = 0; piece < pieces; piece += 1) {
        const odd_text *one = &odd_texts[test_random_next(random) % odd_texts_count];
        if (one->bytes > bytes_max - size) break;
        (void)memcpy(&text[size], one->text, one->bytes);
        size += one->bytes;
    }
    return size;
}
