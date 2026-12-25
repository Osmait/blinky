// The tests of Monaco about folds: `indentRangeProvider.test.ts`, `indentFold.test.ts`,
// `syntaxFold.test.ts`, `foldingRanges.test.ts`, `foldingModel.test.ts` and
// `hiddenRangeModel.test.ts`. The lines count from 1, as there, and a region is `#region` and not
// `//#region`, because that is what the languages here have.
#include "base/arena.h"
#include "base/result.h"
#include "language/fold_commands.h"
#include "language/fold_given.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/folds_world.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_BYTES 4096U

static folds_world world;

static void model_open(uint32_t language, const char *text, uint32_t limit, bool uses_given) {
    const folds_world_options options = {.lines_max = 4096,
        .limit = limit,
        .kept_max = 40,
        .language = language,
        .uses_given = uses_given};
    folds_world_open(&world, text, &options);
    if (!uses_given) folds_world_settle(&world);
}

static void text_check(const char *now, const char *expected) {
    if (strcmp(now, expected) == 0) return;
    (void)fprintf(stderr, "there is  %s\nand not  %s\n", now, expected);
    TEST_CHECK(false);
}

typedef struct wants {
    bool parents;
    bool only_folded;
} wants;

// As `1-10 3-5<1+`: with the first line of the one around it, and whether it is folded.
static void list_write(const bk_fold_list *list, wants what, char *to) {
    uint32_t size = 0;
    to[0] = 0;
    for (uint32_t index = 0; index < list->count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(list, index);
        if (what.only_folded && !fold.is_collapsed) continue;
        const uint32_t parent = bk_fold_list_parent(list, index);
        char around[16] = "";
        if (what.parents && parent != BK_FOLD_NONE) {
            (void)snprintf(around, sizeof(around), "<%u", list->starts[parent] + 1U);
        }
        const int written = snprintf(&to[size], TEXT_BYTES - size, "%s%u-%u%s%s",
            size == 0 ? "" : " ", fold.start_line + 1U, fold.end_line + 1U, around,
            !what.only_folded && fold.is_collapsed ? "+" : "");
        TEST_CHECK(written > 0);
        TEST_CHECK((uint32_t)written < TEXT_BYTES - size);
        size += (uint32_t)written;
    }
}

static void ranges_check(const char *expected) {
    char now[TEXT_BYTES];
    list_write(&world.folds.shown, (wants){.parents = false}, now);
    text_check(now, expected);
}

static void folded_check(const char *expected) {
    char now[TEXT_BYTES];
    list_write(&world.folds.shown, (wants){.only_folded = true}, now);
    text_check(now, expected);
}

// `indentRangeProvider.test.ts` ------------------------------------------------------------------

typedef struct ranges_case {
    uint32_t language;
    const char *expected;
    const char *text;
} ranges_case;

