// Writes the commands of an editor as Swift and Go name them, from `include/blinky.h`, or says if
// they are old. All the rest of the header, each compiler reads by itself.
//
// Usage: names [--check] swift|go HEADER FILE
#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_BYTES_MAX (1U << 20U)
#define NAME_BYTES_MAX 64U
#define PREFIX "#define BLK_DO_"

typedef struct output {
    char text[TEXT_BYTES_MAX];
    size_t used;
} output;

typedef enum language { LANGUAGE_SWIFT, LANGUAGE_GO } language;

static _Noreturn void stop(const char *reason, const char *detail) {
    (void)fprintf(stderr, "names: %s: %.*s\n", reason, (int)strcspn(detail, "\n"), detail);
    exit(EXIT_FAILURE);
}

static void add_bytes(output *to, const char *text, size_t bytes) {
    BK_ASSERT(text != NULL);
    if (to->used + bytes >= sizeof(to->text)) stop("the file is too long", text);
    (void)memcpy(&to->text[to->used], text, bytes);
    to->used += bytes;
    to->text[to->used] = '\0';
}

static void add(output *to, const char *text) {
    add_bytes(to, text, strlen(text));
}

static size_t line_bytes(const char *text) {
    return strcspn(text, "\n");
}

static const char *line_next(const char *text) {
    const char *end = &text[line_bytes(text)];
    return *end == '\n' ? &end[1] : end;
}

// `WORD_LEFT` as `wordLeft` in Swift and as `DoWordLeft` in Go.
static void name_add(output *to, const char *name, size_t bytes, language in) {
    static const char *const words[] = {"case", "default", "do", "in", "init", "is", "repeat"};
    char made[NAME_BYTES_MAX];
    size_t used = 0;
    bool is_first = in == LANGUAGE_GO;
    BK_ASSERT(bytes > 0);
    if (bytes >= sizeof(made)) stop("a name is too long", name);
    for (size_t at = 0; at < bytes; at += 1) {
        if (name[at] == '_') {
            is_first = true;
            continue;
        }
        // Without `tolower`, which is a macro of itself in some libc.
        const bool is_capital = name[at] >= 'A' && name[at] <= 'Z';
        made[used] = (char)(is_capital && !is_first ? name[at] - 'A' + 'a' : name[at]);
        used += 1;
        is_first = false;
    }
    made[used] = '\0';
    bool is_word = false;
    for (size_t at = 0; at < sizeof(words) / sizeof(words[0]); at += 1) {
        if (strcmp(made, words[at]) == 0) is_word = in == LANGUAGE_SWIFT;
    }
    if (in == LANGUAGE_GO) add(to, "Do");
    if (is_word) add(to, "`");
    add_bytes(to, made, used);
    if (is_word) add(to, "`");
}

// The comment after a number, and the lines below it that go on in the same column. Answers where
// the next line starts.
static const char *comment_add(
    output *to, const char *line, const char *comment, const char *mark) {
    const size_t column = (size_t)(comment - line);
    for (;;) {
        add(to, mark);
        add_bytes(to, &comment[2], line_bytes(comment) - 2U);
        add(to, "\n");
        line = line_next(line);
        const size_t blanks = strspn(line, " ");
        if (blanks != column || strncmp(&line[blanks], "//", 2) != 0) return line;
        comment = &line[blanks];
    }
}

// The comment above a number that has none of its own. False if there is none either.
static bool comment_above_add(output *to, const char *start, const char *line, const char *mark) {
    const char *first = line;
    for (;;) {
        const char *before = first;
        if (before == start) break;
        before -= 1;
        while (before > start && before[-1] != '\n') before -= 1;
        if (strncmp(before, "//", 2) != 0) break;
        first = before;
    }
    for (const char *each = first; each < line; each = line_next(each)) {
        add(to, mark);
        add_bytes(to, &each[2], line_bytes(each) - 2U);
        add(to, "\n");
    }
    return first != line;
}

static uint32_t commands_add(output *to, const char *header, language in) {
    uint32_t count = 0;
    BK_ASSERT(header != NULL);
    for (const char *line = strstr(header, PREFIX); line != NULL; line = strstr(line, PREFIX)) {
        const char *name = &line[strlen(PREFIX)];
        const size_t name_bytes = strcspn(name, " ");
        const char *number = &name[name_bytes + 1U];
        const size_t digits = strspn(number, "0123456789");
        const char *comment = strstr(line, "//");
        if (digits == 0 || number[digits] != 'U') stop("a number that is not known", line);
        if (count > 0) add(to, "\n");
        const char *mark = in == LANGUAGE_SWIFT ? "    ///" : "\t//";
        const char *next = line_next(line);
        if (comment != NULL && comment < next) {
            next = comment_add(to, line, comment, mark);
        } else if (!comment_above_add(to, header, line, mark)) {
            add(to, mark);
            add(to, " `BLK_DO_");
            add_bytes(to, name, name_bytes);
            add(to, "`.\n");
        }
        add(to, in == LANGUAGE_SWIFT ? "    case " : "\t");
        name_add(to, name, name_bytes, in);
        add(to, in == LANGUAGE_SWIFT ? " = " : " Do = ");
        add_bytes(to, number, digits);
        add(to, "\n");
        count += 1;
        line = next;
    }
    return count;
}

static void file_read(char *text, const char *path) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) stop("cannot read", path);
    const size_t bytes = fread(text, 1, TEXT_BYTES_MAX - 1U, file);
    if (ferror(file) != 0 || fclose(file) != 0) stop("cannot read", path);
    if (bytes == TEXT_BYTES_MAX - 1U) stop("a file is too long", path);
    text[bytes] = '\0';
}

static void file_write(const output *self, const char *path) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) stop("cannot write", path);
    const bool is_written = fwrite(self->text, 1, self->used, file) == self->used;
    if (fclose(file) != 0 || !is_written) stop("cannot write", path);
}

int main(int argc, char **argv) {
    static output made;
    static char header[TEXT_BYTES_MAX];
    static char there[TEXT_BYTES_MAX];
    const bool is_check = argc == 5 && strcmp(argv[1], "--check") == 0;
    if (argc != 4 && !is_check) stop("usage", "names [--check] swift|go HEADER FILE");
    const bool is_swift = strcmp(argv[argc - 3], "swift") == 0;
    if (!is_swift && strcmp(argv[argc - 3], "go") != 0) stop("no such language", argv[argc - 3]);
    file_read(header, argv[argc - 2]);
    if (is_swift) {
        add(&made, "// Written by `tools/names` from `include/blinky.h`. Do not edit it.\n\n"
                   "/// What an editor can do. Each one is a command of Monaco, which its comment "
                   "names.\npublic enum Do: UInt32, CaseIterable, Sendable {\n");
    } else {
        add(&made, "// Code generated by tools/names from include/blinky.h. DO NOT EDIT.\n\n"
                   "package blinky\n\n"
                   "// Do is what an editor can do. Each one is a command of Monaco, which its "
                   "comment names.\ntype Do uint32\n\nconst (\n");
    }
    if (commands_add(&made, header, is_swift ? LANGUAGE_SWIFT : LANGUAGE_GO) == 0) {
        stop("no command", argv[argc - 2]);
    }
    add(&made, is_swift ? "}\n" : ")\n");
    if (!is_check) {
        file_write(&made, argv[argc - 1]);
        return EXIT_SUCCESS;
    }
    file_read(there, argv[argc - 1]);
    if (strcmp(there, made.text) != 0) {
        stop("it is not what the header says, build the target `names_written`", argv[argc - 1]);
    }
    return EXIT_SUCCESS;
}
