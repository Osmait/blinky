#include "vim_random.h"

#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define KEYS_BYTES_MAX 4096U
#define PATH_BYTES_MAX 1024U

// libFuzzer calls them from another file, so they cannot be static, and chooses their names.
// NOLINTNEXTLINE(misc-use-internal-linkage,readability-identifier-naming,readability-non-const*)
int LLVMFuzzerInitialize(int *count, char ***arguments);
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

/// The sessions go to the folder of inputs, if it has one, before libFuzzer reads it.
// NOLINTNEXTLINE(readability-identifier-naming,readability-non-const-parameter): as it is above.
int LLVMFuzzerInitialize(int *count, char ***arguments) {
    const char *folder = NULL;
    for (int index = 1; index < *count; index += 1) {
        if ((*arguments)[index][0] != '-') folder = (*arguments)[index];
    }
    uint8_t data[VIM_RANDOM_SESSION_BYTES];
    uint32_t session = 0;
    uint32_t size = folder == NULL ? 0 : vim_random_session(0, data, sizeof(data));
    while (size > 0) {
        char path[PATH_BYTES_MAX];
        const int written = snprintf(path, sizeof(path), "%s/session-%u", folder, session);
        TEST_CHECK(written > 0 && (size_t)written < sizeof(path));
        FILE *file = fopen(path, "wb");
        if (file == NULL) return 0; // It is one input, and not a folder.
        TEST_CHECK(fwrite(data, 1, size, file) == size);
        TEST_CHECK(fclose(file) == 0);
        session += 1;
        size = vim_random_session(session, data, sizeof(data));
    }
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > KEYS_BYTES_MAX) return -1;
    vim_random_run(data, (uint32_t)size_bytes);
    return 0;
}
