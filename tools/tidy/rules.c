#include "scan.h"
#include "tidy.h"

#include "base/assert.h"

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_COLUMNS_MAX 100
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

// From the bottom to the top, as in section 4 of `PLAN.md`. A layer includes itself and the ones
// before it.
static const char *const layers[] = {
    "base",
    "text",
    "rules",
    "edit",
    "language",
    "view",
    "features",
    "api",
};

// What each module of `modules/` includes, besides its own files and the headers for the apps. It
// uses the core as an app does, so what is here is an exception with its reason.
static const struct {
    const char *module;
    const char *header; // Or how it starts.
} modules_includes[] = {
    {"large", "base/"},
    {"lsp", "base/"},
    {"treesitter", "base/"},
    {"together", "base/"},
    {"vim", "base/"},
    {"treesitter", "rules/pattern"}, // For `#match?`. And it reads a text as the core does:
    {"treesitter", "api/convert.h"},
    {"treesitter", "names.h"}, // Its own, for the code of others, which does not see the folder.
};

// What a compiler gives without libc. The second one is only for `src/base/memory.h`.
static const char *const system_headers[] = {
    "<stdalign.h>",
    "<stdatomic.h>",
    "<stdbool.h>",
    "<stddef.h>",
    "<stdint.h>",
};
static const char modules_folder[] = "modules/";
static const char system_header_sanitizer[] = "<sanitizer/";

static const char *const words_banned_in_core[] = {
    "int",
    "long",
    "short",
    "unsigned",
};

static const char *const words_banned[] = {"alloca", "goto", "longjmp", "setjmp"};

// What tree-sitter was doing when its memory ended is left in the middle, and in C there is no
// other way (`docs/adr/0010-tree-sitter-in-a-block.md`). It is this file and no other one.
static const char file_with_jumps[] = "modules/treesitter/block.c";

void tidy_report_add(tidy_report *report, const char *rule, const char *path, uint32_t line) {
    BK_ASSERT(report->count < TIDY_FINDING_COUNT_MAX);
    BK_ASSERT(strlen(path) < TIDY_PATH_SIZE_BYTES_MAX);
    tidy_finding *finding = &report->findings[report->count];
    finding->rule = rule;
    finding->line = line;
    finding->what[0] = '\0';
    (void)snprintf(finding->path, sizeof(finding->path), "%s", path);
    report->count += 1;
}

static uint32_t line_of(const char *text, const char *at) {
    uint32_t line = 1;
    for (const char *letter = text; letter < at; letter += 1) line += *letter == '\n' ? 1U : 0U;
    return line;
}

static size_t layer_rank(const char *name) {
    for (size_t rank = 0; rank < COUNT(layers); rank += 1) {
        const size_t length = strlen(layers[rank]);
        if (scan_starts_with(name, layers[rank]) && name[length] == '/') return rank;
    }
    return COUNT(layers);
}

static bool in_core(const char *path) {
    return scan_starts_with(path, "src/");
}

static void check_file_name(tidy_report *report, const char *path) {
    const char *slash = strrchr(path, '/');
    const char *name = slash == NULL ? path : slash + 1;
    for (const char *letter = name; *letter != '\0'; letter += 1) {
        const bool good = islower((unsigned char)*letter) != 0 ||
                          isdigit((unsigned char)*letter) != 0 || *letter == '_' || *letter == '.';
        if (good) continue;
        tidy_report_add(report, "file_name", path, 0);
        return;
    }
}

// Where the name of a header starts, with its `<` or its `"`, or NULL if the line includes none.
// `code` is the same line without comments: one inside of a comment is not an `#include`.
static const char *include_header(const char *line, const char *code) {
    static const char word[] = "include";
    size_t at = strspn(code, " \t");
    if (code[at] != '#') return NULL;
    at += 1U;
    at += strspn(&code[at], " \t");
    if (!scan_starts_with(&code[at], word)) return NULL;
    at += strlen(word);
    BK_ASSERT(at <= scan_line_length(line));
    return line + at + strspn(&line[at], " \t");
}

