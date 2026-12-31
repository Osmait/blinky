#include "api/command_world.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include "growth/sweep_commands.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static app_memory languages_memory;
static blk_languages *languages;

void command_languages_open(void) {
    const blk_allocator allocator = app_allocator(&languages_memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript(), blk_grammar_ruby()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 2, &languages) == BLK_OK);
}

void command_languages_close(void) {
    blk_languages_destroy(languages);
    TEST_CHECK(languages_memory.alive == 0);
}

static blk_result author_fits(void *context, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    const command_world *self = context;
    TEST_CHECK(edits != NULL || count == 0);
    TEST_CHECK(more_written < UINT32_MAX && more_deleted < UINT32_MAX);
    return count + more_edits <= self->author_left ? BLK_OK : BLK_LIMIT_REACHED;
}

static uint32_t author_change(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts) {
    command_world *self = context;
    TEST_CHECK(starts <= 1);
    TEST_CHECK(self->author_left > 0);
    const uint32_t before = self->author_count;
    self->author_count += (uint32_t)(end - start + written_bytes);
    self->author_left -= 1;
    return before;
}

/// Nobody undoes with it here: `together_test` does.
static blk_result author_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    TEST_CHECK(context != NULL && missing_bytes != NULL);
    TEST_CHECK(first < end && flags <= 7U);
    *missing_bytes = 0;
    return BLK_LIMIT_REACHED;
}

static uint32_t limit_or(room_limit limit, room_limit which, uint32_t value, uint32_t enough) {
    return limit == which ? value : enough;
}

bool command_world_open(
    command_world *self, blk_piece text, uint32_t language, room_limit limit, uint32_t value) {
    *self = (command_world){.document = NULL, .limit = limit};
    const blk_allocator allocator = app_allocator(&self->memory);
    const uint64_t bytes = text.text_bytes;
    const uint32_t room = limit_or(limit, ROOM_TEXT, value, 65536);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = text.text,
        .text_bytes = bytes,
        .text_bytes_max = bytes + room,
        .undo_steps_max = limit_or(limit, ROOM_UNDO_STEPS, value, 256),
        .edits_max = 16,
        .anchors_max = limit_or(limit, ROOM_ANCHORS, value, 1024)};
    if (blk_document_create(&document, &self->document) != BLK_OK) return false;
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = COMMAND_CURSORS,
        .allocator = allocator,
        .document = self->document,
        .edits_max = limit_or(limit, ROOM_EDITS, value, 256),
        .text_bytes_max = limit_or(limit, ROOM_EDITS_TEXT, value, 4096),
        .undo_groups_max = limit_or(limit, ROOM_GROUPS, value, 16),
        .undo_selections_max = limit_or(limit, ROOM_SELECTIONS, value, 128),
        .line_bytes_max = limit_or(limit, ROOM_LINE, value, 1024),
        .closed_max = limit_or(limit, ROOM_CLOSED, value, 32),
        .compose_bytes_max = limit_or(limit, ROOM_COMPOSE, value, 1024),
        .sort_lines_max = limit_or(limit, ROOM_SORT_LINES, value, 64),
        .cursor_undo_selections_max = limit_or(limit, ROOM_CURSOR_UNDO, value, 128),
        .find_bytes_max = limit_or(limit, ROOM_FIND, value, 256),
        .snippet_markers_max = 64,
        .snippet_bytes_max = 256,
        .snippet_edits_max = 4,
        .linked_ranges_max = 4};
    if (blk_editor_create(&editor, &self->editor) != BLK_OK) {
        TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
        TEST_CHECK(self->memory.alive == 0);
        return false;
    }
    TEST_CHECK(blk_editor_language_set(self->editor, languages, language) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = allocator,
        .languages = languages,
        .document = self->document,
        .language = language};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = allocator,
        .colours = self->colours,
        .document = self->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
    TEST_CHECK(blk_growing_create(&allocator, COMMAND_CURSORS, &self->growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(self->editor, self->growing, 0) == BLK_OK);
    // Undo only gives the selections back to the editor where the person is.
    blk_editor_focus_set(self->editor, 1);
    self->has_author = limit == ROOM_AUTHOR;
    self->author_left = value;
    const blk_author author = {.size = sizeof(author),
        .context = self,
        .fits = author_fits,
        .change = author_change,
        .undo = author_undo};
    if (self->has_author) {
        TEST_CHECK(blk_document_author_set(self->document, &author) == BLK_OK);
    }
    return true;
}

