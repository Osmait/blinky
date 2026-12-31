#ifdef __linux__
// `fallocate` is only there with this name.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _GNU_SOURCE 1
#endif
#include "terminal_file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/falloc.h>
#include <sys/xattr.h>

#define ATTRIBUTE_BYTES 65536U // The most that Linux takes, of a value and of all the names.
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

#ifdef __linux__

// One of them. False if it cannot be the same.
static bool attribute_copy(int from, int to, const char *name) {
    static uint8_t wanted[ATTRIBUTE_BYTES];
    static uint8_t own[ATTRIBUTE_BYTES];
    const ssize_t count = fgetxattr(from, name, wanted, sizeof(wanted));
    if (count < 0) return errno == ENODATA; // It went away meanwhile.
    // Some may be given only by the system, which gives the same to a new file.
    if (fgetxattr(to, name, own, sizeof(own)) == count && memcmp(wanted, own, (size_t)count) == 0) {
        return true;
    }
    return fsetxattr(to, name, wanted, (size_t)count, 0) == 0;
}

bool file_attributes_copy(int from, int to) {
    static char names[ATTRIBUTE_BYTES];
    ssize_t count = flistxattr(from, names, sizeof(names));
    if (count < 0 && errno != ENOTSUP) return false;
    for (ssize_t at = 0; at < count; at += (ssize_t)strlen(&names[at]) + 1) {
        if (!attribute_copy(from, to, &names[at])) return false;
    }
    // A folder may give its own list to each new file, and the old one may have none.
    count = flistxattr(to, names, sizeof(names));
    if (count < 0 && errno != ENOTSUP) return false;
    for (ssize_t at = 0; at < count; at += (ssize_t)strlen(&names[at]) + 1) {
        const bool is_extra = fgetxattr(from, &names[at], NULL, 0) < 0 && errno == ENODATA;
        if (is_extra && fremovexattr(to, &names[at]) != 0) return false;
    }
    return true;
}

#else

bool file_attributes_copy(int from, int to) {
    (void)from;
    (void)to;
    return true;
}

#endif