static const ranges_case ranges_cases[] = {
    // Fold one level.
    {HEADS_WORDS, "1-4",
        "A\n"
        "  A\n"
        "  A\n"
        "  A"},
    {HEADS_PLAIN, "1-4",
        "A\n"
        "  A\n"
        "  A\n"
        "  A"},
    // Fold two levels.
    {HEADS_WORDS, "1-5 3-5<1",
        "A\n"
        "  A\n"
        "  A\n"
        "    A\n"
        "    A"},
    {HEADS_PLAIN, "1-5 3-5<1",
        "A\n"
        "  A\n"
        "  A\n"
        "    A\n"
        "    A"},
    // Fold three levels.
    {HEADS_WORDS, "1-4 2-4<1 3-4<2",
        "A\n"
        "  A\n"
        "    A\n"
        "      A\n"
        "A"},
    {HEADS_PLAIN, "1-4 2-4<1 3-4<2",
        "A\n"
        "  A\n"
        "    A\n"
        "      A\n"
        "A"},
    // Fold decreasing indent.
    {HEADS_WORDS, "",
        "    A\n"
        "  A\n"
        "A"},
    {HEADS_PLAIN, "",
        "    A\n"
        "  A\n"
        "A"},
    // Fold Java.
    {HEADS_PLAIN, "1-9 2-4<1 7-8<1 11-12",
        "class A {\n"
        "  void foo() {\n"
        "    console.log();\n"
        "    console.log();\n"
        "  }\n"
        "\n"
        "  void bar() {\n"
        "    console.log();\n"
        "  }\n"
        "}\n"
        "interface B {\n"
        "  void bar();\n"
        "}"},
    // Fold Javadoc.
    {HEADS_PLAIN, "1-3 4-6",
        "/**\n"
        " * Comment\n"
        " */\n"
        "class A {\n"
        "  void foo() {\n"
        "  }\n"
        "}"},
    // Fold Whitespace Java.
    {HEADS_PLAIN, "1-7 3-5<1",
        "class A {\n"
        "\n"
        "  void foo() {\n"
        "     \n"
        "     return 0;\n"
        "  }\n"
        "      \n"
        "}"},
    // Fold Whitespace Python.
    {HEADS_WORDS, "1-5 4-5<1",
        "def a:\n"
        "  pass\n"
        "   \n"
        "  def b:\n"
        "    pass\n"
        "  \n"
        "      \n"
        "def c: # since there was a deintent here"},
    // Fold Tabs.
    {HEADS_PLAIN, "1-7 3-5<1",
        "class A {\n"
        "\t\t\n"
        "\tvoid foo() {\n"
        "\t \t//hello\n"
        "\t    return 0;\n"
        "  \t}\n"
        "      \n"
        "}"},
    // Inside region, indented.
    {HEADS_CSHARP, "1-7 2-7<1 3-5<2",
        "class A {\n"
        "  #region\n"
        "  void foo() {\n"
        "     \n"
        "     return 0;\n"
        "  }\n"
        "  #endregion\n"
        "}"},
    // Inside region, not indented.
    {HEADS_CSHARP, "2-7 3-6<2",
        "var x;\n"
        "#region\n"
        "void foo() {\n"
        "     \n"
        "     return 0;\n"
        "  }\n"
        "#endregion\n"
        ""},
    // Empty Regions.
    {HEADS_CSHARP, "2-3 4-6",
        "var x;\n"
        "#region\n"
        "#endregion\n"
        "#region\n"
        "\n"
        "#endregion\n"
        "var y;"},
    // Nested Regions.
    {HEADS_CSHARP, "2-6 3-5<2",
        "var x;\n"
        "#region\n"
        "#region\n"
        "\n"
        "#endregion\n"
        "#endregion\n"
        "var y;"},
    // Nested Regions 2.
    {HEADS_CSHARP, "1-8 2-8<1 4-6<2",
        "class A {\n"
        "  #region\n"
        "\n"
        "  #region\n"
        "\n"
        "  #endregion\n"
        "  // comment\n"
        "  #endregion\n"
        "}"},
    // Incomplete Regions.
    {HEADS_CSHARP, "2-3",
        "class A {\n"
        "#region\n"
        "  // comment\n"
        "}"},
    // Incomplete Regions 2.
    {HEADS_CSHARP, "3-7 4-6<3",
        "\n"
        "#region\n"
        "#region\n"
        "#region\n"
        "  // comment\n"
        "#endregion\n"
        "#endregion\n"
        " // hello"},
    // Indented region before.
    {HEADS_CSHARP, "1-3 4-6",
        "if (x)\n"
        "  return;\n"
        "\n"
        "#region\n"
        "  // comment\n"
        "#endregion"},
    // Indented region before 2.
    {HEADS_CSHARP, "1-6 2-6<1 4-6<2",
        "if (x)\n"
        "  log();\n"
        "\n"
        "    #region\n"
        "      // comment\n"
        "    #endregion"},
    // Indented region in-between.
    {HEADS_CSHARP, "1-6 3-5<1",
        "#region\n"
        "  // comment\n"
        "  if (x)\n"
        "    return;\n"
        "\n"
        "#endregion"},
    // Indented region after.
    {HEADS_CSHARP, "1-4 5-6",
        "#region\n"
        "  // comment\n"
        "\n"
        "#endregion\n"
        "  if (x)\n"
        "    return;"},
    // With off-side.
    {HEADS_PYTHON, "1-4",
        "#region\n"
        "  \n"
        "\n"
        "#endregion\n"
        ""},
    // Nested with off-side.
    {HEADS_PYTHON, "1-7 3-5<1",
        "#region\n"
        "  \n"
        "#region\n"
        "\n"
        "#endregion\n"
        "\n"
        "#endregion\n"
        ""},
    // Issue 35981.
    {HEADS_CSHARP, "1-4 2-4<1 7-8",
        "function thisFoldsToEndOfPage() {\n"
        "  const variable = []\n"
        "    // #region\n"
        "    .reduce((a, b) => a,[]);\n"
        "}\n"
        "\n"
        "function thisFoldsProperly() {\n"
        "  const foo = \"bar\"\n"
        "}"},
    // Misspelled Markers.
    {HEADS_PYTHON, "",
        "#Region\n"
        "#endregion\n"
        "#regionsandmore\n"
        "#endregion\n"
        "#region\n"
        "#end region\n"
        "#region\n"
        "#endregionff"},
    // Issue 79359.
    {HEADS_PYTHON, "1-9 3-4<1 6-7<1",
        "#region\n"
        "\n"
        "class A\n"
        "  foo\n"
        "\n"
        "class A\n"
        "  foo\n"
        "\n"
        "#endregion"},
    // Markers with stateful flags. A pattern has no state here.
    {HEADS_CSHARP, "1-3",
        "#region\n"
        "content\n"
        "#endregion"},
};

static void test_the_ranges_of_the_indentation(void) {
    for (uint32_t at = 0; at < sizeof(ranges_cases) / sizeof(ranges_cases[0]); at += 1) {
        const ranges_case *each = &ranges_cases[at];
        model_open(each->language, each->text, 100, false);
        char now[TEXT_BYTES];
        list_write(&world.folds.shown, (wants){.parents = true}, now);
        text_check(now, each->expected);
        folds_world_close(&world);
    }
}

// `indentFold.test.ts` and `syntaxFold.test.ts` --------------------------------------------------

#define LIMITS 10U

static void test_the_limit_of_the_indentation(void) {
    static const struct {
        uint32_t limit;
        const char *expected;
    } cases[LIMITS] = {
        {1000, "1-14 3-11 4-5 6-11 8-9 10-11 12-14 13-14 15-16"},
        {9, "1-14 3-11 4-5 6-11 8-9 10-11 12-14 13-14 15-16"},
        {8, "1-14 3-11 4-5 6-11 8-9 10-11 12-14 15-16"},
        {7, "1-14 3-11 4-5 6-11 8-9 12-14 15-16"},
        {6, "1-14 3-11 4-5 6-11 12-14 15-16"},
        {5, "1-14 3-11 4-5 12-14 15-16"},
        {4, "1-14 3-11 12-14 15-16"},
        {3, "1-14 3-11 15-16"},
        {2, "1-14 15-16"},
        {1, "1-14"},
    };
    for (uint32_t at = 0; at < LIMITS; at += 1) {
        model_open(HEADS_WORDS,
            "A\n  A\n  A\n    A\n      A\n    A\n      A\n      A\n         A\n      A\n"
            "         A\n  A\n              A\n                 A\nA\n  A",
            cases[at].limit, false);
        ranges_check(cases[at].expected);
        TEST_CHECK(world.folds.found_count == 9);
        folds_world_close(&world);
    }
}

