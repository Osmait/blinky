// A terminal of our own is only there with this name, which POSIX gives.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _XOPEN_SOURCE 700
#include "terminal.h"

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
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

terminal self;

void terminal_size_set(uint16_t rows, uint16_t columns) {
    const struct winsize size = {.ws_row = rows, .ws_col = columns};
    TEST_CHECK(ioctl(self.master, TIOCSWINSZ, &size) == 0);
}

bool terminal_read(int milliseconds) {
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

void terminal_forget(void) {
    self.shown_count = 0;
    self.shown[0] = '\0';
}

bool terminal_shows(const char *text) {
    while (strstr(self.shown, text) == NULL) {
        if (!terminal_read(WAIT_MS)) return false;
    }
    return true;
}

void terminal_settle(void) {
    while (terminal_read(QUIET_MS)) continue;
}

const char *terminal_row(uint32_t row, uint32_t columns) {
    static char cells[CELLS_MAX + 1U];
    TEST_CHECK(columns <= CELLS_MAX);
    memset(cells, ' ', columns);
    cells[columns] = '\0';
    unsigned long at_row = 1;
    unsigned long at = 1;
    for (const char *next = self.shown; *next != '\0'; next += 1) {
        if (next[0] == '\x1b' && next[1] == '[') {
            char *end = NULL;
            const unsigned long first = strtoul(&next[2], &end, 10);
            const unsigned long second = *end == ';' ? strtoul(&end[1], &end, 10) : 1U;
            next = end + strcspn(end, "ABCDEFGHJKSTfhlmnqrsu");
            if (*next == '\0') break;
            if (*next == 'H') at_row = first;
            if (*next == 'H') at = second;
            if (*next == 'K' && at_row == row) memset(&cells[at - 1U], ' ', columns - at + 1U);
        } else if ((unsigned char)*next >= 0x20U && ((unsigned char)*next & 0xC0U) != 0x80U) {
            if (at_row == row) cells[at - 1U] = (char)((unsigned char)*next < 0x80U ? *next : '?');
            if (at < columns) at += 1;
        }
    }
    return cells;
}

// What a child does before anything: the terminal is its own, for the three files.
static void child_enter(void) {
    // What it breaks on purpose leaves no file.
    const struct rlimit none = {.rlim_cur = 0, .rlim_max = 0};
    (void)setrlimit(RLIMIT_CORE, &none);
    if (setsid() < 0 || ioctl(self.slave, TIOCSCTTY, 0) != 0) _exit(126);
    for (int file = 0; file < 3; file += 1) {
        if (dup2(self.slave, file) < 0) _exit(126);
    }
    (void)close(self.master);
    (void)close(self.slave);
}

static _Noreturn void program_run(const char *program, const char *const *arguments) {
    // It changes none of them, but its type does not say it.
    char *const *given = NULL;
    memcpy(&given, &arguments, sizeof(given));
    (void)execv(program, given);
    _exit(127);
}

static void line_say(const char *text) {
    (void)!write(STDOUT_FILENO, text, strlen(text));
}

// The little of a shell that has to do with a program that stops.
static _Noreturn void shell_run(const char *program, const char *const *arguments) {
    (void)signal(SIGTTOU, SIG_IGN); // It gives the terminal away, and takes it back.
    const pid_t job = fork();
    if (job < 0) _exit(126);
    // Both do it, as nobody knows which one is first.
    (void)setpgid(job, job);
    (void)tcsetpgrp(STDIN_FILENO, job == 0 ? getpid() : job);
    if (job == 0) {
        (void)signal(SIGTTOU, SIG_DFL);
        program_run(program, arguments);
    }
    int status = 0;
    while (waitpid(job, &status, WUNTRACED) == job && WIFSTOPPED(status)) {
        struct termios now;
        (void)tcsetpgrp(STDIN_FILENO, getpid());
        const bool is_before = tcgetattr(STDIN_FILENO, &now) == 0 &&
                               now.c_lflag == self.before.c_lflag &&
                               now.c_iflag == self.before.c_iflag &&
                               now.c_oflag == self.before.c_oflag;
        line_say(is_before ? "STOPPED as before\n" : "STOPPED in another mode\n");
        char line[16];
        (void)!read(STDIN_FILENO, line, sizeof(line));
        (void)tcsetpgrp(STDIN_FILENO, job);
        (void)kill(job, SIGCONT);
    }
    _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 125);
}

