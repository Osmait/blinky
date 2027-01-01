// Takes the code out of a page of `docs/guide/`, or of `README.md`, so that a test builds it and
// runs it.
//
// Usage: `guide LANGUAGE PAGE FILE` writes the blocks of a language, each line in its own place, so
// that a mistake of the compiler has the line of the page. `guide output PAGE FILE` writes only the
// lines of those blocks: what the program has to print.
//
// A block starts with three quotes and its language. One that a reader does not need, as the `main`
// around the others, is a comment of HTML that starts with `<!-- c` and ends with `-->`.
#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_BYTES_MAX 512U

// Of any other one there is no test, and it is probably a mistake.
static const char *const languages[] = {"c", "js", "output", "cmake", "sh", "html", "zig", "go",
    "rust", "swift", "python", "kotlin", "java", "kts", "toml"};

static _Noreturn void stop(const char *page, uint32_t line, const char *reason) {
    (void)fprintf(stderr, "%s:%u: %s\n", page, (unsigned)line, reason);
    exit(EXIT_FAILURE);
}

typedef enum block { BLOCK_NONE, BLOCK_SHOWN, BLOCK_HIDDEN } block;

typedef struct reading {
    const char *page;
    const char *language;
    block block;
    bool is_wanted; // The block is of that language.
    uint32_t line;
    uint32_t started;
    uint32_t wanted_count;
} reading;

static void block_start(reading *self, block kind, const char *language) {
    BK_ASSERT(self->block == BLOCK_NONE);
    BK_ASSERT(kind != BLOCK_NONE);
    bool is_known = false;
    for (uint32_t index = 0; index < sizeof(languages) / sizeof(languages[0]); index += 1) {
        if (strcmp(language, languages[index]) == 0) is_known = true;
    }
    if (!is_known) stop(self->page, self->line, "a block without a language that is known");
    self->block = kind;
    self->started = self->line;
    self->is_wanted = strcmp(language, self->language) == 0;
    if (self->is_wanted) self->wanted_count += 1;
}

// Whether the line is code, and not of the page nor one that starts or ends a block.
static bool line_is_code(reading *self, const char *line) {
    static const char shown[] = "```";
    static const char hidden[] = "<!-- ";
    if (self->block != BLOCK_NONE) {
        const bool is_end = strcmp(line, self->block == BLOCK_SHOWN ? shown : "-->") == 0;
        if (is_end) self->block = BLOCK_NONE;
        return !is_end;
    }
    if (strncmp(line, shown, sizeof(shown) - 1U) == 0) {
        block_start(self, BLOCK_SHOWN, &line[sizeof(shown) - 1U]);
    } else if (strncmp(line, hidden, sizeof(hidden) - 1U) == 0) {
        block_start(self, BLOCK_HIDDEN, &line[sizeof(hidden) - 1U]);
    }
    return false;
}

static void page_read(reading *self, FILE *from, FILE *to) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(to != NULL);
    const bool is_output = strcmp(self->language, "output") == 0;
    char line[LINE_BYTES_MAX];
    while (fgets(line, sizeof(line), from) != NULL) {
        self->line += 1;
        const size_t length = strlen(line);
        if (length == 0) stop(self->page, self->line, "a line with a zero");
        if (line[length - 1U] != '\n') stop(self->page, self->line, "a line that is too long");
        line[length - 1U] = '\0';
        const bool is_code = line_is_code(self, line) && self->is_wanted;
        if (is_code) (void)fputs(line, to);
        if (is_code || !is_output) (void)fputc('\n', to);
    }
    if (self->block != BLOCK_NONE) stop(self->page, self->started, "a block without an end");
    if (self->wanted_count == 0) stop(self->page, self->line, "no block of that language");
}

int main(int argc, char **argv) {
    if (argc != 4) {
        (void)fputs("usage: guide LANGUAGE PAGE FILE\n", stderr);
        return EXIT_FAILURE;
    }
    reading self = {.page = argv[2], .language = argv[1]};
    FILE *from = fopen(argv[2], "rb");
    if (from == NULL) stop(argv[2], 0, "cannot open it");
    FILE *to = fopen(argv[3], "wb");
    if (to == NULL) stop(argv[3], 0, "cannot write it");
    if (strcmp(self.language, "c") == 0) (void)fprintf(to, "#line 1 \"%s\"\n", self.page);
    page_read(&self, from, to);
    const bool has_failed = ferror(from) != 0 || ferror(to) != 0;
    (void)fclose(from);
    if (fclose(to) != 0 || has_failed) stop(argv[3], 0, "cannot write it");
    return EXIT_SUCCESS;
}
