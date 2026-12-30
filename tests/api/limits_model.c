#include "api/limits_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LIMITS_COUNT 14U
#define TEXT_MAX 256U
#define CURSORS_COUNT_MAX 4U
#define EDITS_COUNT_MAX 6U

typedef struct limits_case {
    const uint8_t *data;
    uint32_t left;
    uint8_t text[TEXT_MAX];
    uint32_t text_bytes;
    blk_selection selections[CURSORS_COUNT_MAX];
    uint32_t selections_count;
    uint32_t kind; // BLK_DO_..., or one of the three below.
    uint32_t flags;
    uint32_t way;
    const char *written;
    uint32_t written_bytes;
    blk_snippet_edit edits[EDITS_COUNT_MAX];
    uint32_t edits_count;
} limits_case;

#define KIND_SNIPPET 1000U
#define KIND_SNIPPET_EDITS 1001U
#define KIND_EDITS 1002U

typedef struct limits_all {
    uint32_t of[LIMITS_COUNT]; // By BLK_FULL_.
} limits_all;

static const limits_all large = {.of = {[BLK_FULL_TEXT] = 1048576,
                                     [BLK_FULL_UNDO_STEPS] = 4096,
                                     [BLK_FULL_ANCHORS] = 8192,
                                     [BLK_FULL_EDITS] = 4096,
                                     [BLK_FULL_EDITS_TEXT] = 65536,
                                     [BLK_FULL_LINE] = 4096,
                                     [BLK_FULL_SORT_LINES] = 4096,
                                     [BLK_FULL_FIND] = 4096,
                                     [BLK_FULL_SNIPPET_MARKERS] = 4096,
                                     [BLK_FULL_SNIPPET_BYTES] = 65536,
                                     [BLK_FULL_SNIPPET_EDITS] = 64}};

static uint32_t take(limits_case *self) {
    if (self->left == 0) return 0;
    const uint32_t byte = *self->data;
    self->data += 1;
    self->left -= 1;
    return byte;
}

static void text_take(limits_case *self) {
    static const char letters[] = "ab a\n\n\t(b}";
    const uint32_t count = take(self) % TEXT_MAX;
    for (uint32_t at = 0; at < count; at += 1) {
        self->text[at] = (uint8_t)letters[take(self) % (sizeof(letters) - 1U)];
    }
    self->text_bytes = count;
}

static void command_take(limits_case *self) {
    static const char *const texts[] = {"x", "one\ntwo\n", "$1a${2:bb}$0", "${1/(.*)/$1$1/}", "(",
        "${1:a${2:b${3:c}}}$1$2$3 and some more text\n"};
    static const uint32_t kinds[] = {BLK_DO_TYPE, BLK_DO_PASTE, BLK_DO_TAB, BLK_DO_INDENT,
        BLK_DO_OUTDENT, BLK_DO_COPY_LINES, BLK_DO_DUPLICATE, BLK_DO_MOVE_LINES, BLK_DO_SORT_LINES,
        BLK_DO_DELETE_DUPLICATES, BLK_DO_REVERSE_LINES, BLK_DO_JOIN_LINES, BLK_DO_CASE,
        BLK_DO_LINE_COMMENT, BLK_DO_BLOCK_COMMENT, BLK_DO_TRIM_WHITESPACE,
        BLK_DO_INDENTATION_TO_SPACES, BLK_DO_INDENTATION_TO_TABS, BLK_DO_REINDENT,
        BLK_DO_ADD_NEXT_MATCH, BLK_DO_SELECT_MATCHES, BLK_DO_DELETE_LEFT, BLK_DO_TRANSPOSE_LETTERS,
        BLK_DO_LINE_AFTER, KIND_SNIPPET, KIND_SNIPPET, KIND_SNIPPET_EDITS, BLK_DO_FINAL_BREAK,
        KIND_EDITS, KIND_EDITS, BLK_DO_WORD_DELETE_LEFT, BLK_DO_CUT, BLK_DO_MARK_SET};
    self->kind = kinds[take(self) % (sizeof(kinds) / sizeof(kinds[0]))];
    self->flags = self->kind == BLK_DO_TYPE && (take(self) & 1U) != 0 ? BLK_HOW_KEYBOARD : 0U;
    self->written = texts[take(self) % (sizeof(texts) / sizeof(texts[0]))];
    while (self->written[self->written_bytes] != '\0') self->written_bytes += 1;
    self->selections_count = 1U + (take(self) % CURSORS_COUNT_MAX);
    for (uint32_t at = 0; at < self->selections_count; at += 1) {
        self->selections[at] = (blk_selection){.anchor = take(self) % (self->text_bytes + 1U),
            .cursor = take(self) % (self->text_bytes + 1U)};
    }
    uint32_t place = 0;
    self->edits_count = 1U + (take(self) % EDITS_COUNT_MAX);
    for (uint32_t at = 0; at < self->edits_count; at += 1) {
        place += take(self) % (self->text_bytes - place + 1U);
        self->edits[at] = (blk_snippet_edit){.start = place,
            .end = place,
            .text = {.text = (const uint8_t *)self->written, .text_bytes = self->written_bytes}};
    }
}

