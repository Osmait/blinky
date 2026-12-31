#ifdef __linux__
// `unshare` is only there with this name.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _GNU_SOURCE 1
#endif
#include "small_disk.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __linux__

#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>

static bool file_say(const char *path, const char *text) {
    const int file = open(path, O_WRONLY);
    if (file < 0) return false;
    const bool is_good = write(file, text, strlen(text)) == (ssize_t)strlen(text);
    return close(file) == 0 && is_good;
}

bool small_disk_enter(const char *folder, uint32_t kilobytes) {
    char users[64];
    char groups[64];
    char size[64];
    (void)snprintf(users, sizeof(users), "0 %u 1", getuid());
    (void)snprintf(groups, sizeof(groups), "0 %u 1", getgid());
    (void)snprintf(size, sizeof(size), "size=%uk", kilobytes);
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS) != 0) return false;
    return file_say("/proc/self/setgroups", "deny") && file_say("/proc/self/uid_map", users) &&
           file_say("/proc/self/gid_map", groups) && mount("none", folder, "tmpfs", 0, size) == 0;
}

#else

bool small_disk_enter(const char *folder, uint32_t kilobytes) {
    (void)folder;
    (void)kilobytes;
    return false;
}

#endif
