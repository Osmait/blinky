// The terminal example in a terminal: what it does when the size changes, and what it leaves behind
// however it ends. `cmake/check_terminal.cmake` checks the rest, without one.
//
// terminal_test PROGRAM FILE SERVER

// A terminal of our own is only there with this name, which POSIX gives.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _XOPEN_SOURCE 700
#include "small_disk.h"
#include "test.h"

#include <errno.h>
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
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/xattr.h>
#endif

#define SHOWN_MAX 1048576U
#define WAIT_MS 20000 // For something that has to come, on a computer that is busy.
#define QUIET_MS 400  // Without anything new, it is waiting for a key.
#define LINES 50U

static const char *program;
static const char *path;
static const char *server; // The one of `tests/lsp/pretend_server.c`, with its arguments.
static const char *command = "none";
static bool has_vim;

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
    if (has_vim) (void)execl(program, program, "--vim", "--server", command, path, (char *)NULL);
    (void)execl(program, program, "--server", command, path, (char *)NULL);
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

#define CELLS_MAX 200U

// What a row of a terminal has after all that was written, by its rules: after the last column the
// cursor stays over it, and `ESC [ K` takes away the cell of the cursor too. It is only for letters
// of one cell, and one that is not ASCII is a `?`.
static const char *row_seen(uint32_t row, uint32_t columns) {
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

// A small window cuts what the terminal has. If it is as before when the program looks, it was cut
// all the same.
static void two_sizes_at_once_draw_every_row(void) {
    terminal_open();
    shown_settle();
    int status = 0;
    TEST_CHECK(kill(self.process, SIGSTOP) == 0);
    TEST_CHECK(waitpid(self.process, &status, WUNTRACED) == self.process);
    shown_forget();
    size_set(10, 30);
    size_set(30, 100);
    TEST_CHECK(kill(self.process, SIGCONT) == 0);
    TEST_CHECK(shows("\x1b[2;1H"));
    TEST_CHECK(shows("\x1b[29;1H"));
    shown_settle();
    // And a key writes only its row again.
    shown_forget();
    TEST_CHECK(write(self.master, "x", 1) == 1);
    TEST_CHECK(shows("xone"));
    shown_settle();
    TEST_CHECK(strstr(self.shown, "\x1b[29;1H") == NULL);
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

#define DIGITS "0123456789012345678901234567890123456789012345678901234567890123456789"

static bool row_ends(const char *row, const char *end) {
    const size_t before = strlen(row) - strlen(end);
    if (strcmp(&row[before], end) == 0) return true;
    (void)fprintf(stderr, "the row is |%s|\n", row);
    return false;
}

// Each row is as wide as the screen, or goes on in the next one: the last letter is seen too.
static void a_full_row_shows_its_last_letter(void) {
    terminal_open();
    shown_settle();
    size_set(10, 80);
    TEST_CHECK(write(self.master, DIGITS, 70) == 70);
    shown_settle();
    TEST_CHECK(row_ends(row_seen(1, 80), DIGITS "one"));
    TEST_CHECK(write(self.master, "ab", 2) == 2);
    shown_settle();
    TEST_CHECK(row_ends(row_seen(1, 80), DIGITS "abo"));
    TEST_CHECK(strncmp(&row_seen(2, 80)[7], "ne ", 3) == 0);
    // Without wrapping it goes on after the screen.
    TEST_CHECK(write(self.master, "\x1bz\x1b[1;5H", 8) == 8);
    shown_settle();
    TEST_CHECK(row_ends(row_seen(1, 80), DIGITS "abo"));
    // And the line of state, when what there is to say takes all of it.
    size_set(10, 30);
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    shown_settle();
    TEST_CHECK(row_ends(row_seen(10, 30), " +  1:1  Not saved: Ctrl+Q aga"));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// The colour is said once for the letters that have it, and again where another one starts.
static void letters_of_a_colour_go_together(void) {
    terminal_open();
    TEST_CHECK(shows("one"));
    shown_settle();
    shown_forget();
    TEST_CHECK(write(self.master, "\x1b[1;2C", 6) == 6); // Its first letter is selected.
    TEST_CHECK(shows("mo\x1b["));
    TEST_CHECK(shows("mne\x1b["));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// As over a slow network: only an Escape is something else when nothing comes after it.
static void a_letter_may_take_long_to_come(void) {
    terminal_open();
    shown_settle();
    TEST_CHECK(write(self.master, "a\xF0\x9F", 3) == 3);
    shown_settle();
    TEST_CHECK(write(self.master, "\x98\x80z", 3) == 3);
    TEST_CHECK(shows("a\xF0\x9F\x98\x80zone"));
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// A letter of several bytes goes in when it comes, and does not wait for the time of an Escape.
static void a_letter_of_several_bytes_does_not_wait(void) {
    int64_t least_us = INT64_MAX;
    terminal_open();
    shown_settle();
    for (uint32_t turn = 0; turn < 20U; turn += 1) {
        struct timespec start;
        struct timespec end;
        shown_forget();
        // Its header is a private one of the system. NOLINTNEXTLINE(misc-include-cleaner)
        TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
        TEST_CHECK(write(self.master, "\xC3\xA9", 2) == 2);
        TEST_CHECK(shows("\xC3\xA9"));
        // NOLINTNEXTLINE(misc-include-cleaner): the same.
        TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &end) == 0);
        const int64_t took_us = (end.tv_sec - start.tv_sec) * 1000000 +
                                (end.tv_nsec - start.tv_nsec) / 1000;
        if (took_us < least_us) least_us = took_us;
        (void)shown_read(5); // The rest of what it draws.
    }
    // The computer may be busy, but not each time.
    TEST_CHECK(least_us < 25000);
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// The cursor has the shape of the mode, and at the end the one of before.
static void file_append(const char *text) {
    FILE *file = fopen(path, "a");
    TEST_CHECK(file != NULL);
    TEST_CHECK(fputs(text, file) >= 0);
    TEST_CHECK(fclose(file) == 0);
}

static bool file_has(const char *text) {
    static char all[4096];
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    all[fread(all, 1, sizeof(all) - 1U, file)] = '\0';
    TEST_CHECK(fclose(file) == 0);
    return strstr(all, text) != NULL;
}

static void keys_give(const char *keys) {
    shown_settle();
    shown_forget();
    TEST_CHECK(write(self.master, keys, strlen(keys)) == (ssize_t)strlen(keys));
}

// What another program wrote is only lost if somebody saves twice.
static void saving_asks_if_somebody_else_wrote(void) {
    terminal_open();
    keys_give("A");
    TEST_CHECK(shows("Aone"));
    file_append("else\n");
    keys_give("\x13");
    TEST_CHECK(shows("Somebody else wrote the file: Ctrl+S again to save"));
    TEST_CHECK(file_has("else") && !file_has("Aone"));
    // An edit forgets that it was asked, and so does another change of the file.
    keys_give("B\x13");
    TEST_CHECK(shows("Somebody else wrote the file: Ctrl+S again to save"));
    file_append("more\n");
    keys_give("\x13");
    TEST_CHECK(shows("Somebody else wrote the file: Ctrl+S again to save"));
    TEST_CHECK(file_has("more") && !file_has("ABone"));
    keys_give("\x13");
    TEST_CHECK(shows("Saved"));
    TEST_CHECK(file_has("ABone") && !file_has("else"));
    // What the example wrote is of nobody else.
    keys_give("C\x13");
    TEST_CHECK(shows("Saved"));
    TEST_CHECK(file_has("ABCone"));
    // A file that is gone is written again.
    TEST_CHECK(remove(path) == 0);
    keys_give("D\x13");
    TEST_CHECK(shows("Saved"));
    TEST_CHECK(file_has("ABCDone"));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

static void vim_asks_if_somebody_else_wrote(void) {
    has_vim = true;
    terminal_open();
    has_vim = false;
    keys_give("x");
    file_append("else\n");
    keys_give(":wq\r");
    TEST_CHECK(shows("Somebody else wrote the file: :w! to save"));
    TEST_CHECK(file_has("else"));
    // Each time, also after moving around, and Ctrl+S twice is no `!` either.
    keys_give("j:w\r");
    TEST_CHECK(shows("Somebody else wrote the file: :w! to save"));
    keys_give("\x13");
    TEST_CHECK(shows("Somebody else wrote the file: :w! to save"));
    keys_give("\x13");
    TEST_CHECK(shows("Somebody else wrote the file: :w! to save"));
    TEST_CHECK(file_has("else"));
    // One that somebody wrote later was not known by who said yes.
    keys_give(":w!\r");
    TEST_CHECK(shows("Saved"));
    file_append("more\n");
    keys_give("x:w\r");
    TEST_CHECK(shows("Somebody else wrote the file: :w! to save"));
    TEST_CHECK(file_has("more"));
    keys_give(":wq!\r");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(file_has("ne\nne\none") && !file_has("else") && !file_has("more"));
}

#define DISK_KILOBYTES 64U
#define PASTE_PIECES 25U // Of 4 KB: more than all of that disk.

static void text_paste(void) {
    static char piece[4001];
    memset(piece, 'x', sizeof(piece) - 1U);
    keys_give("\x1b[200~");
    for (uint32_t index = 0; index < PASTE_PIECES; index += 1) {
        TEST_CHECK(write(self.master, piece, sizeof(piece) - 1U) == (ssize_t)sizeof(piece) - 1);
        (void)shown_read(20); // The program does not read if nobody reads it.
    }
    TEST_CHECK(write(self.master, "\x1b[201~", 6) == 6);
}

static bool file_is_whole(void) {
    static char all[LINES * 4U + 2U];
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    const size_t count = fread(all, 1, sizeof(all), file);
    TEST_CHECK(fclose(file) == 0);
    for (size_t at = 0; at < count; at += 1) {
        if (all[at] != "one\n"[at % 4U]) return false;
    }
    return count == (size_t)LINES * 4U;
}

// A new file cannot take the place of one with two names, so it is the only text that there is.
static void full_disk_try(const char *folder) {
    static char file[4096 + 16];
    static char other[4096 + 16];
    (void)snprintf(file, sizeof(file), "%s/one.txt", folder);
    (void)snprintf(other, sizeof(other), "%s/two.txt", folder);
    path = file;
    for (uint32_t names = 1; names <= 2U; names += 1) {
        terminal_open();
        if (names == 2U) TEST_CHECK(link(file, other) == 0);
        text_paste();
        keys_give("\x13");
        TEST_CHECK(shows("Cannot save: No space left on device"));
        TEST_CHECK(file_is_whole());
        // What the program tried is of nobody else.
        keys_give("\x13");
        TEST_CHECK(shows("Cannot save: No space left on device"));
        TEST_CHECK(file_is_whole());
        // And there is room again.
        keys_give("\x1a\x13");
        TEST_CHECK(shows("Saved"));
        TEST_CHECK(file_is_whole());
        int status = 0;
        TEST_CHECK(write(self.master, "\x11", 1) == 1);
        terminal_close(&status);
        TEST_CHECK(WIFEXITED(status));
    }
}

#define EXIT_NO_DISK 77

static void a_full_disk_takes_nothing_away(void) {
    static char folder[4096];
    (void)snprintf(folder, sizeof(folder), "%s.disk", path);
    TEST_CHECK(mkdir(folder, 0755) == 0 || errno == EEXIST);
    (void)fflush(NULL);
    const pid_t tried = fork();
    TEST_CHECK(tried >= 0);
    if (tried == 0) {
        if (!small_disk_enter(folder, DISK_KILOBYTES)) _exit(EXIT_NO_DISK);
        full_disk_try(folder);
        _exit(0);
    }
    int status = 0;
    TEST_CHECK(waitpid(tried, &status, 0) == tried);
    TEST_CHECK(WIFEXITED(status));
    if (WEXITSTATUS(status) == EXIT_NO_DISK) {
        (void)printf("    not tried: nobody may mount a small disk here\n");
        return;
    }
    TEST_CHECK(WEXITSTATUS(status) == 0);
}

#ifdef __linux__

// What `setfacl -m u:1234:rw` writes over a file of `rw-r-----`: the bits of the group are then the
// most that anybody in the list may do.
static const uint8_t access_list[] = {2, 0, 0, 0, // Its version.
    1, 0, 6, 0, 0xFF, 0xFF, 0xFF, 0xFF,           // The owner.
    2, 0, 6, 0, 0xD2, 0x04, 0, 0,                 // The user 1234.
    4, 0, 4, 0, 0xFF, 0xFF, 0xFF, 0xFF,           // The group.
    0x10, 0, 6, 0, 0xFF, 0xFF, 0xFF, 0xFF,        // The mask.
    0x20, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};       // The others.

static bool has_attribute(const char *name, const void *value, size_t size) {
    uint8_t found[256];
    return getxattr(path, name, found, sizeof(found)) == (ssize_t)size &&
           memcmp(found, value, size) == 0;
}

static void key_save_quit(void) {
    keys_give("x\x13");
    TEST_CHECK(shows("Saved"));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(file_has("xone"));
}

static void saving_keeps_the_access_list(void) {
    terminal_open();
    TEST_CHECK(chmod(path, 0640) == 0);
    const char *list = "system.posix_acl_access";
    if (setxattr(path, list, access_list, sizeof(access_list), 0) != 0 ||
        setxattr(path, "user.note", "mine", 4, 0) != 0) {
        TEST_CHECK(errno == ENOTSUP);
        (void)printf("    not tried: this disk has no access lists\n");
    }
    const bool has_lists = has_attribute(list, access_list, sizeof(access_list));
    const bool has_notes = has_attribute("user.note", "mine", 4);
    key_save_quit();
    TEST_CHECK(has_attribute(list, access_list, sizeof(access_list)) == has_lists);
    TEST_CHECK(has_attribute("user.note", "mine", 4) == has_notes);
    TEST_CHECK(remove(path) == 0); // The next cases have a file of their own.
}

// A folder may give a list to its new files, and the one that is saved is not new.
static void saving_takes_no_access_list_of_the_folder(void) {
    static char folder[4096];
    static char file[4096 + 16];
    const char *before = path;
    const char *list = "system.posix_acl_default";
    (void)snprintf(folder, sizeof(folder), "%s.list", path);
    (void)snprintf(file, sizeof(file), "%s/one.txt", folder);
    TEST_CHECK(mkdir(folder, 0755) == 0 || errno == EEXIST);
    TEST_CHECK(removexattr(folder, list) == 0 || errno == ENODATA || errno == ENOTSUP);
    TEST_CHECK(remove(file) == 0 || errno == ENOENT);
    path = file;
    terminal_open();
    const bool has_lists = setxattr(folder, list, access_list, sizeof(access_list), 0) == 0;
    TEST_CHECK(has_lists || errno == ENOTSUP);
    key_save_quit();
    TEST_CHECK(getxattr(path, "system.posix_acl_access", NULL, 0) < 0);
    path = before;
}

#endif

// Escape and `O` come together over a slow network, and the letters after them come later.
static void vim_takes_an_escape_that_comes_with_a_command(void) {
    has_vim = true;
    terminal_open();
    has_vim = false;
    keys_give("iab");
    TEST_CHECK(shows("-- INSERT --"));
    keys_give("\x1bO");
    keys_give("new");
    TEST_CHECK(shows("new"));
    keys_give("\x1b[");
    keys_give("(:wq\r");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(file_has("new\nabone\none"));
}

static void vim_shows_its_mode(void) {
    has_vim = true;
    terminal_open();
    has_vim = false;
    TEST_CHECK(shows("\x1b[2 q")); // Normal mode.
    shown_settle();
    shown_forget();
    TEST_CHECK(write(self.master, "i", 1) == 1);
    TEST_CHECK(shows("\x1b[6 q"));
    TEST_CHECK(shows("-- INSERT --"));
    shown_settle();
    shown_forget();
    // Escape alone, and an operator that waits.
    TEST_CHECK(write(self.master, "\x1b", 1) == 1);
    TEST_CHECK(shows("\x1b[2 q"));
    shown_settle();
    TEST_CHECK(strstr(self.shown, "INSERT") == NULL);
    TEST_CHECK(write(self.master, "d", 1) == 1);
    TEST_CHECK(shows("\x1b[4 q"));
    // The first `d` of these goes with the other one.
    TEST_CHECK(write(self.master, "d:q!\r", 5) == 5);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
    TEST_CHECK(strstr(self.shown, "\x1b[0 q") != NULL);
}

// What Alt+H says is over the text, and its place is counted from the width of the screen.
static void a_box_fits_in_any_width(void) {
    command = server;
    terminal_open();
    command = "none";
    // The server takes a moment to be there, and until then nobody answers.
    for (int turn = 0; strstr(self.shown, "It is a fruit") == NULL; turn += 1) {
        TEST_CHECK(turn < WAIT_MS / QUIET_MS);
        TEST_CHECK(write(self.master, "\x1bh", 2) == 2);
        shown_settle();
    }
    static const uint16_t widths[] = {12, 4, 3, 2, 1};
    for (uint32_t index = 0; index < sizeof(widths) / sizeof(widths[0]); index += 1) {
        shown_settle();
        shown_forget();
        size_set(10, widths[index]);
        shown_settle();
        // No column is after the ones that there were, nor before zero.
        for (const char *at = self.shown; (at = strstr(at, "\x1b[")) != NULL; at += 2) {
            char *end = NULL;
            (void)strtoul(&at[2], &end, 10);
            const unsigned long column = *end == ';' ? strtoul(&end[1], &end, 10) : 0;
            if (*end == 'H') TEST_CHECK(column <= 12U);
        }
    }
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// The keys go between what it says, and the program ends in the time that any server has for it.
static void a_server_that_never_pauses_stops_no_key(void) {
    static char chatty[4096];
    TEST_CHECK(snprintf(chatty, sizeof(chatty), "%s chatty", server) < (int)sizeof(chatty));
    command = chatty;
    terminal_open();
    command = "none";
    static const char letters[] = "abcdefghijklmnopqrst";
    for (uint32_t index = 0; index + 1U < sizeof(letters); index += 1) {
        const char seen[] = {letters[index], 'o', 'n', 'e', '\0'};
        shown_forget();
        TEST_CHECK(write(self.master, &letters[index], 1) == 1);
        TEST_CHECK(shows(seen));
        if (index == 0) (void)poll(NULL, 0, QUIET_MS); // By now it says nothing else.
    }
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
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
        TEST_CASE(two_sizes_at_once_draw_every_row),
        TEST_CASE(a_full_row_shows_its_last_letter),
        TEST_CASE(letters_of_a_colour_go_together),
        TEST_CASE(a_letter_may_take_long_to_come),
        TEST_CASE(a_letter_of_several_bytes_does_not_wait),
        TEST_CASE(saving_asks_if_somebody_else_wrote),
        TEST_CASE(vim_asks_if_somebody_else_wrote),
        TEST_CASE(a_full_disk_takes_nothing_away),
#ifdef __linux__
        TEST_CASE(saving_keeps_the_access_list),
        TEST_CASE(saving_takes_no_access_list_of_the_folder),
#endif
        TEST_CASE(vim_takes_an_escape_that_comes_with_a_command),
        TEST_CASE(vim_shows_its_mode),
        TEST_CASE(a_box_fits_in_any_width),
        TEST_CASE(a_server_that_never_pauses_stops_no_key),
        TEST_CASE(a_crash_leaves_the_terminal),
    };
    TEST_CHECK(count == 4);
    program = arguments[1];
    path = arguments[2];
    server = arguments[3];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
