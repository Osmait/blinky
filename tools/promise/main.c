// Usage: `promise OLD NOW` says what an app that was built with a header would lose with another
// one, and `promise --samples` checks the tool itself.
#include "promise.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char texts[2][PROMISE_BYTES_MAX];

static bool file_read(const char *path, char *text) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) return false;
    const size_t bytes = fread(text, 1, PROMISE_BYTES_MAX - 1U, file);
    const bool is_whole = feof(file) != 0 && ferror(file) == 0;
    text[bytes] = '\0';
    return fclose(file) == 0 && is_whole && bytes > 0;
}

int main(int count, char **arguments) {
    uint32_t broken = 0;
    if (count == 2 && strcmp(arguments[1], "--samples") == 0) {
        broken = promise_samples();
    } else if (count == 3) {
        for (uint32_t index = 0; index < 2U; index += 1) {
            if (file_read(arguments[index + 1U], texts[index])) continue;
            (void)fprintf(stderr, "promise: cannot read %s\n", arguments[index + 1U]);
            return EXIT_FAILURE;
        }
        broken = promise_broken(texts[0], texts[1]);
    } else {
        (void)fprintf(stderr, "usage: promise OLD NOW | promise --samples\n");
        return EXIT_FAILURE;
    }
    if (broken > 0) (void)fprintf(stderr, "promise: %u\n", broken);
    return broken == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
