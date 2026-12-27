#include "blinky.h"

#include <stdint.h>

uint32_t sim_run(void);

uint32_t sim_run(void) {
    return blk_old_one(1);
}
