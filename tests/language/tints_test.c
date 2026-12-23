#include "language/tints.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define FOUND_MAX 16U

static uint32_t tints_read(const char *text, uint32_t step, bk_tint_found *found) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t to = bk_reader_end(&reader).of[BK_SUM_BYTES];
    bk_tints tints = bk_tints_open(&reader, (bk_line){0});
    uint32_t count = 0;
    while (true) {
        uint32_t bytes = step;
        const bk_tints_state state = bk_tints_next(&reader, &tints, to, &bytes, &found[count]);
        if (state == BK_TINTS_DONE) break;
        if (state == BK_TINTS_MORE) TEST_CHECK(bytes == 0);
        if (state == BK_TINTS_FOUND) count += 1;
        TEST_CHECK(count < FOUND_MAX);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return count;
}

static void has(const char *text, uint32_t expected) {
    bk_tint_found found[FOUND_MAX];
    TEST_CHECK(tints_read(text, UINT32_MAX, found) == expected);
    TEST_CHECK(tints_read(text, 1, found) == expected);
}

static void is_only(const char *text, bk_tint tint) {
    bk_tint_found found[FOUND_MAX];
    TEST_CHECK(tints_read(text, UINT32_MAX, found) == 1);
    TEST_CHECK(found[0].tint.red == tint.red);
    TEST_CHECK(found[0].tint.green == tint.green);
    TEST_CHECK(found[0].tint.blue == tint.blue);
    TEST_CHECK(found[0].tint.alpha == tint.alpha);
}

// `defaultDocumentColorsComputer.test.ts`.
static void digits_of_monaco(void) {
    is_only("const color = '#ff0000';", (bk_tint){.red = 255, .alpha = 1000});
    is_only("const color = \"#00ff00\";", (bk_tint){.green = 255, .alpha = 1000});
    is_only("const color = '#ff0000ff';", (bk_tint){.red = 255, .alpha = 1000});
    has("const colors = ['#ff0000', '#00ff00', '#0000ff'];", 3);
    static const char *const seen[] = {"const color = ' #ff0000';", "#ff0000", "  #ff0000", "#add",
        "#add;", "#add)", "#add,", "#add }", "'#add'", "\"#add\"", "#add\nnext"};
    for (uint32_t index = 0; index < sizeof(seen) / sizeof(seen[0]); index += 1) {
        has(seen[index], 1);
    }
    static const char *const others[] = {"class MyClass {\n\t#add() {}\n}", "#add-mailbox",
        "const color = ' #add(';", "  #ffffff-suffix", "#add.call()", "#add:"};
    for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        has(others[index], 0);
    }
}

static void calls_of_monaco(void) {
    static const char *const seen[] = {"hsl(253, 100.00%, 47.10%)", "hsl(253, 100%, 47.10%)",
        "hsl(0, 83.60%, 47.80%)", "hsl(253.5, 100%, 50%)", "hsl(360.0, 50%, 50%)",
        "hsl(100.5, 50.5%, 50.5%)", "hsl(0.5, 50%, 50%)", "hsl(359.9, 100%, 50%)",
        "hsla(253.5, 100%, 50%, 0.5)", "hsla(360.0, 50.5%, 50.5%, 1)", "hsla(0.5, 50%, 50%, 0.25)",
        "hsl(253 100% 50%)", "hsl(253.5 100% 50%)", "hsla(253 100% 50% / 0.5)",
        "hsla(253.5 100% 50% / 0.5)", "hsla(253 100% 50% / 1)", "rgb(255 0 0)", "rgb(128 128 128)",
        "rgba(255 0 0 / 0.5)", "rgba(128 128 128 / 0.8)", "rgba(255 0 0 / 1)", "rgb(255, 0, 0)",
        "rgba(255, 0, 0, 0.5)"};
    for (uint32_t index = 0; index < sizeof(seen) / sizeof(seen[0]); index += 1) {
        char text[128] = "const color = ";
        test_text_add(text, sizeof(text), seen[index]);
        test_text_add(text, sizeof(text), ";");
        has(text, 1);
    }
    is_only("rgba(1 2 3 / .25)", (bk_tint){.red = 1, .green = 2, .blue = 3, .alpha = 250});
}

static void what_is_not_one(void) {
    static const char *const others[] = {"", "rgb(256, 0, 0)", "rgb(00, 0, 0)", "rgb(1,,2,3)",
        "rgb(1, 2)", "rgb(1, 2, 3, 4)", "rgba(1, 2, 3)", "rgba(1, 2, 3, 1.0)", "argb(1, 2, 3)",
        "_rgb(1, 2, 3)", "RGB(1, 2, 3)", "rgb (1, 2, 3)", "rgb(1, 2, 3", "rgb(1,\n2, 3)",
        "hsl(361, 0%, 0%)", "hsl(1, 100.5%, 0%)", "hsl(1, 0, 0)", "x#fff", "#ff", "#fffff",
        "#fffffffff", "rgb(", "h", "#"};
    for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        has(others[index], 0);
    }
    has("rgb(1,2,3)rgb(1,2,3) \xC3\xB1rgb(1,2,3)", 3);
}

static void very_long(void) {
    char text[1024] = "rgb(1,";
    (void)memset(text + 6, ' ', 200);
    text[206] = 0;
    test_text_add(text, sizeof(text), "2, 3) #fff");
    has(text, 2);
    (void)memset(text + 6, ' ', 600);
    text[606] = 0;
    test_text_add(text, sizeof(text), "2, 3) #fff");
    has(text, 1);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(digits_of_monaco),
        TEST_CASE(calls_of_monaco),
        TEST_CASE(what_is_not_one),
        TEST_CASE(very_long),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
