#include "base/assert.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

// Two threads may fail at once, and only one of them has the handler. The core has no locks.
_Static_assert(ATOMIC_POINTER_LOCK_FREE == 2, "a pointer is exchanged in one step");

// The only state shared by the whole process. `cmake/check_symbols.cmake` allows it by name.
static struct {
    _Atomic(bk_assert_handler) handler;
    void *context; // Written before the handler, and read by who takes the handler away.
} assert_state;

void bk_assert_handler_set(bk_assert_handler handler, void *context) {
    assert_state.context = context;
    atomic_store_explicit(&assert_state.handler, handler, memory_order_release);
}

_Noreturn void bk_assert_fail(const char *condition, const char *file, uint32_t line) {
    // Forget the handler first: if it breaks an assertion too, the program stops at once.
    const bk_assert_handler handler = atomic_exchange_explicit(
        &assert_state.handler, NULL, memory_order_acquire);
    if (handler != NULL) handler(assert_state.context, condition, file, line);
    __builtin_trap();
}
