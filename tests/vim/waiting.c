// In place of the two questions of the document, for a build of the module of its own
// (`cmake/vim.cmake`): each one is refused the first time, so every command waits for room once and
// starts again.
#define BLK_UNSTABLE
#include "blinky.h"

#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

const blk_document *waiting_never = NULL;

static bool waiting_is_refused(const blk_document *document, blk_answer *answer) {
    static bool was_refused = false;
    if (document == waiting_never) return false;
    was_refused = !was_refused;
    if (!was_refused) return false;
    answer->missing_bytes = WORLD_BYTES_NOT_MISSING;
    return true;
}

blk_result waiting_edit_room(blk_document *document, const blk_command *command,
    uint32_t more_edits, uint64_t more_bytes, blk_answer *answer) {
    if (waiting_is_refused(document, answer)) return BLK_LIMIT_REACHED;
    return blk_document_edit_room(document, command, more_edits, more_bytes, answer);
}

blk_result waiting_undo_room(blk_document *document, uint32_t is_redo, blk_answer *answer) {
    const blk_result result = blk_document_undo_room(document, is_redo, answer);
    if (result != BLK_OK || !waiting_is_refused(document, answer)) return result;
    return BLK_LIMIT_REACHED;
}
