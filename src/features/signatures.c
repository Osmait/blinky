#include "features/signatures.h"

#include "base/assert.h"
#include "base/utf8.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool letters_have(const bk_signatures_letters *letters, uint32_t point) {
    BK_ASSERT(letters->count <= BK_SIGNATURES_LETTERS_MAX);
    BK_ASSERT(point != 0);
    for (uint32_t index = 0; index < letters->count; index += 1) {
        if (letters->points[index] == point) return true;
    }
    return false;
}

// Once each. False if they do not fit.
static bool letters_add(bk_signatures_letters *letters, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    uint32_t place = 0;
    while (place < text.size) {
        const uint32_t point = bk_utf8_point(&text.text[place]);
        place += bk_utf8_letter_bytes(&text.text[place], text.size - place);
        BK_ASSERT(place <= text.size);
        if (point == 0 || letters_have(letters, point)) continue;
        if (letters->count == BK_SIGNATURES_LETTERS_MAX) return false;
        letters->points[letters->count] = point;
        letters->count += 1;
    }
    return true;
}

bk_signatures bk_signatures_create(void) {
    const bk_signatures made = {.is_automatic = true, .is_cycling = true};
    BK_ASSERT(!bk_signatures_is_asked(&made));
    BK_ASSERT(made.seen.request == 0);
    return made;
}

void bk_signatures_cancel(bk_signatures *self) {
    BK_ASSERT(self->mode <= BK_SIGNATURES_OPEN);
    self->mode = BK_SIGNATURES_IDLE;
    self->seen = (bk_signatures_seen){.request = 0};
    self->is_waiting = false;
    BK_ASSERT(!bk_signatures_is_asked(self));
}

void bk_signatures_options_set(bk_signatures *self, bool is_automatic, bool is_cycling) {
    BK_ASSERT(self->mode <= BK_SIGNATURES_OPEN);
    self->is_automatic = is_automatic;
    self->is_cycling = is_cycling;
    if (!is_automatic) bk_signatures_cancel(self);
    BK_ASSERT(is_automatic || self->mode == BK_SIGNATURES_IDLE);
}

bool bk_signatures_letters_set(bk_signatures *self, bk_name letters, bk_name again) {
    bk_signatures_letters first = {.count = 0};
    if (!letters_add(&first, letters)) return false;
    bk_signatures_letters both = first;
    if (!letters_add(&both, again)) return false;
    BK_ASSERT(both.count >= first.count);
    self->letters = first;
    self->again = both;
    bk_signatures_cancel(self);
    BK_ASSERT(self->mode == BK_SIGNATURES_IDLE);
    return true;
}

// `isTriggered`.
static bool signatures_are_on(const bk_signatures *self) {
    BK_ASSERT(self->mode <= BK_SIGNATURES_OPEN);
    BK_ASSERT(self->mode != BK_SIGNATURES_OPEN || self->seen.count > 0);
    return self->mode != BK_SIGNATURES_IDLE || self->is_waiting;
}

// `trigger`, with `mergeTriggerContexts`: a change says less than what was already waiting.
static void signatures_wait(bk_signatures *self, bk_signatures_cause cause, uint32_t letter) {
    BK_ASSERT(cause != BK_SIGNATURES_CAUSE_NONE);
    BK_ASSERT((letter != 0) == (cause == BK_SIGNATURES_CAUSE_LETTER));
    if (!self->is_waiting || cause != BK_SIGNATURES_CAUSE_CHANGE) {
        self->next_cause = cause;
        self->next_letter = letter;
    }
    self->is_waiting = true;
    self->turn += 1;
}

void bk_signatures_did(bk_signatures *self, const bk_signatures_change *change) {
    BK_ASSERT(change != NULL);
    // Monaco tells first what changed, then where the cursors are, and then what was typed.
    if (change->has_text && signatures_are_on(self)) {
        signatures_wait(self, BK_SIGNATURES_CAUSE_CHANGE, 0);
    }
    if (change->has_moved && change->is_mouse) {
        bk_signatures_cancel(self);
    } else if (change->has_moved && signatures_are_on(self)) {
        signatures_wait(self, BK_SIGNATURES_CAUSE_CHANGE, 0);
    }
    const uint32_t point = change->typed_last;
    BK_ASSERT(point == 0 || !change->is_mouse);
    if (point == 0 || !self->is_automatic) return;
    const bool is_again = signatures_are_on(self) && letters_have(&self->again, point);
    if (is_again || letters_have(&self->letters, point)) {
        signatures_wait(self, BK_SIGNATURES_CAUSE_LETTER, point);
    }
}

void bk_signatures_tick(bk_signatures *self) {
    if (!self->is_waiting) return;
    BK_ASSERT(self->next_cause != BK_SIGNATURES_CAUSE_NONE);
    BK_ASSERT(self->request.number < UINT32_MAX);
    // The ones that are seen stay: the source is told about them, and they are changed at once.
    self->request = (bk_signatures_request){.number = self->request.number + 1U,
        .cause = self->next_cause,
        .letter = self->next_letter,
        .is_again = self->mode != BK_SIGNATURES_IDLE};
    self->mode = BK_SIGNATURES_ASKED;
    self->is_waiting = false;
    BK_ASSERT(bk_signatures_is_asked(self));
}

void bk_signatures_ask(bk_signatures *self) {
    signatures_wait(self, BK_SIGNATURES_CAUSE_INVOKED, 0);
    BK_ASSERT(self->is_waiting);
    bk_signatures_tick(self);
    BK_ASSERT(self->mode == BK_SIGNATURES_ASKED);
}

bool bk_signatures_is_asked(const bk_signatures *self) {
    BK_ASSERT(self->mode <= BK_SIGNATURES_OPEN);
    BK_ASSERT(self->mode != BK_SIGNATURES_ASKED || self->request.number > 0);
    return self->mode == BK_SIGNATURES_ASKED && !self->is_waiting;
}

bool bk_signatures_answer(bk_signatures *self, uint32_t request, uint32_t count, uint32_t active) {
    if (!bk_signatures_is_asked(self) || self->request.number != request) return false;
    BK_ASSERT(request > 0);
    if (count == 0) {
        bk_signatures_cancel(self);
        return true;
    }
    self->mode = BK_SIGNATURES_OPEN;
    self->seen = (bk_signatures_seen){.request = request, .count = count, .active = active};
    BK_ASSERT(!self->is_waiting);
    return true;
}

void bk_signatures_next(bk_signatures *self) {
    if (self->mode != BK_SIGNATURES_OPEN) return;
    const uint32_t count = self->seen.count;
    BK_ASSERT(count > 0);
    const bool is_last = self->seen.active % count == count - 1U;
    if ((count < 2U || is_last) && !self->is_cycling) {
        bk_signatures_cancel(self);
        return;
    }
    self->seen.active = is_last ? 0 : self->seen.active + 1U;
    BK_ASSERT(self->seen.request > 0);
}

void bk_signatures_previous(bk_signatures *self) {
    if (self->mode != BK_SIGNATURES_OPEN) return;
    const uint32_t count = self->seen.count;
    BK_ASSERT(count > 0);
    const bool is_first = self->seen.active == 0;
    if ((count < 2U || is_first) && !self->is_cycling) {
        bk_signatures_cancel(self);
        return;
    }
    self->seen.active = is_first ? count - 1U : self->seen.active - 1U;
    BK_ASSERT(self->seen.request > 0);
}
