#include "tidy.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define COLUMNS_50 "//////////////////////////////////////////////////"

typedef struct sample {
    const char *rule; // `NULL` when nothing is wrong.
    const char *path;
    const char *text;
} sample;

static const sample samples_of_files[] = {
    {NULL, "src/text/a.h", "#pragma once\n#include \"base/assert.h\"\n#include <stdint.h>\n"},
    {NULL, "src/base/a.h", "#pragma once\n#include \"blinky.h\"\n"},
    {"layer_include", "src/features/a.c", "#include \"api/convert.h\"\n"},
    {NULL, "src/text/a.c", "// goto, int and && \"\n"},
    {NULL, "src/text/a.c", "static const char a[] = \"goto \\\" int\";\n"},
    {NULL, "src/text/a.c", "void a(void) {\n    BK_ASSERT(b);\n    BK_ASSERT(c || d);\n}\n"},
    {NULL, "src/text/a.c", "// TODO(#12): later.\n"},
    {NULL, "tests/a.c", "int main(void) {\n    size_t a = 0;\n}\n"},
    {NULL, "a.yml", "uses: a/b@0123456789012345678901234567890123456789 # v1\n"},
    {NULL, "modules/lsp/a.c",
        "#include \"base/arena.h\"\n#include \"blinky.h\"\n#include \"blinky_lsp.h\"\n"
        "#include \"lsp/json.h\"\n#include <string.h>\n"},
    {NULL, "modules/treesitter/a.c",
        "#include \"rules/pattern_match.h\"\n#include \"api/convert.h\"\n"},
    {"layer_include", "modules/treesitter/a.c", "#include \"text/document.h\"\n"},
    {"layer_include", "modules/lsp/a.c", "#include \"rules/pattern.h\"\n"},
    {"layer_include", "modules/lsp/a.c", "#include \"treesitter/block.h\"\n"},
    {"layer_include", "modules/lsp/a.c", "#include \"blinky_treesitter.h\"\n"},
    {NULL, "modules/vim/a.c",
        "#include \"base/arena.h\"\n#include \"blinky.h\"\n#include \"blinky_vim.h\"\n"
        "#include \"vim/lines.h\"\n"},
    {NULL, "modules/large/a.c",
        "#include \"base/arena.h\"\n#include \"blinky_large.h\"\n#include \"large/pages.h\"\n"},
    {"layer_include", "modules/large/a.c", "#include \"text/source.h\"\n"},
    {"layer_include", "modules/vim/a.c", "#include \"rules/pattern.h\"\n"},
    {"layer_include", "modules/vim/a.c", "#include \"lsp/json.h\"\n"},
    {NULL, "modules/together/a.c",
        "#include \"base/arena.h\"\n#include \"blinky.h\"\n#include \"together/runs.h\"\n"},
    {"layer_include", "modules/together/a.c", "#include \"text/document.h\"\n"},
    {"layer_include", "modules/together/a.c", "#include \"vim/lines.h\"\n"},
    {"layer_include", "modules/new/a.c", "#include \"base/arena.h\"\n"},
    {"line_length", "tests/a.c", COLUMNS_50 COLUMNS_50 "/\n"},
    {"file_name", "src/text/BadName.c", "\n"},
    {"header_once", "src/text/a.h", "// #pragma once\n"},
    {"header_once", "include/a.h", "#pragma once\n"},
    {"unknown_layer", "src/network/a.c", "\n"},
    {"layer_include", "src/text/a.c", "#include \"view/row.h\"\n"},
    {"layer_include", "src/text/a.c", "#include \"elsewhere.h\"\n"},
    {"system_include", "src/text/a.c", "#include <stdlib.h>\n"},
    {"system_include", "src/text/a.c", "#include <sanitizer/asan_interface.h>\n"},
    {"system_include", "src/text/a.c", "  #  include <stdlib.h>\n"},
    {"layer_include", "src/text/a.c", "#include /* A. */ \"base/a.h\"\n"},
    {"layer_include", "src/text/a.c", "/* A. */ #include \"view/row.h\" // \"blinky.h\"\n"},
    {"layer_include", "modules/lsp/a.c", "#  include \"rules/pattern.h\"\n"},
    {NULL, "src/text/a.c", "/*\n#include <stdlib.h>\n*/\n#include \"base/a.h\" // <b>\n"},
    {NULL, "modules/lsp/a.c", "/*\n#include \"rules/a.h\"\n*/\n#include <b.h> // \"c\"\n"},
    {"banned_word", "tests/a.c", "goto end;\n"},
    {"banned_word", "src/text/a.c", "static unsigned a;\n"},
    {"banned_word", "modules/treesitter/a.c", "longjmp(a, 1);\n"},
    {NULL, "modules/treesitter/block.c", "longjmp(a, 1);\n"},
    {"banned_word", "modules/treesitter/block.c", "alloca(1);\n"},
    {"word_size", "src/text/a.c", "static size_t a;\n"},
    {"size_by_hand", "src/api/a.c", "bool b = a->size != sizeof(*a);\n"},
    {"size_by_hand", "src/api/a.c", "bool b = a->size >= sizeof(blk_a);\n"},
    {"size_by_hand", "src/rules/a.c", "bool b = c->a.size == sizeof(a);\n"},
    {"size_by_hand", "modules/lsp/a.c", "bool b = (sizeof(*a) != a->size);\n"},
    {NULL, "src/api/a.c", "a.size = sizeof(a);\nbool c = b.size > sizeof(small);\n"},
    {NULL, "src/api/a.c", "bool c = !bk_app_a_fits(a) || sizeof(*a) != 8;\nd = a->size;\n"},
    {NULL, "examples/a.c", "bool b = a->size != sizeof(*a);\n"},
    {"compound_assert", "src/text/a.c", "BK_ASSERT(a &&\n    b);\n"},
    {"assert_density", "src/text/a.c", "void a(void) {\n    BK_ASSERT(b);\n}\n"},
    {"todo_issue", "src/text/a.c",
        "// TO"
        "DO: later.\n"},
    {"dependency_fetched", "CMakeLists.txt", "include(FetchContent)\n"},
    {"dependency_fetched", "build.zig.zon", ".a = .{ .url = \"b\" },\n"},
    {"dependency_fetched", "a.cmake", "find_package(blinky)\n"},
    {NULL, "a.cmake", "# `find_package(blinky 1.0)`\n"},
    {"dependency_fetched", "a.cmake", "# `find_package(blinky 1.0)`\nfind_package(OpenSSL)\n"},
    {NULL, "third_party/a/b.c", "int main() { goto end; }\n"},
    {"workflow_pinned", "a.yml", "uses: a/b@v1\n"},
};

