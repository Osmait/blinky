#include "features/completion.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "blinky.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_near.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"
#include "features/completion_typed.h"
#include "rules/grammar.h"
#include "text/anchors.h"
#include "text/change.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

bk_completion_limits bk_completion_usual_limits(uint32_t items_max) {
    BK_ASSERT(items_max > 0);
    BK_ASSERT(items_max <= UINT32_MAX / 64U);
    return (bk_completion_limits){
        .items_max = items_max,
        .text_bytes_max = items_max * 64U,
        .insert_bytes_max = 1U << 16U,
        .edits_max = 256,
        .typed_bytes_max = 1U << 16U,
        .letters_max = 256,
    };
}

// The follower is only for what is before a change.
static void completion_follow(void *context, const bk_reader *reader, const bk_change *change) {
    BK_ASSERT(context != NULL);
    BK_ASSERT(reader != NULL);
    (void)change;
}

bk_result bk_completion_create(bk_completion *self, bk_arena *arena,
    const bk_completion_limits *limits, bk_editor *editor, bk_completion_picks *picks) {
    BK_ASSERT(limits->insert_bytes_max > 0);
    BK_ASSERT(limits->insert_bytes_max <= UINT32_MAX / 2U);
    *self = (bk_completion){.editor = editor,
        .picks = picks,
        .settings = bk_completion_settings_usual(),
        .list = bk_completion_list_create(arena, limits->items_max, limits->text_bytes_max),
        .near = bk_completion_near_create(arena, limits->near_max),
        .typed = bk_completion_typed_create(
            arena, editor->cursors.count_max, limits->typed_bytes_max),
        .letters_max = limits->letters_max,
        .insert_bytes_max = limits->insert_bytes_max,
        .edits_max = limits->edits_max,
        .selected = BK_INDEX_NONE,
        .choice = BK_MARKER_NONE,
        .requested = UINT64_MAX,
        .late = {.item = BK_INDEX_NONE}};
    bk_completion_model_create(&self->model, arena, &self->list);
    self->letters = bk_arena_take(arena,
        (uint64_t)limits->letters_max * sizeof(bk_completion_letter),
        alignof(bk_completion_letter));
    self->edits = bk_arena_take(
        arena, (uint64_t)limits->edits_max * sizeof(blk_edit), alignof(blk_edit));
    self->line = bk_arena_take(arena, BK_COMPLETION_LINE_BYTES_MAX, 1);
    self->old_line = bk_arena_take(arena, BK_COMPLETION_LINE_BYTES_MAX, 1);
    self->insert = bk_arena_take(arena, (uint64_t)limits->insert_bytes_max * 2U, 1);
    if (self->line == NULL) return BK_OK; // It only measures.
    const bk_follower follower = {
        .context = self, .leave = bk_completion_leave, .follow = completion_follow};
    const bk_result result = bk_followers_add(editor->document, &follower);
    if (result == BK_OK) bk_completion_start(self);
    return result;
}

void bk_completion_close(bk_completion *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->line != NULL);
    // Nobody will read what the key has to do instead, and to know it the cursor is needed. It may
    // still be the one of the text before the last change.
    self->best.is_on = false;
    bk_completion_cancel(self);
    if (self->suffix.has_anchor) bk_anchor_remove(self->editor->document, self->suffix.anchor);
    self->suffix = (bk_completion_suffix){.is_on = false};
    bk_followers_remove(self->editor->document, self);
}
