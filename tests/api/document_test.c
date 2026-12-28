// Only with `blinky.h`, as an app. What each function does inside has its own tests in
// `tests/text`. One case looks inside, to be where nobody gets in a test.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

static blk_document *document_open(app_memory *memory, const char *text) {
    const blk_document_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(memory),
        .text = letters(text),
        .text_bytes = strlen(text),
        .text_bytes_max = 65536,
    };
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

static blk_result document_write(
    blk_document *document, uint64_t start, uint64_t end, const char *text, blk_answer *answer) {
    const blk_edit edit = {
        .start = start, .end = end, .text = letters(text), .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1, .tag = 9};
    return blk_document_edit(document, &command, answer);
}

static void text_is(const blk_text *text, const char *expected) {
    uint8_t buffer[256];
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(text, 0, buffer, sizeof(buffer), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(buffer, expected, (size_t)size) == 0);
}

static void what_an_app_does_all_day(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "\xEF\xBB\xBFone\r\ntwo\r\n");
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(info.newline == BLK_NEWLINE_CRLF);
    TEST_CHECK(info.has_mark == 1);
    TEST_CHECK(info.can_undo == 0);
    const uint32_t content = info.content;

    blk_anchor anchor;
    TEST_CHECK(blk_anchor_add(document, 4, BLK_SIDE_AFTER, &anchor) == BLK_OK);
    blk_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(document_write(document, 0, 3, "three", &answer) == BLK_OK);
    text_is(blk_document_text(document), "three\ntwo\n");
    uint64_t byte = 0;
    TEST_CHECK(blk_anchor_place(document, anchor, &byte) == BLK_OK);
    TEST_CHECK(byte == 6);

    blk_change change;
    TEST_CHECK(blk_document_changes(document, NULL, 0) == 1);
    TEST_CHECK(blk_document_changes(document, &change, 1) == 1);
    TEST_CHECK(change.start.byte == 0);
    TEST_CHECK(change.end_old.byte == 3);
    TEST_CHECK(change.end_new.byte == 5);
    TEST_CHECK(blk_document_changes_since(document) == info.version);

    TEST_CHECK(blk_document_undo(document, &answer) == BLK_OK);
    TEST_CHECK(answer.tag == 9);
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(info.content == content);
    TEST_CHECK(info.can_redo == 1);
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_NOTHING_TO_DO);

    TEST_CHECK(blk_anchor_remove(document, anchor) == BLK_OK);
    TEST_CHECK(blk_anchor_remove(document, anchor) == BLK_INVALID);
    TEST_CHECK(blk_anchor_place(document, anchor, &byte) == BLK_INVALID);
    TEST_CHECK(memory.allocations == 1);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

static blk_document_info info_of(const blk_document *document) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    return info;
}

// After 4,294,967,296 edits the numbers of `content` start again, and undo goes over that as over
// any other edit. The version says which of two texts with one number it is.
static void the_numbers_start_again(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "");
    const blk_document_info first = info_of(document);
    bk_document *inside = bk_api_document(document);
    inside->content_count = UINT32_MAX - 2U;
    uint32_t contents[6];
    for (uint32_t at = 0; at < 6; at += 1) {
        TEST_CHECK(document_write(document, at, at, "a", NULL) == BLK_OK);
        contents[at] = info_of(document).content;
    }
    TEST_CHECK(contents[1] == UINT32_MAX && contents[2] == 0 && contents[5] == 3);
    for (uint32_t at = 5; at > 0; at -= 1) {
        TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
        TEST_CHECK(info_of(document).content == contents[at - 1U]);
    }
    for (uint32_t at = 1; at < 6; at += 1) {
        TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
        TEST_CHECK(info_of(document).content == contents[at]);
    }
    text_is(blk_document_text(document), "aaaaaa");
    for (uint32_t at = 0; at < 6; at += 1) TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(info_of(document).content == first.content);
    TEST_CHECK(info_of(document).version - first.version == 6 + 5 + 5 + 6);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// A rename: the same number in every document, and one is edited later (G5.6).