static blk_result command_do(
    const limits_case *self, blk_editor *editor, blk_editor_answer *answer) {
    const uint8_t *text = (const uint8_t *)self->written;
    if (self->kind == KIND_SNIPPET || self->kind == KIND_SNIPPET_EDITS) {
        blk_snippet snippet = {.size = sizeof(snippet)};
        if (self->kind == KIND_SNIPPET) {
            snippet.text = (blk_piece){.text = text, .text_bytes = self->written_bytes};
        } else {
            snippet.edits = self->edits;
            snippet.edits_count = self->edits_count;
        }
        return blk_editor_snippet(editor, &snippet, answer);
    }
    if (self->kind == KIND_EDITS) {
        blk_edit edits[EDITS_COUNT_MAX];
        for (uint32_t at = 0; at < self->edits_count; at += 1) {
            edits[at] = (blk_edit){.start = self->edits[at].start,
                .end = self->edits[at].end,
                .text = text,
                .text_bytes = self->written_bytes};
        }
        return blk_editor_edit(editor, edits, self->edits_count, answer);
    }
    blk_editor_command command = {
        .size = sizeof(command), .kind = self->kind, .flags = self->flags};
    if (self->kind == BLK_DO_TYPE || self->kind == BLK_DO_PASTE) {
        command.text = text;
        command.text_bytes = self->written_bytes;
    }
    return blk_editor_do(editor, &command, answer);
}

// With an order of the app, a line is copied before it is compared.
static int32_t lines_order(
    void *context, const uint8_t *a, uint64_t a_bytes, const uint8_t *b, uint64_t b_bytes) {
    TEST_CHECK(context == NULL);
    const uint64_t least = a_bytes < b_bytes ? a_bytes : b_bytes;
    for (uint64_t at = 0; at < least; at += 1) {
        if (a[at] != b[at]) return a[at] < b[at] ? -1 : 1;
    }
    if (a_bytes == b_bytes) return 0;
    return a_bytes < b_bytes ? -1 : 1;
}

typedef struct limits_world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
} limits_world;

