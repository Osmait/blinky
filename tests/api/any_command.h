// Which command a fuzzer gives to an editor. The common ones come more often, and any other one
// comes too: `any_command_test.c` counts them.
#pragma once

#include <stdint.h>

/// Of 256 first bytes, `often` give one of `kinds`. The others give the command of the second byte.
typedef struct any_commands {
    uint32_t often;
    uint32_t kinds_count;
    uint8_t kinds[8];
} any_commands;

extern const any_commands any_commands_of_editor;
extern const any_commands any_commands_of_proposals;
extern const any_commands any_commands_of_view;

/// A BLK_DO_... from two bytes of the fuzzer. Both are always taken, as one is not enough: with the
/// rest of the first one, what is after the common ones never came (#492).
uint32_t any_command(const any_commands *self, uint32_t first, uint32_t second);