static void an_edit_of_several_documents(void) {
    app_memory memory = {.allocations = 0};
    blk_document *documents[3];
    uint32_t tag = 0;
    for (uint32_t index = 0; index < 3; index += 1) {
        documents[index] = document_open(&memory, "old = 1");
        TEST_CHECK(blk_document_undo_tag(documents[index], 0, &tag) == BLK_NOTHING_TO_DO);
        TEST_CHECK(document_write(documents[index], 0, 3, "name", NULL) == BLK_OK);
        TEST_CHECK(blk_document_undo_tag(documents[index], 0, &tag) == BLK_OK);
        TEST_CHECK(tag == 9);
        TEST_CHECK(blk_document_undo_tag(documents[index], 1, &tag) == BLK_NOTHING_TO_DO);
    }
    TEST_CHECK(blk_document_undo_tag(documents[0], 2, &tag) == BLK_NOTHING_TO_DO);
    const blk_edit edit = {.start = 0, .end = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(documents[2], &command, NULL) == BLK_OK);
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(blk_document_undo_tag(documents[index], 0, &tag) == BLK_OK);
        TEST_CHECK(tag == (index == 2 ? 0U : 9U));
        if (tag == 9U) TEST_CHECK(blk_document_undo(documents[index], NULL) == BLK_OK);
    }
    text_is(blk_document_text(documents[0]), "old = 1");
    text_is(blk_document_text(documents[1]), "old = 1");
    text_is(blk_document_text(documents[2]), "ame = 1");
    TEST_CHECK(blk_document_undo_tag(documents[0], 1, &tag) == BLK_OK);
    TEST_CHECK(tag == 9);
    TEST_CHECK(blk_document_undo(documents[2], NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo_tag(documents[2], 0, &tag) == BLK_OK);
    TEST_CHECK(tag == 9);
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(blk_document_destroy(documents[index]) == BLK_OK);
    }
    TEST_CHECK(memory.alive == 0);
}

/// The tags of all the steps, going back or on, each one as a digit.
static void steps_are(const blk_document *document, uint32_t is_redo, const char *wanted) {
    char found[16];
    uint32_t count = 0;
    uint32_t place = 0;
    uint32_t tag = 0;
    while (blk_document_undo_step(document, is_redo, &place, &tag) == BLK_OK) {
        TEST_CHECK(count + 1U < sizeof(found) && tag < 10U);
        found[count] = (char)('0' + tag);
        count += 1;
    }
    found[count] = 0;
    TEST_CHECK(strcmp(found, wanted) == 0);
    const uint32_t last = place;
    TEST_CHECK(blk_document_undo_step(document, is_redo, &place, &tag) == BLK_NOTHING_TO_DO);
    TEST_CHECK(place == last);
    place = last + 1U;
    TEST_CHECK(blk_document_undo_step(document, is_redo, &place, &tag) == BLK_INVALID);
}

