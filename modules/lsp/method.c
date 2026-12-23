#define BLK_UNSTABLE
#include "lsp/method.h"

#include "base/assert.h"
#include "base/memory.h"
#include "blinky_lsp.h" // IWYU pragma: keep. The rows of methods.h use its numbers.
#include "lsp/methods.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A text that starts an array of letters cannot be inside of parentheses.
// NOLINTNEXTLINE(bugprone-macro-parentheses)
#define METHOD_ROW(constant, name_text, asks, who, where)                                          \
    [(constant)] = {name_text, where, (who), (asks), {0}},

static const bk_lsp_method methods[] = {BK_LSP_METHODS(METHOD_ROW)};
_Static_assert(sizeof(methods) / sizeof(methods[0]) == BK_LSP_METHODS_COUNT, "all of them");

const bk_lsp_method *bk_lsp_method_get(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(methods[method].name[0] != '\0');
    return &methods[method];
}

uint32_t bk_lsp_method_find(const uint8_t *name, uint32_t name_bytes) {
    BK_ASSERT(name != NULL || name_bytes == 0);
    if (name_bytes == 0 || name_bytes >= sizeof(methods[0].name)) return BK_LSP_METHODS_COUNT;
    for (uint32_t index = 0; index < BK_LSP_METHODS_COUNT; index += 1) {
        const bk_lsp_method *method = &methods[index];
        // The names have zeros after them.
        if (method->name[name_bytes] != '\0' || method->name[name_bytes - 1U] == '\0') continue;
        if (bk_memory_is_equal(method->name, name, name_bytes)) return index;
    }
    BK_ASSERT(name_bytes > 0);
    return BK_LSP_METHODS_COUNT;
}