static void check_include_system(tidy_report *report, const tidy_file *file, const char *header) {
    BK_ASSERT(*header == '<');
    for (size_t index = 0; index < COUNT(system_headers); index += 1) {
        if (scan_starts_with(header, system_headers[index])) return;
    }
    const bool memory = strcmp(file->path, "src/base/memory.h") == 0;
    if (memory && scan_starts_with(header, system_header_sanitizer)) return;
    tidy_report_add(report, "system_include", file->path, line_of(file->text, header));
}

static void check_include(tidy_report *report, const tidy_file *file, const char *header) {
    if (*header == '<') {
        check_include_system(report, file, header);
        return;
    }
    // What an app sees has no layer: the types that cross the border are the same at both sides.
    if (scan_starts_with(header, "\"blinky.h\"")) return;
    const bool below = *header == '"' && layer_rank(header + 1) <= layer_rank(file->path + 4);
    if (below) return;
    tidy_report_add(report, "layer_include", file->path, line_of(file->text, header));
}

static bool module_may_include(const char *module, size_t length, const char *header) {
    static const char app[] = "blinky";
    BK_ASSERT(length > 0);
    if (strncmp(header, module, length) == 0 && header[length] == '/') return true;
    if (scan_starts_with(header, "blinky.h\"")) return true;
    if (scan_starts_with(header, app) && header[strlen(app)] == '_') {
        const char *own = &header[strlen(app) + 1U];
        return strncmp(own, module, length) == 0 && scan_starts_with(&own[length], ".h\"");
    }
    for (size_t index = 0; index < COUNT(modules_includes); index += 1) {
        const char *name = modules_includes[index].module;
        if (strlen(name) != length || strncmp(name, module, length) != 0) continue;
        if (scan_starts_with(header, modules_includes[index].header)) return true;
    }
    return false;
}

static void check_include_module(tidy_report *report, const tidy_file *file, const char *header) {
    const char *module = file->path + strlen(modules_folder);
    BK_ASSERT(scan_starts_with(file->path, modules_folder));
    if (*header == '<') return; // Each module has its reasons for a header of the system.
    const bool is_name = *header == '"';
    if (is_name && module_may_include(module, strcspn(module, "/"), header + 1)) return;
    tidy_report_add(report, "layer_include", file->path, line_of(file->text, header));
}

static void check_lines(tidy_report *report, const tidy_file *file, const char *code) {
    uint32_t number = 1;
    for (const char *line = file->text; line != NULL; line = scan_line_next(line)) {
        if (scan_line_length(line) > LINE_COLUMNS_MAX) {
            tidy_report_add(report, "line_length", file->path, number);
        }
        const char *header = include_header(line, &code[line - file->text]);
        if (header != NULL && in_core(file->path)) check_include(report, file, header);
        if (header != NULL && scan_starts_with(file->path, modules_folder)) {
            check_include_module(report, file, header);
        }
        number += 1;
    }
}

static void check_words(tidy_report *report, const tidy_file *file, const char *code) {
    const bool has_jumps = strcmp(file->path, file_with_jumps) == 0;
    for (size_t index = 0; index < COUNT(words_banned); index += 1) {
        if (has_jumps && scan_ends_with(words_banned[index], "jmp")) continue;
        const char *word = scan_word(code, words_banned[index]);
        if (word == NULL) continue;
        tidy_report_add(report, "banned_word", file->path, line_of(code, word));
    }
    if (!in_core(file->path)) return;

    for (size_t index = 0; index < COUNT(words_banned_in_core); index += 1) {
        const char *word = scan_word(code, words_banned_in_core[index]);
        if (word == NULL) continue;
        tidy_report_add(report, "banned_word", file->path, line_of(code, word));
    }
    const char *word_size = scan_word(code, "size_t");
    if (word_size != NULL && !scan_starts_with(file->path, "src/base/")) {
        tidy_report_add(report, "word_size", file->path, line_of(code, word_size));
    }
}

static bool is_name(char letter) {
    return isalnum((unsigned char)letter) != 0 || letter == '_';
}

static const char *skip_open(const char *at) {
    while (*at == ' ' || *at == '\n' || *at == '(') at += 1;
    return at;
}

