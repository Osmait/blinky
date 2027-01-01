// The terminal example in a terminal: what it does when the size changes, and what it leaves behind
// however it ends. `cmake/check_terminal.cmake` checks the rest, without one.
//
// terminal_test PROGRAM FILE SERVER

// A terminal of our own is only there with this name, which POSIX gives.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _XOPEN_SOURCE 700
#include "small_disk.h"
#include "terminal.h"
#include "test.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/xattr.h>
#endif

#define LINES 50U

static const char *program;
static const char *path;
static const char *server; // The one of `tests/lsp/pretend_server.c`, with its arguments.
static const char *command = "none";
static bool has_vim;
static bool is_job;                 // Started by a shell, which can stop it.
static uint32_t open_lines = LINES; // What the file has.
static const char *open_line = "one\n";

// The program with a file of its own, which has the same lines each time.
static void terminal_open(void) {
    FILE *file = fopen(path, "w");
    TEST_CHECK(file != NULL);
    for (uint32_t index = 0; index < open_lines; index += 1) (void)fputs(open_line, file);
    TEST_CHECK(fclose(file) == 0);
    const char *plain[] = {program, "--server", command, path, NULL};
    const char *with_vim[] = {program, "--vim", "--server", command, path, NULL};
    const char *const *given = has_vim ? with_vim : plain;
    if (is_job) terminal_start_job(program, given);
    if (!is_job) terminal_start(program, given);
}

static void quitting_leaves_the_terminal(void) {
    terminal_open();
    terminal_forget();
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
}

