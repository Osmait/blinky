#include "text/document_model.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "test.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/end_of_line.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/room.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MODEL_TEXT_MAX 20000U
#define MODEL_VERSIONS_MAX 64U
#define MODEL_SNAPSHOTS_MAX 3U
#define MODEL_EDITS_MAX 12U
#define MODEL_CHECK_EVERY 8U

typedef struct version {
    uint64_t content; // The number that the document gave it.
    uint32_t size;
    // Of the group that goes to the next version: what undo keeps alive, and what redo does.
    uint32_t removed_bytes;
    uint32_t written_bytes;
    bool is_pair;
    uint8_t text[MODEL_TEXT_MAX];
} version;

typedef struct model {
    bk_document *document;
    uint64_t limit_bytes;
    uint32_t version_count; // With the one of now.
    uint32_t version_now;
    uint32_t place_last;
    bk_snapshot *snapshots[MODEL_SNAPSHOTS_MAX];
} model;

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

// One group goes from each version to the next one.
static version versions[MODEL_VERSIONS_MAX];
static version snapshot_versions[MODEL_SNAPSHOTS_MAX];
static version scratch;

static uint32_t source_take(source *from, uint32_t limit) {
    uint32_t value = 0;
    for (uint32_t step = 0; step < 2; step += 1) {
        const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
        value = (value << 8U) | byte;
        from->at += 1;
    }
    return value % limit;
}

static void *model_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    // `aligned_alloc` wants a multiple of the alignment.
    return aligned_alloc((size_t)alignment_bytes, (size_t)((size_bytes + 63U) / 64U * 64U));
}

static void model_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    TEST_CHECK(size_bytes > 0);
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    free(memory);
}

static uint32_t boundary(const version *now, uint32_t at) {
    uint32_t place = at < now->size ? at : now->size;
    while (place > 0 && place < now->size && bk_utf8_is_tail(now->text[place])) place -= 1;
    return place;
}

static bk_tree_sums simple_sums(const uint8_t *text, uint32_t size) {
    bk_tree_sums sums = {.of = {size, 0, 0, 0}};
    for (uint32_t at = 0; at < size; at += 1) {
        if (text[at] == '\n') sums.of[BK_SUM_BREAKS] += 1;
        if ((text[at] & 0xC0U) == 0x80U) continue;
        sums.of[BK_SUM_POINTS] += 1;
        sums.of[BK_SUM_UNITS] += text[at] >= 0xF0U ? 2U : 1U;
    }
    return sums;
}

static void sums_check_equal(const bk_tree_sums *left, const bk_tree_sums *right) {
    for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
        TEST_CHECK(left->of[sum] == right->of[sum]);
    }
}

static void text_check(const bk_reader *reader, const version *expected) {
    TEST_CHECK(bk_reader_end(reader).of[BK_SUM_BYTES] == expected->size);
    uint32_t at = 0;
    while (at < expected->size) {
        const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){at});
        TEST_CHECK(chunk.size_bytes > 0);
        TEST_CHECK(chunk.size_bytes <= expected->size - at);
        TEST_CHECK(memcmp(chunk.text, &expected->text[at], chunk.size_bytes) == 0);
        const bk_chunk same = bk_reader_chunk_before(reader, (bk_byte){at + chunk.size_bytes});
        TEST_CHECK(same.text == chunk.text);
        TEST_CHECK(same.size_bytes == chunk.size_bytes);
        at += chunk.size_bytes;
    }
    TEST_CHECK(bk_reader_chunk_after(reader, (bk_byte){at}).size_bytes == 0);
}

