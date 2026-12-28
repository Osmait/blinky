// The example of large files in a terminal: what it does with what other programs do to its file,
// with what takes long, and what it leaves behind. `cmake/check_large.cmake` checks the rest,
// without a terminal.
//
// example_large_test PROGRAM FOLDER
#include "terminal.h"
#include "test.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/xattr.h>
#endif

#define PATH_BYTES 4096
#define HUGE_BYTES 4294967296 // Nearly all of it is a hole, which takes no room in the disk.

static const char *program;
static const char *folder; // Only for this program.
static char path[PATH_BYTES];
static char other[PATH_BYTES];

static void file_write(const char *name, const char *text) {
    FILE *file = fopen(name, "w");
    TEST_CHECK(file != NULL);
    TEST_CHECK(fputs(text, file) >= 0);
    TEST_CHECK(fclose(file) == 0);
}

static bool file_has(const char *name, const char *text) {
    static char all[4096];
    FILE *file = fopen(name, "r");
    TEST_CHECK(file != NULL);
    all[fread(all, 1, sizeof(all) - 1U, file)] = '\0';
    TEST_CHECK(fclose(file) == 0);
    return strstr(all, text) != NULL;
}

// How many files of the folder have something in their name.
static uint32_t files_with(const char *part) {
    DIR *names = opendir(folder);
    TEST_CHECK(names != NULL);
    uint32_t count = 0;
    // One thread. NOLINTNEXTLINE(concurrency-mt-unsafe)
    for (const struct dirent *one = readdir(names); one != NULL; one = readdir(names)) {
        if (strstr(one->d_name, part) != NULL) count += 1;
    }
    TEST_CHECK(closedir(names) == 0);
    return count;
}

static void example_open(void) {
    const char *arguments[] = {program, path, NULL};
    terminal_start(program, arguments);
    TEST_CHECK(terminal_shows(" bytes, "));
}

static void example_quit(void) {
    TEST_CHECK(write(self.master, "\x11\x11", 2) == 2);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
    TEST_CHECK(files_with(".saving-") == 0);
}

// Until it starts, the terminal gives Enter as a line break.
static void what_is_typed_before_the_start_stays(void) {
    file_write(path, "one\n");
    self.typed_before = "new\r\rx";
    example_open();
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    example_quit();
    TEST_CHECK(file_has(path, "new\n\nxone"));
}

// As an editor saves, and as a log starts again.
static void name_give_to_another(const char *text) {
    file_write(other, text);
    TEST_CHECK(rename(other, path) == 0);
}

static void another_file_with_the_name_is_followed(void) {
    file_write(path, "one\n");
    example_open();
    TEST_CHECK(terminal_shows("one"));
    terminal_settle();
    terminal_forget();
    name_give_to_another("two\n");
    TEST_CHECK(terminal_shows("two"));
    TEST_CHECK(terminal_shows("Another program changed the file"));
    // And what grows is the new one.
    FILE *file = fopen(path, "a");
    TEST_CHECK(file != NULL);
    TEST_CHECK(fputs("three\n", file) >= 0);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(terminal_shows("three"));
    example_quit();
}

// Over the same file, in one go, as an editor that keeps the name and the file does.
static void lines_write_over(const char *first, const char *middle, uint32_t count) {
    static char text[4194304];
    size_t bytes = (size_t)snprintf(text, sizeof(text), "%s", first);
    for (uint32_t line = 0; line < count; line += 1) {
        const char *what = line == count / 2U ? middle : "the file";
        const int more = snprintf(
            &text[bytes], sizeof(text) - bytes, "line %08u of %s\n", (unsigned)line, what);
        TEST_CHECK(more > 0);
        bytes += (size_t)more;
        TEST_CHECK(bytes < sizeof(text));
    }
    const int file = open(path, O_WRONLY | O_CREAT, S_IRUSR | S_IWUSR);
    TEST_CHECK(file >= 0);
    TEST_CHECK(pwrite(file, text, bytes, 0) == (ssize_t)bytes);
    TEST_CHECK(ftruncate(file, (off_t)bytes) == 0);
    TEST_CHECK(close(file) == 0);
}

