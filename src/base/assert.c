#include "base/assert.h"

#include <stddef.h>
#include <stdint.h>

// The only state shared by the whole process. `cmake/check_symbols.cmake` allows it by name.
static struct {
    blk_assert_handler handler;
    void *context;
} assert_state;

void blk_assert_handler_set(blk_assert_handler handler, void *context) {
    assert_state.handler = handler;
    assert_state.context = context;
}

_Noreturn void blk_assert_fail(const char *condition, const char *file, uint32_t line) {
    // Forget the handler first: if it breaks an assertion too, the program stops at once.
    const blk_assert_handler handler = assert_state.handler;
    assert_state.handler = NULL;
    if (handler != NULL) handler(assert_state.context, condition, file, line);
    __builtin_trap();
}
