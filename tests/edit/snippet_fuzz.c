// Any template in a room of any size. The tree is whole or there is a reason, and a transform of
// any text ends.
#include "base/result.h"
#include "base/utf8.h"
#include "edit/snippet.h"
#include "edit/snippet_change.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "edit/snippet_template.h"
#include "rules/names.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

#define TEMPLATE_BYTES_MAX 2048U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

// Every transform of a tree, on the text of the tree.
static void change_all(bk_snippet_room *room, uint32_t root, bk_slice text) {
    uint32_t at = root;
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        const uint32_t transform = room->markers[at].transform;
        if (transform == BK_MARKER_NONE) continue;
        const bk_slice made = bk_snippet_transform(room, transform, text);
        if (room->result != BK_OK) return;
        const bk_name name = bk_slice_name(room, made);
        TEST_CHECK(bk_utf8_is_valid(name.text, name.size));
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    if (size_bytes < 2 || size_bytes > TEMPLATE_BYTES_MAX) return -1;
    const bk_name source = {.text = data + 2, .size = (uint32_t)size_bytes - 2U};
    if (!bk_utf8_is_valid(source.text, source.size)) return -1;
    const bk_snippet_limits limits = {
        .markers_max = 2U + (data[0] * 16U), .text_bytes_max = 1U + (data[1] * 64U)};
    bk_snippet_room *room = snippet_room_open(limits);
    const uint32_t root = bk_snippet_parse(room, source,
        (bk_snippet_final){.is_inserted = data[0] % 2U == 1U, .is_enforced = data[1] % 2U == 1U});
    if (room->result != BK_OK) return 0;
    snippet_check(room, root);
    const uint32_t bytes = bk_snippet_write(room, root, NULL);
    const uint32_t start = room->text_count;
    uint8_t *to = bk_snippet_reserve(room, bytes);
    if (to == NULL) return 0;
    TEST_CHECK(bk_snippet_write(room, root, to) == bytes);
    TEST_CHECK(bk_utf8_is_valid(to, bytes));
    TEST_CHECK(bk_snippet_template(room, root, NULL) >= bytes);
    const uint32_t copy = bk_snippet_parse(room, source, (bk_snippet_final){0});
    if (room->result == BK_OK) TEST_CHECK(bk_snippet_write(room, copy, NULL) == bytes);
    if (room->result == BK_OK) change_all(room, root, (bk_slice){.start = start, .bytes = bytes});
    return 0;
}
