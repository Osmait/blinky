// The terminal example in a terminal: what it does when the size changes, and what it leaves behind
// however it ends. `cmake/check_terminal.cmake` checks the rest, without one.
//
// terminal_test PROGRAM FILE

// A terminal of our own is only there with this name, which POSIX gives.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _XOPEN_SOURCE 700
#include "test.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#define SHOWN_MAX 1048576U
#define WAIT_MS 20000 // For something that has to come, on a computer that is busy.
#define QUIET_MS 400  // Without anything new, it is waiting for a key.
#define LINES 50U

static const char *program;
static const char *path;

typedef struct terminal {
    int master;
    int slave;
    pid_t process;
    struct termios before;
    uint32_t shown_count;
    char shown[SHOWN_MAX]; // What the program wrote, with a zero at the end.
} terminal;

static terminal self;

static void size_set(uint16_t rows, uint16_t columns) {
    const struct winsize size = {.ws_row = rows, .ws_col = columns};
    TEST_CHECK(ioctl(self.master, TIOCSWINSZ, &size) == 0);
}

static _Noreturn void child_run(void) {
    // What it breaks on purpose leaves no file.
    const struct rlimit none = {.rlim_cur = 0, .rlim_max = 0};
    (void)setrlimit(RLIMIT_CORE, &none);
    if (setsid() < 0 || ioctl(self.slave, TIOCSCTTY, 0) != 0) _exit(126);
    for (int file = 0; file < 3; file += 1) {
        if (dup2(self.slave, file) < 0) _exit(126);
    }
    (void)close(self.master);
    (void)close(self.slave);
    (void)execl(program, program, "--server", "none", path, (char *)NULL);
    _exit(127);
}

// Reads what it writes for a time. False if nothing came.
static bool shown_read(int milliseconds) {
    struct pollfd file = {.fd = self.master, .events = POLLIN};
    if (poll(&file, 1, milliseconds) <= 0) return false;
    TEST_CHECK(self.shown_count + 1U < SHOWN_MAX);
    const ssize_t got = read(
        self.master, &self.shown[self.shown_count], SHOWN_MAX - 1U - self.shown_count);
    if (got <= 0) return false;
    self.shown_count += (uint32_t)got;
    self.shown[self.shown_count] = '\0';
    return true;
}

static void shown_forget(void) {
    self.shown_count = 0;
    self.shown[0] = '\0';
}

static bool shows(const char *text) {
    while (strstr(self.shown, text) == NULL) {
        if (!shown_read(WAIT_MS)) return false;
    }
    return true;
}

// Until there is nothing else to draw.
static void shown_settle(void) {
    while (shown_read(QUIET_MS)) continue;
}

static void terminal_open(void) {
    FILE *file = fopen(path, "w");
    TEST_CHECK(file != NULL);
    for (uint32_t line = 0; line < LINES; line += 1) (void)fputs("one\n", file);
    TEST_CHECK(fclose(file) == 0);
    self.master = posix_openpt(O_RDWR | O_NOCTTY);
    TEST_CHECK(self.master >= 0);
    TEST_CHECK(grantpt(self.master) == 0);
    TEST_CHECK(unlockpt(self.master) == 0);
    // It stays open here, so what the program leaves can be read when it is gone.
    self.slave = open(ptsname(self.master), O_RDWR | O_NOCTTY);
    TEST_CHECK(self.slave >= 0);
    TEST_CHECK(tcgetattr(self.slave, &self.before) == 0);
    TEST_CHECK((self.before.c_lflag & (tcflag_t)ICANON) != 0);
    size_set(30, 100);
    shown_forget();
    (void)fflush(NULL);
    self.process = fork();
    TEST_CHECK(self.process >= 0);
    if (self.process == 0) child_run();
    TEST_CHECK(shows("\x1b[?25h"));
}

// Waits for its end, and checks that the terminal is as it was.
static void terminal_close(int *status) {
    pid_t ended = 0;
    // In macOS it does not leave the terminal until somebody reads what it wrote.
    for (int turn = 0; ended == 0; turn += 1) {
        TEST_CHECK(turn < WAIT_MS);
        if (!shown_read(20)) (void)poll(NULL, 0, 1);
        ended = waitpid(self.process, status, WNOHANG);
    }
    TEST_CHECK(ended == self.process);
    while (shown_read(0)) continue;
    // From this side: in macOS the other one is no terminal any more when its session is gone.
    struct termios after;
    TEST_CHECK(tcgetattr(self.master, &after) == 0);
    TEST_CHECK(after.c_lflag == self.before.c_lflag);
    TEST_CHECK(after.c_iflag == self.before.c_iflag);
    TEST_CHECK(after.c_oflag == self.before.c_oflag);
    // The mouse, the pastes, the lines that wrap, and the other screen.
    TEST_CHECK(strstr(self.shown, "\x1b[?1000l") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?2004l") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?7h") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?25h") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?1049l") != NULL);
    TEST_CHECK(close(self.slave) == 0);
    TEST_CHECK(close(self.master) == 0);
}

static void quitting_leaves_the_terminal(void) {
    terminal_open();
    shown_forget();
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
}

static void a_resize_draws_without_a_key(void) {
    terminal_open();
    TEST_CHECK(strstr(self.shown, "    29 ") != NULL);
    shown_settle();
    shown_forget();
    size_set(12, 40);
    TEST_CHECK(shows("    11 "));
    shown_settle();
    TEST_CHECK(strstr(self.shown, "    12 ") == NULL);
    // Several at once, as when somebody drags a corner: the last one stays.
    shown_forget();
    for (uint16_t rows = 13; rows <= 20; rows += 1) size_set(rows, 60);
    TEST_CHECK(shows("    19 "));
    shown_settle();
    TEST_CHECK(strstr(self.shown, "    20 ") == NULL);
    // It still reads the keys.
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

static void a_crash_leaves_the_terminal(void) {
    // An assertion ends the program with one of the first ones, by the machine.
    static const int signals[] = {SIGILL, SIGABRT, SIGSEGV, SIGTERM, SIGHUP};
    for (uint32_t index = 0; index < sizeof(signals) / sizeof(signals[0]); index += 1) {
        terminal_open();
        shown_forget();
        TEST_CHECK(kill(self.process, signals[index]) == 0);
        int status = 0;
        terminal_close(&status);
        // Whoever started it still knows how it ended.
        TEST_CHECK(WIFSIGNALED(status));
        TEST_CHECK(WTERMSIG(status) == signals[index]);
    }
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(quitting_leaves_the_terminal),
        TEST_CASE(a_resize_draws_without_a_key),
        TEST_CASE(a_crash_leaves_the_terminal),
    };
    TEST_CHECK(count == 3);
    program = arguments[1];
    path = arguments[2];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