static void test_the_limit_of_the_ranges_of_the_app(void) {
    static const char *const expected[] = {"1-20", "1-20 22-23", "1-20 3-19 22-23",
        "1-20 3-19 4-5 22-23", "1-20 3-19 4-5 7-18 22-23", "1-20 3-19 4-5 7-18 9-10 22-23",
        "1-20 3-19 4-5 7-18 9-10 12-17 22-23", "1-20 3-19 4-5 7-18 9-10 12-17 13-16 22-23",
        "1-20 3-19 4-5 7-18 9-10 12-17 13-16 14-15 22-23"};
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[TEXT_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_fold_list list = bk_fold_list_create(&arena, 20);
    for (uint32_t limit = 1; limit <= 10; limit += 1) {
        bk_fold_given ranges[] = {{.start_line = 0, .end_line = 19},
            {.start_line = 2, .end_line = 18}, {.start_line = 3, .end_line = 4},
            {.start_line = 6, .end_line = 17}, {.start_line = 8, .end_line = 9},
            {.start_line = 11, .end_line = 16}, {.start_line = 12, .end_line = 15},
            {.start_line = 13, .end_line = 14}, {.start_line = 21, .end_line = 22}};
        TEST_CHECK(bk_fold_given_take(ranges, 9, 24, limit, &list) == 9);
        char now[TEXT_BYTES];
        list_write(&list, (wants){.parents = false}, now);
        text_check(now, expected[(limit < 9 ? limit : 9U) - 1U]);
    }
}

// `foldingRanges.test.ts` ------------------------------------------------------------------------

static void test_the_most_ranges_of_a_list(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 20U];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_fold_list list = bk_fold_list_create(&arena, BK_FOLDS_MAX);
    for (uint32_t at = 0; at < BK_FOLDS_MAX; at += 1) {
        const bk_fold_range fold = {.start_line = 2U * at, .end_line = (2U * at) + 1U};
        bk_fold_list_add(&list, &fold);
    }
    TEST_CHECK(bk_fold_list_nest(&list));
    TEST_CHECK(list.count == BK_FOLDS_MAX);
}

// `find_range`, and `getRegionAtLine` of the model.
static void find_check(uint32_t line, const char *expected) {
    char now[TEXT_BYTES] = "";
    uint32_t size = 0;
    const bk_fold_list *shown = &world.folds.shown;
    uint32_t index = bk_fold_list_find(shown, line - 1U);
    while (index != BK_FOLD_NONE) {
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        const int written = snprintf(&now[size], sizeof(now) - size, "%s%u-%u",
            size == 0 ? "" : " ", fold.start_line + 1U, fold.end_line + 1U);
        TEST_CHECK(written > 0);
        size += (uint32_t)written;
        index = bk_fold_list_parent(shown, index);
    }
    text_check(now, expected);
}

#define CLASS_TEXT                                                                                 \
    "#region\n#endregion\nclass A {\n  void foo() {\n    if (true) {\n        return;\n    }\n\n"  \
    "    if (true) {\n      return;\n    }\n  }\n}"
#define CLASS_RANGES "1-2 3-12 4-11 5-6 9-10"

static void test_find_range(void) {
    model_open(HEADS_CSHARP, CLASS_TEXT, 100, false);
    ranges_check(CLASS_RANGES);
    static const char *const expected[] = {"1-2", "1-2", "3-12", "4-11 3-12", "5-6 4-11 3-12",
        "5-6 4-11 3-12", "4-11 3-12", "4-11 3-12", "9-10 4-11 3-12", "9-10 4-11 3-12", "4-11 3-12",
        "3-12", ""};
    for (uint32_t line = 1; line <= 13; line += 1) find_check(line, expected[line - 1U]);
    folds_world_close(&world);
}

static void test_set_collapsed(void) {
#define REGIONS 500U
    static char text[REGIONS * 20U];
    static bk_fold_saved saved[REGIONS];
    text[0] = 0;
    uint32_t size = 0;
    for (uint32_t at = 0; at < 2U * REGIONS; at += 1) {
        const char *line = at < REGIONS ? "#region\n" : "#endregion\n";
        const uint32_t bytes = (uint32_t)strlen(line);
        memcpy(&text[size], line, bytes);
        size += bytes;
    }
    text[size - 1U] = 0;
    model_open(HEADS_CSHARP, text, REGIONS, false);
    TEST_CHECK(world.folds.shown.count == REGIONS);
    uint32_t count = 0;
    for (uint32_t at = 0; at < REGIONS; at += 3) {
        saved[count] = (bk_fold_saved){
            .start_line = at, .end_line = (2U * REGIONS) - 1U - at, .is_collapsed = true};
        count += 1;
    }
    TEST_CHECK(bk_folds_restore(&world.folds, saved, count, false) == BK_OK);
    TEST_CHECK(world.folds.shown.count == REGIONS);
    for (uint32_t at = 0; at < REGIONS; at += 1) {
        const bk_fold_range fold = bk_fold_list_at(&world.folds.shown, at);
        TEST_CHECK(fold.is_collapsed == (at % 3U == 0));
        TEST_CHECK(fold.source == BK_FOLD_FOUND);
    }
    folds_world_close(&world);
#undef REGIONS
}

// The names of the ranges of Monaco are the kinds from `BK_FOLD_OWN` on.
typedef struct merge_range {
    uint32_t start;
    uint32_t end;
    char name;
    bool is_collapsed;
    bk_fold_source source;
} merge_range;

typedef struct merge_case {
    merge_range found[8];
    merge_range kept[8];
    merge_range merged[10];
} merge_case;

static uint32_t kind_of(char name) {
    return name == 0 ? BK_FOLD_PLAIN : BK_FOLD_OWN + (uint32_t)(name - 'A');
}

