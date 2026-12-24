#include "test.h"
#include "web/check.h"
#include "web/heap_model.h"

#include <stddef.h>
#include <stdint.h>

#define ACTION_BYTES_MAX 65536U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

void web_fail(const char *condition, const char *file, uint32_t line) {
    test_fail(condition, file, line);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes > ACTION_BYTES_MAX) return -1;
    web_heap_model_run(data, (uint32_t)size_bytes);
    return 0;
}
