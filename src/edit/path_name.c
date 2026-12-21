#include "edit/path_name.h"

#include "base/assert.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PATH_NONE UINT32_MAX

static bool path_is_break(bk_name path, uint32_t at, bool is_windows) {
    BK_ASSERT(path.text != NULL);
    BK_ASSERT(at < path.size);
    return path.text[at] == '/' || (is_windows && path.text[at] == '\\');
}

// Where a run of breaks, or of other letters, ends.
static uint32_t path_run(bk_name path, uint32_t at, bool is_break) {
    BK_ASSERT(path.text != NULL);
    BK_ASSERT(at <= path.size);
    while (at < path.size && path_is_break(path, at, true) == is_break) at += 1U;
    return at;
}

// `C:`.
static bool path_has_drive(bk_name path) {
    BK_ASSERT(path.text != NULL || path.size == 0);
    if (path.size < 2 || path.text[1] != ':') return false;
    const uint8_t letter = path.text[0];
    BK_ASSERT(path.size >= 2);
    return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
}

// Where the root of a path of Windows ends, or `PATH_NONE` without one: `\`, `C:`, `C:\` or
// `\\server\share\`. All of the path if there is nothing after the share.
static uint32_t path_root_windows(bk_name path) {
    BK_ASSERT(path.size > 1);
    if (path_has_drive(path)) return path.size > 2 && path_is_break(path, 2, true) ? 3U : 2U;
    if (!path_is_break(path, 0, true)) return PATH_NONE;
    if (!path_is_break(path, 1, true)) return 1;
    const uint32_t server = path_run(path, 2, false);
    if (server == path.size || server == 2) return 1;
    const uint32_t share = path_run(path, server, true);
    if (share == path.size) return 1;
    const uint32_t end = path_run(path, share, false);
    BK_ASSERT(end > share);
    return end == path.size ? end : end + 1U;
}

bk_name bk_path_base(bk_name path, bool is_windows) {
    BK_ASSERT(path.text != NULL || path.size == 0);
    const uint32_t first = is_windows && path_has_drive(path) ? 2U : 0U;
    uint32_t end = path.size;
    while (end > first && path_is_break(path, end - 1U, is_windows)) end -= 1U;
    uint32_t start = end;
    while (start > first && !path_is_break(path, start - 1U, is_windows)) start -= 1U;
    BK_ASSERT(start <= end);
    if (start == end) return (bk_name){.text = path.text, .size = 0};
    return (bk_name){.text = &path.text[start], .size = end - start};
}

bk_name bk_path_folder(bk_name path, bool is_windows) {
    static const uint8_t dot[1] = {'.'};
    bk_name folder = {.text = dot, .size = 1};
    BK_ASSERT(path.text != NULL || path.size == 0);
    if (path.size == 0) return folder;
    if (path.size == 1 && !path_is_break(path, 0, is_windows)) return folder;
    uint32_t root = PATH_NONE;
    if (is_windows && path.size > 1) {
        root = path_root_windows(path);
    } else if (path_is_break(path, 0, is_windows)) {
        root = 1;
    }
    const uint32_t first = root == PATH_NONE ? 0U : root;
    // The breaks at the end, the last part, and one break before it.
    uint32_t end = path.size;
    while (end > first && path_is_break(path, end - 1U, is_windows)) end -= 1U;
    while (end > first && !path_is_break(path, end - 1U, is_windows)) end -= 1U;
    if (end == first && root == PATH_NONE) return folder;
    if (end > first) {
        end -= 1U;
        // `//a` is in `//`.
        if (!is_windows && root == 1 && end == 1) end = 2;
    }
    folder = (bk_name){.text = path.text, .size = end};
    BK_ASSERT(folder.size <= path.size);
    return folder;
}

bool bk_path_is_dot(bk_name path) {
    BK_ASSERT(path.text != NULL || path.size == 0);
    BK_ASSERT(path.size < PATH_NONE);
    return path.size == 1 && path.text[0] == '.';
}