// Not with `bk_fold_list_add`, which wants them in order.
static void merge_fill(bk_fold_list *list, const merge_range *ranges) {
    static const uint8_t flags[] = {0, BK_FOLD_IS_MADE, BK_FOLD_IS_RECOVERED};
    list->count = 0;
    for (const merge_range *each = ranges; each->start > 0; each += 1) {
        list->starts[list->count] = each->start - 1U;
        list->ends[list->count] = each->end - 1U;
        list->kinds[list->count] = (uint8_t)kind_of(each->name);
        list->flags[list->count] = flags[each->source];
        if (each->is_collapsed) list->flags[list->count] |= BK_FOLD_IS_COLLAPSED;
        list->count += 1;
    }
}

// The range that starts in the line 0 cannot be written here, and it is not in the first case.
static const merge_case merge_cases[] = {
    // sanitizeAndMerge1. What is kept is not in order, and Monaco loses the one of 18 to 80. Here
    // nobody loses a fold for that: docs/DIVERGENCES.md.
    {.found = {{1, 100, 'A', false, BK_FOLD_FOUND}, {1, 100, 'Z', false, BK_FOLD_FOUND},
         {10, 10, 0, false, BK_FOLD_FOUND}, {20, 80, 'C', false, BK_FOLD_FOUND},
         {22, 80, 'D', true, BK_FOLD_FOUND}, {90, 101, 0, false, BK_FOLD_FOUND}},
        .kept = {{20, 80, 0, true, BK_FOLD_FOUND}, {18, 80, 0, true, BK_FOLD_FOUND},
            {21, 81, 'Z', true, BK_FOLD_FOUND}, {22, 80, 'E', true, BK_FOLD_FOUND}},
        .merged = {{1, 100, 'A', false, BK_FOLD_FOUND}, {18, 80, 0, true, BK_FOLD_RECOVERED},
            {20, 80, 'C', true, BK_FOLD_FOUND}, {22, 80, 'D', true, BK_FOLD_FOUND}}},
    // sanitizeAndMerge2.
    {.found = {{1, 100, 'A', false, BK_FOLD_FOUND}, {2, 100, 'B', false, BK_FOLD_FOUND},
         {3, 19, 'C', false, BK_FOLD_FOUND}, {20, 71, 'D', false, BK_FOLD_FOUND},
         {21, 29, 'E', false, BK_FOLD_FOUND}, {81, 91, 'F', false, BK_FOLD_FOUND}},
        .kept = {{30, 39, 'G', true, BK_FOLD_FOUND}, {40, 49, 'H', true, BK_FOLD_MADE},
            {50, 100, 'I', true, BK_FOLD_MADE}, {80, 90, 'J', true, BK_FOLD_MADE},
            {92, 100, 'K', true, BK_FOLD_MADE}},
        .merged = {{1, 100, 'A', false, BK_FOLD_FOUND}, {2, 100, 'B', false, BK_FOLD_FOUND},
            {3, 19, 'C', false, BK_FOLD_FOUND}, {21, 29, 'E', false, BK_FOLD_FOUND},
            {30, 39, 'G', true, BK_FOLD_RECOVERED}, {40, 49, 'H', true, BK_FOLD_MADE},
            {50, 100, 'I', true, BK_FOLD_MADE}, {80, 90, 'J', true, BK_FOLD_MADE},
            {92, 100, 'K', true, BK_FOLD_MADE}}},
    // sanitizeAndMerge3.
    {.found = {{1, 100, 'A', false, BK_FOLD_FOUND}, {10, 29, 'B', false, BK_FOLD_FOUND},
         {35, 39, 'C', true, BK_FOLD_RECOVERED}},
        .kept = {{10, 29, 'D', true, BK_FOLD_RECOVERED}, {20, 28, 'E', true, BK_FOLD_FOUND},
            {30, 39, 'F', true, BK_FOLD_RECOVERED}},
        .merged = {{1, 100, 'A', false, BK_FOLD_FOUND}, {10, 29, 'B', true, BK_FOLD_FOUND},
            {20, 28, 'E', true, BK_FOLD_RECOVERED}, {30, 39, 'F', true, BK_FOLD_RECOVERED},
            {35, 39, 'C', true, BK_FOLD_RECOVERED}}},
    // sanitizeAndMerge4.
    {.found = {{1, 100, 'A', false, BK_FOLD_FOUND}},
        .kept = {{20, 28, 'B', true, BK_FOLD_FOUND}, {30, 38, 'C', true, BK_FOLD_FOUND}},
        .merged = {{1, 100, 'A', false, BK_FOLD_FOUND}, {20, 28, 'B', true, BK_FOLD_RECOVERED},
            {30, 38, 'C', true, BK_FOLD_RECOVERED}}},
};

