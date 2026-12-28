#include "text/edit.h"

#include "blinky.h"

#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/document_found.h"
#include "text/document_model.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ACTION_BYTES 16384U
#define SEED_COUNT 150U

static void random_commands_equal_the_model(void) {
    static uint8_t actions[ACTION_BYTES];
    const test_part part = test_part_asked();
    for (uint32_t seed = part.at; seed < SEED_COUNT; seed += part.count) {
        test_random random = {.state = seed};
        for (uint32_t index = 0; index < ACTION_BYTES; index += 1) {
            actions[index] = (uint8_t)test_random_next(&random);
        }
        document_model_run(actions, ACTION_BYTES);
    }
}

static uint32_t text_write(const bk_document *document, char *text) {
    const bk_reader reader = bk_document_reader(document);
    const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(bytes < 256);
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)text, bytes) == bytes);
    text[bytes] = 0;
    return bytes;
}

// The text of before with every change in it is the one of now, but for the letters that some
// change wrote.
static void gathered_check(const bk_document *document, const char *before, char *now) {
    static char text[256];
    uint32_t bytes = (uint32_t)strlen(before);
    memcpy(text, before, (size_t)bytes + 1U);
    for (uint32_t index = 0; index < document->changes_count; index += 1) {
        const bk_change *change = &document->changes[index];
        const uint32_t start = change->start.of[BK_SUM_BYTES];
        const uint32_t end = change->end_old.of[BK_SUM_BYTES];
        const uint32_t added = change->end_new.of[BK_SUM_BYTES] - start;
        TEST_CHECK(start <= end && end <= bytes);
        TEST_CHECK(bytes - end + start + added < sizeof(text));
        memmove(&text[start + added], &text[end], bytes - end);
        memset(&text[start], '?', added);
        bytes = bytes - end + start + added;
    }
    TEST_CHECK(text_write(document, now) == bytes);
    for (uint32_t at = 0; at < bytes; at += 1) TEST_CHECK(text[at] == '?' || text[at] == now[at]);
}

