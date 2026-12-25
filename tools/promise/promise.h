// What a header promised to the apps that were built with it, against the header of now.
#pragma once

#include <stdint.h>

#define PROMISE_BYTES_MAX (1U << 20U)

/// How many things of the stable part of `old` are not in `now` as they were, and prints each one.
/// A function, a type and a number stay as they are written. A struct with `size` may have more
/// fields at its end, and a field `reserved` may get a name. The version may change. A condition in
/// the stable part is one more, but its guard and the ones of C++: nobody knows what an app gets.
uint32_t promise_broken(const char *old, const char *now);

/// Small headers that break each rule, and others that do not. How many were judged wrong.
uint32_t promise_samples(void);