// Gives the place after a comparison, or NULL if there is none.
static const char *compared(const char *at) {
    while (*at == ' ' || *at == '\n' || *at == ')') at += 1;
    const bool is_equality = (at[0] == '=' || at[0] == '!') && at[1] == '=';
    if (!is_equality && at[0] != '<' && at[0] != '>') return NULL;
    return at + (at[1] == '=' ? 2 : 1);
}

// If what goes after a `sizeof` is a struct of the app: `*a`, `blk_a` or the same `a` as in
// `a.size`. Another one, as in `name.size < sizeof(letters)`, has a size of its own.
static bool is_app_size(const char *measured, const char *owner, size_t owner_length) {
    BK_ASSERT(measured != NULL);
    const char *what = skip_open(measured);
    if (*what == '*' || scan_starts_with(what, "blk_")) return true;
    return owner_length > 0 && strncmp(what, owner, owner_length) == 0 &&
           !is_name(what[owner_length]);
}

// `a->size != sizeof(*a)`, and the same in the other order.
static bool is_size_by_hand(const char *code, const char *size) {
    const char *end = size;
    if (end > code && end[-1] == '.') {
        end -= 1;
    } else if (end > code + 1 && end[-1] == '>' && end[-2] == '-') {
        end -= 2;
    } else {
        return false;
    }
    const char *owner = end;
    while (owner > code && is_name(owner[-1])) owner -= 1;
    const size_t owner_length = (size_t)(end - owner);
    const char *right = compared(size + strlen("size"));
    if (right != NULL) {
        right = skip_open(right);
        if (scan_starts_with(right, "sizeof")) {
            return is_app_size(right + strlen("sizeof"), owner, owner_length);
        }
    }
    const char *start = owner;
    while (start > code && start[-1] != ';' && start[-1] != '{' && start[-1] != '}') start -= 1;
    const char *measured = scan_word(start, "sizeof");
    while (measured != NULL && measured < owner) {
        const char *after = measured + strcspn(measured, ")");
        const char *left = *after == ')' ? compared(after) : NULL;
        while (left != NULL && left < owner && !is_name(*left)) left += 1;
        if (left == owner) return is_app_size(measured + strlen("sizeof"), owner, owner_length);
        measured = scan_word(measured + strlen("sizeof"), "sizeof");
    }
    return false;
}

// Only `base/app_struct.h` knows which versions of a struct are good.
static void check_sizes(tidy_report *report, const tidy_file *file, const char *code) {
    if (!in_core(file->path) && !scan_starts_with(file->path, modules_folder)) return;
    const char *at = scan_word(code, "size");
    while (at != NULL) {
        if (is_size_by_hand(code, at)) {
            tidy_report_add(report, "size_by_hand", file->path, line_of(code, at));
        }
        at = scan_word(at + strlen("size"), "size");
    }
}

// Returns how many assertions there are.
static uint32_t check_asserts(tidy_report *report, const tidy_file *file, const char *code) {
    uint32_t count = 0;
    const char *at = scan_word(code, "BK_ASSERT");
    while (at != NULL) {
        count += 1;
        const size_t length = strcspn(at, ";");
        for (size_t index = 0; index + 1 < length; index += 1) {
            if (at[index] != '&' || at[index + 1] != '&') continue;
            tidy_report_add(report, "compound_assert", file->path, line_of(code, at));
            break;
        }
        at = scan_word(at + length, "BK_ASSERT");
    }
    return count;
}

// With our format, only a function ends in a line that is just `}`.
static uint32_t function_count(const char *code) {
    uint32_t count = 0;
    for (const char *line = code; line != NULL; line = scan_line_next(line)) {
        if (line[0] == '}' && scan_line_length(line) == 1) count += 1;
    }
    return count;
}

static void check_todo(tidy_report *report, const tidy_file *file) {
    static const char mark[] = "TO"
                               "DO";
    const char *at = scan_word(file->text, mark);
    while (at != NULL) {
        const char *after = at + strlen(mark);
        const bool issue = scan_starts_with(after, "(#") && isdigit((unsigned char)after[2]) != 0;
        if (!issue) tidy_report_add(report, "todo_issue", file->path, line_of(file->text, at));
        at = scan_word(after, mark);
    }
}

