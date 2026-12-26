// The terminal as an editor needs it, for the examples: each key comes at once, there is another
// screen, and all is as it was however the program ends, and also while it is stopped.
#pragma once

#include <stdbool.h>

/// Changes the mode and writes `enter`. At the end, when a signal ends or stops the program, it
/// writes `leave` and puts the mode of before. When it goes on, `enter` again. Both texts stay
/// where they are. Nothing happens if the input is no terminal.
void terminal_mode_enter(const char *enter, const char *leave);

/// For `poll`: there is something to read when everything has to be drawn again. -1 if nobody can
/// say it.
int terminal_mode_file(void);

/// Whether everything has to be drawn again, since the last question: the size may be another one,
/// or the program was stopped and somebody else wrote in the screen.
bool terminal_mode_is_new(void);

/// A file that is not whole yet: it goes away if a signal ends the program. NULL for none. The name
/// stays where it is until the next call.
void terminal_mode_unfinished(const char *path);
