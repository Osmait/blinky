#include "terminal_mode.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios mode_before;
static struct termios mode_raw;
static const char *text_enter;
static const char *text_leave;
static int woken[2] = {-1, -1}; // A pipe: a signal writes in it, and whoever waits wakes up.
// A signal reads it, and each one comes between two whole writes of it.
static const char *volatile unfinished;
// How many bytes that nobody read yet are of before the mode changed.
static volatile sig_atomic_t early;

// What is below is only with what a signal may call --------------------------------------------

static void text_write(const char *text) {
    (void)!write(STDOUT_FILENO, text, strlen(text));
}

// What was typed before stays: whoever types does not wait for the program. `ioctl` is not in the
// list of POSIX, but `tcsetattr` is, and it is made with it.
static void mode_enter(void) {
    int waiting = 0;
    (void)tcsetattr(STDIN_FILENO, TCSADRAIN, &mode_raw);
    // NOLINTNEXTLINE(bugprone-signal-handler,cert-msc54*,cert-sig30*)
    if (ioctl(STDIN_FILENO, FIONREAD, &waiting) == 0) early = waiting;
}

static void mode_leave(void) {
    text_write(text_leave);
    (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &mode_before);
}

// `atexit` is not for a program that a signal ends, as an assertion does. The signal goes on after
// this, so whoever started the program knows how it ended.
static void signal_ends(int number) {
    const char *path = unfinished;
    if (path != NULL) (void)unlink(path);
    mode_leave();
    (void)signal(number, SIG_DFL);
    (void)raise(number);
}

static void signal_wakes(int number) {
    // Whoever was stopped still finds its own `errno`, which POSIX lets a signal read and write.
    // NOLINTNEXTLINE(bugprone-signal-handler,cert-msc54*,cert-sig30*)
    const int error = errno;
    // Some systems forget it each time. One that comes before this line is lost, and it changes
    // nothing: nobody asks for the size until the byte below is there.
    (void)signal(number, signal_wakes);
    (void)!write(woken[1], "", 1); // If it is full, there is something to read already.
    errno = error;
}

// The shell gets its terminal, and the usual action of the signal stops the program after this.
static void signal_stops(int number) {
    // NOLINTNEXTLINE(bugprone-signal-handler,cert-msc54*,cert-sig30*): as above.
    const int error = errno;
    mode_leave();
    (void)signal(number, SIG_DFL);
    (void)raise(number);
    errno = error;
}

// The shell wrote in the screen meanwhile, and the mode is the one of the shell.
static void signal_goes_on(int number) {
    // NOLINTNEXTLINE(bugprone-signal-handler,cert-msc54*,cert-sig30*): as above.
    const int error = errno;
    (void)signal(number, signal_goes_on);
    (void)signal(SIGTSTP, signal_stops);
    mode_enter();
    text_write(text_enter);
    (void)!write(woken[1], "", 1);
    errno = error;
}

// Out of the signals ----------------------------------------------------------------------------

static void signals_take(void) {
    static const int ends[] = {
        SIGILL, SIGTRAP, SIGABRT, SIGSEGV, SIGBUS, SIGFPE, SIGTERM, SIGHUP, SIGINT, SIGQUIT};
    for (uint32_t index = 0; index < sizeof(ends) / sizeof(ends[0]); index += 1) {
        (void)signal(ends[index], signal_ends);
    }
    if (pipe(woken) != 0) return;
    for (uint32_t index = 0; index < 2U; index += 1) {
        (void)fcntl(woken[index], F_SETFL, O_NONBLOCK);
        (void)fcntl(woken[index], F_SETFD, FD_CLOEXEC); // Not for a program that this one starts.
    }
    (void)signal(SIGWINCH, signal_wakes);
    (void)signal(SIGTSTP, signal_stops);
    (void)signal(SIGCONT, signal_goes_on);
}

void terminal_mode_enter(const char *enter, const char *leave) {
    // There would be nothing to put back.
    if (tcgetattr(STDIN_FILENO, &mode_before) != 0) return;
    text_enter = enter;
    text_leave = leave;
    mode_raw = mode_before;
    mode_raw.c_iflag &= ~(tcflag_t)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    mode_raw.c_oflag &= ~(tcflag_t)OPOST;
    mode_raw.c_cflag |= (tcflag_t)CS8;
    mode_raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    mode_raw.c_cc[VMIN] = 1;
    mode_raw.c_cc[VTIME] = 0;
    mode_enter();
    (void)atexit(mode_leave);
    signals_take();
    text_write(text_enter);
}

int terminal_mode_file(void) {
    return woken[0];
}

bool terminal_mode_is_new(void) {
    uint8_t told[64];
    bool is_new = false;
    while (woken[0] >= 0 && read(woken[0], told, sizeof(told)) > 0) is_new = true;
    return is_new;
}

void terminal_mode_read(uint8_t *bytes, size_t count) {
    const size_t before = early > 0 ? (size_t)early : 0U;
    const size_t most = count < before ? count : before;
    for (size_t index = 0; index < most; index += 1) {
        if (bytes[index] == '\n') bytes[index] = '\r';
    }
    early = (sig_atomic_t)(before - most);
}

void terminal_mode_unfinished(const char *path) {
    unfinished = path;
}
