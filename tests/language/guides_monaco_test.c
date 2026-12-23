// The tests of Monaco about the guides of indentation: `TextModel.getLineIndentGuide` in
// `textModelWithTokens.test.ts`. The lines count from 1, as there.
#include "language/guides.h"

#include "language/folds_world.h"
#include "language/heads.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINES_MAX 32U
#define TEXT_BYTES 512U

typedef struct guides_case {
    uint32_t indent_size;
    // For each line, how many guides it has, and which ones are the lines and the level of the
    // active one when the cursor is there: `0:2-4:1`.
    const char *expected;
    const char *text;
} guides_case;

static const guides_case guides_cases[] = {
    // getLineIndentGuide one level 2.
    {2, "0:2-4:1 1:2-4:1 1:2-4:1 1:2-4:1",
        "A\n"
        "  A\n"
        "  A\n"
        "  A"},
    // getLineIndentGuide two levels.
    {2, "0:2-5:1 1:2-5:1 1:4-5:2 2:4-5:2 2:4-5:2",
        "A\n"
        "  A\n"
        "  A\n"
        "    A\n"
        "    A"},
    // getLineIndentGuide three levels.
    {2, "0:2-4:1 1:3-4:2 2:4-4:3 3:4-4:3 0:5-5:0",
        "A\n"
        "  A\n"
        "    A\n"
        "      A\n"
        "A"},
    // getLineIndentGuide decreasing indent.
    {2, "2:1-1:2 1:1-1:2 0:1-2:1",
        "    A\n"
        "  A\n"
        "A"},
    // getLineIndentGuide Java.
    {2,
        "0:2-9:1 1:3-4:2 2:3-4:2 2:3-4:2 1:3-4:2 1:2-9:1 1:8-8:2 2:8-8:2 1:8-8:2 0:2-9:1 0:12-12:1 "
        "1:12-12:1 0:12-12:1",
        "class A {\n"
        "  void foo() {\n"
        "    console.log(1);\n"
        "    console.log(2);\n"
        "  }\n"
        "\n"
        "  void bar() {\n"
        "    console.log(3);\n"
        "  }\n"
        "}\n"
        "interface B {\n"
        "  void bar();\n"
        "}"},
    // getLineIndentGuide Javadoc.
    {2, "0:2-3:1 1:2-3:1 1:2-3:1 0:5-6:1 1:5-6:1 1:5-6:1 0:5-6:1",
        "/**\n"
        " * Comment\n"
        " */\n"
        "class A {\n"
        "  void foo() {\n"
        "  }\n"
        "}"},
    // getLineIndentGuide Whitespace.
    {2, "0:2-7:1 1:2-7:1 1:4-5:2 2:4-5:2 2:4-5:2 1:4-5:2 1:2-7:1 0:2-7:1",
        "class A {\n"
        "\n"
        "  void foo() {\n"
        "    \n"
        "    return 1;\n"
        "  }\n"
        "      \n"
        "}"},
    // getLineIndentGuide Tabs.
    {4, "0:2-7:1 1:2-7:1 1:4-5:2 2:4-5:2 2:4-5:2 1:4-5:2 1:2-7:1 0:2-7:1",
        "class A {\n"
        "\t\t\n"
        "\tvoid foo() {\n"
        "\t \t//hello\n"
        "\t    return 2;\n"
        "  \t}\n"
        "      \n"
        "}"},
    // getLineIndentGuide checker.ts.
    {4,
        "0:1-1:0 0:2-2:0 0:3-3:0 0:5-16:1 1:5-16:1 1:5-16:1 1:5-16:1 1:5-16:1 1:5-16:1 1:11-15:2 "
        "2:12-13:3 3:12-13:3 3:12-13:3 2:12-13:3 2:11-15:2 1:11-15:2 0:5-16:1",
        "/// <reference path=\"binder.ts\"/>\n"
        "\n"
        "/* @internal */\n"
        "namespace ts {\n"
        "    let nextSymbolId = 1;\n"
        "    let nextNodeId = 1;\n"
        "    let nextMergeId = 1;\n"
        "    let nextFlowId = 1;\n"
        "\n"
        "    export function getNodeId(node: Node): number {\n"
        "        if (!node.id) {\n"
        "            node.id = nextNodeId;\n"
        "            nextNodeId++;\n"
        "        }\n"
        "        return node.id;\n"
        "    }\n"
        "}"},
    // issue #8425 - Missing indentation lines for first level indentation.
    {4, "1:2-3:2 2:2-3:2 2:2-3:2 1:2-3:2",
        "\tindent1\n"
        "\t\tindent2\n"
        "\t\tindent2\n"
        "\tindent1"},
    // issue #8952 - Indentation guide lines going through text on .yml file.
    {4, "0:2-5:1 1:3-5:2 2:3-5:2 2:5-5:3 3:5-5:3 0:6-6:0",
        "properties:\n"
        "    emailAddress:\n"
        "        - bla\n"
        "        - length:\n"
        "            max: 255\n"
        "getters:"},
    // issue #11892 - Indent guides look funny.
    {4, "0:2-7:1 1:3-6:2 2:4-4:3 3:4-4:3 2:6-6:3 3:6-6:3 1:2-7:1 0:2-7:1",
        "function test(base) {\n"
        "\tswitch (base) {\n"
        "\t\tcase 1:\n"
        "\t\t\treturn 1;\n"
        "\t\tcase 2:\n"
        "\t\t\treturn 2;\n"
        "\t}\n"
        "}"},
    // issue #12398 - Problem in indent guidelines.
    {4, "2:2-2:3 3:2-2:3 0:3-3:0",
        "\t\t.bla\n"
        "\t\t\tlabel(for)\n"
        "include script"},
    // tweaks - no active.
    {2, "0:1-1:0 0:2-2:0",
        "A\n"
        "A"},
    // tweaks - inside scope.
    {2, "0:2-2:1 1:2-2:1",
        "A\n"
        "  A"},
    // tweaks - scope start.
    {2, "0:2-2:1 1:2-2:1 0:2-2:1",
        "A\n"
        "  A\n"
        "A"},
    // tweaks - empty line.
    {2, "0:2-4:1 1:2-4:1 1:2-4:1 1:2-4:1 0:2-4:1",
        "A\n"
        "  A\n"
        "\n"
        "  A\n"
        "A"},
};