static void the_steps_of_undo_say_their_tags(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "a text");
    steps_are(document, 0, "");
    steps_are(document, 1, "");
    // The third step has three commands of two edits, and it has the tag of the first one.
    const blk_edit edits[] = {{.start = 0, .end = 1},
        {.start = 1, .end = 1, .text = (const uint8_t *)"xy", .text_bytes = 2}};
    const uint32_t tags[] = {1, 2, 3, 7, 7, 0, 4};
    for (uint32_t index = 0; index < 7; index += 1) {
        const blk_command command = {.size = sizeof(command),
            .edits = edits,
            .count = 2,
            .tag = tags[index],
            .flags = tags[index] == 7 ? BLK_COMMAND_CONTINUES : 0U};
        TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    }
    steps_are(document, 0, "40321");
    steps_are(document, 1, "");
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    }
    steps_are(document, 0, "21");
    steps_are(document, 1, "304");
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
    steps_are(document, 0, "321");
    steps_are(document, 1, "04");
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void a_snapshot_does_not_change(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "before");
    blk_snapshot *snapshot = NULL;
    TEST_CHECK(blk_snapshot_take(document, &snapshot) == BLK_OK);
    TEST_CHECK(document_write(document, 0, 6, "after", NULL) == BLK_OK);
    text_is(blk_snapshot_text(snapshot), "before");
    text_is(blk_document_text(document), "after");
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_snapshot_release(snapshot);
    blk_snapshot *many[17];
    for (uint32_t index = 0; index < 16; index += 1) {
        TEST_CHECK(blk_snapshot_take(document, &many[index]) == BLK_OK);
    }
    TEST_CHECK(blk_snapshot_take(document, &many[16]) == BLK_LIMIT_REACHED);
    for (uint32_t index = 0; index < 16; index += 1) blk_snapshot_release(many[index]);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void a_full_document_says_how_much_to_reserve(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "");
    static char large[200001];
    (void)memset(large, 'z', sizeof(large) - 1U);
    blk_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(document_write(document, 0, 0, large, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes > 0);
    TEST_CHECK(blk_document_reserve(document, answer.missing_bytes) == BLK_OK);
    TEST_CHECK(document_write(document, 0, 0, large, &answer) == BLK_OK);
    TEST_CHECK(answer.is_almost_full == 1);
    TEST_CHECK(blk_text_end(blk_document_text(document)).byte == 200000);
    TEST_CHECK(memory.allocations == 2);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

#define MANY_EDITS 1000U
#define LONG_BYTES 1000U

// More edits than `edits_max`, each one a letter for a text that goes from one block to the next.
// The app reserves what it is told, and then the command and its undo end well.
static void many_edits_in_a_full_document(uint32_t text_bytes) {
    static uint8_t text[2U * MANY_EDITS];
    static uint8_t instead[LONG_BYTES];
    static blk_edit edits[MANY_EDITS];
    (void)memset(text, 'x', sizeof(text));
    (void)memset(instead, 'y', sizeof(instead));
    for (uint32_t index = 0; index < MANY_EDITS; index += 1) {
        const uint64_t start = 2U * (uint64_t)index;
        edits[index] = (blk_edit){
            .start = start, .end = start + 1U, .text = instead, .text_bytes = text_bytes};
    }
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = text,
        .text_bytes = sizeof(text),
        .text_bytes_max = sizeof(text) + 1000U,
        .edits_max = 264};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = MANY_EDITS};
    blk_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_document_edit(document, &command, &answer);
    for (uint32_t turn = 0; turn < 31U && result == BLK_LIMIT_REACHED; turn += 1) {
        TEST_CHECK(blk_document_reserve(document, answer.missing_bytes) == BLK_OK);
        result = blk_document_edit(document, &command, &answer);
    }
    TEST_CHECK(result == BLK_OK);
    const uint64_t end = MANY_EDITS * ((uint64_t)text_bytes + 1U);
    TEST_CHECK(blk_text_end(blk_document_text(document)).byte == end);
    TEST_CHECK(blk_document_undo(document, &answer) == BLK_OK);
    uint8_t read[sizeof(text)];
    uint64_t read_bytes = 0;
    const blk_text *now = blk_document_text(document);
    TEST_CHECK(blk_text_end(now).byte == sizeof(text));
    TEST_CHECK(blk_text_read(now, 0, read, sizeof(read), &read_bytes) == BLK_OK);
    TEST_CHECK(read_bytes == sizeof(text) && memcmp(read, text, sizeof(text)) == 0);
    // Redo may have had no room, and then undo said it.
    const blk_result redone = blk_document_redo(document, NULL);
    TEST_CHECK(redone == (answer.undo_forgotten > 0 ? BLK_NOTHING_TO_DO : BLK_OK));
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// With the usual limits, one insert in each line of a text (#157). It is taken, and undo keeps what
// redo needs. If each insert went in twice it is two pieces, and there is no room for a tree in
// each line: the text comes back, and it says what it forgot.
static void undo_with_little_room_for_redo(bool is_twice) {
    enum { LINES = 1500, LINE_BYTES = 66 };
    static uint8_t text[LINES * LINE_BYTES];
    static uint8_t read[sizeof(text)];
    static blk_edit edits[LINES];
    (void)memset(text, 'x', sizeof(text));
    for (uint32_t line = 0; line < LINES; line += 1) {
        const uint64_t start = (uint64_t)line * LINE_BYTES;
        text[start + LINE_BYTES - 1U] = '\n';
        edits[line] = (blk_edit){
            .start = start, .end = start, .text = (const uint8_t *)"  ", .text_bytes = 2};
    }
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = text,
        .text_bytes = sizeof(text),
        .text_bytes_max = 2U * sizeof(text)};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = LINES};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    for (uint32_t line = 0; line < LINES; line += 1) {
        edits[line].start += 2ULL * (line + 1U);
        edits[line].end = edits[line].start;
    }
    const blk_command more = {
        .size = sizeof(more), .edits = edits, .count = LINES, .flags = BLK_COMMAND_CONTINUES};
    if (is_twice) TEST_CHECK(blk_document_edit(document, &more, NULL) == BLK_OK);
    blk_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_document_undo(document, &answer) == BLK_OK);
    TEST_CHECK((answer.undo_forgotten > 0) == is_twice);
    uint64_t read_bytes = 0;
    const blk_text *now = blk_document_text(document);
    TEST_CHECK(blk_text_read(now, 0, read, sizeof(read), &read_bytes) == BLK_OK);
    TEST_CHECK(read_bytes == sizeof(text) && memcmp(read, text, sizeof(text)) == 0);
    TEST_CHECK(blk_text_end(now).byte == sizeof(text));
    TEST_CHECK(blk_document_redo(document, NULL) == (is_twice ? BLK_NOTHING_TO_DO : BLK_OK));
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void undo_without_room_for_redo(void) {
    undo_with_little_room_for_redo(false);
    undo_with_little_room_for_redo(true);
}

