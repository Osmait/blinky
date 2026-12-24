// What the page has to have right, checked in every build.
#pragma once

#include <stdint.h>

/// Says what is wrong and never returns: the page throws an error, and the module is of no use any
/// more. A test gives its own.
#if defined(__wasm__)
__attribute__((import_module("blinky"), import_name("fail")))
#endif
_Noreturn void web_fail(const char *condition, const char *file, uint32_t line);

#define WEB_CHECK(condition)                                                                       \
    ((condition) ? (void)0 : web_fail(#condition, __FILE__, (uint32_t)__LINE__))