static const sample samples_of_places[] = {
    {NULL, "src/text/tested.c", "src/text/tested.c"},
    {NULL, "oracle/record.mjs", ""},
    {NULL, "web/a.js", ""},
    {NULL, "web/a.d.ts", ""},
    {NULL, "examples/web/a.js", ""},
    {NULL, "tests/web/a.mjs", ""},
    {NULL, "site/a.mjs", ""},
    {NULL, "rust/blinky/tests/a.rs", ""},
    {NULL, "tests/lsp/projects/rust/src/a.rs", ""},
    {NULL, "swift/Blinky/a.swift", ""},
    {NULL, "examples/swift/a.swift", ""},
    {NULL, "tests/swift/a.swift", ""},
    {NULL, "sources.go", ""},
    {NULL, "go/blinky/a.go", ""},
    {NULL, "examples/go/raw/a.go", ""},
    {NULL, "tests/lsp/projects/go/a.go", ""},
    {NULL, "python/src/a.py", ""},
    {NULL, "python/src/a.pyi", ""},
    {NULL, "examples/python/a.py", ""},
    {NULL, "kotlin/src/a.kt", ""},
    {NULL, "kotlin/build.gradle.kts", ""},
    {NULL, "kotlin/src/test/java/A.java", ""},
    {NULL, "examples/kotlin/a.kt", ""},
    {NULL, "tests/samples/recursion.c", ""},
    {NULL, "tests/outside/main.c", ""},
    {"dead_file", "tests/a.c", ""},
    {"missing_test", "src/text/a.c", "src/text/a.c"},
    {"script_language", "tools/a.sh", ""},
    {"script_language", "web/a.sh", ""},
    {"script_language", "web/a.ts", ""},
    {"script_language", "tests/web/a.py", ""},
    {"script_language", "site/a.sh", ""},
    {"script_language", "src/web/a.js", ""},
    {"script_language", "examples/a.js", ""},
    {"script_language", "tests/a.mjs", ""},
    {"script_language", "tools/a.rs", ""},
    {"script_language", "tests/lsp/a.rs", ""},
    {"script_language", "oracle/a.rs", ""},
    {"script_language", "rust/a.py", ""},
    {"script_language", "tools/a.swift", ""},
    {"script_language", "examples/a.swift", ""},
    {"script_language", "swift/a.sh", ""},
    {"script_language", "swift/a.rs", ""},
    {"script_language", "oracle/a.swift", ""},
    {"dead_file", "swift/CBlinky/a.c", ""},
    {"script_language", "tools/a.go", ""},
    {"script_language", "tests/lsp/a.go", ""},
    {"script_language", "swift/a.go", ""},
    {"script_language", "go/a.swift", ""},
    {"script_language", "go/a.sh", ""},
    {"dead_file", "go/blinky/a.c", ""},
    {"script_language", "tools/a.py", ""},
    {"script_language", "examples/a.py", ""},
    {"script_language", "src/a.pyi", ""},
    {"script_language", "python/a.sh", ""},
    {"script_language", "python/a.js", ""},
    {"script_language", "python/a.kt", ""},
    {"script_language", "examples/a.kt", ""},
    {"script_language", "tests/a.java", ""},
    {"script_language", "build.gradle.kts", ""},
    {"script_language", "kotlin/a.py", ""},
    {"script_language", "kotlin/a.sh", ""},
};