static void check_c(tidy_report *report, const tidy_file *file) {
    static char code[TIDY_TEXT_SIZE_BYTES_MAX];
    scan_code_only(file->text, code);
    const bool header = scan_ends_with(file->path, ".h");
    // What other projects include uses what every compiler of C knows.
    const char *once = scan_starts_with(file->path, "include/") ? "#ifndef " : "#pragma once";
    if (header && strstr(code, once) == NULL) {
        tidy_report_add(report, "header_once", file->path, 0);
    }
    if (in_core(file->path) && layer_rank(file->path + 4) == COUNT(layers)) {
        tidy_report_add(report, "unknown_layer", file->path, 0);
        return;
    }
    check_lines(report, file, code);
    check_words(report, file, code);
    check_sizes(report, file, code);
    check_todo(report, file);

    const uint32_t assert_count = check_asserts(report, file, code);
    const bool counted = in_core(file->path) && !header &&
                         strcmp(file->path, "src/base/assert.c") != 0;
    if (counted && assert_count < function_count(code) * 2U) {
        tidy_report_add(report, "assert_density", file->path, 0);
    }
}

// Nothing is downloaded while building, and nobody else's library is looked for in the system.
static void check_build(tidy_report *report, const tidy_file *file) {
    static const char *const banned[] = {
        "FetchContent", "ExternalProject", "DOWNLOAD", "find_package", "find_library", ".url ="};
    // The comment that tells an app how to find this library.
    static const char allowed[] = "`find_package(blinky";
    if (scan_starts_with(file->path, "tests/outside/")) return;
    for (size_t index = 0; index < COUNT(banned); index += 1) {
        const char *at = strstr(file->text, banned[index]);
        while (at != NULL) {
            const bool is_allowed = at > file->text && scan_starts_with(at - 1, allowed);
            if (!is_allowed) {
                tidy_report_add(report, "dependency_fetched", file->path, line_of(file->text, at));
            }
            at = strstr(at + strlen(banned[index]), banned[index]);
        }
    }
}

static void check_workflow(tidy_report *report, const tidy_file *file) {
    const char *at = strstr(file->text, "uses:");
    while (at != NULL) {
        const size_t length = scan_line_length(at);
        const char *pin = memchr(at, '@', length);
        const size_t digits = pin == NULL ? 0 : strspn(pin + 1, "0123456789abcdef");
        if (digits != 40) {
            tidy_report_add(report, "workflow_pinned", file->path, line_of(file->text, at));
        }
        at = strstr(at + length, "uses:");
    }
}

static bool is_build(const char *path) {
    return scan_ends_with(path, ".cmake") || scan_ends_with(path, "CMakeLists.txt") ||
           scan_ends_with(path, ".zon");
}

// Code of others is as they wrote it.
static bool is_own_source(const char *path) {
    if (scan_starts_with(path, "third_party/")) return false;
    return scan_ends_with(path, ".c") || scan_ends_with(path, ".h");
}

bool tidy_file_has_rules(const char *path) {
    BK_ASSERT(path != NULL);
    return scan_ends_with(path, ".yml") || scan_ends_with(path, ".md") || is_build(path) ||
           is_own_source(path);
}

void tidy_file_check(tidy_report *report, const tidy_file *file) {
    BK_ASSERT(file->path != NULL);
    BK_ASSERT(file->text != NULL);
    if (scan_ends_with(file->path, ".yml")) check_workflow(report, file);
    if (is_build(file->path)) check_build(report, file);
    if (!is_own_source(file->path)) return;
    check_file_name(report, file->path);
    check_c(report, file);
}

// Each folder of `third_party` has its row in the inventory, with its version and its license.
void tidy_dependency_check(tidy_report *report, const char *path, const char *inventory) {
    static const char folder[] = "third_party/";
    BK_ASSERT(path != NULL);
    BK_ASSERT(inventory != NULL);
    if (!scan_starts_with(path, folder)) return;
    const char *name = path + strlen(folder);
    const size_t length = strcspn(name, "/");
    char row[TIDY_PATH_SIZE_BYTES_MAX];
    const int written = snprintf(row, sizeof(row), "`%s%.*s/`", folder, (int)length, name);
    BK_ASSERT(written > 0);
    BK_ASSERT((size_t)written < sizeof(row));
    if (strstr(inventory, row) == NULL) tidy_report_add(report, "dependency_unlisted", path, 0);
}

