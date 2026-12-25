#define BLK_UNSTABLE
#include "blinky.h"

#include "base/app_struct.h"
#include "base/app_structs.h"
#include "json.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define TEXT_BYTES_MAX 65536U
#define NODES_MAX 8192U
#define NAME_BYTES_MAX 64U
#define FAILURE_SEEN 42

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

// Copies the type of a field as the layout says it: `uint64_t inside[32];` is `u64[32]`.
static void type_of(const char *line, const json *parsed, char type[NAME_BYTES_MAX]) {
    static const char *const names[][2] = {{"uint8_t", "u8"}, {"uint16_t", "u16"},
        {"uint32_t", "u32"}, {"uint64_t", "u64"}, {"int32_t", "i32"}, {"int64_t", "i64"},
        {"blk_result", "i32"}, {"blk_line_compare", "function"}, {"blk_first_word", "function"},
        {"blk_server_value", "function"}};
    const char *end = strchr(line, ';');
    TEST_CHECK(end != NULL);
    const char *star = strchr(line, '*');
    if (star != NULL && star < end) {
        (void)snprintf(
            type, NAME_BYTES_MAX, "%s", strstr(line, "(*") != NULL ? "function" : "pointer");
        return;
    }
    char word[NAME_BYTES_MAX] = "";
    TEST_CHECK(sscanf(line, " %63[a-z0-9_]", word) == 1);
    const char *name = word;
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        if (strcmp(word, names[index][0]) == 0) name = names[index][1];
    }
    const char *open = strchr(line, '[');
    if (open == NULL || open > end) {
        (void)snprintf(type, NAME_BYTES_MAX, "%s", name);
        return;
    }
    char count[NAME_BYTES_MAX] = "";
    TEST_CHECK(sscanf(open, "[%63[A-Z0-9_]]", count) == 1);
    int64_t number = strtoll(count, NULL, 10);
    if (count[0] > '9') {
        const uint32_t constants = json_member(parsed, 0, "constants");
        TEST_CHECK(json_integer(parsed, json_member(parsed, constants, count), &number));
    }
    TEST_CHECK(snprintf(type, NAME_BYTES_MAX, "%s[%d]", name, (int)number) < (int)NAME_BYTES_MAX);
}

// A line, or two if the first one is only the type of a field: `uint32_t`, and then `lines_max;`.
static bool line_next(FILE *file, char *line, uint32_t line_bytes) {
    if (fgets(line, (int)line_bytes, file) == NULL) return false;
    const size_t size = strlen(line);
    const bool is_type = strncmp(line, "    ", 4) == 0 && size > 6 &&
                         strcmp(&line[size - 3U], "_t\n") == 0 && strpbrk(line, ";/(,") == NULL;
    if (!is_type) return true;
    return fgets(&line[size - 1U], (int)(line_bytes - size + 1U), file) != NULL;
}