static const sample samples_of_dependencies[] = {
    {NULL, "src/text/a.c", ""},
    {NULL, "third_party/one/a.c", "| One | `third_party/one/` | 1.0 | MIT |\n"},
    {"dependency_unlisted", "third_party/two/a.c", "| One | `third_party/one/` | 1.0 | MIT |\n"},
};

static const sample samples_of_links[] = {
    {NULL, "tests/a.md", "[a](text/tested_test.c), [`b`](./text/tested_test.c#c) and [d](#e)\n"},
    {NULL, "tests/web/a.md", "[a](https://a.org/b) [c](mailto:d@e.org)\n"},
    {NULL, "tests/a.md", "`[a](b.md)` is code\n```\n[a](b.md)\n```\n"},
    {NULL, "tests/a.c", "// [a](b.md)\n"},
    {"dead_link", "tests/a.md", "[a](tests/text/tested_test.c)\n"},
    {"dead_link", "a.md", "`c` is [a](b.md#c)\n"},
    {"dead_link", "a.md", "```c\n```\n`one accent, and [a](b.md)\n"},
};

// The header of the samples of the answers, which has what all of them say.
static const char answers_header[] = "#define BLK_OK 0\n#define BLK_INVALID (-2)\n"
                                     "#define BLK_BUSY (-6)\n#define BLK_UNSUPPORTED (-8)\n\n"
                                     "// BLK_BUSY of another one.\n\n"
                                     "// BLK_INVALID for a wrong one.\nblk_result blk_a(int a);\n"
                                     "blk_result blk_a_too(\n    int a);\n\n"
                                     "blk_result blk_b(int a);\n";

static const sample samples_of_answers[] = {
    {"answer_unsaid", "src/api/a.c", "blk_result blk_a(int a) {\n    return BLK_BUSY;\n}\n"},
    {"answer_unsaid", "modules/vim/a.c",
        "blk_result blk_a(\n    int a) {\n    return a == 0 ? BLK_OK : BLK_BUSY;\n}\n"},
    {"answer_unsaid", "src/api/a.c",
        "blk_result blk_a(int a) {\n    return a == BLK_BUSY ? BLK_BUSY : a;\n}\n"},
    {"answer_unsaid", "src/api/a.c",
        "int c(void) {\n}\n\nblk_result blk_b(int a) {\n    a = BLK_INVALID;\n    return a;\n}\n"},
    // Of a helper, and of the one that it calls.
    {"answer_unsaid", "modules/vim/a.c",
        "static blk_result b(int a) {\n    return BLK_BUSY;\n}\n\n"
        "blk_result blk_a(int a) {\n    return b(a);\n}\n"},
    {"answer_unsaid", "src/api/a.c",
        "static blk_result b(int a) {\n    return BLK_BUSY;\n}\n\n"
        "static blk_result c(\n    int a) {\n    return b(a);\n}\n\n"
        "blk_result blk_a(int a) {\n    return c(a);\n}\n"},
    {NULL, "src/api/a.c",
        "static blk_result b(int a) {\n    return BLK_INVALID;\n}\n\n"
        "blk_result blk_a(int a) {\n    return b(a);\n}\n"},
    {NULL, "src/api/a.c", "blk_result blk_a(int a) {\n    return BLK_INVALID; // BLK_BUSY\n}\n"},
    {NULL, "src/api/a.c", "blk_result blk_a_too(int a) {\n    return BLK_INVALID;\n}\n"},
    {NULL, "src/api/a.c", "blk_result blk_b(int a) {\n    return BLK_UNSUPPORTED;\n}\n"},
    {NULL, "src/api/a.c", "blk_result blk_b(int a) {\n    return BLK_BUSY;\n}\n"}, // It is known.
    {NULL, "src/api/a.c",
        "blk_result blk_a(int a) {\n    if (a != BLK_BUSY) return a;\n    if (BLK_BUSY == (a)) "
        "b();\n"
        "    switch (a) {\n    case BLK_BUSY:\n    }\n    return BLK_OK;\n}\n"},
    {NULL, "src/api/a.c",
        "blk_result blk_a(int a) {\n    return BLK_OK;\n}\n\nstatic int b(void) {\n"
        "    return BLK_BUSY;\n}\n"},
    {NULL, "src/api/a.c", "static blk_result b(void) {\n    return BLK_BUSY;\n}\n"},
    {NULL, "src/api/a.c", "blk_result blk_c(void) {\n    return BLK_BUSY;\n}\n"},
    {NULL, "src/text/a.c", "blk_result blk_a(int a) {\n    return BLK_BUSY;\n}\n"},
};

