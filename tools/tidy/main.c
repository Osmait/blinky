// Usage: `tidy ROOT` checks the repository, and `tidy --samples` checks the rules themselves.
#include "scan.h"
#include "tidy.h"

#include "known.h"

#include <dirent.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FOLDER_COUNT_MAX 256U
#define HEADER_COUNT 6U

// Folders still to visit. A stack and not recursion, so it has a limit.
typedef struct folder_stack {
    char paths[FOLDER_COUNT_MAX][TIDY_PATH_SIZE_BYTES_MAX];
    uint32_t count;
} folder_stack;

static _Noreturn void stop(const char *reason, const char *path) {
    (void)fprintf(stderr, "tidy: %s: %s\n", reason, path);
    exit(EXIT_FAILURE);
}

// Writes at most `size_bytes`, with the zero at the end, and returns the length of the text.
static size_t file_read(const char *path, char *text, size_t size_bytes) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) stop("cannot open", path);
    const size_t length = fread(text, 1, size_bytes, file);
    const bool failed = ferror(file) != 0;
    (void)fclose(file);
    if (failed) stop("cannot read", path);
    if (length == size_bytes) stop("too long", path);
    text[length] = '\0';
    return length;
}

static bool file_exists(const char *path) {
    return access(path, F_OK) == 0;
}

static void folder_push(folder_stack *stack, const char *path) {
    if (stack->count == FOLDER_COUNT_MAX) stop("too many folders", path);
    (void)snprintf(stack->paths[stack->count], TIDY_PATH_SIZE_BYTES_MAX, "%s", path);
    stack->count += 1;
}

// What some rules have to look at besides the file.
typedef struct repository {
    char build[TIDY_TEXT_SIZE_BYTES_MAX];
    char inventory[TIDY_TEXT_SIZE_BYTES_MAX];
    char headers[HEADER_COUNT][TIDY_TEXT_SIZE_BYTES_MAX];
    tidy_file headers_files[HEADER_COUNT];
    tidy_answers answers;
} repository;

static void headers_read(repository *whole) {
    static const char *const paths[HEADER_COUNT] = {"include/blinky.h", "include/blinky_large.h",
        "include/blinky_lsp.h", "include/blinky_together.h", "include/blinky_treesitter.h",
        "include/blinky_vim.h"};
    for (size_t index = 0; index < HEADER_COUNT; index += 1) {
        (void)file_read(paths[index], whole->headers[index], sizeof(whole->headers[index]));
        whole->headers_files[index] = (tidy_file){
            .path = paths[index], .text = whole->headers[index]};
    }
    known_read("tests/known/answers.txt");
    whole->answers = (tidy_answers){
        .headers = whole->headers_files, .headers_count = HEADER_COUNT, .is_known = known_is};
}

static void entry_check(
    tidy_report *report, folder_stack *stack, const char *path, const repository *whole) {
    static char text[TIDY_TEXT_SIZE_BYTES_MAX];
    struct stat status;
    if (lstat(path, &status) != 0) stop("cannot look at", path);
    if (S_ISDIR(status.st_mode)) {
        folder_push(stack, path);
        return;
    }
    if (!S_ISREG(status.st_mode)) return;
    tidy_place_check(report, path, whole->build, file_exists);
    tidy_dependency_check(report, path, whole->inventory);
    if (!tidy_file_has_rules(path)) return;
    (void)file_read(path, text, sizeof(text));
    const tidy_file file = {.path = path, .text = text};
    tidy_file_check(report, &file);
    tidy_links_check(report, &file, file_exists);
    tidy_answers_check(report, &file, &whole->answers);
}

// The pages of the first folder, which has other files that are of no rule.
static void documents_check(tidy_report *report) {
    static char text[TIDY_TEXT_SIZE_BYTES_MAX];
    DIR *entries = opendir(".");
    if (entries == NULL) stop("cannot open", ".");
    for (const struct dirent *entry = readdir(entries); entry != NULL; entry = readdir(entries)) {
        if (!scan_ends_with(entry->d_name, ".md")) continue;
        (void)file_read(entry->d_name, text, sizeof(text));
        tidy_links_check(report, &(tidy_file){.path = entry->d_name, .text = text}, file_exists);
    }
    (void)closedir(entries);
}

// What Zig leaves beside the `build.zig` of an example: packages of others, and its cache. Git does
// not have them.
static bool is_of_zig(const char *name) {
    return strcmp(name, "zig-pkg") == 0 || strcmp(name, ".zig-cache") == 0;
}