void command_world_close(command_world *self) {
    if (self->has_author) {
        TEST_CHECK(blk_document_author_set(self->document, NULL) == BLK_OK);
    }
    TEST_CHECK(blk_editor_growing_set(self->editor, NULL, 0) == BLK_OK);
    blk_growing_destroy(self->growing);
    TEST_CHECK(blk_editor_brackets_set(self->editor, NULL) == BLK_OK);
    blk_document_brackets_destroy(self->brackets);
    TEST_CHECK(blk_editor_colours_set(self->editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

void command_world_see(const command_world *self, command_seen *seen) {
    *seen = (command_seen){.text_bytes = 0};
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(blk_text_end(text).byte <= COMMAND_TEXT_BYTES);
    TEST_CHECK(blk_text_read(text, 0, seen->text, COMMAND_TEXT_BYTES, &seen->text_bytes) == BLK_OK);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    seen->version = info.version;
    seen->selections_count = blk_editor_selections(self->editor, seen->selections, COMMAND_CURSORS);
    TEST_CHECK(seen->selections_count <= COMMAND_CURSORS);
}

bool command_seen_is_text(const command_seen *left, const command_seen *right) {
    return left->text_bytes == right->text_bytes &&
           memcmp(left->text, right->text, (size_t)left->text_bytes) == 0;
}

bool command_seen_is_same(const command_seen *left, const command_seen *right) {
    if (!command_seen_is_text(left, right) || left->selections_count != right->selections_count)
        return false;
    for (uint32_t index = 0; index < left->selections_count; index += 1) {
        const blk_selection *one = &left->selections[index];
        const blk_selection *other = &right->selections[index];
        if (one->anchor != other->anchor || one->cursor != other->cursor) return false;
    }
    return true;
}

/// A third of the way to the end, or a little less if that is inside of a letter.
static uint64_t third_of(const command_world *self) {
    const blk_text *text = blk_document_text(self->document);
    uint64_t at = blk_text_end(text).byte / 3U;
    uint8_t byte = 0;
    uint64_t bytes = 0;
    while (at > 0) {
        TEST_CHECK(blk_text_read(text, at, &byte, 1, &bytes) == BLK_OK);
        if ((byte & 0xC0U) != 0x80U) break;
        at -= 1;
    }
    return at;
}

blk_result command_world_do(command_world *self, const sweep_command *command,
    blk_editor_answer *answer, uint64_t skipped) {
    const char *text = command->text == NULL ? "" : command->text;
    TEST_CHECK(skipped <= strlen(text));
    *answer = (blk_editor_answer){.size = sizeof(*answer)};
    const blk_editor_command asked = {.size = sizeof(asked),
        .kind = command->kind,
        .flags = command->flags,
        .way = command->way,
        .text = (const uint8_t *)&text[skipped],
        .text_bytes = strlen(text) - skipped,
        .from = third_of(self)}; // To the start.
    TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
    blk_result done = blk_editor_do(self->editor, &asked, answer);
    while (done == BLK_NEEDS_TOKENS) {
        const blk_editor_command go = {
            .size = sizeof(go), .kind = BLK_DO_SEQUENCE_CONTINUE, .flags = command->flags};
        TEST_CHECK(answer->is_open == 1);
        TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
        done = blk_editor_do(self->editor, &go, answer);
    }
    return done;
}

/// A snippet that is open, in its first place, or in the second one to go back.
static blk_result prepare_snippet(command_world *self, uint32_t kind) {
    const char *text = self->has_transform ? "${1:one} ${1/(o)/X/} ${2:two}$0"
                                           : "${1:one} ${2:two}$0";
    const blk_snippet snippet = {.size = sizeof(snippet),
        .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)}};
    blk_editor_answer answer = {.size = sizeof(answer)};
    const sweep_command next = {.kind = BLK_DO_SNIPPET_NEXT};
    const blk_result done = blk_editor_snippet(self->editor, &snippet, &answer);
    if (done != BLK_OK || kind != BLK_DO_SNIPPET_PREVIOUS) return done;
    return command_world_do(self, &next, &answer, 0);
}

/// A mark, and the cursor goes to another place.
static blk_result prepare_mark(command_world *self) {
    blk_editor_answer answer;
    const sweep_command mark = {.kind = BLK_DO_MARK_SET};
    const sweep_command top = {.kind = BLK_DO_TOP};
    const blk_result done = command_world_do(self, &mark, &answer, 0);
    return done == BLK_LIMIT_REACHED ? done : command_world_do(self, &top, &answer, 0);
}

bool command_world_prepare(command_world *self, uint32_t kind) {
    blk_editor_answer answer;
    blk_result done = BLK_OK;
    const sweep_command typed = {.kind = BLK_DO_TYPE, .text = "a"};
    const sweep_command right = {.kind = BLK_DO_RIGHT};
    const sweep_command undo = {.kind = BLK_DO_UNDO};
    const sweep_command back = {.kind = BLK_DO_CURSOR_UNDO};
    const sweep_command start = {.kind = BLK_DO_COMPOSE_START, .flags = BLK_HOW_KEYBOARD};
    const sweep_command grow = {.kind = BLK_DO_GROW};
    if (kind == BLK_DO_SHRINK) done = command_world_do(self, &grow, &answer, 0);
    if (kind >= BLK_DO_SNIPPET_NEXT && kind <= BLK_DO_SNIPPET_LEAVE) {
        done = prepare_snippet(self, kind);
    }
    if (kind > BLK_DO_MARK_SET && kind <= BLK_DO_MARK_CANCEL) done = prepare_mark(self);
    if (kind == BLK_DO_UNDO || kind == BLK_DO_REDO)
        done = command_world_do(self, &typed, &answer, 0);
    if (done == BLK_LIMIT_REACHED) return false;
    if (kind == BLK_DO_REDO) done = command_world_do(self, &undo, &answer, 0);
    if (kind == BLK_DO_CURSOR_UNDO || kind == BLK_DO_CURSOR_REDO) {
        done = command_world_do(self, &right, &answer, 0);
    }
    if (kind == BLK_DO_CURSOR_REDO) done = command_world_do(self, &back, &answer, 0);
    if (kind == BLK_DO_COMPOSE || kind == BLK_DO_COMPOSE_END) {
        done = command_world_do(self, &start, &answer, 0);
    }
    return done != BLK_LIMIT_REACHED; // Nothing to do is the same with any room.
}
