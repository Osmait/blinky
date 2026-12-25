#include "api/limits_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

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
    uint32_t kind; // BLK_DO_..., or one of the two below.
    uint32_t flags;
    uint32_t way;
    const char *written;
    uint32_t written_bytes;
    blk_snippet_edit edits[EDITS_COUNT_MAX];
    uint32_t edits_count;
} limits_case;

#define KIND_SNIPPET 1000U
#define KIND_SNIPPET_EDITS 1001U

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
        BLK_DO_LINE_AFTER, KIND_SNIPPET, KIND_SNIPPET, KIND_SNIPPET_EDITS, BLK_DO_FINAL_BREAK};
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

// In a text and an editor of its own.
static blk_editor_answer command_try(
    const limits_case *self, const limits_all *limits, blk_result *result) {
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = self->text,
        .text_bytes = self->text_bytes,
        .text_bytes_max = limits->of[BLK_FULL_TEXT],
        .undo_steps_max = limits->of[BLK_FULL_UNDO_STEPS],
        .edits_max = 64,
        .anchors_max = limits->of[BLK_FULL_ANCHORS]};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_editor_settings settings = {.size = sizeof(settings), .compare = lines_order};
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .settings = &settings,
        .cursors_max = CURSORS_COUNT_MAX,
        .allocator = app_allocator(&memory),
        .document = document,
        .edits_max = limits->of[BLK_FULL_EDITS],
        .text_bytes_max = limits->of[BLK_FULL_EDITS_TEXT],
        .line_bytes_max = limits->of[BLK_FULL_LINE],
        .compose_bytes_max = 64,
        .sort_lines_max = limits->of[BLK_FULL_SORT_LINES],
        .find_bytes_max = limits->of[BLK_FULL_FIND],
        .snippet_markers_max = limits->of[BLK_FULL_SNIPPET_MARKERS],
        .snippet_bytes_max = limits->of[BLK_FULL_SNIPPET_BYTES],
        .snippet_edits_max = limits->of[BLK_FULL_SNIPPET_EDITS]};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&editor_options, &editor) == BLK_OK);
    TEST_CHECK(blk_editor_select(editor, self->selections, self->selections_count, NULL) == BLK_OK);
    blk_editor_answer answer = {.size = sizeof(answer), .limit_full = 99};
    *result = command_do(self, editor, &answer);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
    return answer;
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
    // The editor needs some of them for its cursors.
    now.of[BLK_FULL_ANCHORS] = (4U * CURSORS_COUNT_MAX) + 2U + (take(&self) % 16U);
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
    blk_editor_answer answer = command_try(&self, &now, &result);
    while (is_poor(result, &answer)) {
        const uint32_t full = answer.limit_full;
        TEST_CHECK((seen & (1U << full)) == 0); // It is large already.
        seen |= 1U << full;
        TEST_CHECK(large.of[full] > 0);
        limits_all only = large;
        only.of[full] = now.of[full];
        answer = command_try(&self, &only, &result);
        TEST_CHECK(is_poor(result, &answer));
        TEST_CHECK(answer.limit_full == full);
        now.of[full] = large.of[full];
        answer = command_try(&self, &now, &result);
    }
    return seen;
}
