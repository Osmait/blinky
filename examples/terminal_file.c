// `fallocate` is only there with this name.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _GNU_SOURCE 1
#include "terminal_file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/falloc.h>
#endif

static bool is_plain(int file, struct stat *now) {
    return fstat(file, now) == 0 && S_ISREG(now->st_mode);
}

bool file_room_take(int file, uint64_t size_bytes) {
    struct stat now;
    struct rlimit most;
    if (!is_plain(file, &now)) return true; // As a terminal or a pipe.
    // Past it a signal would end the program.
    if (getrlimit(RLIMIT_FSIZE, &most) == 0 && most.rlim_cur != RLIM_INFINITY &&
        size_bytes > most.rlim_cur) {
        errno = EFBIG;
        return false;
    }
#ifdef __linux__
    // Its size stays, so whoever reads it meanwhile finds no zeros at its end.
    while (size_bytes > 0 && fallocate(file, FALLOC_FL_KEEP_SIZE, 0, (off_t)size_bytes) != 0) {
        const int error = errno;
        if (error == EINTR) continue;
        if (error != ENOSPC && error != EDQUOT && error != EFBIG) return true; // It cannot say.
        (void)!ftruncate(file, now.st_size); // The part that there was goes back.
        errno = error;
        return false;
    }
#endif
    return true;
}

bool file_end_set(int file, uint64_t size_bytes) {
    struct stat now;
    if (!is_plain(file, &now)) return true;
    while (ftruncate(file, (off_t)size_bytes) != 0) {
        if (errno != EINTR) return false;
    }
    return true;
}
