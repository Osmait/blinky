// The keys of a person that delete, which go on with the records of undo of the key before.
#include "text/edit.h"

#include "blinky.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CURSORS 12U
#define APART 60U
#define KEYS 25U
#define TEXT_BYTES_MAX 256U

// Delete takes out what is after the cursor, and Backspace what is before it. Both make one record
// longer for each cursor (#262).
static void every_way_to_delete_makes_one_record_each(void) {
    static char text[(CURSORS * APART) + 1U];
    for (uint32_t at = 0; at < CURSORS * APART; at += 1) text[at] = (char)('a' + (char)(at % 23U));
    for (uint32_t way = 0; way < 2; way += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, text, 65536);
        bk_answer answer;
        for (uint32_t key = 0; key < KEYS; key += 1) {
            blk_edit edits[CURSORS];
            for (uint32_t index = 0; index < CURSORS; index += 1) {
                // The cursors before this one took out a letter in each key too.
                const uint32_t place = (APART * index) + (APART / 2U) - (index * key);
                const uint32_t start = way == 0 ? place : place - key - 1U;
                edits[index] = (blk_edit){.start = start, .end = start + 1U};
            }
            const bk_edit_batch batch = {
                .edits = edits, .count = CURSORS, .forgets = true, .continues = key > 0};
            TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
            TEST_CHECK(document->history.undo_count == CURSORS);
            document_check(document);
        }
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        const bk_reader reader = bk_document_reader(document);
        app_text_check(&reader, text);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// A document, and the text that it should have.
typedef struct world {
    bk_document *document;
    char text[TEXT_BYTES_MAX];
    uint32_t places[CURSORS]; // Of the cursors, from left to right.
    uint32_t count;
} world;

static void text_replace(char *text, uint32_t start, uint32_t end, const char *with) {
    const size_t after = strlen(&text[end]) + 1U;
    const size_t written = strlen(with);
    TEST_CHECK(start + written + after <= TEXT_BYTES_MAX);
    (void)memmove(&text[start + written], &text[end], after);
    for (size_t at = 0; at < written; at += 1) text[start + at] = with[at];
}

// Deletes to one side at every cursor, or types a letter. Those that meet are one from then on.
static void world_key(world *self, uint32_t key, bool continues) {
    const uint32_t size = (uint32_t)strlen(self->text);
    blk_edit edits[CURSORS];
    uint32_t count = 0;
    uint32_t end = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const uint32_t place = self->places[index];
        const bool is_first = count == 0;
        uint32_t start = place;
        uint32_t stop = place;
        if (key < 2 && place < size) stop += 1U;
        if (key == 2 && place > 0) start -= 1U;
        if (!is_first && start < end) start = end;
        if (!is_first && (stop < start || place == self->places[index - 1U])) continue;
        edits[count] = (blk_edit){.start = start,
            .end = stop,
            .text = (const uint8_t *)"X",
            .text_bytes = key == 3 ? 1U : 0U};
        end = stop;
        count += 1;
    }
    const bk_edit_batch batch = {
        .edits = edits, .count = count, .forgets = true, .continues = continues};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
    for (uint32_t index = count; index > 0; index -= 1) {
        const blk_edit *edit = &edits[index - 1U];
        text_replace(self->text, (uint32_t)edit->start, (uint32_t)edit->end, key == 3 ? "X" : "");
    }
    uint32_t shift = 0; // It goes around zero, and comes back.
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t written = (uint32_t)edits[index].text_bytes;
        self->places[index] = (uint32_t)edits[index].start + shift + written;
        shift += written - (uint32_t)(edits[index].end - edits[index].start);
    }
    self->count = count;
}

static void world_check(const world *self) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, self->text);
    document_check(self->document);
}

// Any keys one after the other are one step, and going back and forth over it gives the texts.
static void any_keys_are_undone(void) {
    for (uint32_t seed = 0; seed < 400; seed += 1) {
        test_random random = {.state = seed};
        app_memory memory = {.allocations = 0};
        static world self;
        static world before;
        self = (world){.text = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWYZ0123456789"};
        self.document = app_document(&memory, self.text, 65536);
        bk_answer answer;
        for (uint32_t step = 0; step < 4; step += 1) {
            before = self;
            const uint32_t size = (uint32_t)strlen(self.text);
            const uint32_t wanted = 1U + (test_random_next(&random) % 5U);
            const uint32_t apart = (size / wanted) + 1U;
            self.count = 0;
            for (uint32_t place = test_random_next(&random) % apart; place <= size;
                place += 1U + (test_random_next(&random) % apart)) {
                if (self.count == CURSORS) break;
                self.places[self.count] = place;
                self.count += 1;
            }
            const uint32_t keys = 1U + (test_random_next(&random) % 12U);
            const uint64_t version = self.document->version;
            for (uint32_t key = 0; key < keys; key += 1) {
                // A key that changes nothing, as at an end of the text, does not open the step.
                const bool continues = self.document->version != version;
                world_key(&self, test_random_next(&random) % (step == 0 ? 3U : 4U), continues);
                world_check(&self);
            }
            if (self.document->version == version) continue;
            TEST_CHECK(bk_document_undo(self.document, &answer) == BK_OK);
            world_check(&before);
            TEST_CHECK(bk_document_redo(self.document, &answer) == BK_OK);
            world_check(&self);
        }
        TEST_CHECK(bk_document_destroy(self.document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_way_to_delete_makes_one_record_each),
        TEST_CASE(any_keys_are_undone),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