static bool sample_is_known(const char *name) {
    return strcmp(name, "blk_b BLK_BUSY") == 0;
}

// No rule looks inside of these, so they are not read.
static const char *const samples_not_read[] = {"third_party/a/b.c", "web/a.png", "docs/a.txt"};

static bool sample_exists(const char *path) {
    return strcmp(path, "tests/text/tested_test.c") == 0 ||
           strcmp(path, "tests/./text/tested_test.c") == 0;
}

// An example must break its rule once, and no other.
static uint32_t sample_judge(const sample *expected, const tidy_report *report) {
    const uint32_t count = expected->rule == NULL ? 0 : 1;
    const bool same = count == 0 ||
                      (report->count == 1 && strcmp(report->findings[0].rule, expected->rule) == 0);
    if (report->count == count && same) return 0;
    (void)fprintf(stderr, "sample of %s in %s: %u findings, the first one is %s\n",
        expected->rule == NULL ? "clean code" : expected->rule, expected->path, report->count,
        report->count == 0 ? "none" : report->findings[0].rule);
    return 1;
}

uint32_t tidy_samples_check(void) {
    static tidy_report report;
    uint32_t wrong = 0;
    for (size_t index = 0; index < COUNT(samples_of_files); index += 1) {
        const sample *each = &samples_of_files[index];
        report.count = 0;
        tidy_file_check(&report, &(tidy_file){.path = each->path, .text = each->text});
        wrong += sample_judge(each, &report);
    }
    for (size_t index = 0; index < COUNT(samples_of_files) + COUNT(samples_not_read); index += 1) {
        const bool is_read = index < COUNT(samples_of_files);
        const char *path = is_read ? samples_of_files[index].path
                                   : samples_not_read[index - COUNT(samples_of_files)];
        if (is_read && samples_of_files[index].rule == NULL) continue;
        if (tidy_file_has_rules(path) == is_read) continue;
        (void)fprintf(stderr, "sample of what is read: %s\n", path);
        wrong += 1;
    }
    for (size_t index = 0; index < COUNT(samples_of_places); index += 1) {
        const sample *each = &samples_of_places[index];
        report.count = 0;
        tidy_place_check(&report, each->path, each->text, sample_exists);
        wrong += sample_judge(each, &report);
    }
    for (size_t index = 0; index < COUNT(samples_of_dependencies); index += 1) {
        const sample *each = &samples_of_dependencies[index];
        report.count = 0;
        tidy_dependency_check(&report, each->path, each->text);
        wrong += sample_judge(each, &report);
    }
    for (size_t index = 0; index < COUNT(samples_of_links); index += 1) {
        const sample *each = &samples_of_links[index];
        report.count = 0;
        tidy_links_check(
            &report, &(tidy_file){.path = each->path, .text = each->text}, sample_exists);
        wrong += sample_judge(each, &report);
    }
    const tidy_file header = {.path = "include/blinky.h", .text = answers_header};
    const tidy_answers answers = {
        .headers = &header, .headers_count = 1, .is_known = sample_is_known};
    for (size_t index = 0; index < COUNT(samples_of_answers); index += 1) {
        const sample *each = &samples_of_answers[index];
        report.count = 0;
        tidy_answers_check(&report, &(tidy_file){.path = each->path, .text = each->text}, &answers);
        wrong += sample_judge(each, &report);
    }
    return wrong;
}
