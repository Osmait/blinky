#include "view/line_opening.h"

#include "base/units.h"
#include "test.h"
#include "text/blocks.h"
#include "text/reader.h"
#include "view/escapes.h"
#include "view/hints.h"
#include "view/line_walk.h"

#include <stdbool.h>
#include <stddef.h>

bk_line_source line_opening(
    const bk_line_rules *rules, const bk_reader *reader, bk_hints *hints, bk_line line) {
    TEST_CHECK(reader != NULL);
    TEST_CHECK(line.at <= bk_reader_end(reader).of[BK_SUM_BREAKS]);
    const bk_line_bytes bytes = bk_reader_line(reader, line);
    const bool has_escapes = rules->is_cutting_escaped &&
                             bk_escapes_has(NULL, reader, line.at, bytes);
    return bk_line_source_at(rules, reader, hints, bytes, has_escapes);
}
