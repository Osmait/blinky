// What patterns can ask with `\p{…}`: every property of JavaScript.
#pragma once

#include "files.h"

/// Reads what it needs from the folder, and writes `rules/unicode_properties.h`.
void properties_output(const char *folder, output *to);