// Any place, found with each one of the sums.
static void place_check(const model *self, source *from) {
    const version *now = &versions[self->version_now];
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t any = source_take(from, now->size + 2U);
    const bool is_inside = any < now->size && bk_utf8_is_tail(now->text[any]);
    TEST_CHECK(bk_reader_is_place(&reader, any) == (any <= now->size && !is_inside));

    const uint32_t byte = boundary(now, any);
    const bk_tree_sums expected = simple_sums(now->text, byte);
    const bk_tree_sums found = bk_reader_place(&reader, (bk_byte){byte});
    sums_check_equal(&found, &expected);
    const bk_tree_sums by_point = bk_reader_locate(&reader, BK_SUM_POINTS, expected.of[2]);
    sums_check_equal(&by_point, &expected);
    const bk_tree_sums by_unit = bk_reader_locate(&reader, BK_SUM_UNITS, expected.of[3]);
    sums_check_equal(&by_unit, &expected);
    if (byte < now->size && now->text[byte] >= 0xF0U) {
        const bk_tree_sums half = bk_reader_locate(
            &reader, BK_SUM_UNITS, expected.of[BK_SUM_UNITS] + 1U);
        sums_check_equal(&half, &expected);
    }
    uint32_t line_start = byte;
    while (line_start > 0 && now->text[line_start - 1U] != '\n') line_start -= 1;
    const bk_tree_sums line = bk_reader_locate(&reader, BK_SUM_BREAKS, expected.of[1]);
    const bk_tree_sums line_expected = simple_sums(now->text, line_start);
    sums_check_equal(&line, &line_expected);
}

// Writes some letters as they come from outside, and how they must be inside.
static uint32_t letters_make(
    source *from, uint32_t size_max, uint8_t *outside, uint8_t *inside, uint32_t *inside_size) {
    static const char *const letters[] = {"a", "b", " ", "\n", "\r\n", "\r", "\xC3\xB1",
        "\xE4\xBD\xA0", "\xF0\x9F\x98\x80", "0123456789abcdef"};
    const uint32_t kind = source_take(from, 4);
    uint32_t state = source_take(from, 65536);
    uint32_t size = 0;
    *inside_size = 0;
    while (size < size_max) {
        state = (state * 1103515245U) + 12345U;
        const uint32_t any = (state >> 16U) % (uint32_t)(sizeof(letters) / sizeof(letters[0]));
        const char *letter = letters[kind == 0 ? 0 : any];
        // `\n` after `\r` would be one line break, and here it is clearer without that.
        if (size > 0 && outside[size - 1U] == '\r' && letter[0] == '\n') continue;
        for (const char *byte = letter; *byte != '\0'; byte += 1) {
            outside[size] = (uint8_t)*byte;
            size += 1;
            if (*byte == '\r') continue;
            inside[*inside_size] = (uint8_t)*byte;
            *inside_size += 1;
        }
        if (letter[0] == '\r' && letter[1] == '\0') {
            inside[*inside_size] = '\n';
            *inside_size += 1;
        }
    }
    return size;
}

static uint64_t model_held_bytes(const model *self) {
    uint64_t held = 0;
    for (uint32_t index = 0; index + 1U < self->version_count; index += 1) {
        const version *one = &versions[index];
        held += index < self->version_now ? one->removed_bytes : one->written_bytes;
    }
    return held;
}

static bool model_has_snapshot(const model *self) {
    for (uint32_t index = 0; index < MODEL_SNAPSHOTS_MAX; index += 1) {
        if (self->snapshots[index] != NULL) return true;
    }
    return false;
}

static uint32_t history_groups(const bk_document *document) {
    uint32_t groups = 0;
    for (uint32_t index = 0; index < document->history.undo_count; index += 1) {
        const bk_record *record = bk_history_at(&document->history, index);
        groups += (record->flags & BK_RECORD_OPENS) != 0 ? 1U : 0U;
    }
    return groups;
}

// What the document forgot, the model forgets too.
static void model_forget(model *self, uint32_t groups) {
    TEST_CHECK(groups <= self->version_now);
    const uint32_t gone = self->version_now - groups;
    if (gone == 0) return;
    for (uint32_t index = gone; index < self->version_count; index += 1) {
        versions[index - gone] = versions[index];
    }
    self->version_now -= gone;
    self->version_count -= gone;
}

typedef struct range {
    uint32_t start;
    uint32_t end;
    uint32_t letters_max; // That enter in its place.
} range;

typedef struct planned {
    blk_edit edits[MODEL_EDITS_MAX];
    uint32_t count;
    uint32_t written_bytes;
    uint32_t removed_bytes;
    bool continues;
    bool forgets;
    uint32_t group; // The records of the step of undo that it goes on.
    bool may_grow;  // More memory helps, so that step is never forgotten for the nodes of it.
} planned;

static uint8_t outside_bytes[MODEL_TEXT_MAX];
static uint8_t inside_bytes[MODEL_TEXT_MAX];
static uint32_t outside_used;