// It is longer, but it is no log that grew.
static void a_file_that_is_written_again_is_followed(void) {
    lines_write_over("", "the file", 10000);
    example_open();
    TEST_CHECK(terminal_shows("line 00000000"));
    terminal_settle();
    terminal_forget();
    lines_write_over("NEW FIRST LINE\n", "the file", 10000);
    TEST_CHECK(terminal_shows("NEW FIRST LINE"));
    TEST_CHECK(terminal_shows("Another program changed the file"));
    terminal_keys("X\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "XNEW FIRST LINE\nline 00000000"));
    example_quit();
}

// Its start and its end say that it grew. That it is another one is only known in the middle.
static void a_page_that_is_another_one_is_followed(void) {
    lines_write_over("", "the file", 100000);
    example_open();
    TEST_CHECK(terminal_shows("100001 lines"));
    terminal_settle();
    terminal_forget();
    lines_write_over("", "THE PAGE", 100001);
    TEST_CHECK(terminal_shows("100002 lines"));
    terminal_keys("X");
    terminal_keys("\a50%\r");
    TEST_CHECK(terminal_shows("Another program changed the file"));
    terminal_keys("\a50001\r");
    TEST_CHECK(terminal_shows("line 00050000 of THE PAGE"));
    // What was typed is not of the other program, so it asks. And then it can be saved.
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Ctrl+S again to save over it"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "Xline 00000000"));
    example_quit();
}

static void saving_over_another_file_asks(void) {
    file_write(path, "one\n");
    example_open();
    terminal_keys("A");
    TEST_CHECK(terminal_shows("Aone"));
    name_give_to_another("somebody else\n");
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Another program changed the file: Ctrl+S again to save over it"));
    TEST_CHECK(file_has(path, "somebody else"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "Aone"));
    example_quit();
}

// Whoever goes on writing has not said that it may be saved over.
static void saving_later_over_another_file_asks_again(void) {
    file_write(path, "one\n");
    example_open();
    terminal_keys("A");
    TEST_CHECK(terminal_shows("Aone"));
    name_give_to_another("somebody else\n");
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Another program changed the file: Ctrl+S again to save over it"));
    terminal_keys("B");
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Another program changed the file: Ctrl+S again to save over it"));
    TEST_CHECK(file_has(path, "somebody else"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "ABone"));
    example_quit();
}

static void saving_takes_no_other_file_away(void) {
    static char beside[PATH_BYTES + 16];
    (void)snprintf(beside, sizeof(beside), "%s.saving", path);
    file_write(beside, "of somebody\n");
    file_write(path, "one\n");
    TEST_CHECK(chmod(path, S_IRUSR | S_IWUSR | S_IRGRP) == 0);
    example_open();
    terminal_keys("A\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "Aone"));
    TEST_CHECK(file_has(beside, "of somebody"));
    struct stat now;
    TEST_CHECK(stat(path, &now) == 0);
    TEST_CHECK((now.st_mode & 07777U) == (S_IRUSR | S_IWUSR | S_IRGRP));
    TEST_CHECK(remove(beside) == 0);
    example_quit();
}

// The new file takes the name, so the other names go on with the old one.
static void a_file_with_two_names_asks(void) {
    static char name[PATH_BYTES + 16];
    (void)snprintf(name, sizeof(name), "%s.name", path);
    file_write(path, "one\n");
    example_open();
    // Also if it got the other name while it was open.
    TEST_CHECK(link(path, name) == 0);
    terminal_keys("A\x13");
    TEST_CHECK(
        terminal_shows("its other names would keep the old text. Ctrl+S again to save it so"));
    TEST_CHECK(files_with(".saving-") == 0);
    TEST_CHECK(file_has(path, "one") && !file_has(path, "Aone"));
    // Who goes on writing has not said yes.
    terminal_keys("B");
    terminal_keys("\x13");
    TEST_CHECK(
        terminal_shows("its other names would keep the old text. Ctrl+S again to save it so"));
    TEST_CHECK(!file_has(path, "ABone"));
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "ABone"));
    TEST_CHECK(file_has(name, "one") && !file_has(name, "ABone"));
    // It has only one name now.
    terminal_keys("C\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "ABCone"));
    TEST_CHECK(remove(name) == 0);
    example_quit();
}

// Its group is another one of the same person, as nobody else may give a file away. And its
// permissions are the ones that it has when it is saved, not the ones that it had when it was
// opened.
static void what_a_file_has_beside_its_text_stays(void) {
    gid_t groups[64];
    const int count = getgroups(64, groups);
    file_write(path, "one\n");
    struct stat before;
    TEST_CHECK(stat(path, &before) == 0);
    gid_t group = before.st_gid;
    for (int index = 0; index < count; index += 1) {
        if (groups[index] != before.st_gid && chown(path, (uid_t)-1, groups[index]) == 0) {
            group = groups[index];
            break;
        }
    }
    if (group == before.st_gid) (void)puts("skipped: there is no other group to give it to");
    example_open();
    TEST_CHECK(chmod(path, S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP) == 0);
    terminal_keys("A\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "Aone"));
    struct stat after;
    TEST_CHECK(stat(path, &after) == 0);
    TEST_CHECK(after.st_ino != before.st_ino);
    TEST_CHECK(after.st_uid == before.st_uid && after.st_gid == group);
    TEST_CHECK((after.st_mode & 07777U) == (S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP));
    example_quit();
    TEST_CHECK(remove(path) == 0);
}

#ifdef __linux__

// Of the owner, the user 1234, the group, the mask and the others, as `setfacl` writes it.
static const uint8_t access_list[] = {2, 0, 0, 0, 1, 0, 6, 0, 0xFF, 0xFF, 0xFF, 0xFF, 2, 0, 6, 0,
    0xD2, 0x04, 0, 0, 4, 0, 4, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0x10, 0, 6, 0, 0xFF, 0xFF, 0xFF, 0xFF,
    0x20, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};

static void saving_keeps_who_may_use_the_file(void) {
    static const char list[] = "system.posix_acl_access";
    uint8_t found[sizeof(access_list) + 1U];
    file_write(path, "one\n");
    if (setxattr(path, list, access_list, sizeof(access_list), 0) != 0 ||
        setxattr(path, "user.note", "mine", 4, 0) != 0) {
        TEST_CHECK(errno == ENOTSUP);
        (void)puts("skipped: this disk has no access lists");
        return;
    }
    example_open();
    terminal_keys("A\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "Aone"));
    TEST_CHECK(getxattr(path, list, found, sizeof(found)) == (ssize_t)sizeof(access_list));
    TEST_CHECK(memcmp(found, access_list, sizeof(access_list)) == 0);
    TEST_CHECK(getxattr(path, "user.note", found, sizeof(found)) == 4);
    TEST_CHECK(memcmp(found, "mine", 4) == 0);
    example_quit();
    TEST_CHECK(remove(path) == 0);
}

#endif

static void a_file_that_nobody_may_write_stays(void) {
    if (geteuid() == 0) {
        (void)puts("skipped: the administrator may write every file");
        return;
    }
    file_write(path, "one\n");
    TEST_CHECK(chmod(path, S_IRUSR) == 0);
    example_open();
    terminal_keys("A\x13");
    TEST_CHECK(terminal_shows("The file cannot be written: "));
    TEST_CHECK(file_has(path, "one") && !file_has(path, "Aone"));
    example_quit();
    TEST_CHECK(remove(path) == 0);
}

// Over a slow network the bytes of a key may come one by one.
static void a_key_that_comes_in_parts_is_one(void) {
    static const char *const parts[] = {
        "\x1b", "[", "B", "\x1b", "[B", "\x1b[", "6~", "\x1b", "OC"};
    file_write(path, "one\ntwo\nthree\n");
    example_open();
    terminal_settle();
    for (uint32_t index = 0; index < sizeof(parts) / sizeof(parts[0]); index += 1) {
        TEST_CHECK(write(self.master, parts[index], strlen(parts[index])) > 0);
        (void)poll(NULL, 0, 5);
    }
    terminal_keys("\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "one\ntwo\nthree\n"));
    struct stat now;
    TEST_CHECK(stat(path, &now) == 0);
    TEST_CHECK(now.st_size == 14);
    // Escape alone has no more bytes, and it closes the question.
    terminal_keys("\x06tw");
    TEST_CHECK(terminal_shows("Find: tw"));
    terminal_keys("\x1b");
    TEST_CHECK(terminal_shows(" of 14 bytes"));
    terminal_keys("\x1b[1;5HA\x13");
    TEST_CHECK(terminal_shows("Saved"));
    TEST_CHECK(file_has(path, "Aone"));
    example_quit();
}

static void huge_open(off_t bytes) {
    file_write(path, "one\n");
    TEST_CHECK(truncate(path, bytes) == 0);
    example_open();
}

// While it counts it draws, so nobody waits here until it is quiet.
static void keys_write(const char *keys) {
    terminal_forget();
    TEST_CHECK(write(self.master, keys, strlen(keys)) == (ssize_t)strlen(keys));
}

// It would take seconds, and longer in a file that is larger.
static void a_key_stops_a_search(void) {
    huge_open(HUGE_BYTES);
    keys_write("\x06needle\r");
    TEST_CHECK(terminal_shows("Finding: "));
    keys_write("x");
    TEST_CHECK(terminal_shows("xone"));
    TEST_CHECK(strstr(self.shown, "It is not in the file") == NULL);
    // And one for a line that nobody has counted yet.
    keys_write("\a5000\r");
    TEST_CHECK(terminal_shows("Counting lines: "));
    keys_write("y");
    TEST_CHECK(terminal_shows("xyone"));
    TEST_CHECK(strstr(self.shown, "so many lines") == NULL);
    example_quit();
}

static void what_is_not_stopped_ends(void) {
    file_write(path, "one\ntwo\nthree\n");
    example_open();
    terminal_keys("\x06three\r");
    TEST_CHECK(terminal_shows("13 of 14 bytes"));
    terminal_keys("\x06nowhere\r");
    TEST_CHECK(terminal_shows("It is not in the file"));
    terminal_keys("\a2\r");
    TEST_CHECK(terminal_shows("4 of 14 bytes"));
    terminal_keys("\a9\r");
    TEST_CHECK(terminal_shows("The file does not have so many lines"));
    example_quit();
}

static void a_signal_while_it_saves_leaves_no_copy(void) {
    huge_open(HUGE_BYTES / 4);
    keys_write("x\x13");
    for (uint32_t turn = 0; files_with(".saving-") == 0; turn += 1) {
        TEST_CHECK(turn < WAIT_MS);
        (void)poll(NULL, 0, 1);
    }
    TEST_CHECK(kill(self.process, SIGTERM) == 0);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFSIGNALED(status));
    TEST_CHECK(WTERMSIG(status) == SIGTERM);
    TEST_CHECK(files_with(".saving-") == 0);
    TEST_CHECK(file_has(path, "one") && !file_has(path, "xone"));
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(what_is_typed_before_the_start_stays),
        TEST_CASE(another_file_with_the_name_is_followed),
        TEST_CASE(a_file_that_is_written_again_is_followed),
        TEST_CASE(a_page_that_is_another_one_is_followed),
        TEST_CASE(saving_over_another_file_asks),
        TEST_CASE(saving_later_over_another_file_asks_again),
        TEST_CASE(saving_takes_no_other_file_away),
        TEST_CASE(a_file_with_two_names_asks),
        TEST_CASE(what_a_file_has_beside_its_text_stays),
#ifdef __linux__
        TEST_CASE(saving_keeps_who_may_use_the_file),
#endif
        TEST_CASE(a_file_that_nobody_may_write_stays),
        TEST_CASE(a_key_that_comes_in_parts_is_one),
        TEST_CASE(a_key_stops_a_search),
        TEST_CASE(what_is_not_stopped_ends),
        TEST_CASE(a_signal_while_it_saves_leaves_no_copy),
    };
    if (count != 3) {
        (void)fprintf(stderr, "usage: %s PROGRAM FOLDER\n", arguments[0]);
        return 1;
    }
    program = arguments[1];
    folder = arguments[2];
    if (mkdir(folder, S_IRWXU) != 0 && errno != EEXIST) {
        perror(folder);
        return 1;
    }
    (void)snprintf(path, sizeof(path), "%s/large.txt", folder);
    (void)snprintf(other, sizeof(other), "%s/other.txt", folder);
    const int result = test_run(cases, sizeof(cases) / sizeof(cases[0]));
    (void)remove(path); // The sparse one says that it has gigabytes.
    return result;
}
