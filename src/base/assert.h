// Assertions that stay on in every build.
//
// An assertion states a fact about our own code. What comes from a file, a server or a person is
// checked with an `if` and answered with an `blk_result`, never with an assertion.
#pragma once

#include <stdint.h>

/// Called once, when an assertion fails, before the program stops. It must not call this library.
typedef void (*blk_assert_handler)(
    void *context, const char *condition, const char *file, uint32_t line);

/// Sets the handler of the whole process. Call it before creating any object or thread. `NULL`
/// removes it. The context must live as long as the handler is set.
void blk_assert_handler_set(blk_assert_handler handler, void *context);

/// Use `BLK_ASSERT` and not this function.
_Noreturn void blk_assert_fail(const char *condition, const char *file, uint32_t line);

#define BLK_ASSERT(condition)                                                                      \
    ((condition) ? (void)0 : blk_assert_fail(#condition, __FILE__, (uint32_t)__LINE__))