// Adds an edit to the plan, and its result to `scratch`, where the text of now is until `copied`.
static void plan_add(
    planned *plan, const version *now, uint32_t *copied, range where, source *from) {
    const uint32_t start = where.start;
    const uint32_t end = where.end;
    const uint32_t letters_max = where.letters_max;
    uint8_t *outside = &outside_bytes[outside_used];
    uint32_t inside_size = 0;
    uint32_t size = 0;
    if (letters_max > 0)
        size = letters_make(from, letters_max, outside, inside_bytes, &inside_size);
    // Half a line break that gets the other half from the text.
    const bool is_line_end = end == now->size || now->text[end] == '\n';
    if (now->is_pair && is_line_end && size > 0 && outside[size - 1U] == '\r') inside_size -= 1;
    outside_used += size;
    (void)memcpy(&scratch.text[scratch.size], &now->text[*copied], start - *copied);
    scratch.size += start - *copied;
    (void)memcpy(&scratch.text[scratch.size], inside_bytes, inside_size);
    scratch.size += inside_size;
    *copied = end;
    plan->edits[plan->count] = (blk_edit){
        .start = start, .end = end, .text = size > 0 ? outside : NULL, .text_bytes = size};
    plan->count += 1;
    plan->written_bytes += inside_size;
    plan->removed_bytes += end - start;
}

static void plan_finish(const version *now, uint32_t copied) {
    (void)memcpy(&scratch.text[scratch.size], &now->text[copied], now->size - copied);
    scratch.size += now->size - copied;
    scratch.is_pair = now->is_pair;
}

// What undo holds of the step that a command goes on with. It is never forgotten for the command,
// if the document can grow.
static uint64_t model_step_bytes(const model *self, const planned *plan) {
    if (plan->group == 0 || !plan->may_grow) return 0;
    TEST_CHECK(plan->continues);
    TEST_CHECK(self->version_now > 0);
    return versions[self->version_now - 1U].removed_bytes;
}

static void result_check(const model *self, const planned *plan, bk_result result) {
    const version *now = &versions[self->version_now];
    const uint64_t limit = self->limit_bytes;
    const uint64_t held = plan->forgets ? model_step_bytes(self, plan) : model_held_bytes(self);
    const bool fits = (uint64_t)now->size + held + plan->written_bytes <= limit;
    if (result == BK_OK) {
        TEST_CHECK(fits);
        return;
    }
    if (!fits) {
        TEST_CHECK(result == BK_LIMIT_REACHED);
        return;
    }
    // A refusal needs a reason, and there are only four.
    if (model_has_snapshot(self) && result == BK_SNAPSHOT_HOLDS_MEMORY) return;
    TEST_CHECK(result == BK_LIMIT_REACHED);
    if (!plan->forgets && self->document->history.undo_count > 0) return;
    const uint32_t edits_max = self->document->limits.edits_max;
    TEST_CHECK(
        plan->count > edits_max || (plan->may_grow && plan->group + plan->count > edits_max));
}

static void plan_group(planned *plan, const bk_document *document) {
    const bk_history *history = &document->history;
    TEST_CHECK(history->undo_count <= history->count_max);
    plan->group = plan->continues ? bk_history_undo_group(history) : 0;
    plan->may_grow = document->regions_count < BK_DOCUMENT_REGIONS_MAX;
}

// Whether the records of the command, and of `more` edits after it, may not fit without taking away
// the start of its own step.
static bool plan_lacks_steps(const planned *plan, const bk_document *document, uint32_t more) {
    if (plan->forgets) return false;
    return plan->group + plan->count + more > document->history.count_max;
}

// A step of undo stays whole while the document can grow, unless its records do not fit. If the
// command may not forget, it always does.
static void group_check(const model *self, const planned *plan, uint32_t records_before) {
    const bk_document *document = self->document;
    if (!plan->forgets) {
        TEST_CHECK(bk_history_undo_group(&document->history) >= plan->group);
    }
    if (!plan->may_grow) return;
    if (records_before + plan->count > document->history.count_max) return;
    TEST_CHECK(bk_history_undo_group(&document->history) >= plan->group);
}

