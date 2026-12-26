// Which documents and files a server is asked about. The questions with their answer are the ones
// of `languageSelector.test.ts` of Monaco.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/server.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static server world;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static uint32_t say(const char *value) {
    char body[4096];
    const int32_t bytes = snprintf(
        body, sizeof(body), "{'method':'telemetry/event','params':{'value':%s}}", value);
    TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(body));
    server_say(&world, body);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD);
    return blk_lsp_value_of(world.lsp, event.value, "value");
}

static void score_is(
    const char *selector, const char *address, const char *language, uint32_t expected) {
    const blk_lsp_answer from = {.lsp = world.lsp, .value = say(selector)};
    const uint32_t score = blk_lsp_selector_score(&from, piece(address), piece(language));
    if (score != expected) (void)fprintf(stderr, "%s and %s: %u\n", selector, address, score);
    TEST_CHECK(score == expected);
}

#define MODEL "file:///testbed/file.fb", "farboo"
#define GIT "git:foo/file.txt", "farboo"
#define SCRIPT "git:/my/file.js", "javascript"

static void as_monaco(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    // score, invalid selector
    score_is("{}", MODEL, 0);
    score_is("null", MODEL, 0);
    score_is("''", MODEL, 0);
    // score, any language
    score_is("{'language':'*'}", MODEL, 5);
    score_is("'*'", MODEL, 5);
    score_is("'*'", "foo:bar", "farboo", 5);
    score_is("'farboo'", "foo:bar", "farboo", 10);
    // score, default schemes
    score_is("'*'", GIT, 5);
    score_is("'farboo'", GIT, 10);
    score_is("{'language':'farboo','scheme':''}", GIT, 10);
    score_is("{'language':'farboo','scheme':'git'}", GIT, 10);
    score_is("{'language':'farboo','scheme':'*'}", GIT, 10);
    score_is("{'language':'farboo'}", GIT, 10);
    score_is("{'language':'*'}", GIT, 5);
    score_is("{'scheme':'*'}", GIT, 5);
    score_is("{'scheme':'git'}", GIT, 10);
    // score, filter
    score_is("'farboo'", MODEL, 10);
    score_is("{'language':'farboo'}", MODEL, 10);
    score_is("{'language':'farboo','scheme':'file'}", MODEL, 10);
    score_is("{'language':'farboo','scheme':'http'}", MODEL, 0);
    score_is("{'pattern':'**/*.fb'}", MODEL, 10);
    score_is("{'pattern':'**/*.fb','scheme':'file'}", MODEL, 10);
    score_is("{'pattern':'**/*.fb'}", "foo:bar", "farboo", 0);
    score_is("{'pattern':'**/*.fb','scheme':'foo'}", "foo:bar", "farboo", 0);
    score_is("'javascript'", SCRIPT, 10);
    score_is("{'language':'javascript','scheme':'git'}", SCRIPT, 10);
    score_is("'*'", SCRIPT, 5);
    score_is("'fooLang'", SCRIPT, 0);
    score_is("['fooLang','*']", SCRIPT, 5);
    // score, max(filters)
    score_is(
        "[{'language':'farboo','scheme':'file'},{'language':'farboo','scheme':'http'}]", MODEL, 10);
    score_is(
        "[{'language':'farboo','scheme':'http'},{'language':'farboo','scheme':'http'}]", MODEL, 0);
    score_is("['farboo','*']", MODEL, 10);
    score_is("['*','farboo']", MODEL, 10);
    // Document selector match - unexpected result value #60232
    score_is("{'language':'json','scheme':'file','pattern':'**/*.interface.json'}",
        "file:///C:/Users/zlhe/Desktop/test.interface.json", "json", 10);
    // Document selector match - platform paths #99938. The protocol calls `baseUri` what is `base`.
    score_is("{'pattern':{'baseUri':'file:///home/user/Desktop','pattern':'*.json'}}",
        "file:///home/user/Desktop/test.json", "json", 10);
    // Monaco compares `Uri.fsPath` with the folder, and that has no scheme. The filter says it.
    score_is("{'pattern':{'baseUri':'file:///a','pattern':'*.c'}}", "git:///a/b.c", "c", 10);
    score_is("{'scheme':'file','pattern':{'baseUri':'file:///a','pattern':'*.c'}}", "git:///a/b.c",
        "c", 0);
    // Only a pattern that is a text may also be the path itself. After a folder it is always a
    // glob.
    score_is("{'pattern':'/a/[id].tsx'}", "file:///a/[id].tsx", "tsx", 10);
    score_is(
        "{'pattern':{'baseUri':'file:///a','pattern':'[id].tsx'}}", "file:///a/[id].tsx", "tsx", 0);
    score_is(
        "{'pattern':{'baseUri':'file:///a','pattern':'[id].tsx'}}", "file:///a/i.tsx", "tsx", 10);
    // NotebookType without notebook
    score_is("{'language':'bat','notebookType':'xxx'}", "file:///my/file.bat", "bat", 0);
    score_is("{'language':'bat','notebookType':'*'}", "file:///my/file.bat", "bat", 0);
    score_is("{'notebook':'xxx','language':'bat'}", "file:///my/file.bat", "bat", 0);
    server_close(&world);
}

