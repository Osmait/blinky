// Writes in the document what the runs say and it does not have.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/assert.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/runs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Some changes that go in one command.
typedef struct show_command {
    uint32_t edits;
    uint32_t runs;
    uint32_t next; // The first run that does not go in it, or BK_RUN_NONE.
} show_command;

bool bk_show_is_done(const blk_together *together) {
    const bk_runs *runs = &together->letters.runs;
    BK_ASSERT(runs->count <= runs->count_max);
    return bk_runs_changed_next(runs, BK_RUN_NONE) == BK_RUN_NONE;
}

static blk_edit written_edit(const bk_written *letters, uint32_t run) {
    const bk_run *self = &letters->runs.all[run];
    const uint64_t place = bk_runs_place(&letters->runs, run);
    if (!bk_run_is_seen(self)) {
        BK_ASSERT(self->shown > 0);
        return (blk_edit){.start = place, .end = place + self->shown};
    }
    BK_ASSERT(self->shown < self->size);
    const bool is_kept = (self->flags & BK_RUN_KEPT) != 0;
    const uint8_t *texts = is_kept ? letters->kept : letters->fresh;
    BK_ASSERT(is_kept || (self->flags & BK_RUN_NEW) != 0);
    const uint32_t at = self->text + self->shown;
    return (blk_edit){.start = place + self->shown,
        .end = place + self->shown,
        .text = &texts[at],
        .text_bytes = self->size - self->shown};
}

// Two that are together as one: who follows the document has less to do.
static bool show_joins(blk_edit *last, const blk_edit *edit) {
    BK_ASSERT(last->end <= edit->start);
    if (last->end != edit->start) return false;
    if (last->text_bytes == 0 && edit->text_bytes == 0) {
        last->end = edit->end;
        return true;
    }
    // Two texts in the same place, one after the other in memory too.
    if (last->start != last->end || edit->start != edit->end) return false;
    if (last->text_bytes == 0 || edit->text_bytes == 0) return false;
    if (last->text + last->text_bytes != edit->text) return false;
    last->text_bytes += edit->text_bytes;
    return true;
}

// As many as fit, from the first one of the text.
static show_command show_gather(blk_together *together) {
    const bk_written *letters = &together->letters;
    show_command command = {.next = bk_runs_changed_next(&letters->runs, BK_RUN_NONE)};
    while (command.next != BK_RUN_NONE && command.runs < together->limits.runs_max) {
        const blk_edit edit = written_edit(letters, command.next);
        blk_edit *last = command.edits == 0 ? NULL : &together->writes[command.edits - 1U];
        if (last == NULL || !show_joins(last, &edit)) {
            if (command.edits == together->limits.writes_max) break;
            together->writes[command.edits] = edit;
            command.edits += 1;
        }
        command.runs += 1;
        command.next = bk_runs_changed_next(&letters->runs, command.next);
    }
    BK_ASSERT(command.edits <= together->limits.writes_max);
    return command;
}

// The runs of a command are in the document now.
static void show_settle(blk_together *together, const show_command *command) {
    bk_written *letters = &together->letters;
    uint32_t run = BK_RUN_NONE;
    for (uint32_t index = 0; index < command->runs; index += 1) {
        run = bk_runs_changed_next(&letters->runs, run);
        BK_ASSERT(run != BK_RUN_NONE);
        bk_run *self = &letters->runs.all[run];
        self->shown = bk_run_is_seen(self) ? self->size : 0;
        self->flags &= (uint8_t)~BK_RUN_NEW;
        bk_written_settle(letters, run);
        BK_ASSERT((self->flags & BK_RUN_CHANGED) == 0);
    }
}

blk_result bk_show_untold(blk_together *together) {
    BK_ASSERT(bk_show_is_done(together));
    if (!together->has_untold) return BLK_OK;
    const blk_command nothing = {.size = sizeof(nothing), .flags = BLK_COMMAND_OF_OTHERS};
    const blk_result result = blk_document_edit(together->document, &nothing, NULL);
    BK_ASSERT(result == BLK_OK || result == BLK_BUSY);
    together->has_untold = result != BLK_OK;
    return result;
}

blk_result bk_show(blk_together *together, bool is_whole, bool only_room) {
    BK_ASSERT(is_whole || !only_room);
    together->missing_bytes = 0;
    // Each turn writes some runs, so it ends.
    for (uint32_t turn = 0; !bk_show_is_done(together); turn += 1) {
        BK_ASSERT(turn <= together->limits.runs_max);
        const show_command command = show_gather(together);
        if (is_whole && command.next != BK_RUN_NONE) {
            together->full = BK_FULL_WRITES;
            return BLK_LIMIT_REACHED;
        }
        const blk_command written = {.size = sizeof(blk_command),
            .flags = BLK_COMMAND_OF_OTHERS,
            .edits = together->writes,
            .count = command.edits};
        blk_answer answer = {.size = sizeof(blk_answer)};
        const blk_result result = only_room
                                      ? blk_document_edit_room(
                                            together->document, &written, 0, 0, &answer)
                                      : blk_document_edit(together->document, &written, &answer);
        BK_ASSERT(result != BLK_INVALID);
        if (result != BLK_OK) {
            together->full = BK_FULL_DOCUMENT;
            together->missing_bytes = answer.missing_bytes;
            return result;
        }
        if (only_room) return BLK_OK;
        show_settle(together, &command);
    }
    together->letters.fresh_bytes = 0;
    return BLK_OK;
}