static void changes_check(const model *self, const version *before, const version *after) {
    const bk_document *document = self->document;
    bk_tree_sums size = simple_sums(before->text, before->size);
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        const bk_change *change = &document->changes[index];
        for (uint32_t sum = 0; sum < BK_TREE_SUMS; sum += 1) {
            TEST_CHECK(change->end_old.of[sum] <= size.of[sum]);
            size.of[sum] -= change->end_old.of[sum] - change->start.of[sum];
            size.of[sum] += change->end_new.of[sum] - change->start.of[sum];
        }
    }
    const bk_tree_sums expected = simple_sums(after->text, after->size);
    sums_check_equal(&size, &expected);
    if (document->changes_count != 1) return;
    const bk_change *change = &document->changes[0];
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    const bk_tree_sums place_start = simple_sums(before->text, start);
    const bk_tree_sums place_old = simple_sums(before->text, end_old);
    const bk_tree_sums place_new = simple_sums(after->text, end_new);
    sums_check_equal(&change->start, &place_start);
    sums_check_equal(&change->end_old, &place_old);
    sums_check_equal(&change->end_new, &place_new);
    TEST_CHECK(memcmp(before->text, after->text, start) == 0);
    TEST_CHECK(before->size - end_old == after->size - end_new);
    TEST_CHECK(memcmp(&before->text[end_old], &after->text[end_new], before->size - end_old) == 0);
}

// To which version the last group of undo goes back.
static uint64_t history_content(const bk_document *document) {
    const bk_history *history = &document->history;
    const uint32_t size = bk_history_undo_group(history);
    TEST_CHECK(size > 0);
    return bk_record_content(bk_history_at(history, history->undo_count - size));
}

// The new version takes the place of the one of now, or goes after it.
static void model_accept(model *self, const planned *plan, uint32_t forgotten) {
    const uint32_t groups = history_groups(self->document);
    const bool is_new = history_content(self->document) == versions[self->version_now].content;
    const bool can_join = plan->continues && self->version_now > 0;
    TEST_CHECK(is_new || can_join);
    TEST_CHECK(!is_new || !can_join || forgotten > 0);
    if (is_new) {
        TEST_CHECK(self->version_now + 1U < MODEL_VERSIONS_MAX);
        versions[self->version_now].removed_bytes = 0;
        versions[self->version_now].written_bytes = 0;
        self->version_now += 1;
    }
    versions[self->version_now - 1U].removed_bytes += plan->removed_bytes;
    versions[self->version_now - 1U].written_bytes += plan->written_bytes;
    versions[self->version_now] = scratch;
    versions[self->version_now].content = self->document->content;
    self->version_count = self->version_now + 1U;
    TEST_CHECK(forgotten > 0 || groups == self->version_now);
    model_forget(self, groups);
}

static void snapshots_release(model *self) {
    for (uint32_t index = 0; index < MODEL_SNAPSHOTS_MAX; index += 1) {
        if (self->snapshots[index] == NULL) continue;
        text_check(bk_snapshot_reader(self->snapshots[index]), &snapshot_versions[index]);
        bk_snapshot_release(self->snapshots[index]);
        self->snapshots[index] = NULL;
    }
}

// Sometimes the app does what the answer says, and then the command must go in.
static bk_result model_again(
    model *self, const bk_edit_batch *batch, bk_result refused, bk_answer *answer) {
    if (self->document->version % 4U != 0) return refused;
    const uint32_t forgotten = answer->forgotten_records;
    // A snapshot may go away, or it stays and the document grows once.
    if (refused == BK_SNAPSHOT_HOLDS_MEMORY && self->document->version % 8U == 0) {
        snapshots_release(self);
    } else if (answer->missing_bytes > 0) {
        TEST_CHECK(bk_document_reserve(self->document, answer->missing_bytes) == BK_OK);
        self->limit_bytes += answer->missing_bytes;
    } else {
        const uint32_t group = batch->continues ? bk_history_undo_group(&self->document->history)
                                                : 0;
        const planned plan = {.count = batch->count, .group = group, .forgets = batch->forgets};
        TEST_CHECK(batch->count > 1 || plan_lacks_steps(&plan, self->document, 0));
        return refused;
    }
    const bk_result result = bk_document_edit(self->document, batch, answer);
    TEST_CHECK(result == BK_OK);
    answer->forgotten_records += forgotten;
    return result;
}

