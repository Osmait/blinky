#define BLK_UNSTABLE
#include "blinky.h"

#include "json.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_BYTES_MAX 65536U
#define NODES_MAX 8192U
#define NAME_BYTES_MAX 64U

static char layout[TEXT_BYTES_MAX];
static json_node nodes[NODES_MAX];

static json layout_parse(void) {
    const uint64_t size = blk_layout_json(NULL, 0);
    TEST_CHECK(size < sizeof(layout));
    TEST_CHECK(blk_layout_json(layout, sizeof(layout)) == size);
    json parsed = {
        .text = layout, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
    const bool is_json = json_parse(&parsed);
    TEST_CHECK(is_json);
    return parsed;
}

// Copies the name before a letter of a line, as in `uint64_t start; // ...`.
static bool name_before(const char *line, char end, char name[NAME_BYTES_MAX]) {
    const char *stop = strchr(line, end);
    const char *comment = strstr(line, "//");
    if (stop == NULL || (comment != NULL && comment < stop)) return false;
    if (stop > line && stop[-1] == ']') stop = strchr(line, '[');
    const char *start = stop;
    while (start > line && (start[-1] == '_' || (start[-1] >= 'a' && start[-1] <= 'z') ||
                               (start[-1] >= '0' && start[-1] <= '9'))) {
        start -= 1;
    }
    const size_t size = (size_t)(stop - start);
    if (size == 0 || size >= NAME_BYTES_MAX) return false;
    (void)memcpy(name, start, size);
    name[size] = '\0';
    return true;
}

// Reads the header, and looks for each struct, field and constant. A new one may not be forgotten.
static void everything_in_the_header_is_there(void) {
    const json parsed = layout_parse();
    const uint32_t structs = json_member(&parsed, 0, "structs");
    const uint32_t constants = json_member(&parsed, 0, "constants");
    FILE *file = fopen(TEST_SOURCE_FOLDER "/include/blinky.h", "r");
    TEST_CHECK(file != NULL);
    char line[256];
    char name[NAME_BYTES_MAX] = "";
    uint32_t fields = JSON_NONE;
    uint32_t count = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (strncmp(line, "typedef struct ", 15) == 0 && strstr(line, " {") != NULL) {
            *strstr(line, " {") = ';';
            TEST_CHECK(name_before(line, ';', name));
            fields = json_member(&parsed, json_member(&parsed, structs, name), "fields");
            TEST_CHECK(fields != JSON_NONE);
        } else if (line[0] == '}') {
            fields = JSON_NONE;
        } else if (strncmp(line, "#define BLK_", 12) == 0) {
            char *end = strchr(&line[8], ' ');
            TEST_CHECK(end != NULL);
            *end = '\0';
            TEST_CHECK(json_member(&parsed, constants, &line[8]) != JSON_NONE);
            count += 1;
        } else if (fields != JSON_NONE && strstr(line, "(*") != NULL) {
            *strchr(strstr(line, "(*"), ')') = ';';
            TEST_CHECK(name_before(line, ';', name));
            TEST_CHECK(json_member(&parsed, fields, name) != JSON_NONE);
        } else if (fields != JSON_NONE && name_before(line, ';', name)) {
            TEST_CHECK(json_member(&parsed, fields, name) != JSON_NONE);
            count += 1;
        }
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count > 80);
}

static void the_numbers_are_the_ones_of_the_compiler(void) {
    const json parsed = layout_parse();
    const uint32_t edit = json_member(&parsed, json_member(&parsed, 0, "structs"), "blk_edit");
    int64_t number = 0;
    TEST_CHECK(json_integer(&parsed, json_member(&parsed, edit, "size"), &number));
    TEST_CHECK(number == sizeof(blk_edit));
    const uint32_t flags = json_member(&parsed, json_member(&parsed, edit, "fields"), "flags");
    TEST_CHECK(json_integer(&parsed, json_member(&parsed, flags, "offset"), &number));
    TEST_CHECK(number == offsetof(blk_edit, flags));
    const uint32_t constants = json_member(&parsed, 0, "constants");
    TEST_CHECK(json_integer(&parsed, json_member(&parsed, constants, "BLK_BUSY"), &number));
    TEST_CHECK(number == BLK_BUSY);
}

static void a_small_buffer_gets_the_start(void) {
    char some[8] = "#######";
    const uint64_t size = blk_layout_json(some, 4);
    TEST_CHECK(size == blk_layout_json(NULL, 0));
    TEST_CHECK(strcmp(some, "{\"st###") == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(everything_in_the_header_is_there),
        TEST_CASE(the_numbers_are_the_ones_of_the_compiler),
        TEST_CASE(a_small_buffer_gets_the_start),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
