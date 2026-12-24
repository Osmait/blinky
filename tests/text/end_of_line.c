#include "text/end_of_line.h"

#include "test.h"
#include "text/document.h"
#include "text/history.h"

#include <stdbool.h>
#include <stdint.h>

void end_of_line_set(bk_document *document, bool is_pair) {
    TEST_CHECK(!document->is_gathering);
    if (document->newline_is_pair == is_pair) return;
    document->changes_count = 0;
    document->changes_first = 0;
    document->is_gathered = false;
    document->version += 1;
    document->content = bk_document_content_next(document);
    document->newline_is_pair = is_pair;
    for (uint32_t index = 0; index < document->history.count; index += 1) {
        bk_record *record = bk_history_at(&document->history, index);
        if ((record->flags & BK_RECORD_NEWLINE) != 0) record->slot = is_pair ? 1U : 0U;
    }
}