static void model_edit(model *self, planned *plan, uint32_t place_last) {
    const version *now = &versions[self->version_now];
    static version before;
    before = *now;
    const bk_edit_batch batch = {.edits = plan->edits,
        .count = plan->count,
        .tag = 7,
        .continues = plan->continues,
        .forgets = plan->forgets};
    const uint64_t version_before = self->document->version;
    const uint32_t records_before = self->document->history.undo_count;
    plan_group(plan, self->document);
    // Sometimes somebody asks first, also for a few edits more, and then it has to go in.
    const bool asks = version_before % 2U == 0;
    const uint32_t more = (uint32_t)(version_before % 3U) * 8U;
    bk_answer asked = {.missing_bytes = 0};
    const bk_result room = asks ? bk_document_edit_room(
                                      self->document, &batch, more, more * 16U, &asked)
                                : BK_LIMIT_REACHED;
    TEST_CHECK(self->document->version == version_before);
    TEST_CHECK(room == BK_OK || !asks || asked.missing_bytes > 0 || plan->count > 1 ||
               plan_lacks_steps(plan, self->document, more));
    bk_answer answer;
    bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(room != BK_OK || result == BK_OK);
    answer.forgotten_records += asked.forgotten_records;
    if (result != BK_OK) result_check(self, plan, result);
    if (result != BK_OK) result = model_again(self, &batch, result, &answer);
    if (result != BK_OK || self->document->version == version_before) {
        TEST_CHECK(self->document->version == version_before);
        // Looking for room may have forgotten undo, also if it was not enough.
        model_forget(self, history_groups(self->document));
        if (self->document->history.redo_end == self->document->history.undo_count) {
            self->version_count = self->version_now + 1U;
        }
        return;
    }
    result_check(self, plan, result);
    group_check(self, plan, records_before);
    changes_check(self, &before, &scratch);
    model_accept(self, plan, answer.forgotten_records);
    self->place_last = place_last;
}

static void plan_start(planned *plan, bool continues, bool forgets) {
    *plan = (planned){.count = 0, .continues = continues, .forgets = forgets};
    scratch.size = 0;
    outside_used = 0;
}

// One edit in one place.
static void model_edit_one(model *self, source *from, range where, bool continues, bool forgets) {
    const version *now = &versions[self->version_now];
    if (now->size + where.letters_max + 64U > MODEL_TEXT_MAX) return;
    planned plan;
    uint32_t copied = 0;
    plan_start(&plan, continues, forgets);
    plan_add(&plan, now, &copied, where, from);
    plan_finish(now, copied);
    model_edit(self, &plan, where.start + plan.written_bytes);
}

static void model_type(model *self, source *from) {
    const version *now = &versions[self->version_now];
    const uint32_t place = boundary(now, self->place_last);
    const range where = {.start = place, .end = place, .letters_max = 1};
    model_edit_one(self, from, where, source_take(from, 8) != 0, true);
}

static void model_backspace(model *self, source *from) {
    const version *now = &versions[self->version_now];
    const uint32_t place = boundary(now, self->place_last);
    if (place == 0) return;
    const uint32_t start = boundary(now, place - 1U);
    const range where = {.start = start, .end = place, .letters_max = 0};
    model_edit_one(self, from, where, source_take(from, 8) != 0, true);
}

static void model_replace(model *self, source *from, uint32_t removed_max, uint32_t letters_max) {
    const version *now = &versions[self->version_now];
    const uint32_t start = boundary(now, source_take(from, now->size + 1U));
    const uint32_t end = boundary(now, start + source_take(from, removed_max + 1U));
    const uint32_t letters = source_take(from, letters_max + 1U);
    const bool forgets = source_take(from, 2) == 1;
    const range where = {.start = start, .end = end, .letters_max = letters};
    model_edit_one(self, from, where, source_take(from, 4) == 0, forgets);
}

// ADR 0004: only edits next to where the recovery goes find some mistakes, so there are many.
static void model_edit_near_recovery(model *self, source *from) {
    const version *now = &versions[self->version_now];
    const uint32_t near = self->document->recovery.byte + source_take(from, 24);
    const uint32_t start = boundary(now, near > 12U ? near - 12U : 0);
    // The edit itself makes the recovery go on before it changes anything, so some are wide.
    const uint32_t size = source_take(from, source_take(from, 2) == 0 ? 12U : 9000U);
    const uint32_t end = boundary(now, start + size);
    const range where = {.start = start, .end = end, .letters_max = source_take(from, 6)};
    model_edit_one(self, from, where, false, true);
}