static void a_resize_draws_without_a_key(void) {
    terminal_open();
    TEST_CHECK(strstr(self.shown, "    29 ") != NULL);
    terminal_settle();
    terminal_forget();
    terminal_size_set(12, 40);
    TEST_CHECK(terminal_shows("    11 "));
    terminal_settle();
    TEST_CHECK(strstr(self.shown, "    12 ") == NULL);
    // Several at once, as when somebody drags a corner: the last one stays.
    terminal_forget();
    for (uint16_t rows = 13; rows <= 20; rows += 1) terminal_size_set(rows, 60);
    TEST_CHECK(terminal_shows("    19 "));
    terminal_settle();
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
    terminal_settle();
    int status = 0;
    TEST_CHECK(kill(self.process, SIGSTOP) == 0);
    TEST_CHECK(waitpid(self.process, &status, WUNTRACED) == self.process);
    terminal_forget();
    terminal_size_set(10, 30);
    terminal_size_set(30, 100);
    TEST_CHECK(kill(self.process, SIGCONT) == 0);
    TEST_CHECK(terminal_shows("\x1b[2;1H"));
    TEST_CHECK(terminal_shows("\x1b[29;1H"));
    terminal_settle();
    // And a key writes only its row again.
    terminal_forget();
    TEST_CHECK(write(self.master, "x", 1) == 1);
    TEST_CHECK(terminal_shows("xone"));
    terminal_settle();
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
    terminal_settle();
    terminal_size_set(10, 80);
    TEST_CHECK(write(self.master, DIGITS, 70) == 70);
    terminal_settle();
    TEST_CHECK(row_ends(terminal_row(1, 80), DIGITS "one"));
    TEST_CHECK(write(self.master, "ab", 2) == 2);
    terminal_settle();
    TEST_CHECK(row_ends(terminal_row(1, 80), DIGITS "abo"));
    TEST_CHECK(strncmp(&terminal_row(2, 80)[7], "ne ", 3) == 0);
    // Without wrapping it goes on after the screen.
    TEST_CHECK(write(self.master, "\x1bz\x1b[1;5H", 8) == 8);
    terminal_settle();
    TEST_CHECK(row_ends(terminal_row(1, 80), DIGITS "abo"));
    // And the line of state, when what there is to say takes all of it.
    terminal_size_set(10, 30);
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    terminal_settle();
    TEST_CHECK(row_ends(terminal_row(10, 30), " +  1:1  Not saved: Ctrl+Q aga"));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// The colour is said once for the letters that have it, and again where another one starts.
static void letters_of_a_colour_go_together(void) {
    terminal_open();
    TEST_CHECK(terminal_shows("one"));
    terminal_settle();
    terminal_forget();
    TEST_CHECK(write(self.master, "\x1b[1;2C", 6) == 6); // Its first letter is selected.
    TEST_CHECK(terminal_shows("mo\x1b["));
    TEST_CHECK(terminal_shows("mne\x1b["));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// As over a slow network: only an Escape is something else when nothing comes after it.
static void a_letter_may_take_long_to_come(void) {
    terminal_open();
    terminal_settle();
    TEST_CHECK(write(self.master, "a\xF0\x9F", 3) == 3);
    terminal_settle();
    TEST_CHECK(write(self.master, "\x98\x80z", 3) == 3);
    TEST_CHECK(terminal_shows("a\xF0\x9F\x98\x80zone"));
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// A letter of several bytes goes in when it comes, and does not wait for the time of an Escape.
static void a_letter_of_several_bytes_does_not_wait(void) {
    int64_t least_us = INT64_MAX;
    terminal_open();
    terminal_settle();
    for (uint32_t turn = 0; turn < 20U; turn += 1) {
        struct timespec start;
        struct timespec end;
        terminal_forget();
        // Its header is a private one of the system. NOLINTNEXTLINE(misc-include-cleaner)
        TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
        TEST_CHECK(write(self.master, "\xC3\xA9", 2) == 2);
        TEST_CHECK(terminal_shows("\xC3\xA9"));
        // NOLINTNEXTLINE(misc-include-cleaner): the same.
        TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &end) == 0);
        const int64_t took_us = (end.tv_sec - start.tv_sec) * 1000000 +
                                (end.tv_nsec - start.tv_nsec) / 1000;
        if (took_us < least_us) least_us = took_us;
        (void)terminal_read(5); // The rest of what it draws.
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

// What another program wrote is only lost if somebody saves twice.
static void saving_asks_if_somebody_else_wrote(void) {
    terminal_open();
    terminal_keys("A");
    TEST_CHECK(terminal_shows("Aone"));
    file_append("else\n");
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: Ctrl+S again to save"));
    TEST_CHECK(file_has("else") && !file_has("Aone"));
    // An edit forgets that it was asked, and so does another change of the file.
    terminal_keys("B\x13");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: Ctrl+S again to save"));
    file_append("more\n");
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: Ctrl+S again to save"));
    TEST_CHECK(file_has("more") && !file_has("ABone"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has("ABone") && !file_has("else"));
    // What the example wrote is of nobody else.
    terminal_keys("C\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has("ABCone"));
    // A file that is gone is written again.
    TEST_CHECK(remove(path) == 0);
    terminal_keys("D\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has("ABCDone"));
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

// Another program deletes the file, as git when the branch changes. What the screen has is the only
// copy, so it is said once, without a key, and closing asks as if there were changes.
static void a_deleted_file_is_not_forgotten(void) {
    terminal_open();
    TEST_CHECK(terminal_shows("one"));
    TEST_CHECK(remove(path) == 0);
    TEST_CHECK(terminal_shows("The file was deleted, and only this text is left"));
    terminal_keys("\x11");
    TEST_CHECK(terminal_shows("The file was deleted: Ctrl+Q again to quit"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved: the file was deleted, and is there again"));
    TEST_CHECK(file_has("one"));
    // Also when it goes just before the key, and nobody had time to look.
    TEST_CHECK(remove(path) == 0);
    terminal_keys("\x11");
    TEST_CHECK(terminal_shows("The file was deleted: Ctrl+Q again to quit"));
    // Whoever knows it may leave.
    TEST_CHECK(write(self.master, "\x11", 1) == 1);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
}

static void vim_asks_if_the_file_was_deleted(void) {
    has_vim = true;
    terminal_open();
    has_vim = false;
    TEST_CHECK(terminal_shows("one"));
    TEST_CHECK(remove(path) == 0);
    terminal_keys(":q\r");
    TEST_CHECK(terminal_shows("The file was deleted (add ! to override)"));
    // `:x` writes only what is not in the file, and nothing is.
    terminal_keys(":x\r");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(file_has("one"));
}

static void vim_asks_if_somebody_else_wrote(void) {
    has_vim = true;
    terminal_open();
    has_vim = false;
    terminal_keys("x");
    file_append("else\n");
    terminal_keys(":wq\r");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: :w! to save"));
    TEST_CHECK(file_has("else"));
    // Each time, also after moving around, and Ctrl+S twice is no `!` either.
    terminal_keys("j:w\r");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: :w! to save"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: :w! to save"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: :w! to save"));
    TEST_CHECK(file_has("else"));
    // One that somebody wrote later was not known by who said yes.
    terminal_keys(":w!\r");
    TEST_CHECK(terminal_shows("Saved"));
    file_append("more\n");
    terminal_keys("x:w\r");
    TEST_CHECK(terminal_shows("Somebody else wrote the file: :w! to save"));
    TEST_CHECK(file_has("more"));
    terminal_keys(":wq!\r");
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
    terminal_keys("\x1b[200~");
    for (uint32_t index = 0; index < PASTE_PIECES; index += 1) {
        TEST_CHECK(write(self.master, piece, sizeof(piece) - 1U) == (ssize_t)sizeof(piece) - 1);
        (void)terminal_read(20); // The program does not read if nobody reads it.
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
        terminal_keys("\x13");
        TEST_CHECK(terminal_shows("Cannot save: No space left on device"));
        TEST_CHECK(file_is_whole());
        // What the program tried is of nobody else.
        terminal_keys("\x13");
        TEST_CHECK(terminal_shows("Cannot save: No space left on device"));
        TEST_CHECK(file_is_whole());
        // And there is room again.
        terminal_keys("\x1a\x13");
        TEST_CHECK(terminal_shows("Saved"));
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
    terminal_keys("x\x13");
    TEST_CHECK(terminal_shows("Saved"));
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
    terminal_keys("iab");
    TEST_CHECK(terminal_shows("-- INSERT --"));
    terminal_keys("\x1bO");
    terminal_keys("new");
    TEST_CHECK(terminal_shows("new"));
    terminal_keys("\x1b[");
    terminal_keys("(:wq\r");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(file_has("new\nabone\none"));
}

static void vim_shows_its_mode(void) {
    has_vim = true;
    terminal_open();
    has_vim = false;
    TEST_CHECK(terminal_shows("\x1b[2 q")); // Normal mode.
    terminal_settle();
    terminal_forget();
    TEST_CHECK(write(self.master, "i", 1) == 1);
    TEST_CHECK(terminal_shows("\x1b[6 q"));
    TEST_CHECK(terminal_shows("-- INSERT --"));
    terminal_settle();
    terminal_forget();
    // Escape alone, and an operator that waits.
    TEST_CHECK(write(self.master, "\x1b", 1) == 1);
    TEST_CHECK(terminal_shows("\x1b[2 q"));
    terminal_settle();
    TEST_CHECK(strstr(self.shown, "INSERT") == NULL);
    TEST_CHECK(write(self.master, "d", 1) == 1);
    TEST_CHECK(terminal_shows("\x1b[4 q"));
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
        terminal_settle();
    }
    static const uint16_t widths[] = {12, 4, 3, 2, 1};
    for (uint32_t index = 0; index < sizeof(widths) / sizeof(widths[0]); index += 1) {
        terminal_settle();
        terminal_forget();
        terminal_size_set(10, widths[index]);
        terminal_settle();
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

// Opens it with this server, and writes until the list has what is wanted.
static void terminal_proposes(const char *with) {
    static char line[4096];
    TEST_CHECK(snprintf(line, sizeof(line), "%s %s", server, with) < (int)sizeof(line));
    command = line;
    terminal_open();
    command = "none";
    // The server takes a moment to be there, and until then nobody proposes.
    for (int turn = 0; strstr(self.shown, "apricot") == NULL; turn += 1) {
        TEST_CHECK(turn < WAIT_MS / QUIET_MS);
        terminal_keys(turn == 0 ? "\x1b[F apr" : "\x7Fr");
        terminal_settle();
    }
    terminal_forget();
}

static void terminal_saves(const char *start) {
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    terminal_keys("\x11");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
    TEST_CHECK(file_has(start));
}

/// Enter comes before the server says what the import is, and it says it only for the text of when
/// it gave the proposals. The keys after it do not wait (#824).
static void an_import_comes_after_its_proposal(void) {
    terminal_proposes("imports 700");
    // Not with `terminal_keys`, which waits for longer than what is left of them.
    TEST_CHECK(write(self.master, "\r;", 2) == 2);
    TEST_CHECK(terminal_shows("apricot;"));
    TEST_CHECK(terminal_shows("use apricot;"));
    // The next list is asked for again, once the server has all of the text.
    terminal_forget();
    terminal_keys(" ap");
    TEST_CHECK(terminal_shows("apple"));
    terminal_keys("\x1b");
    terminal_settle();
    terminal_saves("use apricot;\none apricot; ap\none");
}

/// One that never says it: the proposal stays without it, that is said, and the server goes on.
static void an_import_that_does_not_come_is_not_waited_for(void) {
    terminal_proposes("imports 60000");
    TEST_CHECK(write(self.master, "\r;", 2) == 2);
    TEST_CHECK(terminal_shows("Its other edits did not come"));
    terminal_forget();
    terminal_keys(" ap");
    TEST_CHECK(terminal_shows("apple"));
    terminal_keys("\x1b");
    terminal_settle();
    terminal_saves("one apricot; ap\none");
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
        terminal_forget();
        TEST_CHECK(write(self.master, &letters[index], 1) == 1);
        TEST_CHECK(terminal_shows(seen));
        if (index == 0) (void)poll(NULL, 0, QUIET_MS); // By now it says nothing else.
    }
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
}

// Over a slow network, or when the command and the keys are pasted together. Until it starts, the
// terminal gives Enter as a line break, which is Ctrl+J later.
static void what_is_typed_before_the_start_stays(void) {
    static const char *const keys[] = {"new\r\rx", "inew\r\rx\x1b:wq\r"};
    for (uint32_t index = 0; index < 2U * strlen(keys[1]); index += 1) {
        has_vim = index % 2U == 1U;
        const char *all = keys[index % 2U];
        const size_t early = index / 2U + 1U;
        if (early > strlen(all)) continue;
        char before[32];
        (void)snprintf(before, sizeof(before), "%.*s", (int)early, all);
        self.typed_before = before;
        self.typed_meanwhile = &all[early];
        terminal_open();
        // Without Vim these two are of the terminal until the start.
        if (!has_vim) terminal_keys("\x13");
        TEST_CHECK(has_vim || terminal_shows("Saved"));
        if (!has_vim) terminal_keys("\x11");
        has_vim = false;
        int status = 0;
        terminal_close(&status);
        TEST_CHECK(WIFEXITED(status));
        TEST_CHECK(WEXITSTATUS(status) == 0);
        TEST_CHECK(file_has("new\n\nxone\none"));
    }
}

// As `kill -TSTP` does, and the shell with it: its terminal comes back, and all is drawn again when
// it goes on.
static void stopping_gives_the_terminal_back(void) {
    is_job = true;
    terminal_open();
    is_job = false;
    terminal_settle();
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        terminal_forget();
        TEST_CHECK(kill(tcgetpgrp(self.master), SIGTSTP) == 0);
        TEST_CHECK(terminal_shows("STOPPED as before\r\n"));
        TEST_CHECK(strstr(self.shown, "\x1b[?1000l") != NULL);
        TEST_CHECK(strstr(self.shown, "\x1b[?1049l") != NULL);
        terminal_forget();
        TEST_CHECK(write(self.master, "fg\n", 3) == 3);
        TEST_CHECK(terminal_shows("\x1b[?1049h"));
        TEST_CHECK(terminal_shows("\x1b[?1006h"));
        TEST_CHECK(terminal_shows("    29 "));
        terminal_settle();
        // Each key comes at once again.
        TEST_CHECK(write(self.master, "x", 1) == 1);
        TEST_CHECK(terminal_shows(turn == 0 ? "xone" : "xxone"));
    }
    // Somebody goes on typing after the line that the shell reads.
    terminal_settle();
    terminal_forget();
    TEST_CHECK(kill(tcgetpgrp(self.master), SIGTSTP) == 0);
    TEST_CHECK(terminal_shows("STOPPED as before\r\n"));
    terminal_keys("fg\nab\rc");
    TEST_CHECK(terminal_shows("cone"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has("xxab\ncone\none"));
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
        terminal_forget();
        TEST_CHECK(kill(self.process, signals[index]) == 0);
        int status = 0;
        terminal_close(&status);
        // Whoever started it still knows how it ended.
        TEST_CHECK(WIFSIGNALED(status));
        TEST_CHECK(WTERMSIG(status) == signals[index]);
    }
}

// A drag out of the text -------------------------------------------------------------------------

static uint64_t clock_ms(void) {
    struct timespec now = {.tv_sec = 0};
    TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return ((uint64_t)now.tv_sec * 1000U) + ((uint64_t)now.tv_nsec / 1000000U);
}

// Without waiting until nothing moves.
static void keys_send(const char *keys) {
    TEST_CHECK(write(self.master, keys, strlen(keys)) == (ssize_t)strlen(keys));
}

// The number of the line in a row of the screen.
static uint32_t line_shown(uint32_t row) {
    return (uint32_t)strtoul(terminal_row(row, 100), NULL, 10);
}

// Until that line is in that row, while nobody touches anything.
static void line_wait(uint32_t row, uint32_t least, uint32_t most) {
    while (line_shown(row) < least || line_shown(row) > most) TEST_CHECK(terminal_read(WAIT_MS));
}

// Nothing moves any more: what comes in that time is nothing.
static void drag_is_over(void) {
    terminal_settle();
    terminal_forget();
    TEST_CHECK(!terminal_read(QUIET_MS));
}

static uint32_t file_lines(void) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    for (int letter = fgetc(file); letter != EOF; letter = fgetc(file)) count += letter == '\n';
    TEST_CHECK(fclose(file) == 0);
    return count;
}

// Writes over what is selected, and saves. The `Z` goes in the line of before in the place of the
// letters from there to the same column of the last line.
static void drag_write(uint32_t first, uint32_t last) {
    terminal_keys(has_vim ? "cZ\x1b:wq\r" : "Z\x13\x11");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    TEST_CHECK(file_lines() == open_lines - (last - first));
    TEST_CHECK(file_has("oZne\n"));
}

// The terminal says where the mouse is once, and then it is still. The last row of the text is the
// 29, and under it there is the line of state.
static void a_drag_under_the_text_takes_it_along(void) {
    open_lines = 300;
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        has_vim = turn == 1;
        terminal_open();
        terminal_settle();
        const uint64_t start = clock_ms();
        terminal_keys("\x1b[<0;9;10M\x1b[<32;9;30M");
        line_wait(29, 90, open_lines);
        // 30 lines each second, and no more: 61 of them are two seconds.
        TEST_CHECK(clock_ms() - start >= 2000U);
        keys_send("\x1b[<0;9;30m");
        terminal_settle();
        const uint32_t last = line_shown(29);
        drag_is_over();
        drag_write(10, last);
    }
    // To the end of the text, and there it waits.
    has_vim = false;
    open_lines = 60;
    terminal_open();
    terminal_keys("\x1b[<0;9;10M\x1b[<32;9;30M");
    TEST_CHECK(terminal_shows("    61 "));
    drag_is_over();
    terminal_keys("\x1b[<0;9;30m\x11");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    open_lines = LINES;
}

// Over the first row there is nothing that the terminal can say.
static void a_drag_to_the_first_row_takes_the_text_back(void) {
    open_lines = 300;
    terminal_open();
    // The wheel, 20 times: the line 61 is the first one.
    for (uint32_t turn = 0; turn < 20; turn += 1) {
        keys_send("\x1b[<65;9;9M");
    }
    line_wait(1, 61, 61);
    // Who selects a word in the first row stays there.
    terminal_keys("\x1b[<0;9;1M\x1b[<32;10;1M");
    terminal_settle();
    TEST_CHECK(line_shown(1) == 61);
    drag_is_over();
    terminal_keys("\x1b[<32;9;20M\x1b[<32;9;1M");
    TEST_CHECK(terminal_shows("     1 "));
    terminal_keys("\x1b[<0;9;1m");
    drag_is_over();
    drag_write(1, 61);
    open_lines = LINES;
}

// A key, as Escape, or the wheel: the terminal may have lost the end of the drag.
static void a_key_ends_a_drag_out_of_the_text(void) {
    open_lines = 3000;
    static const char *const keys[] = {"\x1b[D", "\x1b[<64;9;9M", "\x1b[<32;9;20M", "x"};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        terminal_open();
        terminal_keys("\x1b[<0;9;10M\x1b[<32;9;30M");
        line_wait(29, 40, open_lines);
        keys_send(keys[index]);
        drag_is_over();
        terminal_keys("\x11\x11");
        int status = 0;
        terminal_close(&status);
        TEST_CHECK(WIFEXITED(status));
    }
    open_lines = LINES;
}

static void a_drag_to_a_side_takes_long_lines_along(void) {
    open_lines = 20;
    open_line = "START " DIGITS DIGITS DIGITS " END\n";
    terminal_open();
    terminal_keys("\x1b[<0;20;5M\x1b[<32;100;5M");
    drag_is_over(); // The lines wrap, so there is nothing at the side.
    terminal_keys("\x1b[<0;100;5m\x1bz");
    terminal_settle();
    TEST_CHECK(strstr(terminal_row(5, 100), "END") == NULL);
    terminal_keys("\x1b[<0;20;5M\x1b[<32;100;5M");
    TEST_CHECK(terminal_shows(" END"));
    terminal_settle();
    terminal_forget();
    keys_send("\x1b[<32;3;5M");
    TEST_CHECK(terminal_shows("START"));
    drag_is_over();
    terminal_keys("\x1b[<0;3;5m\x11");
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    open_lines = LINES;
    open_line = "one\n";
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
        TEST_CASE(a_deleted_file_is_not_forgotten),
        TEST_CASE(vim_asks_if_the_file_was_deleted),
        TEST_CASE(a_full_disk_takes_nothing_away),
#ifdef __linux__
        TEST_CASE(saving_keeps_the_access_list),
        TEST_CASE(saving_takes_no_access_list_of_the_folder),
#endif
        TEST_CASE(vim_takes_an_escape_that_comes_with_a_command),
        TEST_CASE(vim_shows_its_mode),
        TEST_CASE(a_box_fits_in_any_width),
        TEST_CASE(an_import_comes_after_its_proposal),
        TEST_CASE(an_import_that_does_not_come_is_not_waited_for),
        TEST_CASE(a_server_that_never_pauses_stops_no_key),
        TEST_CASE(what_is_typed_before_the_start_stays),
        TEST_CASE(a_drag_under_the_text_takes_it_along),
        TEST_CASE(a_drag_to_the_first_row_takes_the_text_back),
        TEST_CASE(a_key_ends_a_drag_out_of_the_text),
        TEST_CASE(a_drag_to_a_side_takes_long_lines_along),
        TEST_CASE(stopping_gives_the_terminal_back),
        TEST_CASE(a_crash_leaves_the_terminal),
    };
    TEST_CHECK(count == 4);
    program = arguments[1];
    path = arguments[2];
    server = arguments[3];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
