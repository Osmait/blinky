#include "api/editor_edit_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define CURSORS_MAX 6U
#define EDITS_MAX 8U
#define TEXT_MAX 8192U
#define STEPS_MAX 12U

typedef struct edit_app {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} edit_app;

typedef struct edit_seen {
    uint8_t text[TEXT_MAX];
    uint64_t size;
    blk_selection selections[CURSORS_MAX];
    uint32_t selections_count;
} edit_seen;

typedef struct edit_script {
    const uint8_t *data;
    uint32_t left;
    edit_app through; // Its editor.
    edit_app beside;
    edit_seen before;
    edit_seen after;
    edit_seen other;
    uint8_t by_hand[TEXT_MAX];
    uint64_t by_hand_size;
    blk_edit edits[EDITS_MAX]; // In the order of the text.
    uint32_t edits_count;
} edit_script;

static uint32_t edit_take(edit_script *self) {
    if (self->left == 0) return 0;
    const uint32_t byte = *self->data;
    self->data += 1;
    self->left -= 1;
    return byte;
}

static void edit_open(edit_app *self) {
    self->memory = (app_memory){.allocations = 0};
    static const char text[] = "one two\n\tthree\n\nfour five six\n";
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = sizeof(text) - 1U,
        .text_bytes_max = 1U << 20U,
        .undo_steps_max = 4096,
        .edits_max = 64,
        .anchors_max = 1024};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS_MAX,
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        .edits_max = CURSORS_MAX + EDITS_MAX};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    // Undo gives back the cursors to the editor that has the keyboard.
    blk_editor_focus_set(self->editor, 1);
}

static void edit_close(edit_app *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void edit_look(const edit_app *self, edit_seen *seen) {
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, seen->text, TEXT_MAX,
                   &seen->size) == BLK_OK);
    TEST_CHECK(seen->size < TEXT_MAX);
    seen->selections_count = blk_editor_selections(self->editor, seen->selections, CURSORS_MAX);
    TEST_CHECK(seen->selections_count > 0 && seen->selections_count <= CURSORS_MAX);
}

static bool edit_text_is(const edit_seen *seen, const uint8_t *text, uint64_t size) {
    return seen->size == size && memcmp(seen->text, text, (size_t)size) == 0;
}

static void edit_seen_same(const edit_seen *a, const edit_seen *b) {
    TEST_CHECK(edit_text_is(a, b->text, b->size));
    TEST_CHECK(a->selections_count == b->selections_count);
    for (uint32_t at = 0; at < a->selections_count; at += 1) {
        TEST_CHECK(a->selections[at].anchor == b->selections[at].anchor);
        TEST_CHECK(a->selections[at].cursor == b->selections[at].cursor);
    }
}

