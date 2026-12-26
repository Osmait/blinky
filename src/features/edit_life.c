#include "features/edit_life.h"

#include "base/assert.h"
#include "rules/grammar.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void end_add(bk_edit_life *self, const bk_edit_end *end) {
    BK_ASSERT(self->ends_count <= BK_EDIT_ENDS_MAX);
    BK_ASSERT(self->ends_first < BK_EDIT_ENDS_MAX);
    if (self->ends_count == BK_EDIT_ENDS_MAX) {
        // The oldest one, and the ones that were lost before it.
        self->ends_lost += 1U + self->ends[self->ends_first].lost;
        self->ends_first = (self->ends_first + 1U) % BK_EDIT_ENDS_MAX;
        self->ends_count -= 1U;
    }
    self->ends[(self->ends_first + self->ends_count) % BK_EDIT_ENDS_MAX] = *end;
    self->ends_count += 1U;
}

static void life_finish(
    bk_edit_life *self, bk_edit_ending ending, bool is_typed_over, uint32_t next) {
    BK_ASSERT(self->is_there);
    const bool is_ignored = ending == BK_EDIT_REJECTED && !self->is_shown;
    const bk_edit_end end = {.id = self->id,
        .next = next,
        .look = self->look,
        .ending = is_ignored ? BK_EDIT_IGNORED : ending,
        .was_shown = self->is_shown,
        .was_typed_over = is_typed_over};
    end_add(self, &end);
    self->is_there = false;
    self->is_shown = false;
    self->is_jumped = false;
    self->look = 0;
    BK_ASSERT(self->ends_count > 0);
}

void bk_edit_life_begin(bk_edit_life *self, uint32_t id, bool is_seen) {
    BK_ASSERT(id != BK_INDEX_NONE);
    const bool is_same = self->is_there && self->id == id;
    if (self->is_there && !is_same) life_finish(self, BK_EDIT_IGNORED, false, id);
    self->id = id;
    self->is_there = true;
    self->was_seen = is_seen;
    BK_ASSERT(is_same || !self->is_shown);
}

void bk_edit_life_end(bk_edit_life *self, bk_edit_ending ending, bool is_typed_over) {
    BK_ASSERT(!is_typed_over || ending == BK_EDIT_IGNORED);
    if (!self->is_there) return;
    life_finish(self, ending, is_typed_over, BK_INDEX_NONE);
    BK_ASSERT(!self->is_there);
}

bool bk_edit_life_show(bk_edit_life *self, uint32_t look) {
    BK_ASSERT(self->is_there);
    if (self->is_shown) return false;
    BK_ASSERT(self->look == 0);
    self->is_shown = true;
    self->look = look;
    return true;
}

void bk_edit_life_flow(bk_edit_life *self, uint64_t version) {
    BK_ASSERT(!self->is_in_flow || self->flow_version <= version);
    self->is_in_flow = true;
    self->flow_version = version;
    BK_ASSERT(bk_edit_life_flows(self, version));
}

bool bk_edit_life_flows(const bk_edit_life *self, uint64_t version) {
    BK_ASSERT(!self->is_in_flow || self->flow_version <= version);
    BK_ASSERT(self->ends_count <= BK_EDIT_ENDS_MAX);
    return self->is_in_flow && self->flow_version == version;
}

void bk_edit_life_look(bk_edit_life *self, const bk_edit_key_question *question) {
    BK_ASSERT(question != NULL);
    BK_ASSERT(self->is_there);
    if (!question->is_near) self->is_jumped = false;
}

bool bk_edit_life_is_mark(const bk_edit_life *self, const bk_edit_key_question *question) {
    BK_ASSERT(question != NULL);
    BK_ASSERT(!question->is_in_its_line || question->is_near);
    BK_ASSERT(!question->is_hidden || !question->is_near);
    const bool is_jumped = self->is_jumped && question->is_near;
    if (question->is_place || question->has_label) return false;
    if (!question->wants_mark && !question->is_touched) return false;
    return !is_jumped && !bk_edit_life_flows(self, question->version);
}

bk_edit_key bk_edit_life_key(const bk_edit_life *self, const bk_edit_key_question *question) {
    const bool is_mark = bk_edit_life_is_mark(self, question);
    const bool is_in_flow = bk_edit_life_flows(self, question->version);
    BK_ASSERT(!is_mark || !is_in_flow);
    BK_ASSERT(!self->is_jumped || self->is_there);
    if (!self->is_there) return BK_EDIT_KEY_NONE;
    if (question->is_indenting && !is_in_flow) return BK_EDIT_KEY_NONE;
    if (question->is_place || is_mark) return BK_EDIT_KEY_JUMP;
    if (is_in_flow && self->was_seen && !question->is_hidden) return BK_EDIT_KEY_ACCEPT;
    return question->is_near ? BK_EDIT_KEY_ACCEPT : BK_EDIT_KEY_JUMP;
}

bool bk_edit_life_told(bk_edit_life *self, bk_edit_end *end) {
    BK_ASSERT(end != NULL);
    BK_ASSERT(self->ends_count <= BK_EDIT_ENDS_MAX);
    if (self->ends_count == 0) return false;
    *end = self->ends[self->ends_first];
    // They were lost before the oldest one that is left, whichever it is by now.
    end->lost += self->ends_lost;
    self->ends_lost = 0;
    self->ends_first = (self->ends_first + 1U) % BK_EDIT_ENDS_MAX;
    self->ends_count -= 1U;
    return true;
}
