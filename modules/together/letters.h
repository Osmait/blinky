// The texts of the runs, and who hides them. What is seen is read in the document. The rest is
// here: the letters that are kept, once each and for ever, and the ones that are on their way.
#pragma once

#include "base/arena.h"
#include "blinky.h"
#include "together/runs.h"

#include <stdbool.h>
#include <stdint.h>

/// What has no more room. The numbers are of `blinky_together.h`.
#define BK_FULL_NONE 0U
#define BK_FULL_RUNS 1U
#define BK_FULL_EDITS 2U
#define BK_FULL_KEPT 3U
#define BK_FULL_PEOPLE 4U
#define BK_FULL_INBOX 5U
#define BK_FULL_MESSAGES 6U
#define BK_FULL_WRITES 7U
#define BK_FULL_DOCUMENT 8U
#define BK_FULL_COUNT 9U // Of what one person did, or of all that was written.
#define BK_FULL_PRESENT 10U

typedef enum bk_turn_kind {
    BK_TURN_HIDE, // One more deletion.
    BK_TURN_SHOW, // One less.
    BK_TURN_OFF,  // Who wrote it undid it.
    BK_TURN_ON,
} bk_turn_kind;

/// Some letters of a person, in what they did.
typedef struct bk_written_part {
    uint32_t count;
    uint32_t size;
    uint16_t person;
} bk_written_part;

typedef struct bk_written {
    blk_document *document;
    bk_runs runs;
    uint8_t *kept;
    uint32_t kept_bytes;
    uint32_t kept_max;
    uint8_t *fresh;
    uint32_t fresh_bytes;
    uint32_t fresh_max;
    uint32_t total; // Bytes that were ever written.
} bk_written;

bk_written bk_written_create(bk_arena *arena, uint32_t runs_max, uint32_t kept_max,
    uint32_t fresh_max, const uint64_t *numbers);

/// Some bytes of a run.
void bk_written_read(
    const bk_written *letters, uint32_t run, uint32_t from, uint8_t *to, uint32_t size);
/// Whether a letter starts at a byte of a run, or the run ends there.
bool bk_written_is_start(const bk_written *letters, uint32_t run, uint32_t at);
/// The largest start of a letter up to `at`.
uint32_t bk_written_start_before(const bk_written *letters, uint32_t run, uint32_t at);

/// The run that starts at that byte of another, which is cut if it does not start there. There is
/// a place for one more.
uint32_t bk_written_cut(bk_written *letters, uint32_t run, uint32_t at);
/// After changing who hides a run, or how much of it is in the document.
void bk_written_settle(bk_written *letters, uint32_t run);

/// Hides or shows some letters, as far as `work` reaches: one for each run. Answers how many bytes.
/// If it is less, and there is work left, `full` says what has no room.
uint32_t bk_written_turn(
    bk_written *letters, bk_turn_kind kind, bk_written_part part, uint32_t *work, uint32_t *full);
