// Goes before each file of the library, with `-include`. Everything is hidden but what the headers
// declare, which `blinky.raw` looks for by its name.
#pragma once

#if defined(_WIN32) && defined(__clang__)
#pragma clang attribute push(__declspec(dllexport), apply_to = function)
#endif
#pragma GCC visibility push(default)
#define BLK_UNSTABLE
#include <blinky.h>
#include <blinky_large.h>
#include <blinky_lsp.h>
#include <blinky_together.h>
#include <blinky_vim.h>
#pragma GCC visibility pop
#if defined(_WIN32) && defined(__clang__)
#pragma clang attribute pop
#endif