static void test_sanitize_and_merge(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[TEXT_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_fold_list found = bk_fold_list_create(&arena, 20);
    bk_fold_list kept = bk_fold_list_create(&arena, 20);
    bk_fold_list merged = bk_fold_list_create(&arena, 20);
    for (uint32_t at = 0; at < sizeof(merge_cases) / sizeof(merge_cases[0]); at += 1) {
        const merge_case *each = &merge_cases[at];
        merge_fill(&found, each->found);
        merge_fill(&kept, each->kept);
        const bk_fold_merge merge = {.found = &found, .kept = &kept, .lines = 100};
        TEST_CHECK(bk_fold_list_merge(&merge, &merged) == 0);
        uint32_t count = 0;
        for (; each->merged[count].start > 0; count += 1) {
            const merge_range *expected = &each->merged[count];
            TEST_CHECK(count < merged.count);
            const bk_fold_range fold = bk_fold_list_at(&merged, count);
            TEST_CHECK(fold.start_line == expected->start - 1U);
            TEST_CHECK(fold.end_line == expected->end - 1U);
            TEST_CHECK(fold.kind == kind_of(expected->name));
            TEST_CHECK(fold.is_collapsed == expected->is_collapsed);
            TEST_CHECK(fold.source == expected->source);
        }
        TEST_CHECK(merged.count == count);
    }
}

// `foldingModel.test.ts` -------------------------------------------------------------------------

typedef struct lines_of {
    uint32_t count;
    uint32_t of[4]; // From 1 on.
} lines_of;

#define LINES(...)                                                                                 \
    (lines_of) {                                                                                   \
        .count = sizeof((uint32_t[]){__VA_ARGS__}) / sizeof(uint32_t), .of = {__VA_ARGS__}         \
    }
#define NO_LINES ((lines_of){.count = 0})

static bk_fold_lines lines_take(lines_of lines) {
    static uint32_t of[4];
    for (uint32_t at = 0; at < lines.count; at += 1) of[at] = lines.of[at] - 1U;
    return (bk_fold_lines){.of = of, .count = lines.count};
}

static void toggle(lines_of lines) {
    const bk_fold_lines taken = lines_take(lines);
    TEST_CHECK(bk_folds_toggle(&world.folds, 1, &taken));
}

static void set_down(bool collapses, uint32_t levels, lines_of lines) {
    const bk_fold_lines taken = lines_take(lines);
    (void)bk_folds_set_down(&world.folds, collapses, levels, &taken);
}

static void set_up(bool collapses, uint32_t levels, lines_of lines) {
    const bk_fold_lines taken = lines_take(lines);
    (void)bk_folds_set_up(&world.folds, collapses, levels, &taken);
}

static void fold_level(uint32_t level, lines_of lines) {
    const bk_fold_lines taken = lines_take(lines);
    (void)bk_folds_fold_level(&world.folds, level, &taken);
}

static void set_rest(bool collapses, lines_of lines) {
    const bk_fold_lines taken = lines_take(lines);
    (void)bk_folds_set_rest(&world.folds, collapses, &taken);
}

static void find_again(void) {
    // `update` with the same ranges.
    bk_folds_forget_given(&world.folds);
    folds_world_settle(&world);
}

#define COMMENT_TEXT "/**\n * Comment\n */\nclass A {\n  void foo() {\n    // comment {\n  }\n}"

static void test_get_region_at_line(void) {
    model_open(HEADS_PLAIN, COMMENT_TEXT, 100, false);
    ranges_check("1-3 4-7 5-6");
    static const char *const expected[] = {
        "1-3", "1-3", "1-3", "4-7", "5-6 4-7", "5-6 4-7", "4-7", ""};
    for (uint32_t line = 1; line <= 8; line += 1) find_check(line, expected[line - 1U]);
    folds_world_close(&world);
}

static void test_collapse(void) {
    model_open(HEADS_PLAIN, COMMENT_TEXT, 100, false);
    toggle(LINES(1));
    find_again();
    ranges_check("1-3+ 4-7 5-6");
    toggle(LINES(5));
    find_again();
    ranges_check("1-3+ 4-7 5-6+");
    toggle(LINES(7));
    find_again();
    ranges_check("1-3+ 4-7+ 5-6+");
    folds_world_close(&world);
}

static void test_update(void) {
    model_open(HEADS_PLAIN, COMMENT_TEXT, 100, false);
    toggle(LINES(2, 5));
    app_edit(world.document, 19, 19, "//hello\n");
    folds_world_settle(&world);
    ranges_check("1-3+ 5-8 6-7+");
    folds_world_close(&world);
}

static void test_delete(void) {
    const char *text =
        "function foo() {\n  switch (x) {\n    case 1:\n      //hello1\n      break;\n"
        "    case 2:\n      //hello2\n      break;\n    case 3:\n      //hello3\n"
        "      break;\n  }\n}";
    model_open(HEADS_PLAIN, text, 100, false);
    ranges_check("1-12 2-11 3-5 6-8 9-11");
    toggle(LINES(6));
    const char *start = strstr(text, ":\n      //hello2");
    const char *end = strstr(text, "    case 3");
    TEST_CHECK(start != NULL);
    TEST_CHECK(end != NULL);
    app_edit(world.document, (uint32_t)(start - text), (uint32_t)(end - text), "");
    const bk_indents_rules rules = heads_rules(HEADS_WORDS, 4);
    bk_indents_rules_set(&world.indents, &rules);
    const uint32_t line = 6;
    const bk_fold_lines cursor = {.of = &line, .count = 1};
    for (uint32_t step = 0; bk_folds_step(&world.folds, &cursor) != BK_FOLDS_DONE; step += 1) {
        TEST_CHECK(step < 10);
    }
    ranges_check("1-9 2-8 3-5 6-8");
    folds_world_close(&world);
}

// Here nobody asks for the ranges inside of another one, but the commands go over them.
static void test_get_regions_inside(void) {
    model_open(HEADS_PLAIN, COMMENT_TEXT, 100, false);
    static const struct {
        uint32_t line;
        const char *folded;
    } cases[] = {{1, "1-3"}, {4, "4-7 5-6"}, {5, "5-6"}};
    for (uint32_t at = 0; at < 3; at += 1) {
        set_down(true, BK_FOLD_LEVELS_ALL, LINES(cases[at].line));
        folded_check(cases[at].folded);
        set_down(false, BK_FOLD_LEVELS_ALL, NO_LINES);
    }
    set_down(true, BK_FOLD_LEVELS_ALL, NO_LINES);
    folded_check("1-3 4-7 5-6");
    folds_world_close(&world);
}

static void test_get_regions_inside_with_level(void) {
    model_open(HEADS_CSHARP,
        "#region\n#endregion\nclass A {\n  void foo() {\n    if (true) {\n        return;\n    }\n"
        "    if (true) {\n      return;\n    }\n  }\n}",
        100, false);
    ranges_check("1-2 3-11 4-10 5-6 8-9");
    static const char *const of_level[] = {"1-2 3-11", "4-10", "5-6 8-9"};
    for (uint32_t level = 1; level <= 3; level += 1) {
        fold_level(level, NO_LINES);
        folded_check(of_level[level - 1U]);
        set_down(false, BK_FOLD_LEVELS_ALL, NO_LINES);
    }
    static const struct {
        uint32_t line;
        uint32_t levels;
        const char *folded; // With the one of the line.
    } cases[] = {
        {3, 2, "3-11 4-10"}, {3, 3, "3-11 4-10 5-6 8-9"}, {4, 2, "4-10 5-6 8-9"}, {1, 2, "1-2"}};
    for (uint32_t at = 0; at < 4; at += 1) {
        set_down(true, cases[at].levels, LINES(cases[at].line));
        folded_check(cases[at].folded);
        set_down(false, BK_FOLD_LEVELS_ALL, NO_LINES);
    }
    // The ones that hide the line 9 open for it.
    set_down(true, BK_FOLD_LEVELS_ALL, NO_LINES);
    const bk_fold_lines line = lines_take(LINES(9));
    TEST_CHECK(bk_folds_reveal(&world.folds, &line));
    folded_check("1-2 5-6");
    folds_world_close(&world);
}

static void test_get_region_at_line_2(void) {
    model_open(HEADS_CSHARP,
        "#region\nclass A {\n  void foo() {\n    if (true) {\n      //hello\n    }\n\n  }\n}\n"
        "#endregion\n",
        100, false);
    ranges_check("1-10 2-8 3-7 4-5");
    static const char *const expected[] = {"1-10", "2-8 1-10", "3-7 2-8 1-10", "4-5 3-7 2-8 1-10",
        "4-5 3-7 2-8 1-10", "3-7 2-8 1-10", "3-7 2-8 1-10", "2-8 1-10", "1-10", "1-10", ""};
    for (uint32_t line = 1; line <= 11; line += 1) find_check(line, expected[line - 1U]);
    folds_world_close(&world);
}

static void test_set_collapse_state_recursively(void) {
    model_open(HEADS_CSHARP, CLASS_TEXT, 100, false);
    set_down(true, BK_FOLD_LEVELS_ALL, LINES(4));
    folded_check("4-11 5-6 9-10");
    set_down(false, BK_FOLD_LEVELS_ALL, LINES(8));
    folded_check("");
    set_down(true, BK_FOLD_LEVELS_ALL, LINES(12));
    folded_check("3-12 4-11 5-6 9-10");
    set_down(false, BK_FOLD_LEVELS_ALL, LINES(7));
    folded_check("3-12");
    set_down(false, BK_FOLD_LEVELS_ALL, NO_LINES);
    folded_check("");
    set_down(true, BK_FOLD_LEVELS_ALL, NO_LINES);
    folded_check(CLASS_RANGES);
    folds_world_close(&world);
}

// No action of Monaco opens the ones of a level, so here they open one by one.
static void test_set_collapse_state_at_level(void) {
    model_open(HEADS_CSHARP,
        "#region\n#endregion\nclass A {\n  void foo() {\n    if (true) {\n        return;\n    "
        "}\n\n"
        "    if (true) {\n      return;\n    }\n  }\n  #region\n  const bar = 9;\n  #endregion\n}",
        100, false);
    ranges_check("1-2 3-15 4-11 5-6 9-10 13-15");
    fold_level(1, NO_LINES);
    folded_check("1-2 3-15");
    toggle(LINES(1, 3));
    fold_level(2, NO_LINES);
    folded_check("4-11 13-15");
    toggle(LINES(13));
    fold_level(3, LINES(4, 9));
    folded_check("4-11 5-6");
    folds_world_close(&world);
}

static void test_set_collapse_state_levels_down(void) {
    model_open(HEADS_CSHARP, CLASS_TEXT, 100, false);
    set_down(true, 1, LINES(4));
    folded_check("4-11");
    set_down(true, 2, LINES(4));
    folded_check("4-11 5-6 9-10");
    set_down(false, 2, LINES(3));
    folded_check("5-6 9-10");
    set_down(false, 2, LINES(2));
    folded_check("5-6 9-10");
    set_down(true, 4, LINES(2));
    folded_check("1-2 5-6 9-10");
    set_down(false, 4, LINES(2, 3));
    folded_check("");
    folds_world_close(&world);
}

static void test_set_collapse_state_levels_up(void) {
    model_open(HEADS_CSHARP, CLASS_TEXT, 100, false);
    set_up(true, 1, LINES(4));
    folded_check("4-11");
    set_up(true, 2, LINES(4));
    folded_check("3-12 4-11");
    set_up(false, 4, LINES(1, 3, 4));
    folded_check("");
    set_up(true, 2, LINES(10));
    folded_check("4-11 9-10");
    folds_world_close(&world);
}

static void test_set_collapse_state_up(void) {
    model_open(HEADS_CSHARP, CLASS_TEXT, 100, false);
    static const struct {
        uint32_t line;
        const char *folded;
    } cases[] = {{5, "5-6"}, {5, "4-11 5-6"}, {4, "3-12 4-11 5-6"}};
    for (uint32_t at = 0; at < 3; at += 1) {
        const bk_fold_lines line = lines_take(LINES(cases[at].line));
        TEST_CHECK(bk_folds_fold(&world.folds, &line));
        folded_check(cases[at].folded);
    }
    folds_world_close(&world);
}

static void test_set_collapse_state_for_matching_lines(void) {
    model_open(HEADS_CSHARP,
        "/**\n * the class\n */\nclass A {\n  /**\n   * the foo\n   */\n  void foo() {\n    /*\n"
        "     * the comment\n     */\n  }\n}",
        100, false);
    ranges_check("1-3 4-12 5-7 8-11 9-11");
    TEST_CHECK(bk_folds_fold_comments(&world.folds));
    folded_check("1-3 5-7 9-11");
    folds_world_close(&world);
}

static void test_set_collapse_state_for_rest(void) {
    model_open(HEADS_CSHARP, CLASS_TEXT, 100, false);
    set_rest(true, LINES(5));
    folded_check("1-2 9-10");
    set_rest(false, LINES(5));
    folded_check("");
    set_rest(true, LINES(1));
    folded_check("3-12 4-11 5-6 9-10");
    set_rest(true, LINES(3));
    folded_check(CLASS_RANGES);
    folds_world_close(&world);
}

// `e` for an open one, `c` for a folded one, and `h` if its line is hidden.
static void signs_check(const char *expected) {
    char now[8] = "";
    const bk_fold_list *shown = &world.folds.shown;
    TEST_CHECK(shown->count < sizeof(now));
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        now[index] = fold.is_collapsed ? 'c' : 'e';
        if (bk_folds_hiding(&world.folds, fold.start_line) != BK_FOLD_NONE) now[index] = 'h';
    }
    text_check(now, expected);
}

