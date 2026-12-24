// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include "text/anchors.h"
#include "text/document.h"

void sample_add(bk_document *document);

void sample_add(bk_document *document) {
    bk_anchor added;
    bk_anchor_add(document, 0, BK_SIDE_AFTER, &added);
}
