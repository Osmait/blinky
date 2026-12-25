// The tests that Unicode publishes for UAX #9. `cmake/unicode_tests.cmake` unpacks them.
#include "base/arena.h"
#include "base/bidi.h"
#include "base/utf8.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LETTERS_MAX 256U
#define TEXT_MAX (LETTERS_MAX * 4U)
#define LINE_MAX_BYTES 65536U
#define NO_LEVEL UINT32_MAX
#define CLASS_PARTS 4U

// One text, and what Unicode says of it.
typedef struct line_case {
    uint32_t points[LETTERS_MAX];
    uint32_t levels[LETTERS_MAX]; // `NO_LEVEL` for a letter that X9 takes away.
    uint32_t order[LETTERS_MAX];  // From left to right, without those.
    uint32_t count;
    uint32_t order_count;
    uint32_t base;
} line_case;

static bk_bidi bidi;

static void bidi_make(void) {
    static _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[TEXT_MAX * 16U];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bidi = bk_bidi_create(&arena, TEXT_MAX);
}

// The level that P2 and P3 give to the line.
static uint32_t base_find(const line_case *line) {
    bk_bidi_seek seek = {.is_found = false};
    for (uint32_t at = 0; at < line->count; at += 1) bk_bidi_seek_add(&seek, line->points[at]);
    return seek.is_from_right ? 1U : 0U;
}

// L2, as it is written: from the highest level to the lowest odd one, each part is turned around.
static uint32_t order_find(const line_case *line, const uint32_t *levels, uint32_t *order) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < line->count; at += 1) {
        if (line->levels[at] == NO_LEVEL) continue;
        order[count] = at;
        count += 1;
    }
    for (uint32_t level = BK_BIDI_DEPTH_MAX + 1U; level > 0; level -= 1) {
        for (uint32_t at = 0; at < count; at += 1) {
            uint32_t end = at;
            while (end < count && levels[order[end]] >= level) end += 1;
            for (uint32_t step = 0; at + step + step + 1U < end; step += 1) {
                const uint32_t kept = order[at + step];
                order[at + step] = order[end - 1U - step];
                order[end - 1U - step] = kept;
            }
            if (end > at) at = end;
        }
    }
    return count;
}

static void case_check(const line_case *line) {
    uint8_t text[TEXT_MAX];
    uint32_t starts[LETTERS_MAX];
    uint32_t bytes = 0;
    for (uint32_t at = 0; at < line->count; at += 1) {
        starts[at] = bytes;
        bytes += bk_utf8_write(line->points[at], &text[bytes]);
    }
    bk_bidi_open(&bidi, text, bytes, false);
    bk_bidi_resolve(&bidi, line->base);
    bk_bidi_row_end(&bidi, 0, bytes);
    uint32_t levels[LETTERS_MAX];
    for (uint32_t at = 0; at < line->count; at += 1) {
        levels[at] = bk_bidi_level(&bidi, starts[at]);
        if (line->levels[at] != NO_LEVEL) TEST_CHECK(levels[at] == line->levels[at]);
        // The ones that are left alone are only so if nothing in them moves.
        const bool is_odd = line->levels[at] != NO_LEVEL && levels[at] % 2U == 1U;
        if (line->base == 0 && is_odd) TEST_CHECK(bk_bidi_is_needed(text, bytes));
    }
    uint32_t order[LETTERS_MAX];
    const uint32_t count = order_find(line, levels, order);
    TEST_CHECK(count == line->order_count);
    for (uint32_t at = 0; at < count; at += 1) TEST_CHECK(order[at] == line->order[at]);
}

// Numbers apart by spaces. `x` is `NO_LEVEL`.
static uint32_t numbers_read(const char *text, int radix, uint32_t *numbers) {
    uint32_t count = 0;
    text += strspn(text, " \t");
    while (*text != '\0' && *text != ';' && *text != '\n') {
        TEST_CHECK(count < LETTERS_MAX);
        if (*text == 'x') {
            numbers[count] = NO_LEVEL;
            text += 1;
        } else {
            char *end = NULL;
            numbers[count] = (uint32_t)strtoul(text, &end, radix);
            TEST_CHECK(end != text);
            text = end;
        }
        count += 1;
        text += strspn(text, " \t");
    }
    return count;
}

static FILE *file_open(const char *path) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    return file;
}