static void model_batch(model *self, source *from) {
    const version *now = &versions[self->version_now];
    const uint32_t count = 1U + source_take(from, MODEL_EDITS_MAX);
    if (now->size + (count * 64U) > MODEL_TEXT_MAX) return;
    planned plan;
    uint32_t copied = 0;
    plan_start(&plan, source_take(from, 4) == 0, source_take(from, 2) == 0);
    uint32_t place = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t rest = now->size - place;
        const uint32_t start = boundary(now, place + source_take(from, (rest / count) + 2U));
        if (start < place) break;
        const uint32_t end = boundary(now, start + source_take(from, 8));
        const range where = {.start = start, .end = end, .letters_max = source_take(from, 5)};
        plan_add(&plan, now, &copied, where, from);
        place = end;
    }
    if (plan.count == 0) return;
    plan_finish(now, copied);
    model_edit(self, &plan, 0);
}

// Undo and redo may forget at both ends.
static void model_forget_far(model *self, uint32_t forgotten) {
    const bk_history *history = &self->document->history;
    uint32_t redo_groups = 0;
    for (uint32_t index = history->undo_count; index < history->redo_end; index += 1) {
        const bool opens = (bk_history_at(history, index)->flags & BK_RECORD_OPENS) != 0;
        redo_groups += opens ? 1U : 0U;
    }
    const uint32_t version_count = self->version_now + 1U + redo_groups;
    TEST_CHECK(version_count <= self->version_count);
    TEST_CHECK(forgotten > 0 || version_count == self->version_count);
    TEST_CHECK(forgotten > 0 || history_groups(self->document) == self->version_now);
    self->version_count = version_count;
    model_forget(self, history_groups(self->document));
}

static bk_result undo_or_redo(bk_document *document, bool is_undo, bk_answer *answer) {
    return is_undo ? bk_document_undo(document, answer) : bk_document_redo(document, answer);
}

// As `model_again`: the document grows once by what the answer says, with the snapshot still there.
static bk_result model_undo_again(model *self, bool is_undo, bk_result refused, bk_answer *answer) {
    if (refused != BK_SNAPSHOT_HOLDS_MEMORY || self->document->version % 4U != 0) return refused;
    const uint32_t forgotten = answer->forgotten_records;
    TEST_CHECK(answer->missing_bytes > 0);
    TEST_CHECK(bk_document_reserve(self->document, answer->missing_bytes) == BK_OK);
    self->limit_bytes += answer->missing_bytes;
    const bk_result result = undo_or_redo(self->document, is_undo, answer);
    TEST_CHECK(result == BK_OK);
    answer->forgotten_records += forgotten;
    return result;
}

static void model_undo(model *self, bool is_undo) {
    const uint32_t from_version = self->version_now;
    const bool has_one = is_undo ? from_version > 0 : from_version + 1U < self->version_count;
    const bk_history *history = &self->document->history;
    const uint32_t records = is_undo ? bk_history_undo_group(history)
                                     : bk_history_redo_group(history);
    bk_answer asked = {.missing_bytes = 0};
    const bool asks = self->document->version % 2U == 0;
    const bk_result room = asks ? bk_document_undo_room(self->document, !is_undo, &asked)
                                : BK_LIMIT_REACHED;
    bk_answer answer;
    bk_result result = undo_or_redo(self->document, is_undo, &answer);
    TEST_CHECK(room != BK_OK || result == BK_OK);
    result = model_undo_again(self, is_undo, result, &answer);
    TEST_CHECK(room != BK_OK || !is_undo || bk_history_has_redo(history));
    answer.forgotten_records += asked.forgotten_records;
    if (!has_one) {
        TEST_CHECK(result == BK_NOTHING_TO_DO);
        return;
    }
    if (result != BK_OK) {
        model_forget_far(self, answer.forgotten_records);
        if (model_has_snapshot(self) && result == BK_SNAPSHOT_HOLDS_MEMORY) return;
        TEST_CHECK(result == BK_LIMIT_REACHED);
        TEST_CHECK(!is_undo); // Without room for both, redo goes away.
        TEST_CHECK(records > self->document->limits.edits_max);
        return;
    }
    self->version_now = is_undo ? from_version - 1U : from_version + 1U;
    const version *before = &versions[from_version];
    const version *after = &versions[self->version_now];
    changes_check(self, before, after);
    // The tag is the one of the first command of the group, and a line ending has none.
    const uint32_t opener = is_undo ? history->undo_count : history->undo_count - records;
    const bool is_newline = (bk_history_at(history, opener)->flags & BK_RECORD_NEWLINE) != 0;
    TEST_CHECK(answer.tag == (is_newline ? 0U : 7U));
    TEST_CHECK(self->document->content == after->content);
    model_forget_far(self, answer.forgotten_records);
}