// A text and an editor of its own, with the selections of the case.
static void limits_open(limits_world *world, const limits_case *self, const limits_all *limits) {
    *world = (limits_world){.memory = {.allocations = 0}};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world->memory),
        .text = self->text,
        .text_bytes = self->text_bytes,
        .text_bytes_max = limits->of[BLK_FULL_TEXT],
        .undo_steps_max = limits->of[BLK_FULL_UNDO_STEPS],
        .edits_max = 64,
        .anchors_max = limits->of[BLK_FULL_ANCHORS]};
    TEST_CHECK(blk_document_create(&options, &world->document) == BLK_OK);
    const blk_editor_settings settings = {.size = sizeof(settings), .compare = lines_order};
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .settings = &settings,
        .cursors_max = CURSORS_COUNT_MAX,
        .allocator = app_allocator(&world->memory),
        .document = world->document,
        .edits_max = limits->of[BLK_FULL_EDITS],
        .text_bytes_max = limits->of[BLK_FULL_EDITS_TEXT],
        .line_bytes_max = limits->of[BLK_FULL_LINE],
        .compose_bytes_max = 64,
        .sort_lines_max = limits->of[BLK_FULL_SORT_LINES],
        .find_bytes_max = limits->of[BLK_FULL_FIND],
        .snippet_markers_max = limits->of[BLK_FULL_SNIPPET_MARKERS],
        .snippet_bytes_max = limits->of[BLK_FULL_SNIPPET_BYTES],
        .snippet_edits_max = limits->of[BLK_FULL_SNIPPET_EDITS]};
    TEST_CHECK(blk_editor_create(&editor_options, &world->editor) == BLK_OK);
    TEST_CHECK(
        blk_editor_select(world->editor, self->selections, self->selections_count, NULL) == BLK_OK);
}

static void limits_close(limits_world *world) {
    blk_editor_destroy(world->editor);
    TEST_CHECK(blk_document_destroy(world->document) == BLK_OK);
    TEST_CHECK(world->memory.alive == 0);
}

static blk_editor_answer command_try(
    const limits_case *self, const limits_all *limits, blk_result *result) {
    limits_world world;
    limits_open(&world, self, limits);
    blk_editor_answer answer = {.size = sizeof(answer), .limit_full = 99};
    *result = command_do(self, world.editor, &answer);
    limits_close(&world);
    return answer;
}

#define SEEN_TEXT_MAX 4096U
#define SEEN_STEPS 3U

// What a person sees after some letters, when they undo and redo.
typedef struct limits_seen {
    uint8_t text[SEEN_STEPS][SEEN_TEXT_MAX];
    uint64_t bytes[SEEN_STEPS];
    blk_selection selections[SEEN_STEPS][CURSORS_COUNT_MAX];
    uint32_t selections_count[SEEN_STEPS];
} limits_seen;

static void limits_look(limits_world *world, limits_seen *seen, uint32_t step) {
    const blk_text *text = blk_document_text(world->document);
    TEST_CHECK(step < SEEN_STEPS);
    TEST_CHECK(
        blk_text_read(text, 0, seen->text[step], SEEN_TEXT_MAX, &seen->bytes[step]) == BLK_OK);
    TEST_CHECK(seen->bytes[step] < SEEN_TEXT_MAX);
    seen->selections_count[step] = blk_editor_selections(
        world->editor, seen->selections[step], CURSORS_COUNT_MAX);
}

static void key_do(limits_world *world, uint32_t kind, const char *letter) {
    const blk_editor_command key = {.size = sizeof(key),
        .kind = kind,
        .flags = kind == BLK_DO_TYPE ? BLK_HOW_KEYBOARD : 0U,
        .text = (const uint8_t *)letter,
        .text_bytes = kind == BLK_DO_TYPE ? 1U : 0U};
    (void)blk_editor_do(world->editor, &key, NULL); // The limits may refuse this one too.
}

// Two letters of one word, with the command between them or without it. True if it was refused, and
// nothing that could be undone went away to make room.
static bool letters_try(
    const limits_case *self, const limits_all *limits, bool is_asked, limits_seen *seen) {
    limits_world world;
    limits_open(&world, self, limits);
    *seen = (limits_seen){.bytes = {0}};
    key_do(&world, BLK_DO_TYPE, "v");
    bool is_refused = false;
    if (is_asked) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result result = command_do(self, world.editor, &answer);
        is_refused = result == BLK_LIMIT_REACHED && answer.undo_forgotten == 0 &&
                     answer.is_edited == 0;
    }
    key_do(&world, BLK_DO_TYPE, "w");
    limits_look(&world, seen, 0);
    key_do(&world, BLK_DO_UNDO, NULL);
    limits_look(&world, seen, 1);
    key_do(&world, BLK_DO_REDO, NULL);
    limits_look(&world, seen, 2);
    limits_close(&world);
    return is_refused;
}

