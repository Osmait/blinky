// What an app does after the answer of a command. It has no state: all of it is in the command.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/app_structs.h"
#include "base/assert.h"

#include <stddef.h>
#include <stdint.h>

// What an answer asks for, whatever is left of the command.
static uint32_t next_wanted(
    const blk_editor_command *command, blk_result result, const blk_editor_answer *answer) {
    BK_ASSERT(command->size > 0);
    BK_ASSERT(answer->size > 0);
    if (result == BLK_NEEDS_WIDTHS) return BLK_NEXT_WIDTHS;
    if (result == BLK_NEEDS_TOKENS && (command->flags & BLK_HOW_WITHOUT_TOKENS) == 0) {
        return BLK_NEXT_COLOURS;
    }
    const bool is_short = result == BLK_LIMIT_REACHED || result == BLK_SNAPSHOT_HOLDS_MEMORY;
    return is_short && answer->missing_bytes > 0 ? BLK_NEXT_ROOM : BLK_NEXT_END;
}

uint32_t blk_editor_command_next(
    blk_editor_command *command, blk_result result, const blk_editor_answer *answer) {
    BK_ASSERT(command != NULL);
    BK_ASSERT(answer != NULL);
    blk_editor_command own;
    blk_editor_answer said;
    // Then `blk_editor_do` did not run it either.
    if (bk_app_editor_command_read(&own, command) != BLK_OK) return BLK_NEXT_END;
    if (bk_app_editor_answer_read(&said, answer) != BLK_OK) return BLK_NEXT_END;
    if (said.text_done > own.text_bytes) return BLK_NEXT_END;
    if (said.text_done > 0) {
        own.text += said.text_done;
        own.text_bytes -= said.text_done;
    }
    const uint32_t next = next_wanted(&own, result, &said);
    // What it wrote is in the text already.
    if (next == BLK_NEXT_COLOURS && said.is_open != 0) {
        own = (blk_editor_command){.kind = BLK_DO_SEQUENCE_CONTINUE};
    }
    bk_app_editor_command_write(command, &own);
    return next;
}
