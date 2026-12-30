// Whether what one person wrote in one step is still in the text, when somebody else writes in
// between: a snippet that is open, and a proposal whose other edits come late. And whether what the
// other person wrote is there after a proposal is accepted.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "together/desk.h"

#include <stdbool.h>
#include <stdint.h>

/// Two people, and the first one has proposals, and a language that closes its pairs. Both have the
/// same text.
typedef struct steps {
    desk mine;
    desk other;
    blk_languages *languages;
    blk_picks *picks;
    blk_completion *completion;
} steps;

void steps_open(steps *self, const char *text);
void steps_close(steps *self);

/// The answer to the last time that they were asked.
blk_result steps_answer(const steps *self, const blk_proposal *proposals, uint32_t count);
/// Asks for proposals, gets these and accepts the first one that is shown, or answers what it was
/// refused with.
blk_result steps_accept(
    const steps *self, const blk_proposal *proposals, uint32_t count, uint32_t flags);
/// Its other edit comes: one that writes `!` at the start of the text.
blk_result steps_edits_come(const steps *self);
/// Writes a snippet, whose first place is selected, whatever there was before it. False if it did
/// not fit.
bool steps_snippet(const steps *self);
bool steps_snippet_is_open(const steps *self);
/// The other person writes or deletes, and the first one gets it.
void steps_other(const steps *self, uint64_t start, uint64_t end, const char *text);

/// All of it at random, as some bytes say. A snippet that is open has its text, and the other edits
/// go in only while their proposal is there.
void steps_run(const uint8_t *data, uint32_t size);
