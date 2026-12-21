// The name and the folder of a path, as `basename` and `dirname` of `path` of Monaco, which are the
// ones of Node: the one of POSIX, or the one of Windows, with its drives and its servers.
#pragma once

#include "rules/names.h"

#include <stdbool.h>

/// The last part. A part of the text of the path, maybe empty.
bk_name bk_path_base(bk_name path, bool is_windows);

/// All before the last part. A path without a folder gives a dot, which is not of its text.
bk_name bk_path_folder(bk_name path, bool is_windows);

/// Whether a folder is that dot.
bool bk_path_is_dot(bk_name path);
