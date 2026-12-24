#define BLK_UNSTABLE
#include "vim/kept.h"

#include "base/assert.h"
#include "base/memory.h"

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_vim_text bk_vim_kept_text(const bk_vim_kept *kept) {
    BK_ASSERT(kept->bytes != NULL);
    BK_ASSERT(kept->size <= kept->room);
    return (bk_vim_text){.bytes = kept->bytes, .size = kept->size};
}

bool bk_vim_kept_change(bk_vim_kept *kept, uint32_t start, uint32_t end, bk_vim_text text) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= kept->size);
    if (text.size > kept->room - (kept->size - (end - start))) return false;
    bk_memory_move(kept->bytes + start + text.size, kept->bytes + end, kept->size - end);
    if (text.size > 0) bk_memory_copy(kept->bytes + start, text.bytes, text.size);
    kept->size = kept->size - (end - start) + text.size;
    return true;
}

bool bk_vim_kept_set(bk_vim_kept *kept, bk_vim_text text) {
    BK_ASSERT(kept->bytes != NULL);
    // The text may not be the one that it has: the place of both is the same.
    BK_ASSERT(text.size == 0 || text.bytes != kept->bytes);
    return bk_vim_kept_change(kept, 0, kept->size, text);
}

bool bk_vim_kept_add(bk_vim_kept *kept, bk_vim_text text) {
    BK_ASSERT(kept->bytes != NULL);
    BK_ASSERT(kept->size <= kept->room);
    return bk_vim_kept_change(kept, kept->size, kept->size, text);
}
