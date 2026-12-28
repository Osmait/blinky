#include "known.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KNOWN_MAX 1024U
#define FILE_BYTES_MAX (256U * 1024U)

static struct {
    char text[FILE_BYTES_MAX];
    const char *names[KNOWN_MAX];
    const char *reasons[KNOWN_MAX];
    bool is_seen[KNOWN_MAX];
    uint32_t count;
} known;

static void known_add(char *line, const char *reason) {
    TEST_CHECK(reason != NULL); // A case without a reason above it.
    TEST_CHECK(known.count < KNOWN_MAX);
    for (uint32_t index = 0; index < known.count; index += 1) {
        TEST_CHECK(strcmp(known.names[index], line) != 0); // It is there twice.
    }
    known.names[known.count] = line;
    known.reasons[known.count] = reason;
    known.count += 1;
}

void known_read(const char *path) {
    TEST_CHECK(known.count == 0);
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(known.text, 1, FILE_BYTES_MAX - 1U, file);
    TEST_CHECK(bytes < FILE_BYTES_MAX - 1U);
    TEST_CHECK(fclose(file) == 0);
    known.text[bytes] = 0;
    const char *reason = NULL;
    char *line = known.text;
    while (*line != 0) {
        char *end = strchr(line, '\n');
        TEST_CHECK(end != NULL); // The last line ends too.
        *end = 0;
        const bool is_reason = line[0] == '[' && end[-1] == ']';
        if (is_reason) {
            TEST_CHECK(end - line > 2);
            end[-1] = 0;
            reason = &line[1];
        } else if (line[0] != '#' && line[0] != 0) {
            known_add(line, reason);
        }
        line = &end[1];
    }
}

static uint32_t known_find(const char *name) {
    TEST_CHECK(name != NULL);
    for (uint32_t index = 0; index < known.count; index += 1) {
        if (strcmp(known.names[index], name) == 0) return index;
    }
    return KNOWN_MAX;
}

bool known_is(const char *name) {
    const uint32_t index = known_find(name);
    if (index < KNOWN_MAX) known.is_seen[index] = true;
    return index < KNOWN_MAX;
}

bool known_check(const char *name, bool is_wrong) {
    const bool is_known = known_is(name);
    if (is_wrong && !is_known) (void)printf("it is wrong, and no list has it: %s\n", name);
    if (!is_wrong && is_known) (void)printf("it is right by now, so take it out: %s\n", name);
    return is_wrong == is_known;
}

const char *known_why(const char *name) {
    const uint32_t index = known_find(name);
    return index < KNOWN_MAX ? known.reasons[index] : NULL;
}

uint32_t known_unseen(void) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < known.count; index += 1) {
        if (known.is_seen[index]) continue;
        (void)printf("nobody asked for it, so take it out: %s\n", known.names[index]);
        count += 1;
    }
    return count;
}