static void test_folding_decoration(void) {
    model_open(HEADS_PLAIN,
        "class A {\n  void foo() {\n    if (true) {\n      hoo();\n    }\n  }\n}", 100, false);
    ranges_check("1-6 2-5 3-4");
    signs_check("eee");
    static const struct {
        lines_of lines;
        const char *ranges;
        const char *signs;
    } cases[] = {{{1, {2}}, "1-6 2-5+ 3-4", "ech"}, {{1, {1}}, "1-6+ 2-5+ 3-4", "chh"},
        {{2, {1, 3}}, "1-6 2-5+ 3-4+", "ech"}};
    for (uint32_t at = 0; at < 3; at += 1) {
        toggle(cases[at].lines);
        for (uint32_t time = 0; time < 2; time += 1) {
            ranges_check(cases[at].ranges);
            signs_check(cases[at].signs);
            find_again();
        }
    }
    folds_world_close(&world);
}

typedef uint32_t (*go)(const bk_folds *folds, uint32_t line);

// Zero is that there is none.
static void go_check(go to, uint32_t line, uint32_t expected) {
    const uint32_t found = to(&world.folds, line - 1U);
    TEST_CHECK(found == (expected == 0 ? BK_FOLD_NONE : expected - 1U));
}

static void test_fold_jumping(void) {
    model_open(HEADS_PLAIN,
        "class A {\n  void foo() {\n    if (1) {\n      a();\n    } else if (2) {\n      if (true) "
        "{\n"
        "        b();\n      }\n    } else {\n      c();\n    }\n  }\n}",
        100, false);
    ranges_check("1-12 2-11 3-4 5-8 6-7 9-10");
    static const struct {
        go to;
        uint32_t line;
        uint32_t expected;
    } cases[] = {{bk_folds_parent_line, 7, 6}, {bk_folds_parent_line, 6, 5},
        {bk_folds_parent_line, 5, 2}, {bk_folds_parent_line, 2, 1}, {bk_folds_parent_line, 1, 0},
        {bk_folds_previous_line, 10, 9}, {bk_folds_previous_line, 9, 5},
        {bk_folds_previous_line, 5, 3}, {bk_folds_previous_line, 3, 0},
        {bk_folds_previous_line, 4, 3}, {bk_folds_previous_line, 7, 6},
        {bk_folds_previous_line, 8, 6}, {bk_folds_next_line, 3, 5}, {bk_folds_next_line, 5, 9},
        {bk_folds_next_line, 9, 0}, {bk_folds_next_line, 4, 5}, {bk_folds_next_line, 7, 9},
        {bk_folds_next_line, 8, 9}};
    for (uint32_t at = 0; at < sizeof(cases) / sizeof(cases[0]); at += 1) {
        go_check(cases[at].to, cases[at].line, cases[at].expected);
    }
    folds_world_close(&world);
}

