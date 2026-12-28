// A document whose undo somebody else keeps does the same as one that keeps it.
#include "text/author.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/keeper.h"
#include "text/line_edits.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX (1U << 16U)
#define EDITS_MAX 6U
#define ROUNDS 40U
#define STEPS 150U

static keeper author;

static void close(bk_document *document) {
    if (bk_author_is_on(document)) {
        TEST_CHECK(bk_document_destroy(document) == BK_BUSY);
        TEST_CHECK(bk_author_set(document, NULL) == BK_OK);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The same with and without an author ------------------------------------------------------------

typedef struct pair {
    bk_document *plain;
    bk_document *kept;
    uint64_t contents[2][STEPS];
    bk_step steps[2]; // One that is asked for after each command.
    uint32_t depth;   // In which group of undo it is. Zero if there is none.
    bool is_undone;
    bool is_lost; // Something else was written when it was undone.
} pair;

static void texts_check(const bk_document *plain, const bk_document *kept) {
    static uint8_t texts[2][TEXT_MAX];
    const bk_reader first = bk_document_reader(plain);
    const bk_reader second = bk_document_reader(kept);
    const uint64_t size = bk_reader_copy(&first, (bk_byte){0}, texts[0], TEXT_MAX);
    TEST_CHECK(size == bk_reader_end(&first).of[BK_SUM_BYTES]);
    TEST_CHECK(size == bk_reader_end(&second).of[BK_SUM_BYTES]);
    TEST_CHECK(bk_reader_copy(&second, (bk_byte){0}, texts[1], TEXT_MAX) == size);
    TEST_CHECK(memcmp(texts[0], texts[1], (size_t)size) == 0);
}

static void pair_check(pair *self, uint32_t step) {
    const bk_document *plain = self->plain;
    const bk_document *kept = self->kept;
    texts_check(plain, kept);
    TEST_CHECK(plain->newline_is_pair == kept->newline_is_pair);
    TEST_CHECK(plain->is_group_open == kept->is_group_open);
    TEST_CHECK(bk_history_has_undo(&plain->history) == bk_history_has_undo(&kept->history));
    TEST_CHECK(bk_history_has_redo(&plain->history) == bk_history_has_redo(&kept->history));
    TEST_CHECK(kept->history.trees == 0);
    document_check(kept);
    // The numbers are not the same ones, but they say the same: which texts are equal.
    self->contents[0][step] = plain->content;
    self->contents[1][step] = kept->content;
    for (uint32_t before = 0; before < step; before += 1) {
        TEST_CHECK((self->contents[0][before] == plain->content) ==
                   (self->contents[1][before] == kept->content));
    }
}

static void pair_edit(pair *self, test_random *random, uint32_t tag) {
    blk_edit edits[EDITS_MAX];
    const uint32_t count = line_edits(self->plain, random, edits, EDITS_MAX);
    const bk_edit_batch batch = {.edits = edits,
        .count = count,
        .tag = tag,
        .continues = test_random_next(random) % 3U > 0,
        .forgets = true};
    bk_answer plain;
    bk_answer kept;
    TEST_CHECK(bk_document_edit(self->plain, &batch, &plain) == BK_OK);
    const uint64_t version = self->kept->version;
    TEST_CHECK(bk_document_edit(self->kept, &batch, &kept) == BK_OK);
    TEST_CHECK(self->kept->version <= version + 1U);
}

// Somebody who types, with one or several cursors.
static void pair_type(pair *self, test_random *random) {
    const bk_reader reader = bk_document_reader(self->plain);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    uint32_t at = test_random_next(random) % (size + 1U);
    while (!bk_reader_is_place(&reader, at)) at -= 1;
    const uint32_t letters = 1U + (test_random_next(random) % 4U);
    for (uint32_t letter = 0; letter < letters; letter += 1) {
        const blk_edit edit = {.start = at + letter,
            .end = at + letter,
            .text = (const uint8_t *)"k",
            .text_bytes = 1};
        const bk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = letter > 0, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(self->plain, &batch, &answer) == BK_OK);
        TEST_CHECK(bk_document_edit(self->kept, &batch, &answer) == BK_OK);
    }
}

static void pair_go(pair *self, bool is_redo) {
    bk_answer plain;
    bk_answer kept;
    const uint64_t version = self->kept->version;
    const bk_result room = bk_document_undo_room(self->kept, is_redo, &kept);
    TEST_CHECK(self->kept->version == version);
    const bk_result first = is_redo ? bk_document_redo(self->plain, &plain)
                                    : bk_document_undo(self->plain, &plain);
    const bk_result second = is_redo ? bk_document_redo(self->kept, &kept)
                                     : bk_document_undo(self->kept, &kept);
    TEST_CHECK(first == second);
    TEST_CHECK(room == second);
    TEST_CHECK(plain.tag == kept.tag);
    if (first != BK_OK) return;
    TEST_CHECK(self->kept->version > version);
    TEST_CHECK(self->kept->changes_since == version);
}

static uint32_t groups_of(const bk_document *document) {
    uint32_t groups = 0;
    for (uint32_t index = 0; index < document->history.undo_count; index += 1) {
        const bk_record *record = bk_history_at(&document->history, index);
        groups += (record->flags & BK_RECORD_OPENS) != 0 ? 1U : 0U;
    }
    return groups;
}

// Whether a step was taken back, known without any number of the text.
static void pair_ask(pair *self, test_random *random, bool is_edit, const uint64_t before[2]) {
    const uint32_t groups = groups_of(self->plain);
    const bool has_changed = self->plain->content != before[0];
    if (is_edit && has_changed && self->is_undone) self->is_lost = true;
    if (!self->is_lost) self->is_undone = groups < self->depth;
    if (is_edit && has_changed && test_random_next(random) % 4U == 0) {
        self->steps[0] = bk_document_step(self->plain, before[0], BK_RECORD_PROPOSAL);
        self->steps[1] = bk_document_step(self->kept, before[1], BK_RECORD_PROPOSAL);
        self->depth = groups;
        self->is_undone = false;
        self->is_lost = false;
    }
    if (self->depth == 0) return;
    const bk_document *documents[2] = {self->plain, self->kept};
    for (uint32_t index = 0; index < 2; index += 1) {
        // It went on with a record of before, and nobody can tell them apart.
        if (!self->steps[index].has_record) continue;
        TEST_CHECK(
            bk_document_is_taken_back(documents[index], &self->steps[index]) == self->is_undone);
    }
}

static void pair_step(pair *self, test_random *random, uint32_t step) {
    const uint32_t action = test_random_next(random) % 16U;
    const uint64_t before[2] = {self->plain->content, self->kept->content};
    bk_answer answer;
    if (action < 5) {
        pair_edit(self, random, step);
    } else if (action < 7) {
        pair_type(self, random);
    } else if (action < 11) {
        pair_go(self, false);
    } else if (action < 14) {
        pair_go(self, true);
    } else if (action == 14) {
        const bool is_pair = !self->plain->newline_is_pair;
        const bool continues = test_random_next(random) % 2U == 0;
        TEST_CHECK(bk_document_newline_set(self->plain, is_pair, continues, &answer) == BK_OK);
        TEST_CHECK(bk_document_newline_set(self->kept, is_pair, continues, &answer) == BK_OK);
    } else {
        bk_document_group_close(self->plain);
        bk_document_group_close(self->kept);
    }
    pair_ask(self, random, action < 7 || action == 14, before);
}

static void test_undo_is_the_same(void) {
    static pair self;
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        app_memory memory = {.alive = 0};
        const char *text = "one\n\ttwo\n\xC3\xB1\xC3\xB1\n\nlast";
        const bk_document_options options = {.allocator = app_allocator(&memory),
            .limits = {.text_bytes_max = TEXT_MAX,
                .undo_records_max = 4000,
                .edits_max = EDITS_MAX,
                .anchors_max = 8},
            .text = (const uint8_t *)text,
            .text_bytes = strlen(text)};
        TEST_CHECK(bk_document_create(&options, &self.plain) == BK_OK);
        TEST_CHECK(bk_document_create(&options, &self.kept) == BK_OK);
        // Every second one goes over the last number that fits in 32 bits.
        self.plain->content_count = round % 2U == 0 ? 0 : UINT32_MAX - round;
        self.plain->content = self.plain->content_count;
        self.kept->content_count = self.plain->content_count;
        self.kept->content = self.plain->content_count;
        keeper_open(&author, self.kept);
        self.depth = 0;
        self.is_undone = false;
        self.is_lost = false;
        test_random random = {.state = 77U + round};
        for (uint32_t step = 0; step < STEPS; step += 1) {
            pair_step(&self, &random, step);
            pair_check(&self, step);
        }
        close(self.plain);
        close(self.kept);
        TEST_CHECK(memory.alive == 0);
    }
}