static void folder_check(
    tidy_report *report, folder_stack *stack, const char *folder, const repository *whole) {
    DIR *entries = opendir(folder);
    if (entries == NULL) stop("cannot open", folder);
    for (const struct dirent *entry = readdir(entries); entry != NULL; entry = readdir(entries)) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (is_of_zig(entry->d_name)) continue;
        char path[TIDY_PATH_SIZE_BYTES_MAX];
        const int length = snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
        if (length < 0 || (size_t)length >= sizeof(path)) stop("path too long", entry->d_name);
        entry_check(report, stack, path, whole);
    }
    (void)closedir(entries);
}

static uint32_t repository_check(void) {
    static const char *const roots[] = {".github", "cmake", "src", "tests", "tools"};
    static const char *const roots_optional[] = {"bench", "bridge", "docs", "examples", "go",
        "include", "kotlin", "modules", "oracle", "python", "rust", "swift", "third_party", "web"};
    static repository whole;
    static const char *const files[] = {"CMakeLists.txt", "build.zig.zon"};
    static folder_stack stack;
    static tidy_report report;
    const size_t length = file_read("CMakeLists.txt", whole.build, sizeof(whole.build));
    size_t end = length;
    static const char *const parts[] = {"cmake/benches.cmake", "cmake/bridge.cmake",
        "cmake/contents.cmake", "cmake/fuzzers.cmake", "cmake/growth.cmake", "cmake/large.cmake",
        "cmake/large_library.cmake", "cmake/lint.cmake", "cmake/lsp.cmake",
        "cmake/lsp_library.cmake", "cmake/simulator.cmake", "cmake/tests_api.cmake",
        "cmake/tests_core.cmake", "cmake/tests_parity.cmake", "cmake/tests_terminal.cmake",
        "cmake/rust.cmake", "cmake/tools.cmake", "cmake/treesitter.cmake", "cmake/web.cmake",
        "cmake/guide.cmake", "cmake/together.cmake", "cmake/together_library.cmake",
        "cmake/vim.cmake", "cmake/vim_library.cmake", "cmake/swift.cmake", "cmake/go.cmake",
        "cmake/bindings.cmake", "cmake/python.cmake", "cmake/kotlin.cmake",
        "kotlin/native/CMakeLists.txt"};
    for (size_t index = 0; index < sizeof(parts) / sizeof(parts[0]); index += 1) {
        if (end >= sizeof(whole.build)) stop("too long", parts[index]);
        end += file_read(parts[index], &whole.build[end], sizeof(whole.build) - end);
    }
    (void)file_read("THIRD_PARTY_NOTICES.md", whole.inventory, sizeof(whole.inventory));
    for (size_t index = 0; index < sizeof(files) / sizeof(files[0]); index += 1) {
        static char text[TIDY_TEXT_SIZE_BYTES_MAX];
        (void)file_read(files[index], text, sizeof(text));
        tidy_file_check(&report, &(tidy_file){.path = files[index], .text = text});
    }
    for (size_t index = 0; index < sizeof(roots) / sizeof(roots[0]); index += 1) {
        folder_push(&stack, roots[index]);
    }
    for (size_t index = 0; index < sizeof(roots_optional) / sizeof(roots_optional[0]); index += 1) {
        if (file_exists(roots_optional[index])) folder_push(&stack, roots_optional[index]);
    }
    headers_read(&whole);
    documents_check(&report);
    while (stack.count > 0) {
        char folder[TIDY_PATH_SIZE_BYTES_MAX];
        stack.count -= 1;
        memcpy(folder, stack.paths[stack.count], sizeof(folder));
        folder_check(&report, &stack, folder, &whole);
    }
    for (uint32_t index = 0; index < report.count; index += 1) {
        const tidy_finding *finding = &report.findings[index];
        (void)fprintf(stderr, "%s:%u: %s%s%s\n", finding->path, finding->line, finding->rule,
            finding->what[0] == '\0' ? "" : ": ", finding->what);
    }
    return report.count + known_unseen();
}

int main(int argument_count, char **arguments) {
    if (argument_count != 2) stop("usage", "tidy ROOT | --samples");
    if (strcmp(arguments[1], "--samples") == 0) {
        return tidy_samples_check() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (chdir(arguments[1]) != 0) stop("cannot enter", arguments[1]);
    return repository_check() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