// What was refused changed nothing, so undo takes back as much as if nobody had asked for it.
static void refused_changes_nothing(const limits_case *self, const limits_all *limits) {
    static limits_seen with;
    static limits_seen without;
    if (!letters_try(self, limits, true, &with)) return;
    (void)letters_try(self, limits, false, &without);
    for (uint32_t step = 0; step < SEEN_STEPS; step += 1) {
        TEST_CHECK(with.bytes[step] == without.bytes[step]);
        TEST_CHECK(memcmp(with.text[step], without.text[step], (size_t)with.bytes[step]) == 0);
        const uint32_t count = with.selections_count[step];
        TEST_CHECK(count == without.selections_count[step]);
        for (uint32_t at = 0; at < count; at += 1) {
            const blk_selection *one = &with.selections[step][at];
            const blk_selection *other = &without.selections[step][at];
            TEST_CHECK(one->anchor == other->anchor && one->cursor == other->cursor);
        }
    }
}

static bool is_poor(blk_result result, const blk_editor_answer *answer) {
    TEST_CHECK((result == BLK_LIMIT_REACHED) == (answer->limit_full != BLK_FULL_NONE));
    TEST_CHECK((answer->limit_full == BLK_FULL_TEXT) == (answer->missing_bytes > 0));
    TEST_CHECK(answer->limit_full < LIMITS_COUNT);
    return result == BLK_LIMIT_REACHED;
}

uint32_t limits_model_run(const uint8_t *data, uint32_t size_bytes) {
    limits_case self = {.data = data, .left = size_bytes};
    text_take(&self);
    command_take(&self);
    limits_all now = large;
    now.of[BLK_FULL_TEXT] = self.text_bytes + 1U + take(&self);
    now.of[BLK_FULL_UNDO_STEPS] = 1U + (take(&self) % 8U);
    // With fewer than two for each cursor, which it asks for, some of them stay in their column.
    now.of[BLK_FULL_ANCHORS] = 1U + (take(&self) % 32U);
    now.of[BLK_FULL_EDITS] = CURSORS_COUNT_MAX + (take(&self) % 8U);
    now.of[BLK_FULL_EDITS_TEXT] = 1U + take(&self);
    now.of[BLK_FULL_LINE] = 1U + (take(&self) % 16U);
    now.of[BLK_FULL_SORT_LINES] = 1U + (take(&self) % 8U);
    now.of[BLK_FULL_FIND] = 1U + (take(&self) % 8U);
    now.of[BLK_FULL_SNIPPET_MARKERS] = 2U + (take(&self) % 32U);
    now.of[BLK_FULL_SNIPPET_BYTES] = 1U + (take(&self) % 64U);
    now.of[BLK_FULL_SNIPPET_EDITS] = 1U + (take(&self) % 4U);
    uint32_t seen = 0;
    blk_result result = BLK_OK;
    refused_changes_nothing(&self, &now);
    blk_editor_answer answer = command_try(&self, &now, &result);
    while (is_poor(result, &answer)) {
        const uint32_t full = answer.limit_full;
        TEST_CHECK((seen & (1U << full)) == 0); // It is large already.
        seen |= 1U << full;
        TEST_CHECK(large.of[full] > 0);
        limits_all only = large;
        only.of[full] = now.of[full];
        refused_changes_nothing(&self, &only);
        answer = command_try(&self, &only, &result);
        TEST_CHECK(is_poor(result, &answer));
        TEST_CHECK(answer.limit_full == full);
        now.of[full] = large.of[full];
        answer = command_try(&self, &now, &result);
    }
    return seen;
}
