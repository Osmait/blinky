// `check_module.cmake` must reject it: it asks the system for memory.
#include <stdlib.h>

void *blk_sample_memory(void);

void *blk_sample_memory(void) {
    return malloc(1);
}
