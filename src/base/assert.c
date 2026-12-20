#include "base/assert.h"

#include <stddef.h>
#include <stdint.h>

// The only state shared by the whole process. `cmake/check_symbols.cmake` allows it by name.
static struct {
    ed_assert_handler handler;
    void *context;
} assert_state;

void ed_assert_handler_set(ed_assert_handler handler, void *context) {
    assert_state.handler = handler;
    assert_state.context = context;
}

_Noreturn void ed_assert_fail(const char *condition, const char *file, uint32_t line) {
    // Forget the handler first: if it breaks an assertion too, the program stops at once.
    const ed_assert_handler handler = assert_state.handler;
    assert_state.handler = NULL;
    if (handler != NULL) handler(assert_state.context, condition, file, line);
    __builtin_trap();
}