static void test_fold_jumping_issue_129503(void) {
    model_open(HEADS_PLAIN, "\nif True:\n  print(1)\nif True:\n  print(1)\n", 100, false);
    ranges_check("2-3 4-6");
    static const uint32_t next[] = {2, 4, 4, 0, 0, 0};
    static const uint32_t previous[] = {0, 0, 2, 2, 4, 4};
    for (uint32_t line = 1; line <= 6; line += 1) {
        go_check(bk_folds_next_line, line, next[line - 1U]);
        go_check(bk_folds_previous_line, line, previous[line - 1U]);
    }
    folds_world_close(&world);
}

typedef struct manual_range {
    uint32_t start;
    uint32_t end;
    bool is_made;
} manual_range;

// `update` of ranges with their source. The ones of the app go through it, and the ones made by
// hand are the ones that another session left.
static void manual_open(const char *text, const manual_range *ranges, uint32_t count) {
    bk_fold_given given[4];
    bk_fold_saved made[4];
    uint32_t given_count = 0;
    uint32_t made_count = 0;
    TEST_CHECK(count <= 4);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t start = ranges[at].start - 1U;
        const uint32_t end = ranges[at].end - 1U;
        if (ranges[at].is_made) {
            made[made_count] = (bk_fold_saved){
                .start_line = start, .end_line = end, .source = BK_FOLD_MADE};
            made_count += 1;
        } else {
            given[given_count] = (bk_fold_given){.start_line = start, .end_line = end};
            given_count += 1;
        }
    }
    model_open(HEADS_PLAIN, text, 100, true);
    const uint64_t version = world.document->version;
    TEST_CHECK(bk_folds_give(&world.folds, version, given, given_count) == BK_OK);
    folds_world_settle(&world);
    TEST_CHECK(bk_folds_restore(&world.folds, made, made_count, false) == BK_OK);
}

