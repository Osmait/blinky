#include "view/spans_check.h"

#include "base/tree_check.h"
#include "test.h"
#include "view/spans.h"

#include <stdbool.h>
#include <stdint.h>

void spans_check(const bk_spans *spans) {
    tree_check(&spans->nodes, spans->root);
    const bk_span total = bk_spans_total(spans);
    uint32_t line = 0;
    uint32_t alone_count = 0;
    while (line < total.lines) {
        const bk_span span = bk_spans_at_line(spans, line);
        const bool has_extra = span.extra.rows > 0 || span.extra.height > 0;
        const bool is_hidden = span.kind == BK_SPAN_HIDDEN;
        TEST_CHECK(span.line == line);
        TEST_CHECK(is_hidden ? span.rows == 0 : span.rows >= span.lines);
        TEST_CHECK(is_hidden == (span.hidden_by > 0));
        TEST_CHECK((span.hidden_by & ~spans->hidden_by) == 0);
        TEST_CHECK(span.kind != BK_SPAN_EVEN || span.rows % span.lines == 0);
        TEST_CHECK(!has_extra || span.lines == 1);
        if (is_hidden || has_extra) alone_count += 1;
        line += span.lines;
    }
    TEST_CHECK(line == total.lines);
    TEST_CHECK(spans->rows == total.rows);
    TEST_CHECK(spans->lines == total.lines);
    TEST_CHECK(spans->alone_count == alone_count);
}