// Goes back to the record that the recovery is looking at, and then changes that one.
static void model_undo_near_recovery(model *self, source *from) {
    const bk_document *document = self->document;
    for (uint32_t step = 0; step < MODEL_VERSIONS_MAX; step += 1) {
        if (document->recovery.phase != BK_RECOVERY_RECORDS) break;
        if (document->history.undo_count <= document->recovery.record) break;
        const uint32_t version_before = self->version_now;
        model_undo(self, true);
        if (self->version_now == version_before) break;
    }
    if (source_take(from, 2) == 0) {
        model_undo(self, false);
    } else {
        model_replace(self, from, 4000, 4);
    }
}

static void model_snapshot(model *self, source *from) {
    const uint32_t index = source_take(from, MODEL_SNAPSHOTS_MAX);
    bk_snapshot *snapshot = self->snapshots[index];
    if (snapshot != NULL) {
        text_check(bk_snapshot_reader(snapshot), &snapshot_versions[index]);
        bk_snapshot_release(snapshot);
        self->snapshots[index] = NULL;
        return;
    }
    self->snapshots[index] = bk_snapshot_take(self->document);
    TEST_CHECK(self->snapshots[index] != NULL);
    snapshot_versions[index] = versions[self->version_now];
}

// `setEOL`: every version takes the new one, because undo and redo do not change it.
static void model_newline_apart(model *self) {
    const bool is_pair = !versions[self->version_now].is_pair;
    const uint32_t records = self->document->history.count;
    end_of_line_set(self->document, is_pair);
    TEST_CHECK(self->document->changes_count == 0);
    TEST_CHECK(self->document->history.count == records);
    for (uint32_t index = 0; index < self->version_count; index += 1) {
        versions[index].is_pair = is_pair;
    }
    versions[self->version_now].content = self->document->content;
}

static void model_newline(model *self, source *from) {
    if (source_take(from, 4) == 0) {
        model_newline_apart(self);
        return;
    }
    bk_answer answer;
    const version *now = &versions[self->version_now];
    scratch = *now;
    scratch.is_pair = !now->is_pair;
    planned plan = {.count = 0, .continues = source_take(from, 3) == 0};
    plan_group(&plan, self->document);
    const uint64_t version_before = self->document->version;
    const bool is_full = plan.continues && plan_lacks_steps(&plan, self->document, 1);
    const bk_result result = bk_document_newline_set(
        self->document, scratch.is_pair, plan.continues, &answer);
    if (result != BK_OK) {
        TEST_CHECK(is_full && result == BK_LIMIT_REACHED);
        TEST_CHECK(answer.limit == BK_LIMIT_UNDO_STEPS && answer.forgotten_records == 0);
        TEST_CHECK(self->document->version == version_before);
        return;
    }
    TEST_CHECK(self->document->changes_count == 0);
    model_accept(self, &plan, answer.forgotten_records);
}

// What comes from outside and is wrong is refused, and nothing changes.
static void model_invalid(model *self, source *from) {
    const version *now = &versions[self->version_now];
    const uint64_t version_before = self->document->version;
    const uint32_t place = source_take(from, now->size + 1U);
    blk_edit edit = {.start = place, .end = place, .text = (const uint8_t *)"x", .text_bytes = 1};
    const uint32_t kind = source_take(from, 3);
    if (kind == 0) {
        edit.end = now->size + 1U;
    } else if (kind == 1) {
        edit.text = (const uint8_t *)"\xC3";
    } else if (place < now->size && bk_utf8_is_tail(now->text[place])) {
        edit.end = now->size;
    } else {
        return;
    }
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_INVALID);
    TEST_CHECK(self->document->version == version_before);
}