// `first` and `last` count from 1.
static void remove_made(uint32_t first, uint32_t last, bool is_empty) {
    const bk_fold_selection selection = {
        .first_line = first - 1U, .last_line = last - 1U, .is_empty = is_empty};
    bk_folds_remove_made(&world.folds, &selection, 1);
}

#define METHOD_TEXT "class A {\n  void foo() {\n    if (true) {\n      return;\n    }\n  }\n}"

static void test_a_cursor_removes_the_innermost_manual_range(void) {
    const manual_range ranges[] = {{1, 6, false}, {2, 5, true}, {3, 4, true}};
    manual_open(METHOD_TEXT, ranges, 3);
    ranges_check("1-6 2-5 3-4");
    remove_made(4, 4, true);
    ranges_check("1-6 2-5");
    remove_made(3, 3, true);
    ranges_check("1-6");
    folds_world_close(&world);
}

static void test_a_cursor_skips_the_ranges_of_the_app(void) {
    const manual_range ranges[] = {{1, 5, true}, {2, 4, false}};
    manual_open("class A {\n  void foo() {\n    return;\n  }\n}", ranges, 2);
    remove_made(3, 3, true);
    ranges_check("2-4");
    folds_world_close(&world);
}

static void test_a_cursor_outside_removes_every_manual_range(void) {
    const manual_range ranges[] = {{2, 4, false}, {3, 4, true}};
    manual_open("// header\nclass A {\n  void foo() {\n  }\n}\n// footer", ranges, 2);
    ranges_check("2-4 3-4");
    remove_made(6, 6, false);
    ranges_check("2-4 3-4");
    remove_made(6, 6, true);
    ranges_check("2-4");
    folds_world_close(&world);
}

static void test_a_selection_removes_the_manual_ranges_that_it_touches(void) {
    const manual_range nested[] = {{1, 6, false}, {2, 5, true}, {3, 4, true}};
    manual_open(METHOD_TEXT, nested, 3);
    remove_made(4, 4, false);
    ranges_check("1-6");
    folds_world_close(&world);
    const manual_range ranges[] = {{1, 5, false}, {2, 3, true}, {4, 5, true}};
    manual_open("class A {\n  void foo() {\n  }\n  void bar() {\n  }\n}", ranges, 3);
    ranges_check("1-5 2-3 4-5");
    remove_made(2, 3, false);
    ranges_check("1-5 4-5");
    folds_world_close(&world);
}

// `hiddenRangeModel.test.ts` ---------------------------------------------------------------------

static void hidden_check(const char *expected) {
    char now[64] = "";
    uint32_t size = 0;
    uint32_t next = 0;
    bk_fold_hidden hidden;
    bool is_hidden[10] = {false};
    while (bk_folds_hidden_next(&world.folds, &next, &hidden)) {
        const int written = snprintf(&now[size], sizeof(now) - size, "%s%u-%u",
            size == 0 ? "" : " ", hidden.first + 1U, hidden.last + 1U);
        TEST_CHECK(written > 0);
        size += (uint32_t)written;
        for (uint32_t line = hidden.first; line <= hidden.last; line += 1) is_hidden[line] = true;
    }
    text_check(now, expected);
    for (uint32_t line = 0; line < 10; line += 1) {
        TEST_CHECK((bk_folds_hiding(&world.folds, line) != BK_FOLD_NONE) == is_hidden[line]);
    }
}

static void test_has_ranges(void) {
    model_open(HEADS_PLAIN,
        "/**\n * Comment\n */\nclass A {\n  void foo() {\n    if (true) {\n      //hello\n    }\n"
        "  }\n}",
        100, false);
    hidden_check("");
    toggle(LINES(1, 6));
    hidden_check("2-3 7-7");
    toggle(LINES(4));
    hidden_check("2-3 5-9");
    toggle(LINES(1, 4, 6));
    hidden_check("");
    folds_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_the_ranges_of_the_indentation),
        TEST_CASE(test_the_limit_of_the_indentation),
        TEST_CASE(test_the_limit_of_the_ranges_of_the_app),
        TEST_CASE(test_the_most_ranges_of_a_list),
        TEST_CASE(test_find_range),
        TEST_CASE(test_set_collapsed),
        TEST_CASE(test_sanitize_and_merge),
        TEST_CASE(test_get_region_at_line),
        TEST_CASE(test_collapse),
        TEST_CASE(test_update),
        TEST_CASE(test_delete),
        TEST_CASE(test_get_regions_inside),
        TEST_CASE(test_get_regions_inside_with_level),
        TEST_CASE(test_get_region_at_line_2),
        TEST_CASE(test_set_collapse_state_recursively),
        TEST_CASE(test_set_collapse_state_at_level),
        TEST_CASE(test_set_collapse_state_levels_down),
        TEST_CASE(test_set_collapse_state_levels_up),
        TEST_CASE(test_set_collapse_state_up),
        TEST_CASE(test_set_collapse_state_for_matching_lines),
        TEST_CASE(test_set_collapse_state_for_rest),
        TEST_CASE(test_folding_decoration),
        TEST_CASE(test_fold_jumping),
        TEST_CASE(test_fold_jumping_issue_129503),
        TEST_CASE(test_a_cursor_removes_the_innermost_manual_range),
        TEST_CASE(test_a_cursor_skips_the_ranges_of_the_app),
        TEST_CASE(test_a_cursor_outside_removes_every_manual_range),
        TEST_CASE(test_a_selection_removes_the_manual_ranges_that_it_touches),
        TEST_CASE(test_has_ranges),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
