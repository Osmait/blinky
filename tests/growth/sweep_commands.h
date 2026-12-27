// What `sweep.c` does in every text.
#pragma once

#include <stdint.h>

typedef struct sweep_command {
    const char *name;
    uint32_t kind;  // BLK_DO_...
    uint32_t flags; // BLK_HOW_...
    uint32_t way;
    const char *text;
    const char *keys; // Of Vim, in place of all the others. `#` is the size of the text.
} sweep_command;

extern const sweep_command sweep_commands[];
extern const uint32_t sweep_commands_count;
