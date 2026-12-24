// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// The place of an anchor is read after the anchor was given back.
#include "base/result.h"
#include "text/anchors.h"
#include "text/app.h"
#include "text/document.h"

int main(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    bk_anchor anchor;
    if (bk_anchor_add(document, 1, BK_SIDE_AFTER, &anchor) != BK_OK) return 1;
    const volatile bk_anchor_slot *slot = &document->anchors.slots[anchor.index];
    bk_anchor_remove(document, anchor);
    return (int)slot->byte;
}
