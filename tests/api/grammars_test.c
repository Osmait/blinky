// The grammars of a file, beside what the core says when it has all of them.
#include "blinky.h"
#include "blinky_grammars.h"
#include "files.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GRAMMARS_MAX 256U
#define TOKENS_MAX 64U
#define LINES_RANDOM 60000U

static const blk_grammar *all[GRAMMARS_MAX];
static uint32_t all_count;

typedef struct loaded {
    app_memory memory;
    blk_languages *languages;
    blk_lexer *lexer;
} loaded;

static void loaded_open(loaded *self, const blk_grammar *const *grammars, uint32_t count) {
    *self = (loaded){.languages = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_languages_create(&allocator, grammars, count, &self->languages) == BLK_OK);
    TEST_CHECK(blk_lexer_create(&allocator, self->languages, &self->lexer) == BLK_OK);
}

static void loaded_close(loaded *self) {
    blk_lexer_destroy(self->lexer);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

static uint32_t of_file(const char *path, const char *line, const blk_grammar **grammars) {
    return blk_grammars_of_file(letters(path), path == NULL ? 0 : strlen(path), letters(line),
        line == NULL ? 0 : strlen(line), grammars, GRAMMARS_MAX);
}

// The core and the function say the same language, or both none.
static void check_same(const loaded *core, const char *path, const char *line) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = of_file(path, line, grammars);
    uint32_t language = UINT32_MAX;
    const blk_result result = blk_lexer_language_of_file(core->lexer, letters(path),
        path == NULL ? 0 : strlen(path), letters(line), line == NULL ? 0 : strlen(line), &language);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    const bool is_same = result == BLK_OK ? count > 0 && grammars[0] == all[language] : count == 0;
    if (!is_same) {
        printf("[%s] [%s]: %u grammars, and the core %u\n", path == NULL ? "" : path,
            line == NULL ? "" : line, count, language);
    }
    TEST_CHECK(is_same);
}

// A name in the place of the `*` of a way.
static void path_write(char *to, const char *way, const char *name) {
    for (const char *from = way; *from != '\0'; from += 1) {
        const size_t size = *from == '*' ? strlen(name) : 1U;
        (void)memcpy(to, *from == '*' ? name : from, size);
        to += size;
    }
    *to = '\0';
}

static void check_paths(const loaded *core, const char *name) {
    static const char *const ways[] = {
        "*", "a*", "/src/a.b*", "C:\\src\\a*", "/src/*/", "a*.x", "*x", "a.*", ".*"};
    for (uint32_t way = 0; way < sizeof(ways) / sizeof(ways[0]); way += 1) {
        char path[256];
        path_write(path, ways[way], name);
        check_same(core, path, NULL);
        // With capitals, and with a first line that says another thing.
        for (char *at = path; *at != '\0'; at += 1) {
            if (*at >= 'a' && *at <= 'z') *at = (char)(*at - 'a' + 'A');
        }
        check_same(core, path, "#!/usr/bin/python3");
    }
}

static void each_name_is_of_the_language_that_the_core_says(void) {
    loaded core;
    loaded_open(&core, all, all_count);
    for (uint32_t file = 0; file < bk_grammar_files_count; file += 1) {
        check_paths(&core, bk_grammar_files[file].text);
    }
    static char longer[1000];
    (void)memset(longer, 'a', sizeof(longer) - 1U);
    (void)memcpy(&longer[sizeof(longer) - 4U], ".go", 4);
    check_same(&core, longer, NULL);
    check_same(&core, "", "");
    check_same(&core, "///", NULL);
    check_same(&core, NULL, NULL);
    loaded_close(&core);
}

// Without the blanks and the ends of line of Unicode, which `of_file.c` takes for letters.
static void each_first_line_is_of_the_language_that_the_core_says(void) {
    static const char *const parts[] = {"#!", "#!/", "/", " ", "\t", "\r", "python", "python3",
        "python3.13", "make", "node", "nodejs", "env", "usr", "bin", "-", ".", "_", "x", "9",
        "\xC3\xA9", "<?xml", "<svg", "<!doctype", "svg", "<", "gmake", "PYTHON", "#", "sh", "bash",
        "zsh", "csh"};
    static const char *const starts[] = {"#!", "#!/", "#! /", "<", "<!doctype", ""};
    loaded core;
    loaded_open(&core, all, all_count);
    test_random random = {.state = 77};
    uint32_t known = 0;
    for (uint32_t run = 0; run < LINES_RANDOM; run += 1) {
        char line[256];
        const char *start =
            starts[test_random_next(&random) % (sizeof(starts) / sizeof(starts[0]))];
        uint32_t size = (uint32_t)strlen(start);
        (void)memcpy(line, start, (size_t)size + 1U);
        const uint32_t count = (uint32_t)(test_random_next(&random) % 6U);
        for (uint32_t index = 0; index < count; index += 1) {
            const char *part =
                parts[test_random_next(&random) % (sizeof(parts) / sizeof(parts[0]))];
            (void)memcpy(&line[size], part, strlen(part) + 1U);
            size += (uint32_t)strlen(part);
        }
        check_same(&core, run % 2U == 0 ? NULL : "/bin/run", line);
        known += of_file(NULL, line, NULL) > 0 ? 1U : 0U;
    }
    TEST_CHECK(known > LINES_RANDOM / 20U);
    TEST_CHECK(known < LINES_RANDOM / 2U);
    loaded_close(&core);
}

#define PAGE_LINES 12U

// A page in each language that has others inside, and one line in each of those.
typedef struct page {
    const char *path;
    const char *lines[PAGE_LINES];
} page;

