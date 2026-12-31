#include "api/header_names.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_BYTES_MAX (1U << 19U)
#define STRUCTS_MAX 256U

static char text[TEXT_BYTES_MAX];
static char sized[STRUCTS_MAX][HEADER_NAME_BYTES];
static uint32_t sized_count;

static bool is_of_name(char letter) {
    return letter == '_' || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
           (letter >= '0' && letter <= '9');
}

// Without comments nor lines of the preprocessor.
static void text_read(const char *header) {
    char path[512];
    const int length = snprintf(path, sizeof(path), "%s/include/%s", TEST_SOURCE_FOLDER, header);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    char line[512];
    size_t size = 0;
    bool is_macro = false;
    while (fgets(line, sizeof(line), file) != NULL) {
        const char *last = strrchr(line, '\\');
        const bool goes_on = last != NULL && last[1] == '\n';
        const bool is_left_out = line[0] == '#' || is_macro;
        is_macro = is_left_out && goes_on;
        if (is_left_out) continue;
        char *comment = strstr(line, "//");
        if (comment != NULL) (void)memcpy(comment, "\n", 2);
        const size_t bytes = strlen(line);
        TEST_CHECK(size + bytes < sizeof(text));
        (void)memcpy(&text[size], line, bytes + 1U);
        size += bytes;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(size > 0);
}

// The next name from `*at` on and before `end`, which goes after it. False if there is no other.
static bool name_next(const char **at, const char *end, char name[HEADER_NAME_BYTES]) {
    const char *start = *at;
    while (start < end && !is_of_name(*start)) start += 1;
    const char *stop = start;
    while (stop < end && is_of_name(*stop)) stop += 1;
    *at = stop;
    const size_t size = (size_t)(stop - start);
    TEST_CHECK(size < HEADER_NAME_BYTES);
    (void)memcpy(name, start, size);
    name[size] = '\0';
    return size > 0;
}

static bool is_asked(const char *type) {
    if (strcmp(type, "blk_piece") == 0) return true;
    for (uint32_t index = 0; index < sized_count; index += 1) {
        if (strcmp(type, sized[index]) == 0) return true;
    }
    return false;
}

// A field or a parameter, from `start` to `end`.
static void one_read(header_names *self, const char *owner, const char *start, const char *end) {
    header_name one = {.is_answer = false};
    char name[HEADER_NAME_BYTES] = "";
    bool is_const = false;
    for (const char *at = start; name_next(&at, end, name);) {
        if (strcmp(name, "const") == 0) is_const = true;
        if (one.type[0] == '\0' && is_asked(name)) (void)memcpy(one.type, name, sizeof(name));
        (void)memcpy(one.name, name, sizeof(name));
    }
    if (one.type[0] == '\0') return;
    TEST_CHECK(strcmp(one.type, one.name) != 0);
    one.is_answer = !is_const && memchr(start, '*', (size_t)(end - start)) != NULL;
    (void)snprintf(one.owner, sizeof(one.owner), "%s", owner);
    TEST_CHECK(self->count < HEADER_NAMES_MAX);
    self->all[self->count] = one;
    self->count += 1;
}

// `blk_result blk_thing_do(blk_thing *thing, const blk_other *other)`.
static void call_read(header_names *self, const char *start, const char *end) {
    const char *open = memchr(start, '(', (size_t)(end - start));
    if (open == NULL) return;
    char owner[HEADER_NAME_BYTES] = "";
    char name[HEADER_NAME_BYTES] = "";
    for (const char *at = start; name_next(&at, open, name);) {
        if (strcmp(name, "typedef") == 0) return;
        (void)memcpy(owner, name, sizeof(name));
    }
    for (const char *at = open + 1; at < end;) {
        const char *stop = at;
        while (stop < end && *stop != ',') stop += 1;
        one_read(self, owner, at, stop);
        at = stop + 1;
    }
}

// The names of the structs whose first field is their size.
static void sized_read(void) {
    static const char before[] = "typedef struct ";
    static const char field[] = " {\n    uint32_t size;";
    for (const char *at = strstr(text, before); at != NULL; at = strstr(at, before)) {
        at += sizeof(before) - 1U;
        char name[HEADER_NAME_BYTES] = "";
        TEST_CHECK(name_next(&at, at + HEADER_NAME_BYTES - 1U, name));
        if (strncmp(at, field, sizeof(field) - 1U) != 0) continue;
        TEST_CHECK(sized_count < STRUCTS_MAX);
        (void)memcpy(sized[sized_count], name, sizeof(name));
        sized_count += 1;
    }
    TEST_CHECK(sized_count > 0);
}

void header_names_read(header_names *self, const char *header) {
    sized_count = 0;
    text_read("blinky.h");
    sized_read();
    if (strcmp(header, "blinky.h") != 0) {
        text_read(header);
        sized_read();
    }
    self->count = 0;
    char owner[HEADER_NAME_BYTES] = ""; // The struct that is open, if one is.
    const char *start = text;
    for (const char *at = text; *at != '\0'; at += 1) {
        if (*at != ';' && *at != '{' && *at != '}') continue;
        if (*at == '{') {
            const char *name = start;
            char word[HEADER_NAME_BYTES] = "";
            while (name_next(&name, at, word)) (void)memcpy(owner, word, sizeof(word));
        } else if (*at == '}') {
            owner[0] = '\0';
        } else if (owner[0] != '\0' && strcmp(owner, "C") != 0) {
            one_read(self, owner, start, at);
        } else {
            call_read(self, start, at);
        }
        start = at + 1;
    }
    TEST_CHECK(self->count > 0);
}

// What goes up to the next `;`, without going in the structs. NULL after the last one, and if not,
// where it ends.
static const char *line_next(const char *start) {
    const char *end = start;
    while (*end != '\0' && *end != ';') {
        // Of the braces only the ones of `extern "C"` have functions inside.
        if (*end == '{' && memchr(start, '"', (size_t)(end - start)) == NULL)
            end = strchr(end, '}');
        TEST_CHECK(end != NULL);
        end += 1;
    }
    return *end == '\0' ? NULL : end;
}

bool header_call_next(uint32_t *at, header_call *call) {
    if (*at == 0) text_read("blinky.h");
    TEST_CHECK(*at < sizeof(text));
    const char *start = &text[*at];
    for (const char *end = line_next(start); end != NULL; end = line_next(start)) {
        const char *open = memchr(start, '(', (size_t)(end - start));
        char name[HEADER_NAME_BYTES] = "";
        *call = (header_call){.of = ""};
        for (const char *next = start; open != NULL && name_next(&next, open, name);) {
            if (strcmp(name, "typedef") == 0) open = NULL;
            (void)memcpy(call->name, name, sizeof(name));
        }
        start = end + 1;
        if (open == NULL) continue;
        for (const char *next = open; call->of[0] == '\0' && name_next(&next, end, name);) {
            if (strcmp(name, "const") != 0) (void)memcpy(call->of, name, sizeof(name));
        }
        *at = (uint32_t)(start - text);
        return true;
    }
    return false;
}