static void edit_select(edit_script *self) {
    blk_selection selections[CURSORS_MAX];
    const uint32_t count = 1U + (edit_take(self) % CURSORS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        selections[at].anchor = edit_take(self) % (self->before.size + 1U);
        const bool is_empty = (edit_take(self) & 1U) != 0;
        selections[at].cursor = is_empty ? selections[at].anchor
                                         : edit_take(self) % (self->before.size + 1U);
    }
    // Where two overlap, the one that was added last says where the joined one points to, and undo
    // gives back cursors without saying which it was. From one cursor, both editors know the same.
    const blk_selection start = {.anchor = 0, .cursor = 0};
    TEST_CHECK(blk_editor_select(self->through.editor, &start, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_select(self->beside.editor, &start, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_select(self->through.editor, selections, count, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_select(self->beside.editor, selections, count, NULL) == BLK_OK);
    edit_look(&self->through, &self->before);
}

// Without two that touch: which of them goes first is another matter.
static void edit_some(edit_script *self) {
    static const char *const texts[] = {"", "x", "two\nlines", "\n", "  "};
    self->edits_count = 0;
    uint64_t from = 0;
    const uint32_t count = 1U + (edit_take(self) % EDITS_MAX);
    for (uint32_t at = 0; at < count && from <= self->before.size; at += 1) {
        const uint64_t start = from + (edit_take(self) % 8U);
        const uint64_t end = start + (edit_take(self) % 6U);
        if (end > self->before.size) break;
        const char *text = texts[edit_take(self) % (sizeof(texts) / sizeof(texts[0]))];
        self->edits[self->edits_count] = (blk_edit){.start = start,
            .end = end,
            .text = (const uint8_t *)text,
            .text_bytes = strlen(text),
            .flags = (edit_take(self) & 1U) != 0 ? BLK_EDIT_MOVES_ANCHORS : 0U};
        self->edits_count += 1;
        from = end + 1U;
    }
}

static void edit_by_hand(edit_script *self) {
    uint8_t *text = self->by_hand;
    uint64_t size = self->before.size;
    memcpy(text, self->before.text, (size_t)size);
    for (uint32_t at = self->edits_count; at > 0; at -= 1) {
        const blk_edit *one = &self->edits[at - 1U];
        const uint64_t bytes = one->text_bytes;
        TEST_CHECK(size + bytes < TEXT_MAX);
        memmove(&text[one->start + bytes], &text[one->end], (size_t)(size - one->end));
        if (bytes > 0) memcpy(&text[one->start], one->text, (size_t)bytes);
        size = size + bytes - (one->end - one->start);
    }
    self->by_hand_size = size;
}

/// Undo gives back the text and the cursors. Redo gives back the text, and nobody saved where its
/// cursors went: the ones that there are now move with it, as the ones of an editor that writes
/// nothing. As Monaco, after `executeEdits` without selections.
static void edit_undo_and_redo(edit_script *self) {
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(self->through.editor, &undo, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo(self->beside.document, NULL) == BLK_OK);
    edit_look(&self->through, &self->other);
    edit_seen_same(&self->other, &self->before);
    edit_select(self); // In other places than undo left them.
    const blk_editor_command redo = {.size = sizeof(redo), .kind = BLK_DO_REDO};
    TEST_CHECK(blk_editor_do(self->through.editor, &redo, NULL) == BLK_OK);
    TEST_CHECK(blk_document_redo(self->beside.document, NULL) == BLK_OK);
    edit_look(&self->through, &self->other);
    TEST_CHECK(edit_text_is(&self->other, self->after.text, self->after.size));
    edit_look(&self->beside, &self->after);
    edit_seen_same(&self->other, &self->after);
}

static void edit_step(edit_script *self) {
    edit_look(&self->through, &self->before);
    edit_select(self);
    edit_some(self);
    edit_by_hand(self);
    // The app of an editor may give them in any order.
    blk_edit mixed[EDITS_MAX];
    const uint32_t first = edit_take(self) % EDITS_MAX;
    for (uint32_t at = 0; at < self->edits_count; at += 1) {
        mixed[at] = self->edits[(first + at) % self->edits_count];
    }
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_result result = blk_editor_edit(
        self->through.editor, mixed, self->edits_count, &answer);
    const bool changes = !edit_text_is(&self->before, self->by_hand, self->by_hand_size);
    TEST_CHECK(result == BLK_OK || (result == BLK_NOTHING_TO_DO && !changes));
    TEST_CHECK(answer.is_edited == 1 || !changes);
    const blk_command command = {
        .size = sizeof(command), .edits = self->edits, .count = self->edits_count};
    TEST_CHECK(blk_document_edit(self->beside.document, &command, NULL) == BLK_OK);
    edit_look(&self->through, &self->after);
    TEST_CHECK(edit_text_is(&self->after, self->by_hand, self->by_hand_size));
    edit_look(&self->beside, &self->other);
    edit_seen_same(&self->after, &self->other);
    if (answer.is_edited == 0) return;
    edit_undo_and_redo(self);
}

void editor_edit_model_run(const uint8_t *data, uint32_t size_bytes) {
    static edit_script self;
    self = (edit_script){.data = data, .left = size_bytes};
    edit_open(&self.through);
    edit_open(&self.beside);
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) edit_step(&self);
    edit_close(&self.beside);
    edit_close(&self.through);
}