static void world_open(folds_world *world, const char *text) {
    const folds_world_options options = {
        .lines_max = 4096, .limit = 100, .kept_max = 4, .language = HEADS_PLAIN};
    folds_world_open(world, text, &options);
}

static void test_get_line_indent_guide(void) {
    static folds_world world;
    for (uint32_t at = 0; at < sizeof(guides_cases) / sizeof(guides_cases[0]); at += 1) {
        const guides_case *each = &guides_cases[at];
        world_open(&world, each->text);
        uint32_t lines = 1;
        for (const char *next = each->text; *next != 0; next += 1) lines += *next == '\n' ? 1 : 0;
        uint16_t levels[LINES_MAX];
        TEST_CHECK(lines <= LINES_MAX);
        TEST_CHECK(bk_guides_of_lines(&world.indents, each->indent_size, 0, lines, levels));
        char now[TEXT_BYTES] = "";
        uint32_t size = 0;
        for (uint32_t line = 0; line < lines; line += 1) {
            const bk_guides_around around = {.line = line, .last_line = lines - 1U};
            const bk_guide_active active = bk_guides_active(
                &world.indents, each->indent_size, &around);
            TEST_CHECK(active.is_complete);
            const int written = snprintf(&now[size], sizeof(now) - size, "%s%u:%u-%u:%u",
                line == 0 ? "" : " ", levels[line], active.start_line + 1U, active.end_line + 1U,
                active.level);
            TEST_CHECK(written > 0);
            TEST_CHECK((uint32_t)written < sizeof(now) - size);
            size += (uint32_t)written;
        }
        if (strcmp(now, each->expected) != 0) {
            (void)fprintf(stderr, "there is  %s\nand not  %s\n", now, each->expected);
            TEST_CHECK(false);
        }
        folds_world_close(&world);
    }
}

static void test_issue_49173(void) {
    static folds_world world;
    world_open(&world,
        "class A {\n\tpublic m1(): void {\n\t}\n\tpublic m2(): void {\n\t}\n"
        "\tpublic m3(): void {\n\t}\n\tpublic m4(): void {\n\t}\n\tpublic m5(): void {\n\t}\n}");
    const bk_guides_around around = {.line = 1, .first_line = 3, .last_line = 8};
    const bk_guide_active active = bk_guides_active(&world.indents, 4, &around);
    TEST_CHECK(active.start_line == 1);
    TEST_CHECK(active.end_line == 8);
    TEST_CHECK(active.level == 1);
    folds_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_get_line_indent_guide),
        TEST_CASE(test_issue_49173),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
