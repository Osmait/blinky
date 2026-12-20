// Reading C without understanding it: enough for the rules, and nothing more.
#pragma once

#include <stdbool.h>
#include <stddef.h>

/// Copies `text` with comments and the inside of strings turned into spaces. Lines stay in place.
/// `code` has room for `TIDY_TEXT_SIZE_BYTES_MAX`.
void scan_code_only(const char *text, char *code);

/// The next time that `word` appears alone, and not inside a longer name. `NULL` if it does not.
const char *scan_word(const char *text, const char *word);

bool scan_starts_with(const char *text, const char *prefix);
bool scan_ends_with(const char *text, const char *suffix);

/// The length of the line, without its end.
size_t scan_line_length(const char *line);

/// The start of the next line, or `NULL` after the last one.
const char *scan_line_next(const char *line);