static void model_check(const model *self) {
    document_check(self->document);
    const version *now = &versions[self->version_now];
    const bk_reader reader = bk_document_reader(self->document);
    text_check(&reader, now);
    TEST_CHECK(self->document->newline_is_pair == now->is_pair);
    TEST_CHECK(history_groups(self->document) == self->version_now);
    for (uint32_t index = 0; index < MODEL_SNAPSHOTS_MAX; index += 1) {
        if (self->snapshots[index] == NULL) continue;
        text_check(bk_snapshot_reader(self->snapshots[index]), &snapshot_versions[index]);
    }
}

static void model_step(model *self, source *from) {
    const uint32_t action = source_take(from, 36);
    if (action < 8) {
        model_type(self, from);
    } else if (action < 11) {
        model_backspace(self, from);
    } else if (action < 15) {
        model_replace(self, from, 40, 40);
    } else if (action < 17) {
        model_replace(self, from, 4000, 3000);
    } else if (action < 20) {
        model_edit_near_recovery(self, from);
    } else if (action < 22) {
        model_batch(self, from);
    } else if (action < 25) {
        model_undo(self, true);
    } else if (action < 27) {
        model_undo(self, false);
    } else if (action < 29) {
        model_snapshot(self, from);
    } else if (action == 29) {
        model_newline(self, from);
    } else if (action == 30) {
        model_invalid(self, from);
    } else if (action < 34) {
        model_undo_near_recovery(self, from);
    } else {
        model_replace(self, from, MODEL_TEXT_MAX, 10);
    }
    place_check(self, from);
}

static void model_open(model *self, source *from) {
    static const uint32_t limits[] = {3000, 9000, 20000, 40000};
    const uint32_t limit = limits[source_take(from, 4)];
    const uint32_t size = letters_make(from, source_take(from, limit / 4U) + 1U, outside_bytes,
        versions[0].text, &versions[0].size);
    const bk_document_options options = {
        .allocator = {.allocate = model_allocate, .release = model_release},
        .limits = {.text_bytes_max = limit,
            .undo_records_max = 1U + MODEL_EDITS_MAX + source_take(from, 40),
            .edits_max = 1U + source_take(from, MODEL_EDITS_MAX),
            .anchors_max = 64},
        .text = outside_bytes,
        .text_bytes = size,
    };
    *self = (model){.limit_bytes = limit, .version_count = 1};
    TEST_CHECK(bk_document_create(&options, &self->document) == BK_OK);
    // `document_check` sees that they are always between two letters.
    for (uint32_t index = 0; index < 8; index += 1) {
        const uint32_t place = boundary(&versions[0], source_take(from, versions[0].size + 1U));
        bk_anchor anchor;
        const bk_side side = index % 2U == 0 ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
        TEST_CHECK(bk_anchor_add(self->document, place, side, &anchor) == BK_OK);
    }
    versions[0].is_pair = self->document->newline_is_pair;
    // As after so many edits that the numbers which an app sees start again a little later.
    if (size % 2U == 0) self->document->content_count = UINT32_MAX - (size % 32U);
    self->document->content = self->document->content_count;
    versions[0].content = self->document->content;
}

void document_model_run(const uint8_t *actions, uint32_t action_bytes) {
    model self;
    source from = {.bytes = actions, .count = action_bytes, .at = 0};
    model_open(&self, &from);
    for (uint32_t step = 0; from.at < from.count; step += 1) {
        model_step(&self, &from);
        if (step % MODEL_CHECK_EVERY == 0) model_check(&self);
    }
    model_check(&self);
    bool is_held = false;
    for (uint32_t index = 0; index < MODEL_SNAPSHOTS_MAX; index += 1) {
        is_held = is_held || self.snapshots[index] != NULL;
    }
    if (is_held) TEST_CHECK(bk_document_destroy(self.document) == BK_BUSY);
    for (uint32_t index = 0; index < MODEL_SNAPSHOTS_MAX; index += 1) {
        if (self.snapshots[index] != NULL) bk_snapshot_release(self.snapshots[index]);
    }
    TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
}