static void every_case_of_letters_passes(void) {
    bidi_make();
    FILE *file = file_open(TEST_UNICODE_TESTS "/BidiCharacterTest.txt");
    static char text[LINE_MAX_BYTES];
    uint32_t count = 0;
    while (fgets(text, sizeof(text), file) != NULL) {
        TEST_CHECK(strchr(text, '\n') != NULL || feof(file) != 0);
        if (text[0] == '#' || text[0] == '\n') continue;
        const char *fields[5];
        const char *field = text;
        for (uint32_t index = 0; index < 5U; index += 1) {
            fields[index] = field;
            field = strchr(field, ';');
            TEST_CHECK((field == NULL) == (index == 4U));
            if (field != NULL) field += 1;
        }
        static line_case line;
        line.count = numbers_read(fields[0], 16, line.points);
        line.base = fields[2][0] == '1' ? 1U : 0U;
        TEST_CHECK(numbers_read(fields[3], 10, line.levels) == line.count);
        line.order_count = numbers_read(fields[4], 10, line.order);
        if (fields[1][0] == '2') TEST_CHECK(base_find(&line) == line.base);
        case_check(&line);
        count += 1;
    }
    (void)fclose(file);
    TEST_CHECK(count > 91000);
}

// A letter of each class.
static uint32_t class_point(const char *name) {
    static const struct {
        const char *name;
        uint32_t point;
    } all[] = {{"L", 'a'}, {"R", 0x05D0}, {"AL", 0x0627}, {"EN", '1'}, {"ES", '+'}, {"ET", '$'},
        {"AN", 0x0661}, {"CS", ','}, {"NSM", 0x0300}, {"BN", 0x200B}, {"B", 0x2029}, {"S", '\t'},
        {"WS", ' '}, {"ON", '!'}, {"LRE", 0x202A}, {"LRO", 0x202D}, {"RLE", 0x202B},
        {"RLO", 0x202E}, {"PDF", 0x202C}, {"LRI", 0x2066}, {"RLI", 0x2067}, {"FSI", 0x2068},
        {"PDI", 0x2069}};
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        if (strcmp(all[index].name, name) == 0) return all[index].point;
    }
    TEST_CHECK(false);
    return 0;
}

// `L R AL; 7`: classes, and in which directions of the line they are tried: 1 is the one of the
// first strong letter, 2 is from left to right, and 4 from right to left.
static uint32_t classes_check(line_case *line, char *text) {
    char *field = strchr(text, ';');
    TEST_CHECK(field != NULL);
    *field = '\0';
    const uint32_t directions = (uint32_t)strtoul(&field[1], NULL, 16);
    TEST_CHECK(directions > 0 && directions < 8U);
    line->count = 0;
    char *rest = NULL;
    for (char *name = strtok_r(text, " \t", &rest); name != NULL;
        name = strtok_r(NULL, " \t", &rest)) {
        TEST_CHECK(line->count < LETTERS_MAX);
        line->points[line->count] = class_point(name);
        line->count += 1;
    }
    uint32_t count = 0;
    for (uint32_t direction = 1; direction < 8U; direction *= 2U) {
        if ((directions & direction) == 0) continue;
        line->base = direction == 1U ? base_find(line) : direction / 4U;
        case_check(line);
        count += 1;
    }
    return count;
}

// One of each `CLASS_PARTS` lines, so that the parts run at the same time.
static void classes_part(uint32_t part) {
    bidi_make();
    FILE *file = file_open(TEST_UNICODE_TESTS "/BidiTest.txt");
    static line_case line;
    static char text[LINE_MAX_BYTES];
    uint32_t levels_count = 0;
    uint32_t lines = 0;
    uint32_t count = 0;
    while (fgets(text, sizeof(text), file) != NULL) {
        TEST_CHECK(strchr(text, '\n') != NULL || feof(file) != 0);
        if (strncmp(text, "@Levels:", 8) == 0) {
            levels_count = numbers_read(&text[8], 10, line.levels);
        } else if (strncmp(text, "@Reorder:", 9) == 0) {
            line.order_count = numbers_read(&text[9], 10, line.order);
        } else if (text[0] != '#' && text[0] != '\n') {
            lines += 1;
            if (lines % CLASS_PARTS != part) continue;
            count += classes_check(&line, text);
            TEST_CHECK(line.count == levels_count);
        }
    }
    (void)fclose(file);
    TEST_CHECK(lines > 490000);
    TEST_CHECK(count > 770000 / CLASS_PARTS - 1000);
}

static void every_case_of_classes_passes(void) {
    classes_part(0);
}

static void every_case_of_classes_passes_1(void) {
    classes_part(1);
}

static void every_case_of_classes_passes_2(void) {
    classes_part(2);
}

static void every_case_of_classes_passes_3(void) {
    classes_part(3);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_case_of_letters_passes),
        TEST_CASE(every_case_of_classes_passes),
        TEST_CASE(every_case_of_classes_passes_1),
        TEST_CASE(every_case_of_classes_passes_2),
        TEST_CASE(every_case_of_classes_passes_3),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
