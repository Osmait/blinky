// A terminal of our own with a program in it, for the tests of the examples: what it wrote can be
// looked at, and the size and the keys come from the test.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <termios.h>

#define SHOWN_MAX 1048576U
#define WAIT_MS 20000 // For something that has to come, on a computer that is busy.
#define QUIET_MS 400  // Without anything new, it is waiting for a key.
#define CELLS_MAX 200U

typedef struct terminal {
    int master;
    int slave;
    pid_t process; // The program, or the shell that started it.
    struct termios before;
    bool has_mouse; // It asked for the mouse.
    bool has_paste; // It asked for marks around what is pasted.
    // What somebody types before the next program starts, and while it does. Each start forgets it.
    const char *typed_before;
    const char *typed_meanwhile;
    uint32_t shown_count;
    char shown[SHOWN_MAX]; // What the program wrote, with a zero at the end.
} terminal;

/// The one of the test that runs. There is only one at a time.
extern terminal self;

/// Runs a program with its arguments, the last one NULL, in a new terminal of 30 rows and 100
/// columns, and waits until it shows its cursor.
void terminal_start(const char *program, const char *const *arguments);

/// The same from a shell, which can be stopped: only the ones that a shell starts can. When it
/// stops, the shell writes `STOPPED` and if the mode is the one of before, and goes on with it
/// after a line.
void terminal_start_job(const char *program, const char *const *arguments);

/// Waits for its end, and checks that the terminal is as it was.
void terminal_close(int *status);

void terminal_size_set(uint16_t rows, uint16_t columns);

/// Reads what it writes for a time. False if nothing came.
bool terminal_read(int milliseconds);

/// Forgets what it wrote before.
void terminal_forget(void);

/// Waits for a text. False if it does not come.
bool terminal_shows(const char *text);

/// Until there is nothing else to draw.
void terminal_settle(void);

/// Settles, forgets, and writes some keys.
void terminal_keys(const char *keys);

/// What a row of a terminal has after all that was written, by its rules: after the last column the
/// cursor stays over it, and `ESC [ K` takes away the cell of the cursor too. It is only for
/// letters of one cell, and one that is not ASCII is a `?`.
const char *terminal_row(uint32_t row, uint32_t columns);