static void a_command_in_a_full_document_ends_well(void) {
    static const uint32_t sizes[] = {1, 100, 300, 500, LONG_BYTES};
    for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
        many_edits_in_a_full_document(sizes[index]);
    }
}

// The step has as many edits as it may have, and the end of the lines would be one more.
static void a_full_step_refuses_another_line_ending(void) {
    enum { STEPS = 16 };
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = letters("a \na \na \na \na \na \na \na \na \na \na \na \na \na \na \na \n"),
        .text_bytes = 3ULL * STEPS,
        .text_bytes_max = 65536,
        .undo_steps_max = STEPS};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    blk_edit edits[STEPS];
    for (uint32_t line = 0; line < STEPS; line += 1) {
        edits[line] = (blk_edit){.start = (3ULL * line) + 1U, .end = (3ULL * line) + 2U};
    }
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = STEPS};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    blk_answer answer = {.size = sizeof(answer), .missing_bytes = 9};
    TEST_CHECK(blk_document_newline_set(document, BLK_NEWLINE_CRLF, BLK_COMMAND_CONTINUES,
                   &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 0);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(info.newline == BLK_NEWLINE_LF);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(blk_text_end(blk_document_text(document)).byte == options.text_bytes);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// A command that changes nothing opens no step, so the first one after it has its flags.
static void after_nothing_the_others_open_the_step(void) {
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = letters("0123456789"),
        .text_bytes = 10,
        .text_bytes_max = 65536,
        .undo_steps_max = 8};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    // A step that has five of the eight.
    for (uint32_t index = 0; index < 5; index += 1) {
        const blk_edit edit = {.start = 9U - (index * 2U),
            .end = 9U - (index * 2U),
            .text = letters("x"),
            .text_bytes = 1};
        const blk_command one = {.size = sizeof(one),
            .flags = index > 0 ? BLK_COMMAND_CONTINUES : 0U,
            .edits = &edit,
            .count = 1};
        TEST_CHECK(blk_document_edit(document, &one, NULL) == BLK_OK);
    }
    const blk_edit nothing = {.text = NULL};
    blk_command command = {.size = sizeof(command), .edits = &nothing, .count = 1};
    command.flags = BLK_COMMAND_CONTINUES;
    blk_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_document_edit_room(document, &command, 5, 5, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 0);
    command.flags = 0;
    TEST_CHECK(blk_document_edit_room(document, &command, 5, 5, &answer) == BLK_OK);
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    for (uint32_t index = 0; index < 5; index += 1) {
        const blk_edit edit = {.start = 1U + (index * 3U),
            .end = 1U + (index * 3U),
            .text = letters("y"),
            .text_bytes = 1};
        const blk_command one = {.size = sizeof(one),
            .flags = index > 0 ? BLK_COMMAND_CONTINUES : 0U,
            .edits = &edit,
            .count = 1};
        TEST_CHECK(blk_document_edit(document, &one, NULL) == BLK_OK);
    }
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// Somebody who has more to do than the edit asks first.
static void it_says_if_an_edit_would_fit(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "one");
    static uint8_t large[200000];
    (void)memset(large, 'z', sizeof(large));
    const blk_edit edit = {.text = large, .text_bytes = sizeof(large)};
    blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    blk_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_document_edit_room(document, &command, 16, 4096, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes > 0);
    TEST_CHECK(blk_document_reserve(document, answer.missing_bytes) == BLK_OK);
    TEST_CHECK(blk_document_edit_room(document, &command, 16, 4096, &answer) == BLK_OK);
    TEST_CHECK(answer.missing_bytes == 0);
    text_is(blk_document_text(document), "one");
    const blk_edit nothing = {.text = NULL};
    blk_command more = {.size = sizeof(more), .edits = &nothing, .count = 1};
    TEST_CHECK(blk_document_edit_room(document, &more, 0, 0, &answer) == BLK_OK);
    TEST_CHECK(blk_document_edit_room(document, &more, 1, 1U << 20U, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes > 0);
    TEST_CHECK(blk_document_undo_room(document, 0, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo_room(document, 0, &answer) == BLK_OK);
    TEST_CHECK(blk_document_undo_room(document, 1, NULL) == BLK_NOTHING_TO_DO);
    // Any number but zero is yes (#299).
    TEST_CHECK(blk_document_undo_room(document, 2, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo_room(document, 4, &answer) == BLK_OK);
    TEST_CHECK(blk_document_undo_room(document, 0, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_edit_room(document, &command, UINT32_MAX, 0, NULL) == BLK_INVALID);
    TEST_CHECK(blk_document_edit_room(document, &command, 0, UINT64_MAX, NULL) == BLK_INVALID);
    command.flags = 1U << 30U;
    TEST_CHECK(blk_document_edit_room(document, &command, 0, 0, NULL) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static uint64_t reserved_with(uint32_t edits_max) {
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text_bytes_max = 1U << 20U,
        .edits_max = edits_max};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    return info.reserved_bytes;
}

// The numbers of the header and of `docs/guide/memory.md` (#300).
static void what_each_edit_of_the_limit_takes(void) {
    const uint64_t thousand = reserved_with(1000);
    const uint64_t usual = reserved_with(0);
    const uint64_t by_hand = reserved_with(16384);
    TEST_CHECK((usual - thousand) / (16384U - 1000U) == 48);
    const uint64_t each = (by_hand - thousand) / (16384U - 1000U);
    TEST_CHECK(each > 1000 && each < 1100);
    TEST_CHECK(by_hand - usual > UINT64_C(14) << 20U);
}

// A struct of another version, a flag that does not exist yet, and places that are not one.
static void what_is_not_known_is_refused(void) {
    app_memory memory = {.allocations = 0};
    blk_document_options options = {
        .size = sizeof(options), .allocator = app_allocator(&memory), .text_bytes_max = 4096};
    blk_document *document = NULL;
    options.size -= 4;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_INVALID);
    options.size = sizeof(options);
    options.flags = 4;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_UNSUPPORTED);
    options.flags = 0;
    options.text = letters("a\xFF");
    options.text_bytes = 2;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_INVALID);
    options.flags = BLK_DOCUMENT_REPLACES_INVALID;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    text_is(blk_document_text(document), "a\xEF\xBF\xBD");

    TEST_CHECK(document_write(document, 2, 2, "x", NULL) == BLK_INVALID);
    TEST_CHECK(document_write(document, 0, 9, "x", NULL) == BLK_INVALID);
    const blk_edit edit = {.flags = 4};
    blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_UNSUPPORTED);
    command.count = 0;
    command.flags = 8;
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_UNSUPPORTED);
    command.flags = 0;
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    blk_answer answer = {.size = 1};
    TEST_CHECK(blk_document_undo(document, &answer) == BLK_INVALID);
    TEST_CHECK(blk_document_newline_set(document, 2, 0, NULL) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_document_newline_set(document, BLK_NEWLINE_CRLF, 2, NULL) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_document_newline_set(document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
    blk_anchor anchor;
    TEST_CHECK(blk_anchor_add(document, 0, 2, &anchor) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    options.text = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_INVALID);
    memory.fails_at = memory.allocations + 1U;
    options.text_bytes = 0;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OUT_OF_MEMORY);
}

// Nobody reads a text that cannot fit, and nobody asks for memory for it.
static void a_text_that_cannot_fit_is_refused_at_once(void) {
    app_memory memory = {.allocations = 0};
    static const uint8_t pairs[] = "\xEF\xBB\xBF\r\n\r\n\r\n\r\n";
    blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = pairs,
        .text_bytes_max = 4};
    blk_document *document = NULL;
    const uint64_t sizes[] = {
        sizeof(pairs), UINT32_MAX, UINT64_C(1) << 32U, (UINT64_MAX / 4U) + 1U, UINT64_MAX};
    for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
        options.text_bytes = sizes[index];
        TEST_CHECK(blk_document_create(&options, &document) == BLK_LIMIT_REACHED);
        TEST_CHECK(document == NULL);
        TEST_CHECK(memory.allocations == 0);
    }
    // The longest text that fits has a mark, and two bytes for each line break.
    options.text_bytes = sizeof(pairs) - 1U;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    text_is(blk_document_text(document), "\n\n\n\n");
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void destroy_nothing(void) {
    (void)blk_document_destroy(NULL);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(destroy_nothing, "document != NULL");
}

