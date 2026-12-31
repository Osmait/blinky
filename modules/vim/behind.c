#define BLK_UNSTABLE
#include "vim/behind.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include "blinky.h"
#include "vim/edits.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// U+FFFF, which is no letter. It goes before a text that is cut: nothing starts there.
#define CUT BK_VIM_TEXT("\xEF\xBF\xBF")
#define CUT_BYTES 3U
#define BYTES_MAX (2U * BK_VIM_BEHIND_BYTES)

static void behind_add(bk_vim_behind *behind, bk_vim_text text) {
    BK_ASSERT(behind->bytes != NULL);
    BK_ASSERT(behind->size <= BYTES_MAX);
    if (text.size == 0) return;
    if (text.size > BK_VIM_BEHIND_BYTES) {
        text = bk_vim_text_part(text, text.size - BK_VIM_BEHIND_BYTES, text.size);
        behind->size = 0;
        behind->is_cut = true;
    }
    uint8_t *bytes = behind->bytes + CUT_BYTES;
    if (behind->size + text.size > BYTES_MAX) {
        const uint32_t gone = behind->size - BK_VIM_BEHIND_BYTES;
        bk_memory_move(bytes, bytes + gone, BK_VIM_BEHIND_BYTES);
        behind->size = BK_VIM_BEHIND_BYTES;
        behind->is_cut = true;
    }
    bk_memory_copy(bytes + behind->size, text.bytes, text.size);
    behind->size += text.size;
    BK_ASSERT(behind->size <= BYTES_MAX);
}

/// The letters of the document from where it is up to a place, which nothing changes.
static void behind_add_same(const bk_vim_window *window, bk_vim_behind *behind, uint32_t place) {
    bk_vim_scratch *scratch = &window->vim->scratch;
    BK_ASSERT(place >= behind->place);
    const uint32_t used = scratch->used;
    uint32_t start = behind->place;
    if (place - start > BK_VIM_BEHIND_BYTES) { // One byte more, so that it is cut.
        start = place - BK_VIM_BEHIND_BYTES - 1U;
    }
    behind_add(behind, bk_vim_copy(window, start, place));
    bk_vim_scratch_return(scratch, used);
    behind->place = place;
}

bk_vim_behind bk_vim_behind_open(const bk_vim_window *window, const bk_vim_edits *edits) {
    BK_ASSERT(edits != NULL);
    BK_ASSERT(edits->count == 0);
    return (bk_vim_behind){
        .edits = edits, .bytes = bk_vim_scratch_take(&window->vim->scratch, CUT_BYTES + BYTES_MAX)};
}

const bk_vim_before *bk_vim_behind_at(
    const bk_vim_window *window, bk_vim_behind *behind, uint32_t place) {
    BK_ASSERT(behind->edits != NULL);
    BK_ASSERT(behind->place <= place);
    behind->before = (bk_vim_before){.start = place};
    if (behind->bytes == NULL) return &behind->before;
    for (; behind->used < behind->edits->count; behind->used += 1) {
        const blk_edit *edit = &behind->edits->all[behind->used];
        behind_add_same(window, behind, (uint32_t)edit->start);
        behind_add(behind, (bk_vim_text){.bytes = edit->text, .size = (uint32_t)edit->text_bytes});
        behind->place = (uint32_t)edit->end;
    }
    behind_add_same(window, behind, place);
    uint8_t *bytes = behind->bytes + CUT_BYTES;
    uint32_t size = behind->size;
    if (behind->is_cut) {
        while (size > 0 && bk_utf8_is_tail(*bytes)) { // The first letter may be cut too.
            bytes += 1;
            size -= 1;
        }
        bytes -= CUT_BYTES;
        size += CUT_BYTES;
        bk_memory_copy(bytes, CUT.bytes, CUT_BYTES);
    }
    BK_ASSERT(size <= CUT_BYTES + BYTES_MAX);
    behind->before.text = (bk_vim_text){.bytes = bytes, .size = size};
    behind->before.cut_bytes = behind->is_cut ? CUT_BYTES : 0U;
    return &behind->before;
}
