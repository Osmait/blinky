#include "together/letters.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"
#include "together/runs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_written bk_written_create(bk_arena *arena, uint32_t runs_max, uint32_t kept_max,
    uint32_t fresh_max, const uint64_t *numbers) {
    BK_ASSERT(kept_max > 0);
    BK_ASSERT(fresh_max >= BK_UTF8_LETTER_BYTES_MAX);
    bk_written letters = {.kept_max = kept_max, .fresh_max = fresh_max};
    letters.runs = bk_runs_create(arena, runs_max, numbers);
    letters.kept = bk_arena_take(arena, kept_max, 1);
    letters.fresh = bk_arena_take(arena, fresh_max, 1);
    return letters;
}

void bk_written_read(
    const bk_written *letters, uint32_t run, uint32_t from, uint8_t *to, uint32_t size) {
    const bk_run *self = &letters->runs.all[run];
    BK_ASSERT(from <= self->size);
    BK_ASSERT(size <= self->size - from);
    if ((self->flags & BK_RUN_KEPT) != 0) {
        bk_memory_copy(to, &letters->kept[self->text + from], size);
        return;
    }
    uint32_t shown = from < self->shown ? self->shown - from : 0;
    if (shown > size) shown = size;
    if (shown > 0) {
        const uint64_t place = (uint64_t)bk_runs_place(&letters->runs, run) + from;
        uint64_t copied = 0;
        const blk_result result = blk_text_read(
            blk_document_text(letters->document), place, to, shown, &copied);
        BK_ASSERT(result == BLK_OK);
        BK_ASSERT(copied == shown);
    }
    if (shown == size) return;
    BK_ASSERT((self->flags & BK_RUN_NEW) != 0);
    // `text` may be before the first byte, if the start of the run is in the document.
    const uint32_t at = self->text + from + shown;
    BK_ASSERT(at < letters->fresh_bytes);
    bk_memory_copy(&to[shown], &letters->fresh[at], size - shown);
}

bool bk_written_is_start(const bk_written *letters, uint32_t run, uint32_t at) {
    BK_ASSERT(run < letters->runs.count);
    BK_ASSERT(at <= letters->runs.all[run].size);
    if (at == 0 || at == letters->runs.all[run].size) return true;
    uint8_t byte = 0;
    bk_written_read(letters, run, at, &byte, 1);
    return !bk_utf8_is_tail(byte);
}

uint32_t bk_written_start_before(const bk_written *letters, uint32_t run, uint32_t at) {
    BK_ASSERT(at <= letters->runs.all[run].size);
    uint32_t start = at;
    while (!bk_written_is_start(letters, run, start)) start -= 1;
    BK_ASSERT(at - start < BK_UTF8_LETTER_BYTES_MAX);
    return start;
}

uint32_t bk_written_cut(bk_written *letters, uint32_t run, uint32_t at) {
    BK_ASSERT(run < letters->runs.count);
    BK_ASSERT(at < letters->runs.all[run].size);
    if (at == 0) return run;
    const uint32_t second = bk_runs_split(&letters->runs, run, at);
    // What is on its way to the document may be only in one of them.
    bk_written_settle(letters, run);
    bk_written_settle(letters, second);
    return second;
}

void bk_written_settle(bk_written *letters, uint32_t run) {
    BK_ASSERT(run < letters->runs.count);
    bk_run *self = &letters->runs.all[run];
    BK_ASSERT(self->shown <= self->size);
    const uint32_t shown = bk_run_is_seen(self) ? self->size : 0;
    const uint32_t flags = self->flags & ~BK_RUN_CHANGED;
    self->flags = (uint8_t)(self->shown == shown ? flags : flags | BK_RUN_CHANGED);
    bk_runs_refresh(&letters->runs, run);
}

// The letters of a run that will not be in the document. False if there is no room.
static bool letters_keep(bk_written *letters, uint32_t run) {
    bk_run *self = &letters->runs.all[run];
    BK_ASSERT(letters->kept_bytes <= letters->kept_max);
    if ((self->flags & BK_RUN_KEPT) != 0) return true;
    if (self->size > letters->kept_max - letters->kept_bytes) return false;
    bk_written_read(letters, run, 0, &letters->kept[letters->kept_bytes], self->size);
    self->text = letters->kept_bytes;
    self->flags = (uint8_t)((self->flags | BK_RUN_KEPT) & ~BK_RUN_NEW);
    letters->kept_bytes += self->size;
    BK_ASSERT(letters->kept_bytes <= letters->kept_max);
    return true;
}

// The run that has just some bytes of another one, with cuts at both ends. BK_RUN_NONE if there is
// no room for them.
static uint32_t letters_take(bk_written *letters, uint32_t run, uint32_t inside, uint32_t size) {
    const uint32_t rest = letters->runs.all[run].size - inside;
    BK_ASSERT(size > 0);
    BK_ASSERT(size <= rest);
    const uint32_t cuts = (inside > 0 ? 1U : 0U) + (size < rest ? 1U : 0U);
    if (bk_runs_free(&letters->runs) < cuts) return BK_RUN_NONE;
    const uint32_t taken = bk_written_cut(letters, run, inside);
    if (size < rest) (void)bk_written_cut(letters, taken, size);
    return taken;
}

static void letters_turn_run(bk_written *letters, bk_turn_kind kind, uint32_t run) {
    bk_run *self = &letters->runs.all[run];
    if (kind == BK_TURN_HIDE) {
        BK_ASSERT(self->hiders < UINT32_MAX);
        self->hiders += 1;
    } else if (kind == BK_TURN_SHOW) {
        BK_ASSERT(self->hiders > 0);
        self->hiders -= 1;
    } else if (kind == BK_TURN_OFF) {
        self->flags |= BK_RUN_OFF;
    } else {
        self->flags &= (uint8_t)~BK_RUN_OFF;
    }
    bk_written_settle(letters, run);
}

uint32_t bk_written_turn(
    bk_written *letters, bk_turn_kind kind, bk_written_part part, uint32_t *work, uint32_t *full) {
    BK_ASSERT(part.size > 0);
    BK_ASSERT(*full == BK_FULL_NONE);
    const bool hides = kind == BK_TURN_HIDE || kind == BK_TURN_OFF;
    uint32_t done = 0;
    while (done < part.size && *work > 0) {
        *work -= 1;
        const uint32_t found = bk_runs_find(&letters->runs, part.person, part.count + done);
        BK_ASSERT(found != BK_RUN_NONE);
        const bk_run *self = &letters->runs.all[found];
        const uint32_t inside = part.count + done - self->count;
        const uint32_t rest = self->size - inside;
        const uint32_t wanted = part.size - done < rest ? part.size - done : rest;
        const uint32_t run = letters_take(letters, found, inside, wanted);
        if (run == BK_RUN_NONE) {
            *full = BK_FULL_RUNS;
            break;
        }
        if (hides && !letters_keep(letters, run)) {
            *full = BK_FULL_KEPT;
            break;
        }
        letters_turn_run(letters, kind, run);
        done += wanted;
    }
    BK_ASSERT(done <= part.size);
    return done;
}
