#include "features/formatting.h"

#include "base/assert.h"
#include "base/units.h"
#include "features/trigger_letters.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_formatting_cancel(bk_formatting *self) {
    BK_ASSERT(self->request.cause <= BK_FORMATTING_CAUSE_ASKED);
    self->request.cause = BK_FORMATTING_CAUSE_NONE;
    self->request.letter = 0;
    BK_ASSERT(self->request.cause == BK_FORMATTING_CAUSE_NONE);
}

bool bk_formatting_letters_set(bk_formatting *self, bk_name letters) {
    BK_ASSERT(letters.text != NULL || letters.size == 0);
    bk_trigger_letters found = {.count = 0};
    if (!bk_trigger_letters_add(&found, letters)) return false;
    self->letters = found;
    bk_formatting_cancel(self);
    BK_ASSERT(self->letters.count <= BK_TRIGGER_LETTERS_MAX);
    return true;
}

void bk_formatting_edited(bk_formatting *self, bk_line line, bk_byte start) {
    BK_ASSERT(self->request.cause <= BK_FORMATTING_CAUSE_ASKED);
    // After a letter only what is after its line may change, and the answer may not go there. The
    // line is the first one that changed. What is before `changed` never moved.
    const bool is_after = self->request.cause == BK_FORMATTING_CAUSE_TYPED &&
                          line.at > self->request.line.at;
    if (!is_after) bk_formatting_cancel(self);
    if (start.at < self->request.changed.at) self->request.changed = start;
    BK_ASSERT(is_after || self->request.cause == BK_FORMATTING_CAUSE_NONE);
}

static void formatting_begin(bk_formatting *self, bk_formatting_request request) {
    BK_ASSERT(request.cause != BK_FORMATTING_CAUSE_NONE);
    BK_ASSERT(request.start.at <= request.end.at);
    request.number = self->request.number + 1U;
    if (request.number == 0) request.number = 1U; // After 4,294,967,295 of them.
    request.changed = (bk_byte){UINT32_MAX};
    self->request = request;
}

void bk_formatting_did(bk_formatting *self, const bk_formatting_change *change) {
    BK_ASSERT(change != NULL);
    BK_ASSERT(change->typed_last == 0 || !change->is_paste);
    const bool is_place = self->request.cause == BK_FORMATTING_CAUSE_PASTED ||
                          self->request.cause == BK_FORMATTING_CAUSE_ASKED;
    if (is_place && change->has_moved) bk_formatting_cancel(self);
    if (!change->is_one_cursor) return;
    if (change->is_paste && self->is_on_paste) {
        formatting_begin(self, (bk_formatting_request){.cause = BK_FORMATTING_CAUSE_PASTED,
                                   .start = change->start,
                                   .end = change->end,
                                   .line = change->line});
    }
    if (change->typed_last == 0 || !self->is_on_type || change->has_selection) return;
    if (!bk_trigger_letters_have(&self->letters, change->typed_last)) return;
    formatting_begin(self, (bk_formatting_request){.cause = BK_FORMATTING_CAUSE_TYPED,
                               .letter = change->typed_last,
                               .start = change->place,
                               .end = change->place,
                               .line = change->line});
}

void bk_formatting_ask(bk_formatting *self, bk_byte start, bk_byte end, bk_line line) {
    BK_ASSERT(start.at <= end.at);
    formatting_begin(
        self, (bk_formatting_request){
                  .cause = BK_FORMATTING_CAUSE_ASKED, .start = start, .end = end, .line = line});
    BK_ASSERT(self->request.number > 0);
}

bool bk_formatting_answer(bk_formatting *self, uint32_t request, uint64_t end) {
    BK_ASSERT(request > 0);
    BK_ASSERT(self->request.cause <= BK_FORMATTING_CAUSE_ASKED);
    const bool is_good = self->request.cause != BK_FORMATTING_CAUSE_NONE &&
                         self->request.number == request;
    if (!is_good) return false;
    // One that ends where the text changed was made for what was there before.
    const bool is_same = self->request.changed.at == UINT32_MAX || end < self->request.changed.at;
    bk_formatting_cancel(self);
    return is_same;
}
