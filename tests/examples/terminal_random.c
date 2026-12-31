// The terminal example with keys made at random. What it does may not depend on how they come: one by
// one, as somebody types, or all together, as over a slow network or while the example is busy.
//
// terminal_random_test PROGRAM FOLDER [SEED]

// A terminal of our own is only there with this name, which POSIX gives.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _XOPEN_SOURCE 700
#include "terminal.h"
#include "test.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define PATH_BYTES 4096U
#define TEXT_BYTES 4096U
#define KEYS_MAX 10U
#define SESSIONS 16U
#define CELL_MS 4           // It draws after each key, and nobody types faster.

static const char *program;
static const char *folder; // Only for this program.
static char path[PATH_BYTES];
static uint32_t seed = 1;

typedef struct session {
    bool has_vim;
    uint32_t count;
    const char *keys[KEYS_MAX + 1U]; // And the ones that save and quit.
} session;

// A fold with others inside, and another one at the end of the text.
static const char *const texts[] = {
    "a\n\tb\n\tc\n\tc2\nd\n\te",
    "int f(void) {\n    if (c) {\n        a();\n        b();\n    }\n    c();\n}\n\nint c;\n",
    "a\n  b\n    c\n  d\n    e\n    f\ng\nh c\n  c\n",
};

// An Escape has a letter after it: with an `O` or a `[` it would be the start of another key.
static const char *const vim_keys[] = {"zM", "zM", "zR", "zo", "zc", "za", "zj", "/c\r", "?a\r",
    "/e\r", "n", "N", "*", "dd", ">>", "yyP", "p", "G", "gg", "3G", "j", "k", "2j", "dj", "u",
    "\x12", "J", "x", "}", "O\tx\x1bl", "o y\x1bl", "A z\x1bl", "Vjd", "Vj>", "d/c\r", "dG", "ma",
    "'a", ":3\r", ":2,3>\r"};

// Alt+F, Alt+0 and Alt+J fold and open. The others move, write, and go back.
static const char *const plain_keys[] = {"\033f", "\033f", "\0330", "\0330", "\033j", "\033[1;5C",
    "\033[1;5C", "\033[1;5D", "\033[H", "\033[F", "\033[A", "\033[B", "\033[C", "\033[D",
    "\033[1;5F", "\033[1;5H", "\033[1;2B", "\033[1;2A", "\033[1;3B", "\033[1;3A", "\033[3~", "\x7F",
    "x", "\r", "\t", "\x0B", "\x04", "\x1A", "\x19"};

#define COUNT_OF(list) ((uint32_t)(sizeof(list) / sizeof((list)[0])))

static void file_write(const char *text) {
    FILE *file = fopen(path, "w");
    TEST_CHECK(file != NULL);
    TEST_CHECK(fputs(text, file) >= 0);
    TEST_CHECK(fclose(file) == 0);
}

static void file_read(char *text) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    memset(text, 0, TEXT_BYTES);
    TEST_CHECK(fread(text, 1, TEXT_BYTES - 1U, file) < TEXT_BYTES - 1U);
    TEST_CHECK(fclose(file) == 0);
}

static void example_open(bool has_vim, const char *text) {
    file_write(text);
    const char *plain[] = {program, "--server", "none", path, NULL};
    const char *with_vim[] = {program, "--vim", "--server", "none", path, NULL};
    terminal_start(program, has_vim ? with_vim : plain);
}

static void keys_write(const char *keys) {
    TEST_CHECK(write(self.master, keys, strlen(keys)) == (ssize_t)strlen(keys));
}

/// Until the example has read all that was written, and has drawn.
static void keys_wait(void) {
    int waiting = 1;
    for (uint32_t turn = 0; waiting > 0; turn += 1) {
        TEST_CHECK(turn < WAIT_MS);
        (void)terminal_read(1);
        TEST_CHECK(ioctl(self.slave, FIONREAD, &waiting) == 0);
    }
    while (terminal_read(CELL_MS)) continue;
}

static void session_run(const session *of, const char *text, bool is_together, char *saved) {
    example_open(of->has_vim, text);
    char all[KEYS_MAX * 16U] = "";
    for (uint32_t index = 0; index <= of->count; index += 1) {
        if (!is_together) {
            keys_write(of->keys[index]);
            if (index < of->count) keys_wait();
            continue;
        }
        TEST_CHECK(strlen(all) + strlen(of->keys[index]) < sizeof(all));
        strncat(all, of->keys[index], sizeof(all) - strlen(all) - 1U);
    }
    if (is_together) keys_write(all);
    int status = 0;
    terminal_close(&status);
    TEST_CHECK(WIFEXITED(status));
    TEST_CHECK(WEXITSTATUS(status) == 0);
    file_read(saved);
}

static void text_say(const char *name, const char *text) {
    (void)printf("    %s: \"", name);
    for (const char *at = text; *at != '\0'; at += 1) {
        const unsigned letter = (unsigned char)*at;
        const bool is_plain = letter >= 0x20U && letter < 0x7FU && letter != '"' && letter != '\\';
        if (is_plain) (void)printf("%c", *at);
        if (!is_plain) (void)printf("\\x%02X", letter);
    }
    (void)printf("\"\n");
}

static void session_check(uint32_t number) {
    static char slowly[TEXT_BYTES];
    static char together[TEXT_BYTES];
    test_random random = {.state = number};
    session of = {.has_vim = test_random_next(&random) % 3U != 0};
    const char *text = texts[test_random_next(&random) % COUNT_OF(texts)];
    of.count = 3U + (test_random_next(&random) % (KEYS_MAX - 2U));
    for (uint32_t index = 0; index < of.count; index += 1) {
        const uint32_t which = test_random_next(&random);
        of.keys[index] = of.has_vim ? vim_keys[which % COUNT_OF(vim_keys)]
                                    : plain_keys[which % COUNT_OF(plain_keys)];
    }
    of.keys[0] = of.has_vim ? "zM" : "\0330"; // All is folded, or most of them check nothing.
    of.keys[of.count] = of.has_vim ? "\x1bl:wq\r" : "\x13\x11";
    session_run(&of, text, false, slowly);
    session_run(&of, text, true, together);
    if (strcmp(slowly, together) == 0) return;
    (void)printf("    the seed %u%s\n", number, of.has_vim ? ", with Vim" : "");
    text_say("the text", text);
    for (uint32_t index = 0; index < of.count; index += 1) text_say("a key", of.keys[index]);
    text_say("one by one", slowly);
    text_say("together", together);
    TEST_CHECK(strcmp(slowly, together) == 0);
}

// The example opened a fold only after all the keys that came together (110, and 259 without Vim),
// and after an edit they found the folds of before it (102, and 248 without Vim): #820.
static const uint32_t seeds_kept[] = {110, 259, 102, 248};

static void keys_may_come_together(void) {
    for (uint32_t index = 0; index < COUNT_OF(seeds_kept) && seed == 1; index += 1) {
        session_check(seeds_kept[index]);
    }
    for (uint32_t index = 0; index < SESSIONS; index += 1) session_check(seed + index);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(keys_may_come_together),
    };
    if (count != 3 && count != 4) {
        (void)fprintf(stderr, "usage: %s PROGRAM FOLDER [SEED]\n", arguments[0]);
        return 1;
    }
    program = arguments[1];
    folder = arguments[2];
    if (mkdir(folder, S_IRWXU) != 0 && errno != EEXIST) {
        perror(folder);
        return 1;
    }
    (void)snprintf(path, sizeof(path), "%s/random.c", folder);
    if (count == 4) seed = (uint32_t)strtoul(arguments[3], NULL, 10);
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
