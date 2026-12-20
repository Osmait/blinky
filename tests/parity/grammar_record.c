#include "parity/grammar_record.h"

#include "blinky.h"

#include "json.h"
#include "test.h"

#include <stdint.h>

#define NUMBERS_MAX 8192U
#define TEXT_BYTES_MAX 8192U

void grammar_record_read(const json *record, uint32_t node, uint32_t place, blk_grammar *grammar) {
    static uint32_t numbers[GRAMMAR_RECORDS][NUMBERS_MAX];
    static char texts[GRAMMAR_RECORDS][TEXT_BYTES_MAX];
    TEST_CHECK(place < GRAMMAR_RECORDS);
    const uint32_t list = json_member(record, node, "numbers");
    const uint32_t count = record->nodes[list].count;
    TEST_CHECK(count <= NUMBERS_MAX);
    uint32_t each = list + 1U;
    for (uint32_t index = 0; index < count; index += 1) {
        int64_t number = 0;
        TEST_CHECK(json_integer(record, each, &number));
        numbers[place][index] = (uint32_t)number;
        each = record->nodes[each].next;
    }
    const uint32_t size = json_text(
        record, json_member(record, node, "text"), texts[place], TEXT_BYTES_MAX);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    *grammar = (blk_grammar){.size = sizeof(*grammar),
        .numbers_count = count,
        .numbers = numbers[place],
        .text = (const uint8_t *)texts[place],
        .text_bytes = size};
}
