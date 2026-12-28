// What is not as a test wants it, and somebody said why: one format for every list, in
// `tests/known/`. A line `[reason]` is of all the cases below it, each one in its line, and one
// that starts with `#` or that is empty says nothing. A case that is right by now has to leave the
// list, so that it only gets shorter.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// Once, before all the others. The text of the file stays in memory of its own.
void known_read(const char *path);

/// Whether a case has to be wrong. It is seen by this.
bool known_is(const char *name);

/// The same, compared with how it was, which is said if it is not as the list has it.
bool known_check(const char *name, bool is_wrong);

/// The reason of a case of the list, or NULL.
const char *known_why(const char *name);

/// Says each case that nobody asked for, and how many there are: for who goes over all of them.
uint32_t known_unseen(void);
