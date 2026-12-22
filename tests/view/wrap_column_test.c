// The options of wrapping. The first ones are of `editorConfiguration.test.ts` of Monaco, whose
// window has 1,000 pixels: 905 of them are for the text without a minimap, and 817 with it.
#include "view/wrap_column.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

static bk_wrap_options options_of(bk_wrap wrap, uint32_t column) {
    return (bk_wrap_options){.wrap = wrap,
        .override_first = BK_WRAP_INHERIT,
        .override_last = BK_WRAP_INHERIT,
        .column = column,
        .width = 817,
        .bar_width = 14,
        .narrow = 640,
        .units = 64};
}

static void check(const bk_wrap_options *options, bool is_at_width, uint32_t column) {
    const bk_wrap_found found = bk_wrap_find(options);
    TEST_CHECK(found.is_at_width == is_at_width);
    TEST_CHECK(found.column == column);
}

static void as_the_tests_of_monaco(void) {
    bk_wrap_options options = options_of(BK_WRAP_OFF, 80); // default, compat false, off
    check(&options, false, 0);
    options = options_of(BK_WRAP_ON, 80); // compat true, on
    check(&options, true, 80);
    options.width = 905; // on without minimap
    check(&options, true, 88);
    options = options_of(BK_WRAP_ON, 10); // on does not use wordWrapColumn
    check(&options, true, 80);
    options = options_of(BK_WRAP_OFF, 10); // off does not use wordWrapColumn
    check(&options, false, 0);
    options = options_of(BK_WRAP_COLUMN, 80); // uses default wordWrapColumn
    check(&options, false, 80);
    options = options_of(BK_WRAP_COLUMN, 100); // uses wordWrapColumn
    check(&options, false, 100);
    options = options_of(BK_WRAP_COLUMN, 0); // validates wordWrapColumn
    check(&options, false, 1);
    options = options_of(BK_WRAP_BOUNDED, 80); // bounded uses default wordWrapColumn
    check(&options, true, 80);
    options = options_of(BK_WRAP_BOUNDED, 40); // bounded uses wordWrapColumn
    check(&options, true, 40);
    options = options_of(BK_WRAP_BOUNDED, 0); // bounded validates wordWrapColumn
    check(&options, true, 1);
}

static void the_overrides(void) {
    bk_wrap_options options = options_of(BK_WRAP_OFF, 40);
    options.override_first = BK_WRAP_ON;
    check(&options, true, 80);
    options.override_last = BK_WRAP_COLUMN;
    check(&options, false, 40);
    options.override_last = BK_WRAP_OFF;
    check(&options, false, 0);
}

static void a_text_of_long_lines(void) {
    bk_wrap_options options = options_of(BK_WRAP_OFF, 40);
    options.is_for_long_lines = true;
    check(&options, true, 80);
    TEST_CHECK(bk_wrap_find(&options).is_for_long_lines);
    // `bounded` still counts, and an override says that somebody chose.
    options.wrap = BK_WRAP_BOUNDED;
    check(&options, true, 40);
    options.override_first = BK_WRAP_OFF;
    check(&options, false, 0);
    TEST_CHECK(!bk_wrap_find(&options).is_for_long_lines);
}

static void small_views(void) {
    bk_wrap_options options = options_of(BK_WRAP_ON, 80);
    options.has_indicator = true;
    check(&options, true, 79);
    options.width = 26; // One letter and the bar.
    TEST_CHECK(bk_wrap_find(&options).columns_seen == 1);
    check(&options, true, 1);
    options.width = 0;
    check(&options, true, 1);
    options.width = 16 + 29; // Almost three letters.
    TEST_CHECK(bk_wrap_find(&options).columns_seen == 2);
    options.width = 16 + 30;
    TEST_CHECK(bk_wrap_find(&options).columns_seen == 3);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(as_the_tests_of_monaco),
        TEST_CASE(the_overrides),
        TEST_CASE(a_text_of_long_lines),
        TEST_CASE(small_views),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