static void *nothing_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    TEST_CHECK(size_bytes > 0 && alignment_bytes > 0);
    return NULL;
}

static void nothing_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    TEST_CHECK(memory == NULL);
}

// The number of the header (#38). Without memory for it, whether it is too large is still known.
static void the_largest_text(void) {
    blk_document_options options = {.size = sizeof(options),
        .allocator = {.allocate = nothing_allocate, .release = nothing_release},
        .text_bytes_max = UINT64_C(3900000000)};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OUT_OF_MEMORY);
    options.text_bytes_max = UINT64_C(3920000000);
    TEST_CHECK(blk_document_create(&options, &document) == BLK_LIMIT_REACHED);
}

// Some at a time, they are the same as all at once.
static void changes_come_in_parts(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = document_open(&memory, "three");
    const blk_edit edits[3] = {{.start = 0, .end = 1, .text = letters("a"), .text_bytes = 1},
        {.start = 2, .end = 2, .text = letters("bc"), .text_bytes = 2}, {.start = 3, .end = 5}};
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = 3};
    TEST_CHECK(blk_document_changes_from(document, 0, NULL, 0) == 0);
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    blk_change all[4];
    TEST_CHECK(blk_document_changes(document, all, 4) == 3);
    for (uint32_t first = 0; first <= 4U; first += 1) {
        blk_change some[2] = {{.start = {.byte = 99}}, {.start = {.byte = 99}}};
        TEST_CHECK(blk_document_changes_from(document, first, some, 2) == 3);
        for (uint32_t index = 0; index < 2U; index += 1) {
            const bool is_there = first + index < 3U;
            const uint64_t byte = is_there ? all[first + index].start.byte : 99U;
            TEST_CHECK(some[index].start.byte == byte);
            if (is_there) TEST_CHECK(some[index].end_new.byte == all[first + index].end_new.byte);
        }
    }
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// Its undo is of who owns it, as with a window over a large file.
static void a_document_that_refuses_undo(void) {
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .flags = BLK_DOCUMENT_REFUSES_UNDO,
        .allocator = app_allocator(&memory),
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_editor_options editor_options = {
        .size = sizeof(editor_options), .allocator = options.allocator, .document = document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&editor_options, &editor) == BLK_OK);
    TEST_CHECK(document_write(document, 0, 0, "one", NULL) == BLK_OK);
    const blk_editor_command types = {
        .size = sizeof(types), .kind = BLK_DO_TYPE, .text = letters("x"), .text_bytes = 1};
    TEST_CHECK(blk_editor_do(editor, &types, NULL) == BLK_OK);
    const uint32_t kinds[] = {BLK_DO_UNDO, BLK_DO_REDO};
    for (uint32_t is_redo = 0; is_redo < 2; is_redo += 1) {
        const blk_editor_command command = {.size = sizeof(command), .kind = kinds[is_redo]};
        blk_editor_answer answer = {.size = sizeof(answer)};
        TEST_CHECK(blk_editor_do(editor, &command, &answer) == BLK_NOTHING_TO_DO);
        uint32_t tag = 0;
        TEST_CHECK(blk_document_undo_tag(document, is_redo, &tag) == BLK_NOTHING_TO_DO);
        TEST_CHECK(blk_document_undo_room(document, is_redo, NULL) == BLK_NOTHING_TO_DO);
        uint32_t place = 0;
        TEST_CHECK(blk_document_undo_step(document, is_redo, &place, &tag) == BLK_NOTHING_TO_DO);
    }
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_NOTHING_TO_DO);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(info.can_undo == 0 && info.can_redo == 0);
    TEST_CHECK(blk_text_end(blk_document_text(document)).byte == 4);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_an_app_does_all_day),
        TEST_CASE(changes_come_in_parts),
        TEST_CASE(an_edit_of_several_documents),
        TEST_CASE(the_steps_of_undo_say_their_tags),
        TEST_CASE(a_snapshot_does_not_change),
        TEST_CASE(a_full_document_says_how_much_to_reserve),
        TEST_CASE(a_command_in_a_full_document_ends_well),
        TEST_CASE(undo_without_room_for_redo),
        TEST_CASE(a_document_that_refuses_undo),
        TEST_CASE(a_full_step_refuses_another_line_ending),
        TEST_CASE(after_nothing_the_others_open_the_step),
        TEST_CASE(it_says_if_an_edit_would_fit),
        TEST_CASE(what_each_edit_of_the_limit_takes),
        TEST_CASE(what_is_not_known_is_refused),
        TEST_CASE(a_text_that_cannot_fit_is_refused_at_once),
        TEST_CASE(the_largest_text),
        TEST_CASE(misuse_stops_the_program),
        TEST_CASE(the_numbers_start_again),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