// The others -------------------------------------------------------------------------------------

static bk_result others_edit(bk_document *document, uint32_t at, const char *text) {
    const blk_edit edit = {
        .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .of_others = true};
    bk_answer answer;
    return bk_document_edit(document, &batch, &answer);
}

static void type(bk_document *document, uint32_t at, const char *text, bool continues) {
    const blk_edit edit = {
        .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .continues = continues};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
}

static void test_others_are_not_undone(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "text", 65536);
    TEST_CHECK(others_edit(document, 0, "a") == BK_INVALID);
    keeper_open(&author, document);
    TEST_CHECK(others_edit(document, 4, "!") == BK_OK);
    TEST_CHECK(!bk_history_has_undo(&document->history));
    TEST_CHECK(!bk_document_group_is_open(document));
    TEST_CHECK(document->authorship.versions == 1);
    TEST_CHECK(author.asked == 0);

    // A word goes on over an edit of others.
    type(document, 0, "w", false);
    TEST_CHECK(others_edit(document, 6, "?") == BK_OK);
    TEST_CHECK(bk_document_group_is_open(document));
    type(document, 1, "o", true);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "wotext!?");
    TEST_CHECK(author.asked == 2);
    TEST_CHECK(author.starts == 1);
    TEST_CHECK(document->history.undo_count == 1);

    // And what was undone can still be done again.
    bk_answer answer;
    const uint64_t content = document->content;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    // Before the word there was no `?`: that number would be of another text.
    TEST_CHECK(document->content > content);
    TEST_CHECK(document->authorship.versions == 2);
    TEST_CHECK(others_edit(document, 6, "#") == BK_OK);
    TEST_CHECK(bk_history_has_redo(&document->history));
    const uint64_t undone = document->content;
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    const bk_reader again = bk_document_reader(document);
    app_text_check(&again, "wotext!?#");
    TEST_CHECK(document->content > undone);
    // Nobody else wrote since then.
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(document->content == undone);
    document_check(document);
    close(document);
}

