// What a fuzzer does before anything, with the bytes at random of `fuzz_random.c` and without them.
#pragma once

/// Does nothing, unless a fuzzer has its own.
void fuzz_start(int count, char *const *arguments);
