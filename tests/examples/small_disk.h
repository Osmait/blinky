// A disk with little room, for what an app does when there is none left.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// Mounts one over a folder that exists, which only this process and the ones that it starts see.
/// It is for a process that ends after it, with one thread. False where a person may not do it.
bool small_disk_enter(const char *folder, uint32_t kilobytes);