// How the lines end is not of the text, but the number of the text has it too.
static void test_others_change_how_lines_end(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "a\nb", 65536);
    TEST_CHECK(bk_document_newline_of_others(document, true) == BK_INVALID);
    keeper_open(&author, document);
    bk_answer answer;
    type(document, 0, "w", false);
    TEST_CHECK(bk_document_newline_set(document, true, false, &answer) == BK_OK);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(!document->newline_is_pair);
    const uint64_t content = document->content;
    const uint64_t version = document->version;
    TEST_CHECK(bk_document_newline_of_others(document, false) == BK_OK); // As it is.
    TEST_CHECK(document->version == version);
    TEST_CHECK(bk_document_newline_of_others(document, true) == BK_OK);
    TEST_CHECK(document->newline_is_pair);
    TEST_CHECK(document->content > content);
    TEST_CHECK(document->version == version + 1U);
    TEST_CHECK(document->authorship.versions == 1);
    // Undo takes back the letter and not the lines, and what was undone can still be done again.
    TEST_CHECK(document->history.undo_count == 1);
    TEST_CHECK(bk_history_has_redo(&document->history));
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(document->newline_is_pair);
    TEST_CHECK(document->content > content);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "a\nb");
    bk_document_lock(document);
    TEST_CHECK(bk_document_newline_of_others(document, false) == BK_BUSY);
    bk_document_unlock(document);
    document_check(document);
    close(document);
}

static void test_what_is_refused_changes_nothing(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "text", 65536);
    keeper_open(&author, document);
    type(document, 0, "a", false);
    type(document, 1, "b", true);
    const uint64_t version = document->version;
    const uint32_t count = author.count;
    author.refuses = BLK_LIMIT_REACHED;
    const blk_edit edit = {.start = 1, .end = 2};
    const bk_edit_batch batch = {.edits = &edit, .count = 1};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 0); // More memory for the document does not help.
    TEST_CHECK(bk_document_undo_room(document, false, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 77);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 77);
    TEST_CHECK(document->version == version);
    TEST_CHECK(author.count == count);
    TEST_CHECK(others_edit(document, 0, "x") == BK_OK); // It is not of this person.
    author.refuses = BLK_OK;

    TEST_CHECK(bk_document_edit_room(document, &batch, 7, 90, &answer) == BK_OK);
    TEST_CHECK(author.more_edits == 7);
    TEST_CHECK(author.more_written == 90);
    TEST_CHECK(author.more_deleted == 0);
    bk_room all = {.text_bytes = 30, .more = 1};
    bk_document_edits_count(document, &edit, 1, &all);
    TEST_CHECK(bk_document_edits_room(document, &all, &answer) == BK_OK);
    TEST_CHECK(author.more_edits == 1);
    TEST_CHECK(author.more_written == 30);
    TEST_CHECK(author.more_deleted == 1);

    bk_document_lock(document);
    TEST_CHECK(others_edit(document, 0, "x") == BK_BUSY);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_BUSY);
    TEST_CHECK(bk_author_set(document, NULL) == BK_BUSY);
    bk_document_unlock(document);
    close(document);
}