static void field_check(const json *parsed, uint32_t fields, const char *name, const char *line) {
    char type[NAME_BYTES_MAX] = "";
    const uint32_t field = json_member(parsed, fields, name);
    TEST_CHECK(field != JSON_NONE);
    type_of(line, parsed, type);
    if (!json_is_text(parsed, json_member(parsed, field, "type"), type)) {
        test_fail(line, "the layout says another type", 0);
    }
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
    while (line_next(file, line, sizeof(line))) {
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
            field_check(&parsed, fields, name, line);
        } else if (fields != JSON_NONE && name_before(line, ';', name)) {
            field_check(&parsed, fields, name, line);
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

typedef struct app_struct {
    const char *name;
    uint32_t first_bytes;
    uint32_t now_bytes;
} app_struct;

#define APP_STRUCT(name, last, bytes)                                                              \
    {"blk_" #name, BK_APP_END_OF(blk_##name, last), sizeof(blk_##name)},
#define APP_STRUCT_GROWN(name, last, bytes, now) APP_STRUCT(name, last, bytes)

#define APP_STRUCT_GROWN(name, last, bytes, now) APP_STRUCT(name, last, bytes)

static uint32_t number_of(const json *parsed, uint32_t node, const char *key) {
    int64_t number = 0;
    TEST_CHECK(json_integer(parsed, json_member(parsed, node, key), &number));
    TEST_CHECK(number >= 0);
    return (uint32_t)number;
}

// How many bytes a field takes, by what the layout says of its type: `u64[32]`, or another struct.
static uint32_t bytes_of(const json *parsed, uint32_t field) {
    static const struct {
        const char *name;
        uint32_t bytes;
    } types[] = {{"u8", 1}, {"u16", 2}, {"u32", 4}, {"u64", 8}, {"i32", 4}, {"i64", 8},
        {"pointer", sizeof(void *)}, {"function", sizeof(void *)}};
    char type[NAME_BYTES_MAX] = "";
    const uint32_t bytes = json_text(
        parsed, json_member(parsed, field, "type"), type, sizeof(type));
    TEST_CHECK(bytes < sizeof(type));
    uint32_t count = 1;
    char *open = strchr(type, '[');
    if (open != NULL) {
        count = (uint32_t)strtoul(&open[1], NULL, 10);
        *open = '\0';
    }
    for (uint32_t index = 0; index < sizeof(types) / sizeof(types[0]); index += 1) {
        if (strcmp(type, types[index].name) == 0) return count * types[index].bytes;
    }
    return count *
           number_of(parsed, json_member(parsed, json_member(parsed, 0, "structs"), type), "size");
}

// Every byte is of a field: a hole would go to the app in an answer without a value, and one at the
// end would be read as the next field.
static void holes_check(const json *parsed, uint32_t of) {
    const uint32_t fields = json_member(parsed, of, "fields");
    uint32_t end = 0;
    uint32_t key = fields + 1U;
    for (uint32_t index = 0; index < parsed->nodes[fields].count; index += 1) {
        TEST_CHECK(number_of(parsed, key + 1U, "offset") == end);
        end += bytes_of(parsed, key + 1U);
        key = parsed->nodes[key + 1U].next;
    }
    TEST_CHECK(number_of(parsed, of, "size") == end);
}

// The table of the first sizes has every struct with `size`, and no other.
static void every_struct_with_size_can_grow(void) {
    // NOLINTNEXTLINE(bugprone-sizeof-expression): the last field of some is a pointer.
    static const app_struct rows[] = {BK_APP_STRUCTS(APP_STRUCT, APP_STRUCT, APP_STRUCT_GROWN)};
    const uint32_t rows_count = sizeof(rows) / sizeof(rows[0]);
    const json parsed = layout_parse();
    const uint32_t structs = json_member(&parsed, 0, "structs");
    uint32_t count = 0;
    uint32_t key = structs + 1U;
    for (uint32_t index = 0; index < parsed.nodes[structs].count; index += 1) {
        const uint32_t of = key + 1U;
        key = parsed.nodes[of].next;
        if (json_member(&parsed, json_member(&parsed, of, "fields"), "size") == JSON_NONE) continue;
        holes_check(&parsed, of);
        count += 1;
    }
    TEST_CHECK(count == rows_count);
    for (uint32_t index = 0; index < rows_count; index += 1) {
        const uint32_t of = json_member(&parsed, structs, rows[index].name);
        TEST_CHECK(of != JSON_NONE);
        TEST_CHECK(json_member(&parsed, json_member(&parsed, of, "fields"), "size") != JSON_NONE);
        TEST_CHECK(rows[index].first_bytes <= rows[index].now_bytes);
    }
}

// The number of a line in a struct is a `u32`, but for the two of the stable part (#149).
static void lines_have_32_bits(void) {
    static const char *const names[] = {"line", "line_end", "start_line", "end_line"};
    const json parsed = layout_parse();
    const uint32_t structs = json_member(&parsed, 0, "structs");
    uint32_t count = 0;
    uint32_t key = structs + 1U;
    for (uint32_t index = 0; index < parsed.nodes[structs].count; index += 1) {
        const uint32_t fields = json_member(&parsed, key + 1U, "fields");
        char name[NAME_BYTES_MAX] = "";
        TEST_CHECK(json_text(&parsed, key, name, sizeof(name)) < sizeof(name));
        const bool is_stable = strcmp(name, "blk_place") == 0 || strcmp(name, "blk_position") == 0;
        key = parsed.nodes[key + 1U].next;
        for (uint32_t which = 0; which < sizeof(names) / sizeof(names[0]); which += 1) {
            const uint32_t field = json_member(&parsed, fields, names[which]);
            if (field == JSON_NONE) continue;
            TEST_CHECK(bytes_of(&parsed, field) == (is_stable ? 8U : 4U));
            count += 1;
        }
    }
    TEST_CHECK(count > 10);
}

static _Noreturn void failure_seen(
    void *context, const char *condition, const char *file, uint32_t line) {
    const bool is_good = strcmp(context, "mine") == 0 && strstr(condition, "buffer") != NULL &&
                         strstr(file, "layout.c") != NULL && line > 0;
    _exit(is_good ? FAILURE_SEEN : EXIT_FAILURE);
}

// The app is told of a failure before the program stops, and no more after NULL.
static void the_app_is_told_of_a_failure(void) {
    for (uint32_t is_removed = 0; is_removed < 2; is_removed += 1) {
        (void)fflush(NULL);
        const pid_t child = fork();
        TEST_CHECK(child >= 0);
        if (child == 0) {
            char mine[] = "mine";
            blk_failure_handler_set(failure_seen, mine);
            if (is_removed == 1) blk_failure_handler_set(NULL, NULL);
            (void)blk_layout_json(NULL, 1);
            _exit(EXIT_SUCCESS);
        }
        int status = 0;
        TEST_CHECK(waitpid(child, &status, 0) == child);
        const bool is_seen = WIFEXITED(status) && WEXITSTATUS(status) == FAILURE_SEEN;
        TEST_CHECK(is_seen == (is_removed == 0));
        TEST_CHECK(is_seen || !WIFEXITED(status) || WEXITSTATUS(status) != EXIT_SUCCESS);
    }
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
        TEST_CASE(every_struct_with_size_can_grow),
        TEST_CASE(lines_have_32_bits),
        TEST_CASE(a_small_buffer_gets_the_start),
        TEST_CASE(the_app_is_told_of_a_failure),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
