// The simulator with the bytes of libFuzzer in place of a seed. `simulator --bytes FILE` says what
// the actions of a file are, and makes them fewer.
#include "simulator/run.h"

#include <stddef.h>
#include <stdint.h>

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static sim_run run;
    run = sim_run_of_bytes(data, size_bytes);
    sim_run_do(&run, false, NULL);
    return 0;
}