static void test_the_oldest_steps_are_forgotten(void) {
    app_memory memory = {.alive = 0};
    const bk_document_options options = {.allocator = app_allocator(&memory),
        .limits = {
            .text_bytes_max = 65536, .undo_records_max = 3, .edits_max = 1, .anchors_max = 1}};
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    // What there was to undo is forgotten when the author comes.
    type(document, 0, "z", false);
    keeper_open(&author, document);
    TEST_CHECK(!bk_history_has_undo(&document->history));
    for (uint32_t step = 0; step < 5; step += 1) type(document, step, "a", false);
    TEST_CHECK(document->history.undo_count == 3);
    // A word is one record, and it always has a place.
    for (uint32_t step = 0; step < 50; step += 1) type(document, 5U + step, "b", true);
    TEST_CHECK(document->history.undo_count == 3);
    bk_answer answer;
    for (uint32_t step = 0; step < 3; step += 1) {
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    }
    TEST_CHECK(bk_document_undo(document, &answer) == BK_NOTHING_TO_DO);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "aaz");
    TEST_CHECK(bk_author_set(document, NULL) == BK_OK);
    TEST_CHECK(!bk_history_has_redo(&document->history));
    document_check(document);
    close(document);
}

// A step that nobody can undo any more is still there, also after undo of the ones that came later.
static void test_a_forgotten_step_is_there(void) {
    for (uint32_t has_author = 0; has_author < 2; has_author += 1) {
        app_memory memory = {.alive = 0};
        const bk_document_options options = {.allocator = app_allocator(&memory),
            .limits = {
                .text_bytes_max = 65536, .undo_records_max = 3, .edits_max = 1, .anchors_max = 1}};
        bk_document *document = NULL;
        TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
        if (has_author != 0) keeper_open(&author, document);
        const uint64_t before = document->content;
        type(document, 0, "a", false);
        const bk_step first = bk_document_step(document, before, BK_RECORD_SNIPPET);
        TEST_CHECK(first.has_record && first.is_of_author == (has_author != 0));
        TEST_CHECK(!bk_document_is_taken_back(document, &first));
        for (uint32_t step = 0; step < 3; step += 1) type(document, step, "b", false);
        TEST_CHECK(!bk_document_is_taken_back(document, &first));
        bk_answer answer;
        for (uint32_t step = 0; step < 3; step += 1) {
            TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
            TEST_CHECK(!bk_document_is_taken_back(document, &first));
        }
        // Nor when who keeps the undo comes or goes, and forgets all of it.
        if (has_author == 0) keeper_open(&author, document);
        if (has_author != 0) TEST_CHECK(bk_author_set(document, NULL) == BK_OK);
        TEST_CHECK(!bk_document_is_taken_back(document, &first));
        type(document, 0, "c", false);
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        TEST_CHECK(!bk_document_is_taken_back(document, &first));
        close(document);
    }
}

// What others write does not bring back a step that was undone, and does not take one away.
static void test_a_step_with_others(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "text", 65536);
    keeper_open(&author, document);
    const uint64_t before = document->content;
    type(document, 0, "w", false);
    const bk_step word = bk_document_step(document, before, BK_RECORD_SNIPPET);
    TEST_CHECK(others_edit(document, 5, "!") == BK_OK);
    TEST_CHECK(!bk_document_is_taken_back(document, &word));
    bk_answer answer;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(bk_document_is_taken_back(document, &word));
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(!bk_document_is_taken_back(document, &word));
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    type(document, 0, "z", false);
    TEST_CHECK(bk_document_is_taken_back(document, &word));
    close(document);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_undo_is_the_same),
        TEST_CASE(test_others_are_not_undone),
        TEST_CASE(test_others_change_how_lines_end),
        TEST_CASE(test_what_is_refused_changes_nothing),
        TEST_CASE(test_the_oldest_steps_are_forgotten),
        TEST_CASE(test_a_forgotten_step_is_there),
        TEST_CASE(test_a_step_with_others),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
