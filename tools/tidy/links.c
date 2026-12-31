#include "scan.h"
#include "tidy.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Where the code of a line ends, if `at` opens some with an accent. Else `at`.
static const char *code_skip(const char *at, const char *end) {
    if (*at != '`') return at;
    const char *close = memchr(at + 1, '`', (size_t)(end - at) - 1U);
    return close == NULL ? at : close;
}

// Whether a link goes to a file of the repository. Nobody asks the network whether an address of it
// is there, and a part of a page is only looked at by who reads.
static bool is_file(const char *target, size_t length) {
    static const char *const others[] = {"#", "http://", "https://", "mailto:"};
    for (size_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        if (scan_starts_with(target, others[index])) return false;
    }
    return length > 0;
}

static void link_check(tidy_report *report, const tidy_file *file, const char *target,
    uint32_t line, bool (*exists)(const char *path)) {
    const size_t length = strcspn(target, "#)> \n");
    if (!is_file(target, length)) return;
    const char *name = strrchr(file->path, '/');
    const size_t folder = name == NULL ? 0 : (size_t)(name - file->path) + 1U;
    char path[TIDY_PATH_SIZE_BYTES_MAX];
    const int written = snprintf(
        path, sizeof(path), "%.*s%.*s", (int)folder, file->path, (int)length, target);
    const bool fits = written > 0 && (size_t)written < sizeof(path);
    if (!fits || !exists(path)) tidy_report_add(report, "dead_link", file->path, line);
}

static void line_check(tidy_report *report, const tidy_file *file, const char *start, uint32_t line,
    bool (*exists)(const char *path)) {
    const char *end = start + scan_line_length(start);
    for (const char *at = start; at < end; at += 1) {
        at = code_skip(at, end);
        if (end - at > 2 && at[0] == ']' && at[1] == '(') {
            link_check(report, file, at + 2, line, exists);
        }
    }
}

void tidy_links_check(
    tidy_report *report, const tidy_file *file, bool (*exists)(const char *path)) {
    BK_ASSERT(file->path != NULL);
    BK_ASSERT(file->text != NULL);
    if (!scan_ends_with(file->path, ".md")) return;
    bool is_code = false;
    uint32_t line = 1;
    for (const char *at = file->text; at != NULL; at = scan_line_next(at)) {
        const bool is_fence = scan_starts_with(at + strspn(at, " "), "```");
        if (is_fence) is_code = !is_code;
        if (!is_fence && !is_code) line_check(report, file, at, line, exists);
        line += 1;
    }
}
