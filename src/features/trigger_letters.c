#include "features/trigger_letters.h"

#include "base/assert.h"
#include "base/utf8.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_trigger_letters_have(const bk_trigger_letters *letters, uint32_t point) {
    BK_ASSERT(letters->count <= BK_TRIGGER_LETTERS_MAX);
    BK_ASSERT(point != 0);
    for (uint32_t index = 0; index < letters->count; index += 1) {
        if (letters->points[index] == point) return true;
    }
    return false;
}

bool bk_trigger_letters_add(bk_trigger_letters *letters, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint32_t place = 0;
    while (place < text.size) {
        const uint32_t point = bk_utf8_point(&text.text[place]);
        place += bk_utf8_letter_bytes(&text.text[place], text.size - place);
        BK_ASSERT(place <= text.size);
        if (point == 0 || bk_trigger_letters_have(letters, point)) continue;
        if (letters->count == BK_TRIGGER_LETTERS_MAX) return false;
        letters->points[letters->count] = point;
        letters->count += 1;
    }
    return true;
}