// Some edits of one command, told as the ones before the last, which may be joined, and the last.
// Whatever they are, what is outside of them is the same text at both sides.
static void several_edits_are_one_command(void) {
    app_memory memory = {.allocations = 0};
    test_random random = {.state = 7};
    static char texts[2][256];
    for (uint32_t turn = 0; turn < 3000; turn += 1) {
        const bk_document_options options = {.allocator = app_allocator(&memory),
            .limits = {.text_bytes_max = 4096,
                .undo_records_max = 64,
                .edits_max = 1U + turn % 4U,
                .anchors_max = 1},
            .text = (const uint8_t *)"0123456789abcdefghij",
            .text_bytes = 20};
        bk_document *document = NULL;
        TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
        app_edit(document, 3, 4, "before");
        text_write(document, texts[0]);
        const uint64_t version = document->version;
        TEST_CHECK(document->changes_since == version - 1U);
        bk_document_gather(document, true);
        const uint32_t edits = 1U + test_random_next(&random) % 9U;
        uint32_t bytes = 0;
        for (uint32_t edit = 0; edit < edits; edit += 1) {
            bytes = text_write(document, texts[1]);
            const uint32_t start = test_random_next(&random) % (bytes + 1U);
            const uint32_t rest = bytes - start < 4U ? bytes - start : 4U;
            const uint32_t end = start + test_random_next(&random) % (rest + 1U);
            app_edit(document, start, end, edit % 2U == 0 ? "XY" : "Z");
            // The last one is alone, for who follows each edit.
            TEST_CHECK(document->changes_count == document->changes_first + 1U);
            TEST_CHECK(document->changes_since == version);
            const bk_change *last = &document->changes[document->changes_first];
            TEST_CHECK(last->start.of[BK_SUM_BYTES] == start);
            TEST_CHECK(last->end_old.of[BK_SUM_BYTES] == end);
        }
        bk_document_gather(document, false);
        TEST_CHECK(document->changes_count <= options.limits.edits_max + 1U);
        if (edits <= options.limits.edits_max) TEST_CHECK(document->changes_count == edits);
        gathered_check(document, texts[0], texts[1]);
        // The next command starts again.
        app_edit(document, 0, 0, "Q");
        TEST_CHECK(document->changes_count == 1 && document->changes_first == 0);
        TEST_CHECK(document->changes_since == version + edits);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// What the fuzzer found once stays fixed.
static void inputs_the_fuzzer_found_equal_the_model(void) {
    for (uint32_t index = 0; index < DOCUMENT_FOUND_COUNT; index += 1) {
        const document_found *found = &document_found_inputs[index];
        document_model_run(found->bytes, found->size);
    }
}

// The text is one piece, cut in many. What each key removes is next to the last one in memory, but
// sometimes it is a whole piece, and its leaf goes away with it.
static void keys_that_delete_whole_pieces_make_one_record(void) {
    app_memory memory = {.allocations = 0};
    static char text[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    bk_document *document = app_document(&memory, text, 20000);
    for (uint32_t at = 2; at < 600; at += 3) app_edit(document, at, at, "X");
    for (uint32_t at = 900; at > 0; at -= 1) {
        const blk_edit edit = {.start = at - 1U, .end = at};
        const bk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = at < 900, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        document_check(document);
    }
    bk_answer undone;
    while (bk_document_undo(document, &undone) == BK_OK) document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void neighbours_in_memory_are_not_neighbours_in_the_text(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    app_edit(document, 2, 2, "X");
    static const blk_edit edits[] = {{.start = 3, .end = 5}, {.start = 0, .end = 2}};
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_edit_batch batch = {
            .edits = &edits[index], .count = 1, .continues = index > 0, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    }
    const bk_reader after = bk_document_reader(document);
    app_text_check(&after, "X");
    bk_answer undone;
    TEST_CHECK(bk_document_undo(document, &undone) == BK_OK);
    const bk_reader before = bk_document_reader(document);
    app_text_check(&before, "abXcd");
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static bk_result continue_at(
    bk_document *document, uint32_t at, bool continues, bool forgets, bk_answer *answer) {
    const blk_edit edit = {.start = at, .end = at, .text = (const uint8_t *)"X", .text_bytes = 1};
    const bk_edit_batch batch = {
        .edits = &edit, .count = 1, .continues = continues, .forgets = forgets};
    return bk_document_edit(document, &batch, answer);
}

// A step of undo that is longer than the history would lose its start, and undo would leave a text
// that nobody wrote. So what does not fit is refused, unless it says that it may forget.
static void a_step_never_loses_its_start_in_silence(void) {
    static char text[401];
    (void)memset(text, 'a', sizeof(text) - 1U);
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 20000);
    bk_answer answer;
    app_edit(document, 400, 400, "old");
    const uint32_t steps = document->limits.undo_records_max;
    uint32_t forgotten = 0;
    for (uint32_t key = 0; key < steps; key += 1) {
        // Each one apart from the one before, so that no record gets longer.
        TEST_CHECK(continue_at(document, 3U * key, key > 0, false, &answer) == BK_OK);
        forgotten += answer.forgotten_records;
    }
    TEST_CHECK(forgotten == 1); // Of the step before.
    const uint64_t version = document->version;
    TEST_CHECK(continue_at(document, 399, true, false, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 0);
    TEST_CHECK(answer.forgotten_records == 0);
    TEST_CHECK(bk_document_newline_set(document, true, true, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 0);
    TEST_CHECK(document->version == version);
    TEST_CHECK(!document->newline_is_pair);
    document_check(document);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const bk_reader before = bk_document_reader(document);
    TEST_CHECK(bk_reader_end(&before).of[BK_SUM_BYTES] == 403);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    // Who types forgets it, and hears so.
    TEST_CHECK(continue_at(document, 399, true, true, &answer) == BK_OK);
    TEST_CHECK(answer.forgotten_records == steps);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The question counts the edits that come after the command, as it promises that they fit.
static void a_question_counts_the_steps_of_what_comes_next(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcdefghijkl", 1U << 20U);
    bk_answer answer;
    TEST_CHECK(continue_at(document, 0, false, false, &answer) == BK_OK);
    const uint32_t steps = document->limits.undo_records_max;
    const blk_edit edit = {.start = 9, .end = 9, .text = (const uint8_t *)"Y", .text_bytes = 1};
    bk_edit_batch batch = {.edits = &edit, .count = 1, .continues = true};
    TEST_CHECK(bk_document_edit_room(document, &batch, steps - 2U, 64, &answer) == BK_OK);
    const bk_result more = bk_document_edit_room(document, &batch, steps - 1U, 64, &answer);
    TEST_CHECK(more == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 0);
    // A new step lets the old one go.
    batch.continues = false;
    TEST_CHECK(bk_document_edit_room(document, &batch, steps - 1U, 64, &answer) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Monaco goes back to another text here: `docs/DIVERGENCES.md`.
static void a_line_ending_is_undone_with_the_edit_before_it(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one\ntwo\nthree", 4096);
    const uint64_t content = document->content;
    app_edit(document, 8, 8, "NEW");
    bk_answer answer;
    TEST_CHECK(bk_document_newline_set(document, true, true, &answer) == BK_OK);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const bk_reader before = bk_document_reader(document);
    app_text_check(&before, "one\ntwo\nthree");
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(document->content == content);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    const bk_reader after = bk_document_reader(document);
    app_text_check(&after, "one\ntwo\nNEWthree");
    TEST_CHECK(document->newline_is_pair);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_command_that_changes_nothing_keeps_the_redo(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\r\nb", 4096);
    TEST_CHECK(document->newline_is_pair);
    app_edit(document, 0, 0, "X");
    bk_answer answer;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const uint64_t version = document->version;
    app_edit(document, 1, 1, "");
    app_edit(document, 1, 1, "\r"); // Half of the line break that is already there.
    TEST_CHECK(document->version == version);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// As an element of the undo stack of Monaco: edits join it until somebody closes it, and undo and
// redo close it.
static void a_group_stays_open_until_it_is_closed(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abc", 4096);
    TEST_CHECK(!bk_document_group_is_open(document));
    app_edit(document, 0, 0, "X");
    TEST_CHECK(bk_document_group_is_open(document));
    bk_document_group_close(document);
    TEST_CHECK(!bk_document_group_is_open(document));
    app_edit(document, 1, 1, "");
    TEST_CHECK(!bk_document_group_is_open(document));
    app_edit(document, 1, 1, "Y");
    bk_answer answer;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(!bk_document_group_is_open(document));
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(!bk_document_group_is_open(document));
    TEST_CHECK(bk_document_newline_set(document, true, false, &answer) == BK_OK);
    TEST_CHECK(bk_document_group_is_open(document));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// While an editor is in the middle of a sequence, nothing changes the text, and then all goes on.
static void a_locked_document_changes_nothing(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abc", 4096);
    app_edit(document, 0, 0, "X");
    bk_document_group_close(document);
    app_edit(document, 4, 4, "Y");
    const uint64_t version = document->version;
    bk_document_lock(document);
    const blk_edit edit = {.start = 0, .end = 1, .text = (const uint8_t *)"Z", .text_bytes = 1};
    const bk_edit_batch batch = {.edits = &edit, .count = 1};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_BUSY);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_BUSY);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_BUSY);
    TEST_CHECK(bk_document_newline_set(document, true, false, &answer) == BK_BUSY);
    TEST_CHECK(document->version == version);
    TEST_CHECK(!document->newline_is_pair);
    bk_document_unlock(document);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "Xabc");
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The tests of `inverse` of `TextEdit` with letters out of the BMP: undo gives back the text.
static void undo_is_the_inverse_of_an_edit(void) {
    static const uint8_t smile[] = "\xF0\x9F\x98\x80";
    static const uint8_t clef[] = "\xF0\x9D\x84\x9E";
    static const uint8_t lines[] = "x\n\xF0\x9F\x98\x80\xF0\x9D\x84\x9E";
    static const struct {
        const char *text;
        blk_edit edits[2];
        uint32_t count;
        const char *after;
    } rows[] = {
        {"abc", {{.start = 1, .end = 1, .text = smile, .text_bytes = 4}}, 1,
            "a\xF0\x9F\x98\x80"
            "bc"},
        {"abc\ndef", {{.start = 1, .end = 5, .text = lines, .text_bytes = 10}}, 1,
            "ax\n\xF0\x9F\x98\x80\xF0\x9D\x84\x9E"
            "ef"},
        {"abcd",
            {{.start = 1, .end = 1, .text = smile, .text_bytes = 4},
                {.start = 2, .end = 3, .text = clef, .text_bytes = 4}},
            2,
            "a\xF0\x9F\x98\x80"
            "b\xF0\x9D\x84\x9E"
            "d"},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, rows[row].text, 4096);
        const bk_edit_batch batch = {.edits = rows[row].edits, .count = rows[row].count};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        bk_reader reader = bk_document_reader(document);
        app_text_check(&reader, rows[row].after);
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        reader = bk_document_reader(document);
        app_text_check(&reader, rows[row].text);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

#define CURSORS 12U

// Some cursors that type and delete at once: as with one, a word is one record for each cursor.
static void a_word_of_many_cursors_is_one_record_each(void) {
    app_memory memory = {.allocations = 0};
    static const char *const before = "ab.ab.ab.ab.ab.ab.ab.ab.ab.ab.ab.ab.";
    bk_document *document = app_document(&memory, before, 65536);
    uint32_t places[CURSORS];
    for (uint32_t index = 0; index < CURSORS; index += 1) places[index] = 3U * index + 2U;
    blk_edit edits[CURSORS];
    bk_answer answer;
    for (uint32_t key = 0; key < 30; key += 1) {
        const bool deletes = key >= 10 && key < 12;
        for (uint32_t index = 0; index < CURSORS; index += 1) {
            const uint32_t place = places[index];
            edits[index] = (blk_edit){.start = deletes ? place - 1U : place,
                .end = place,
                .text = (const uint8_t *)"x",
                .text_bytes = deletes ? 0 : 1};
            // Every cursor before this one moved it too.
            places[index] = deletes ? place - index - 1U : place + index + 1U;
        }
        const bk_edit_batch batch = {
            .edits = edits, .count = CURSORS, .forgets = true, .continues = key > 0};
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        TEST_CHECK(answer.forgotten_records == 0);
        document_check(document);
        if (key < 10) TEST_CHECK(document->history.undo_count == CURSORS);
        // What they delete was just typed, so it is another record, and then there is a third one.
        if (key >= 12) TEST_CHECK(document->history.undo_count == 3U * CURSORS);
    }
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, before);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The document moves its own letters while it makes room, so an edit cannot read them there.
static void the_text_of_an_edit_is_not_in_the_document(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one two", 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_chunk chunk = bk_reader_chunk_after(&reader, (bk_byte){4});
    blk_edit edit = {.text = chunk.text, .text_bytes = 3};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    const uint64_t version = document->version;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_INVALID);
    TEST_CHECK(document->version == version);
    edit.text_bytes = 0;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_commands_equal_the_model),
        TEST_CASE(inputs_the_fuzzer_found_equal_the_model),
        TEST_CASE(several_edits_are_one_command),
        TEST_CASE(keys_that_delete_whole_pieces_make_one_record),
        TEST_CASE(neighbours_in_memory_are_not_neighbours_in_the_text),
        TEST_CASE(a_line_ending_is_undone_with_the_edit_before_it),
        TEST_CASE(a_command_that_changes_nothing_keeps_the_redo),
        TEST_CASE(a_step_never_loses_its_start_in_silence),
        TEST_CASE(a_question_counts_the_steps_of_what_comes_next),
        TEST_CASE(a_group_stays_open_until_it_is_closed),
        TEST_CASE(a_locked_document_changes_nothing),
        TEST_CASE(undo_is_the_inverse_of_an_edit),
        TEST_CASE(a_word_of_many_cursors_is_one_record_each),
        TEST_CASE(the_text_of_an_edit_is_not_in_the_document),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