static const page pages[] = {
    {"a.html", {"<style>", "a { color: red }", "</style><script>", "let a = 1; // b",
                   "</script><script type=\"application/json\">", "{\"a\": true}",
                   "</script><script type=\"text/typescript\">", "let a: number = 1",
                   "</script><style type=\"text/less\">", "@a: red; .b { c: ~`d` }", "</style>",
                   "<b>c</b>"}},
    {"a.php", {"<script>", "let a = 1", "</script><?php", "$a = 1; // b", "?><style>",
                  "a { color: red }", "</style>"}},
    {"a.md", {"# a", "```rust", "fn a() -> u8 { 1 }", "```", "```python", "def a(): pass", "```",
                 "```c", "int a;", "```"}},
    {"a.mdx", {"---", "a: 1", "---", "```go", "func a() {}", "```"}},
    {"a.graphql", {"type A {", "\"\"\"", "# a `b`", "\"\"\"", "b: Int", "}"}},
    {"a.less", {"@a: `let b = 1`;"}}, {"a.cshtml", {"<script>", "let a = 1", "</script>"}},
    {"a.twig", {"<style>", "a { color: red }", "</style>", "{{ a }}"}},
    {"a.handlebars", {"<script>", "let a = 1", "</script>", "{{a}}"}},
    {"a.c", {"int a; /* b", "c */ char d = 'e';"}}};

typedef struct painter {
    const loaded *from;
    blk_line_colours colours;
    blk_token tokens[TOKENS_MAX];
} painter;

static void painter_open(painter *self, const loaded *from, uint32_t language) {
    *self = (painter){.from = from};
    self->colours = (blk_line_colours){
        .size = sizeof(self->colours), .tokens = self->tokens, .tokens_max = TOKENS_MAX};
    TEST_CHECK(blk_lexer_start(from->lexer, language, &self->colours.state) == BLK_OK);
}

static void painter_line(painter *self, const char *line) {
    self->colours.text = letters(line);
    self->colours.text_bytes = strlen(line);
    TEST_CHECK(blk_lexer_line(self->from->lexer, &self->colours) == BLK_OK);
}

// The numbers of the types are others, and their names are the same.
static void check_same_tokens(const painter *few, const painter *every) {
    TEST_CHECK(few->colours.tokens_count == every->colours.tokens_count);
    for (uint32_t token = 0; token < few->colours.tokens_count; token += 1) {
        const uint8_t *names[2] = {NULL, NULL};
        uint64_t sizes[2] = {0, 0};
        TEST_CHECK(blk_lexer_type(
                       few->from->lexer, few->tokens[token].type, &names[0], &sizes[0]) == BLK_OK);
        TEST_CHECK(blk_lexer_type(every->from->lexer, every->tokens[token].type, &names[1],
                       &sizes[1]) == BLK_OK);
        TEST_CHECK(few->tokens[token].start == every->tokens[token].start);
        TEST_CHECK(sizes[0] == sizes[1]);
        TEST_CHECK(memcmp(names[0], names[1], (size_t)sizes[0]) == 0);
    }
}

static void check_page(const loaded *core, const page *one) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = of_file(one->path, NULL, grammars);
    loaded some;
    loaded_open(&some, grammars, count);
    uint32_t language = 0;
    TEST_CHECK(blk_lexer_language_of_file(core->lexer, letters(one->path), strlen(one->path), NULL,
                   0, &language) == BLK_OK);
    painter few;
    painter every;
    painter_open(&few, &some, 0);
    painter_open(&every, core, language);
    for (uint32_t line = 0; line < PAGE_LINES && one->lines[line] != NULL; line += 1) {
        painter_line(&few, one->lines[line]);
        painter_line(&every, one->lines[line]);
        check_same_tokens(&few, &every);
    }
    loaded_close(&some);
}

static void a_few_grammars_colour_as_all_of_them(void) {
    loaded core;
    loaded_open(&core, all, all_count);
    for (uint32_t index = 0; index < sizeof(pages) / sizeof(pages[0]); index += 1) {
        check_page(&core, &pages[index]);
    }
    loaded_close(&core);
}

static void it_says_how_many_there_are(void) {
    const blk_grammar *grammars[GRAMMARS_MAX] = {NULL};
    TEST_CHECK(of_file("a.nothing", "nothing", grammars) == 0);
    TEST_CHECK(grammars[0] == NULL);
    TEST_CHECK(of_file("a.c", NULL, grammars) == 1);
    TEST_CHECK(of_file("a.md", NULL, grammars) == all_count);
    const uint8_t path[] = "a.html";
    const uint32_t count = of_file("a.html", NULL, grammars);
    TEST_CHECK(count > 2);
    const blk_grammar *few[2] = {NULL, NULL};
    TEST_CHECK(blk_grammars_of_file(path, sizeof(path) - 1U, NULL, 0, few, 1) == count);
    TEST_CHECK(few[0] == grammars[0]);
    TEST_CHECK(few[1] == NULL);
    TEST_CHECK(blk_grammars_of_file(path, sizeof(path) - 1U, NULL, 0, NULL, 0) == count);
    TEST_CHECK(blk_grammars_of_file(NULL, 0, NULL, 0, NULL, 0) == 0);
}

int main(void) {
    all_count = blk_grammars_all(all, GRAMMARS_MAX);
    TEST_CHECK(all_count > 0 && all_count <= GRAMMARS_MAX);
    static const test_case cases[] = {TEST_CASE(each_name_is_of_the_language_that_the_core_says),
        TEST_CASE(each_first_line_is_of_the_language_that_the_core_says),
        TEST_CASE(a_few_grammars_colour_as_all_of_them), TEST_CASE(it_says_how_many_there_are)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
