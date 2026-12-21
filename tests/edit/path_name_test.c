#include "edit/path_name.h"

#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bool name_is(bk_name name, const char *text) {
    return name.size == strlen(text) && (name.size == 0 || memcmp(name.text, text, name.size) == 0);
}

// `snippet_variables_replay` has thousands more, with the answers of Monaco.
static void names_and_folders(void) {
    static const struct {
        const char *path;
        const char *base;
        const char *folder;
        bool is_windows;
    } known[] = {
        {"/foo/files/text.txt", "text.txt", "/foo/files", false},
        {"fff.ts", "fff.ts", ".", false},
        {"/fff.ts", "fff.ts", "/", false},
        {"//fff.ts", "fff.ts", "//", false},
        {"a\\b", "a\\b", ".", false},
        {"a\\b", "b", "a", true},
        {"C:\\b", "b", "C:\\", true},
        {"C:b", "b", "C:", true},
        {"\\\\server\\share\\b\\", "b", "\\\\server\\share\\", true},
        {"\\\\server\\share", "share", "\\\\server\\share", true},
        {"", "", ".", false},
    };
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        const bk_name path = name_of(known[index].path);
        TEST_CHECK(name_is(bk_path_base(path, known[index].is_windows), known[index].base));
        const bk_name folder = bk_path_folder(path, known[index].is_windows);
        TEST_CHECK(name_is(folder, known[index].folder));
        TEST_CHECK(bk_path_is_dot(folder) == (strcmp(known[index].folder, ".") == 0));
    }
}

static void read_a_path_without_text(void) {
    (void)bk_path_base((bk_name){.text = NULL, .size = 3}, false);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(read_a_path_without_text, "path.text != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(names_and_folders),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
