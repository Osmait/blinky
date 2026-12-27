#include "features/headings.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define USUAL "\\bMARK:\\s*(?<separator>\\-?)\\s*(?<label>.*)$"
#define BOXED "^// =+\\n^// (?<label>[^\\n]+?)\\n^// =+$"
#define EITHER "^// [-=]+\\n^// (?<label>[^\\n]+?)\\n^// [-=]+$"
#define LINE "// ==========\n"

typedef struct question {
    const char *pattern;
    const char *open;
    const char *close;
    bool is_region;
} question;

static bk_name name_of(const char *text) {
    return (bk_name){(const uint8_t *)text, text == NULL ? 0 : (uint32_t)strlen(text)};
}

// Writes each heading as `first-last name`, with the lines from 1 on, and `--` if it has a line.
static void headings_write(const bk_headings_options *options, const char *text, uint32_t work,
    char *written, uint32_t written_bytes) {
    static bk_headings headings;
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    bk_headings_open(&headings, &reader, options);
    written[0] = 0;
    bk_headings_state state = BK_HEADINGS_MORE;
    while (state != BK_HEADINGS_DONE) {
        bk_heading heading;
        state = bk_headings_next(&headings, work, &heading);
        if (state != BK_HEADINGS_FOUND) continue;
        char label[256] = "";
        const uint32_t size = heading.label.end.at - heading.label.start.at;
        TEST_CHECK(size < sizeof(label));
        if (size > 0) {
            TEST_CHECK(
                bk_reader_copy(&reader, heading.label.start, (uint8_t *)label, size) == size);
        }
        char line[400];
        const int32_t bytes = snprintf(line, sizeof(line), "%u-%u%s %s|",
            bk_reader_place(&reader, heading.range.start).of[BK_SUM_BREAKS] + 1U,
            bk_reader_place(&reader, heading.range.end).of[BK_SUM_BREAKS] + 1U,
            heading.has_line ? " --" : "", label);
        TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(line));
        test_text_add(written, written_bytes, line);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void check(const question *asked, const char *text, const char *expected) {
    workshop *shop = workshop_open();
    bk_pattern made;
    bk_headings_options options = {.room = &shop->room,
        .comment_open = name_of(asked->open),
        .comment_close = name_of(asked->close)};
    const bk_name source = name_of(asked->pattern);
    if (asked->is_region) {
        TEST_CHECK(
            bk_pattern_compile(&shop->shop, source.text, source.size, 0, &made) == BK_PATTERN_GOOD);
        options.regions = (bk_heading_pattern){
            .pattern = &made, .label = bk_pattern_group_named(&shop->shop, "label")};
    } else {
        TEST_CHECK(bk_heading_compile(&shop->shop, &shop->room, source, &made, &options.marks) ==
                   BK_PATTERN_GOOD);
    }
    static const uint32_t works[] = {1, 40, 100000};
    for (uint32_t index = 0; index < sizeof(works) / sizeof(works[0]); index += 1) {
        char written[1024];
        headings_write(&options, text, works[index], written, sizeof(written));
        if (strcmp(written, expected) != 0) (void)printf("%s\n", written);
        TEST_CHECK(strcmp(written, expected) == 0);
    }
}

// `findSectionHeaders.test.ts`, by hand because its texts are not of a model.
static void marks_in_one_line(void) {
    check(&(question){.pattern = "MARK:\\s*(?<label>.*)$"},
        "regular line\nMARK: My Section\nanother line\nMARK: Another Section\nlast line",
        "2-2 My Section|4-4 Another Section|");
    check(&(question){.pattern = "MARK:\\s*(?<separator>-?)\\s*(?<label>.*)$"},
        "regular line\nMARK: -My Section\nanother line\nMARK: - Another Section\nlast line",
        "2-2 -- My Section|4-4 -- Another Section|");
}

static void marks_in_many_lines(void) {
    check(&(question){.pattern = BOXED},
        "regular line\n" LINE "// My Section\n" LINE "code...\n" LINE "// Another Section\n" LINE
        "more code...",
        "2-4 My Section|6-8 Another Section|");
    check(&(question){.pattern = BOXED}, LINE "// Section 1\n" LINE LINE "// Section 2\n" LINE,
        "1-3 Section 1|4-6 Section 2|");
    check(&(question){.pattern = BOXED},
        LINE "// Section 1\n" LINE "some code\n" LINE "// Section 2\n" LINE "more code\n" LINE
             "// Section 3\n" LINE,
        "1-3 Section 1|5-7 Section 2|9-11 Section 3|");
    check(&(question){.pattern = EITHER},
        LINE "// Major Section\n" LINE "\n// ----------\n// Subsection\n// ----------",
        "1-3 Major Section|5-7 Subsection|");
    // The second one shares a line with the first one.
    check(&(question){.pattern = BOXED},
        LINE "// Section 1\n" LINE "// Section 2\n" LINE LINE "// Section 3\n" LINE,
        "1-3 Section 1|6-8 Section 3|");
    check(&(question){.pattern = EITHER},
        LINE "// Major Section 1\n" LINE "// --------\n// Subsection 1.1\n// --------\n" LINE
             "// Major Section 2\n" LINE,
        "1-3 Major Section 1|4-6 Subsection 1.1|7-9 Major Section 2|");
}

// The lines are looked at 100 at a time, and here one heading ends where they do.
static void marks_over_the_end_of_some_lines(void) {
    static char text[8192];
    text[0] = 0;
    for (uint32_t line = 0; line < 97U; line += 1) test_text_add(text, sizeof(text), "line\n");
    test_text_add(text, sizeof(text), LINE "// Section 1\n" LINE LINE "// Section 2\n" LINE);
    for (uint32_t line = 0; line < 47U; line += 1) test_text_add(text, sizeof(text), "line\n");
    check(&(question){.pattern = BOXED}, text, "98-100 Section 1|101-103 Section 2|");
}

static void the_end_of_a_comment_is_not_in_the_name(void) {
    static const char text[] = "<!-- MARK: Html Section -->\n/* MARK: - C Section */\n"
                               "<!-- MARK: Spaced Section   -->   \n<!-- MARK: -->\n"
                               "<!-- MARK: - -->\n// MARK: Line Comment Section */ trailing\n"
                               "// MARK: Regex /foo.*/\n"
                               "/* closed */ // MARK: After Closed Comment */";
    check(&(question){.pattern = USUAL, .open = "<!--", .close = "-->"}, text,
        "1-1 Html Section|2-2 -- C Section */|3-3 Spaced Section|5-5 -- |"
        "6-6 Line Comment Section */ trailing|7-7 Regex /foo.*/|8-8 After Closed Comment */|");
    check(&(question){.pattern = USUAL, .open = "/*", .close = "*/"}, text,
        "1-1 Html Section -->|2-2 -- C Section|3-3 Spaced Section   -->   |4-4 -- ->|5-5 -- -->|"
        "6-6 Line Comment Section */ trailing|7-7 Regex /foo.*/|8-8 After Closed Comment */|");
    check(&(question){.pattern = USUAL}, "<!-- MARK: Html Section -->", "1-1 Html Section -->|");
    check(&(question){.pattern = USUAL, .open = "\"\"\"", .close = "\"\"\""},
        "\"\"\" MARK: Doc Section \"\"\"\n\"\"\"closed\"\"\" # MARK: Quote \"\"\"",
        "1-1 Doc Section|2-2 Quote \"\"\"|");
}

static void the_groups_say_where_the_comment_is(void) {
    const char *const both = "<!-- MARK: Section -->\n<!-- MARK: - -> -->";
    check(&(question){.pattern = "\\bMARK:\\s*(?<separator>[- ]*)\\s*(?<label>.*)$",
              .open = "<!--",
              .close = "-->"},
        "<!-- MARK: - -->\n<!-- MARK: -->", "1-1 -- |");
    check(&(question){.pattern = "^<!--\\s*MARK:\\s*(?<label>.*)$", .open = "<!--", .close = "-->"},
        both, "1-1 Section|2-2 - ->|");
    check(&(question){.pattern = "\\bMARK:\\s*(?<separator>-?)\\s*(?<label>.*?)\\s*-->$",
              .open = "<!--",
              .close = "-->"},
        both, "1-1 Section|2-2 -- ->|");
    check(&(question){.pattern = "\\bMARK:\\s*(?<label>\\w+ \\w+)", .open = "<!--", .close = "-->"},
        "<!-- MARK: Html Section -->", "1-1 Html Section|");
}

// What is not a heading does not hide the next one, and what is a comment is known after it (#609).
static void after_marks_without_a_name(void) {
    check(&(question){.pattern = "x(?<label>y?)", .open = "/*", .close = "*/"}, "xxxxy xy\nxx\nxxy",
        "1-1 y|3-3 y|");
    check(&(question){.pattern = "(?<label>\\*/|k)", .open = "/*", .close = "*/"}, "/**//**/k",
        "1-1 k|");
    // A mark ends in the middle of what opens the comment.
    check(&(question){.pattern = "/|(?<label>n+\\*/)", .open = "/*", .close = "*/"}, "/* n*/",
        "1-1 n|");
    check(&(question){.pattern = "/|(?<label>n+\\*/)", .open = "/*", .close = "*/"},
        "/* */ n*/\n/* */ /* n*/", "1-1 n*/|2-2 n|");
}

static void regions_have_a_name(void) {
    check(&(question){.pattern = "^\\s*<!--\\s*#?region\\b\\s*(?<label>.*?)\\s*-->",
              .is_region = true},
        "<!-- #region Html Section -->\n<!-- #region -->\n  <!--#region Indented-->",
        "1-1 Html Section|3-3 Indented|");
    check(&(question){.pattern = "^\\s*\\/\\*\\s*#region\\b\\s*(?<label>.*?)\\s*\\*\\/",
              .is_region = true},
        "/* #region Css Section */\n/* #region */", "1-1 Css Section|");
    check(&(question){.pattern = "^\\s*//\\s*#?region\\b", .is_region = true},
        "// #region Ts Section\n// #region\n// #region - Below a line -\n//region --",
        "1-1 Ts Section|3-3 --  Below a line |4-4 -- |");
}

static void a_pattern_that_would_be_everywhere_is_none(void) {
    static const char *const sources[] = {"", "   ", "\t\n", "a*", "^", "(?<label>)", "$", "("};
    for (uint32_t index = 0; index < sizeof(sources) / sizeof(sources[0]); index += 1) {
        workshop *shop = workshop_open();
        bk_pattern made;
        bk_heading_pattern marks;
        TEST_CHECK(bk_heading_compile(&shop->shop, &shop->room, name_of(sources[index]), &made,
                       &marks) == BK_PATTERN_WRONG);
    }
}

static void without_patterns_there_is_nothing(void) {
    workshop *shop = workshop_open();
    const bk_headings_options options = {.room = &shop->room};
    char written[8];
    headings_write(&options, "// MARK: One\n// #region Two", 1, written, sizeof(written));
    TEST_CHECK(written[0] == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(marks_in_one_line),
        TEST_CASE(marks_in_many_lines),
        TEST_CASE(marks_over_the_end_of_some_lines),
        TEST_CASE(the_end_of_a_comment_is_not_in_the_name),
        TEST_CASE(the_groups_say_where_the_comment_is),
        TEST_CASE(after_marks_without_a_name),
        TEST_CASE(regions_have_a_name),
        TEST_CASE(a_pattern_that_would_be_everywhere_is_none),
        TEST_CASE(without_patterns_there_is_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