// The language of a package is only in its places: Rust by ADR 0022, Swift by ADR 0023, Go by
// ADR 0024, Python by ADR 0025, and Kotlin with Java by ADR 0026. What is in `tests/lsp/projects/`
// is not of ours: a test gives it to the language server of that language.
static const char *const package_places[][2] = {{"rust/", ".rs"},
    {"tests/lsp/projects/rust/", ".rs"}, {"swift/", ".swift"}, {"examples/swift/", ".swift"},
    {"tests/swift/", ".swift"}, {"sources.go", ".go"}, {"go/", ".go"}, {"examples/go/", ".go"},
    {"tests/lsp/projects/go/", ".go"}, {"python/", ".py"}, {"python/", ".pyi"},
    {"examples/python/", ".py"}, {"kotlin/", ".kt"}, {"kotlin/", ".kts"}, {"kotlin/", ".java"},
    {"examples/kotlin/", ".kt"}};

typedef enum package_place { PACKAGE_NONE, PACKAGE_RIGHT, PACKAGE_WRONG } package_place;

// Whether the language of a file is the one of a package, and whether the file is in its places.
static package_place package_place_of(const char *path) {
    package_place found = PACKAGE_NONE;
    BK_ASSERT(path != NULL);
    for (size_t index = 0; index < COUNT(package_places); index += 1) {
        if (!scan_ends_with(path, package_places[index][1])) continue;
        if (scan_starts_with(path, package_places[index][0])) return PACKAGE_RIGHT;
        found = PACKAGE_WRONG;
    }
    return found;
}

// Of the others, only JavaScript has places of its own: reading Monaco needs it, and so do the
// package for the web, with its example and its tests, and the web site (ADR 0015).
static bool script_is_allowed(const char *path) {
    static const char *const folders[] = {"web/", "examples/web/", "tests/web/", "site/"};
    BK_ASSERT(path != NULL);
    if (scan_starts_with(path, "oracle/")) return true;
    const bool is_web = scan_ends_with(path, ".js") || scan_ends_with(path, ".mjs") ||
                        scan_ends_with(path, ".d.ts");
    for (size_t index = 0; index < COUNT(folders) && is_web; index += 1) {
        if (scan_starts_with(path, folders[index])) return true;
    }
    return false;
}

static void check_script(tidy_report *report, const char *path) {
    static const char *const endings[] = {".js", ".mjs", ".pl", ".sh", ".ts"};
    const package_place place = package_place_of(path);
    if (place == PACKAGE_WRONG) tidy_report_add(report, "script_language", path, 0);
    if (place != PACKAGE_NONE || script_is_allowed(path)) return;
    for (size_t index = 0; index < COUNT(endings); index += 1) {
        if (scan_ends_with(path, endings[index])) {
            tidy_report_add(report, "script_language", path, 0);
        }
    }
}

void tidy_place_check(
    tidy_report *report, const char *path, const char *build, bool (*exists)(const char *path)) {
    BK_ASSERT(path != NULL);
    BK_ASSERT(build != NULL);
    if (scan_starts_with(path, "third_party/")) return;
    check_script(report, path);
    if (!scan_ends_with(path, ".c")) return;
    // Each file of `tests/samples` breaks a rule on purpose. CMake finds them by itself.
    if (scan_starts_with(path, "tests/samples/")) return;
    // Another project, with its own build.
    if (scan_starts_with(path, "tests/outside/")) return;
    if (strstr(build, path) == NULL) tidy_report_add(report, "dead_file", path, 0);
    if (!in_core(path)) return;

    char test[TIDY_PATH_SIZE_BYTES_MAX];
    const int stem_length = (int)(strlen(path) - strlen("src/") - strlen(".c"));
    const int written = snprintf(
        test, sizeof(test), "tests/%.*s_test.c", stem_length, path + strlen("src/"));
    BK_ASSERT(written > 0);
    BK_ASSERT((size_t)written < sizeof(test));
    if (!exists(test)) tidy_report_add(report, "missing_test", path, 0);
}
