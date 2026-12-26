// What saving asks of the disk beyond POSIX, for the examples of the terminal and of the window.
// All of it is for the owner of a file: that nothing of it is lost when somebody saves.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// Takes the room for all of a text before anything of a file that is open is written over. False
/// with `errno` if there is none, and then the file is as it was. A disk that cannot say it, and a
/// system that is not Linux, only say what the limit of the process is.
bool file_room_take(int file, uint64_t size_bytes);

/// Ends a file after a text that was written over a longer one, and gives back the room that was
/// not used. False with `errno`.
bool file_end_set(int file, uint64_t size_bytes);

/// Gives to `to` what `from` has beside its owner and its permissions: its access list, and what
/// other programs keep with it. False if something cannot be the same. It goes after `fchmod`,
/// because with a list the bits of the group mean another thing. Only in Linux: in other systems
/// it says yes and does nothing, so there a list is lost if the file is replaced.
bool file_attributes_copy(int from, int to);