static void typed_write(const char **typed) {
    if (*typed == NULL) return;
    TEST_CHECK(write(self.master, *typed, strlen(*typed)) == (ssize_t)strlen(*typed));
    *typed = NULL;
}

static void terminal_make(void) {
    self.master = posix_openpt(O_RDWR | O_NOCTTY);
    TEST_CHECK(self.master >= 0);
    TEST_CHECK(grantpt(self.master) == 0);
    TEST_CHECK(unlockpt(self.master) == 0);
    // It stays open here, so what the program leaves can be read when it is gone.
    self.slave = open(ptsname(self.master), O_RDWR | O_NOCTTY);
    TEST_CHECK(self.slave >= 0);
    TEST_CHECK(tcgetattr(self.slave, &self.before) == 0);
    TEST_CHECK((self.before.c_lflag & (tcflag_t)ICANON) != 0);
    terminal_size_set(30, 100);
    terminal_forget();
    typed_write(&self.typed_before);
    (void)fflush(NULL);
}

static void program_wait(void) {
    typed_write(&self.typed_meanwhile);
    TEST_CHECK(terminal_shows("\x1b[?25h"));
    self.has_mouse = strstr(self.shown, "\x1b[?1000h") != NULL;
    self.has_paste = strstr(self.shown, "\x1b[?2004h") != NULL;
}

void terminal_start(const char *program, const char *const *arguments) {
    terminal_make();
    self.process = fork();
    TEST_CHECK(self.process >= 0);
    if (self.process == 0) {
        child_enter();
        program_run(program, arguments);
    }
    program_wait();
}

void terminal_start_job(const char *program, const char *const *arguments) {
    terminal_make();
    self.process = fork();
    TEST_CHECK(self.process >= 0);
    if (self.process == 0) {
        child_enter();
        shell_run(program, arguments);
    }
    program_wait();
}

void terminal_close(int *status) {
    pid_t ended = 0;
    // In macOS it does not leave the terminal until somebody reads what it wrote.
    for (int turn = 0; ended == 0; turn += 1) {
        TEST_CHECK(turn < WAIT_MS);
        if (!terminal_read(20)) (void)poll(NULL, 0, 1);
        ended = waitpid(self.process, status, WNOHANG);
    }
    TEST_CHECK(ended == self.process);
    while (terminal_read(0)) continue;
    // From this side: in macOS the other one is no terminal any more when its session is gone.
    struct termios after;
    TEST_CHECK(tcgetattr(self.master, &after) == 0);
    TEST_CHECK(after.c_lflag == self.before.c_lflag);
    TEST_CHECK(after.c_iflag == self.before.c_iflag);
    TEST_CHECK(after.c_oflag == self.before.c_oflag);
    // The mouse and the pastes, if it had them, the lines that wrap, and the other screen.
    TEST_CHECK(!self.has_mouse || strstr(self.shown, "\x1b[?1000l") != NULL);
    TEST_CHECK(!self.has_paste || strstr(self.shown, "\x1b[?2004l") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?7h") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?25h") != NULL);
    TEST_CHECK(strstr(self.shown, "\x1b[?1049l") != NULL);
    TEST_CHECK(close(self.slave) == 0);
    TEST_CHECK(close(self.master) == 0);
}

void terminal_keys(const char *keys) {
    terminal_settle();
    terminal_forget();
    TEST_CHECK(write(self.master, keys, strlen(keys)) == (ssize_t)strlen(keys));
}