static void cell_is(const char *selector, const char *address, const char *language,
    const char *notebook, const char *type, uint32_t expected) {
    const blk_lsp_answer from = {.lsp = world.lsp, .value = say(selector)};
    const uint32_t score = blk_lsp_selector_score_cell(
        &from, piece(address), piece(language), piece(notebook), piece(type));
    if (score != expected) (void)fprintf(stderr, "%s and %s: %u\n", selector, address, score);
    TEST_CHECK(score == expected);
}

#define CELL                                                                                       \
    "vscode-notebook-cell:///my/file.js#blabla", "javascript", "file:///my/file.js", "fooBook"
#define PYTHON                                                                                     \
    "vscode-notebook-cell:///some/path/file.py", "python", "file:///some/path/file.py", "jupyter"
#define LOST "'scheme':'vscode-notebook-cell','pattern':'/some/path/file.py','language':'python'"

static void cells(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    // score, notebookType
    cell_is("'javascript'", "vscode-notebook-cell:///my/file.js#blabla", "javascript", "", "", 10);
    cell_is("'javascript'", CELL, 10);
    cell_is("{'notebookType':'fooBook'}", CELL, 10);
    cell_is("{'notebookType':'fooBook','language':'javascript','scheme':'file'}", CELL, 10);
    cell_is("{'notebookType':'fooBook','language':'*'}", CELL, 10);
    cell_is("{'notebookType':'*','language':'*'}", CELL, 5);
    cell_is("{'notebookType':'*','language':'javascript'}", CELL, 10);
    // Snippet choices lost #149363
    cell_is("{" LOST "}", PYTHON, 10);
    cell_is("{" LOST ",'notebookType':'jupyter'}", PYTHON, 0);
    // As the protocol writes them.
    cell_is("{'notebook':'fooBook','language':'javascript'}", CELL, 10);
    cell_is("{'notebook':'fooBook'}", CELL, 10);
    cell_is("{'notebook':'*'}", CELL, 5);
    cell_is("{'notebook':'other','language':'javascript'}", CELL, 0);
    cell_is("{'notebook':'fooBook','language':'python'}", CELL, 0);
    cell_is("[{'notebook':{'notebookType':'fooBook','scheme':'file'}}]", CELL, 10);
    cell_is("{'notebook':{'scheme':'vscode-notebook-cell'}}", CELL, 0);
    cell_is("{'notebook':{'pattern':'**/*.js'},'language':'javascript'}", CELL, 10);
    cell_is("{'notebook':{'pattern':'**/*.py'},'language':'javascript'}", CELL, 0);
    cell_is("{'notebook':{}}", CELL, 0);
    cell_is("{'notebook':'fooBook'}", "vscode-notebook-cell:///a", "b", "no address", "fooBook", 0);
    server_close(&world);
}

static void has(const char *pattern, const char *address, uint32_t expected) {
    const blk_lsp_answer from = {.lsp = world.lsp, .value = say(pattern)};
    const uint32_t found = blk_lsp_pattern_has(&from, piece(address));
    if (found != expected) (void)fprintf(stderr, "%s and %s: %u\n", pattern, address, found);
    TEST_CHECK(found == expected);
}

static void files(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    has("'**/*.c'", "file:///a/b.c", 1);
    has("'**/*.c'", "file:///a/b.c?x=1#2.h", 1);
    has("'**/a b.\xC3\xB1'", "file:///a%20b.%C3%B1", 1);
    has("'**/100%'", "file:///100%", 1);
    has("'**/*'", "file:///a%C3", 0);
    has("'**/*.c'", "a/b.c", 0);
    has("'c:/a/*'", "file:///C:/a/b", 1);
    has("'c:/a/*'", "file:///C%3A/a/b", 1);
    has("'//host/a'", "file://host/a", 1);
    has("7", "file:///a", 0);
    has("null", "file:///a", 0);
    const char *folder = "{'baseUri':{'uri':'file:///a/','name':'a'},'pattern':'*.c'}";
    has(folder, "file:///a/b.c", 1);
    has(folder, "file:///ab/b.c", 0);
    has(folder, "file:///a", 0);
    has(folder, "file:///a/b/b.c", 0);
    has("{'baseUri':'file:///','pattern':'*.c'}", "file:///b.c", 1);
    has("{'pattern':'*.c'}", "file:///b.c", 0);
    // Longer than any document.
    static char address[4096] = "file:///";
    (void)memset(&address[8], 'a', sizeof(address) - 9U);
    has("'**'", address, 0);
    address[2000] = '\0';
    has("'**'", address, 1);
    const blk_lsp_answer odd = {.lsp = world.lsp, .value = say("'**'"), .reserved = 1};
    TEST_CHECK(blk_lsp_pattern_has(&odd, piece(address)) == 0);
    TEST_CHECK(blk_lsp_selector_score(&odd, piece(address), piece("c")) == 0);
    server_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(as_monaco),
        TEST_CASE(cells),
        TEST_CASE(files),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
