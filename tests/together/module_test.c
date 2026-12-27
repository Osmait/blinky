// What an app sees of the module: options, refusals, limits, and messages that make no sense.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define SESSION 40U

typedef struct person {
    app_memory memory;
    blk_document *document;
    blk_together *together;
} person;

static blk_document *document_of(person *self, const char *text) {
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = app_allocator(&self->memory),
                                       .text = (const uint8_t *)text,
                                       .text_bytes = strlen(text),
                                       .text_bytes_max = 4096},
                   &document) == BLK_OK);
    return document;
}

static blk_together_options options_of(person *self, uint64_t number) {
    return (blk_together_options){.size = sizeof(blk_together_options),
        .flags = BLK_TOGETHER_STARTS,
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        .session = SESSION,
        .person = number};
}

static void open_with(
    person *self, const char *text, uint64_t number, const blk_together_limits *limits) {
    *self = (person){.document = NULL};
    self->document = document_of(self, text);
    blk_together_options options = options_of(self, number);
    options.limits = limits;
    TEST_CHECK(blk_together_create(&options, &self->together) == BLK_OK);
}

static void close(person *self) {
    TEST_CHECK(blk_together_destroy(self->together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static blk_result edit(const person *self, uint64_t start, uint64_t end, const char *text) {
    const blk_edit one = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    return blk_document_edit(self->document,
        &(blk_command){.size = sizeof(blk_command), .edits = &one, .count = 1}, NULL);
}

static void text_is(const person *self, const char *expected) {
    uint8_t text[256];
    uint64_t size = 0;
    TEST_CHECK(
        blk_text_read(blk_document_text(self->document), 0, text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, (size_t)size) == 0);
}

static blk_together_info info_of(const person *self) {
    blk_together_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_together_info_get(self->together, &info) == BLK_OK);
    return info;
}

static void person_sends(const person *from, const person *to) {
    uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t size = 0;
    while (blk_together_send(from->together, message, sizeof(message), &size) == BLK_OK) {
        TEST_CHECK(blk_together_receive(to->together, message, size, 0) == BLK_OK);
    }
}

static void person_gets(const person *to, const person *from) {
    person_sends(from, to);
    TEST_CHECK(blk_together_step(to->together, 0, NULL) == BLK_OK);
}

static void test_what_makes_no_sense_is_refused(void) {
    person self = {.document = NULL};
    self.document = document_of(&self, "text");
    blk_together *together = NULL;
    blk_together_options options = options_of(&self, 0);
    TEST_CHECK(blk_together_create(&options, &together) == BLK_INVALID); // Nobody.
    options = options_of(&self, 1);
    options.flags = 0;
    TEST_CHECK(blk_together_create(&options, &together) == BLK_INVALID); // Whose text is it?
    options.flags = 2;
    TEST_CHECK(blk_together_create(&options, &together) == BLK_UNSUPPORTED);
    struct {
        blk_together_options options;
        uint64_t more[8]; // Of a version that has more fields than any library of today.
    } newer = {.options = options_of(&self, 1)};
    newer.options.size = sizeof(newer);
    TEST_CHECK(blk_together_create(&newer.options, &together) == BLK_UNSUPPORTED);
    options = options_of(&self, 1);
    options.document = NULL;
    TEST_CHECK(blk_together_create(&options, &together) == BLK_INVALID);
    options = options_of(&self, 1);
    blk_together_limits limits = {.size = sizeof(limits), .people_max = 65001};
    options.limits = &limits;
    TEST_CHECK(blk_together_create(&options, &together) == BLK_INVALID);
    limits = (blk_together_limits){.size = sizeof(limits), .runs_max = UINT32_MAX};
    TEST_CHECK(blk_together_create(&options, &together) == BLK_INVALID);
    // Each one of its two blocks may be missing.
    options.limits = NULL;
    for (uint32_t block = 1; block <= 2; block += 1) {
        self.memory.fails_at = self.memory.allocations + block;
        TEST_CHECK(blk_together_create(&options, &together) == BLK_OUT_OF_MEMORY);
        TEST_CHECK(self.memory.alive == 1);
    }
    self.memory.fails_at = 0;
    TEST_CHECK(blk_together_destroy(NULL) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    TEST_CHECK(self.memory.alive == 0);
}

static void test_a_command_without_room_changes_nothing(void) {
    static const blk_together_limits limits = {
        .size = sizeof(limits), .runs_max = 6, .edits_max = 64, .kept_bytes_max = 64};
    person self;
    open_with(&self, "some text", 1, &limits);
    const uint32_t allocations = self.memory.allocations;
    TEST_CHECK(edit(&self, 4, 4, "-") == BLK_OK); // Three runs of six.
    TEST_CHECK(edit(&self, 2, 2, "-") == BLK_LIMIT_REACHED);
    TEST_CHECK(info_of(&self).full == BLK_TOGETHER_FULL_RUNS);
    text_is(&self, "some- text");
    // Undo still has its room.
    TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
    text_is(&self, "some text");
    TEST_CHECK(self.memory.allocations == allocations);
    blk_together_limits larger = {.size = sizeof(larger), .runs_max = 5};
    TEST_CHECK(blk_together_reserve(self.together, &larger) == BLK_INVALID);
    larger.runs_max = 64;
    self.memory.fails_at = self.memory.allocations + 1U;
    TEST_CHECK(blk_together_reserve(self.together, &larger) == BLK_OUT_OF_MEMORY);
    self.memory.fails_at = 0;
    TEST_CHECK(blk_together_reserve(self.together, &larger) == BLK_OK);
    TEST_CHECK(info_of(&self).runs_max == 64 && info_of(&self).edits_max == 64);
    TEST_CHECK(edit(&self, 2, 2, "-") == BLK_OK);
    text_is(&self, "so-me text");
    // More than undo could keep.
    const char *long_text = "0123456789012345678901234567890123456789012345678901234567890123456";
    TEST_CHECK(edit(&self, 0, 0, long_text) == BLK_LIMIT_REACHED);
    TEST_CHECK(info_of(&self).full == BLK_TOGETHER_FULL_KEPT);
    close(&self);
}

// Somebody else writes in many places, until this person has no run left. Each text takes two.
static void runs_fill(const person *self, const person *other) {
    const blk_together_info info = info_of(self);
    const blk_together_limits even = {
        .size = sizeof(even), .runs_max = info.runs_max + ((info.runs_max - info.runs) % 2U)};
    TEST_CHECK(blk_together_reserve(self->together, &even) == BLK_OK);
    for (uint32_t at = 12; info_of(self).runs < even.runs_max; at += 2) {
        TEST_CHECK(at < 40);
        TEST_CHECK(edit(other, at, at, "X") == BLK_OK);
        person_gets(self, other);
    }
}

// The room that a command left for its undo may be gone when it comes, as the others use it too.
static void test_an_undo_without_room_changes_nothing(void) {
    static const blk_together_limits limits = {.size = sizeof(limits), .runs_max = 16};
    static const char *const steps[] = {"abc", "def", "ghi"};
    for (uint32_t undone = 0; undone < 3; undone += 1) {
        person self;
        person other;
        open_with(&self, "0123456789012345678901234567890123456789", 1, &limits);
        open_with(&other, "", 2, NULL);
        // One run, and each step is a part of it. The middle one deletes something too.
        for (uint32_t step = 0; step < 3; step += 1) {
            const uint32_t at = 3U * step;
            TEST_CHECK(edit(&self, at, at + (step == 1 ? 1U : 0U), steps[step]) == BLK_OK);
        }
        for (uint32_t step = 0; step < undone; step += 1) {
            TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
        }
        person_gets(&other, &self);
        runs_fill(&self, &other);
        uint8_t before[128] = {0};
        uint8_t after[128] = {0};
        uint64_t size = 0;
        const blk_text *text = blk_document_text(self.document);
        TEST_CHECK(blk_text_read(text, 0, before, sizeof(before) - 1U, &size) == BLK_OK);
        const uint32_t edits = info_of(&self).edits;
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            const blk_result room = blk_document_undo_room(self.document, 0, NULL);
            const blk_result result = blk_document_undo(self.document, NULL);
            TEST_CHECK(room == result);
            if (result == BLK_OK) break; // Its cuts were there already.
            TEST_CHECK(result == BLK_LIMIT_REACHED);
            TEST_CHECK(info_of(&self).full == BLK_TOGETHER_FULL_RUNS);
            TEST_CHECK(info_of(&self).has_unseen == 0 && info_of(&self).edits == edits);
            text_is(&self, (const char *)before);
        }
        const blk_together_limits larger = {.size = sizeof(larger), .runs_max = 64};
        TEST_CHECK(blk_together_reserve(self.together, &larger) == BLK_OK);
        while (blk_document_undo(self.document, NULL) == BLK_OK) {
        }
        while (blk_document_redo(self.document, NULL) == BLK_OK) {
        }
        for (uint32_t step = 0; step < undone; step += 1) {
            TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
        }
        TEST_CHECK(blk_text_read(blk_document_text(self.document), 0, after, sizeof(after) - 1U,
                       &size) == BLK_OK);
        TEST_CHECK(memcmp(before, after, sizeof(before)) == 0);
        person_gets(&other, &self);
        text_is(&other, (const char *)after);
        close(&self);
        close(&other);
    }
}

// The first half of a text is off when there is no room to keep the second one.
static void test_an_undo_that_stops_in_the_middle(void) {
    static const blk_together_limits limits = {.size = sizeof(limits), .kept_bytes_max = 8};
    person self;
    person other;
    open_with(&self, "0123456789", 1, &limits);
    open_with(&other, "", 2, NULL);
    TEST_CHECK(edit(&self, 0, 0, "abcdef") == BLK_OK);
    person_gets(&other, &self);
    TEST_CHECK(edit(&other, 3, 3, "-") == BLK_OK);
    TEST_CHECK(edit(&other, 7, 11, "") == BLK_OK);
    person_gets(&self, &other);
    text_is(&self, "abc-def456789");
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_LIMIT_REACHED);
        TEST_CHECK(info_of(&self).full == BLK_TOGETHER_FULL_KEPT);
        TEST_CHECK(info_of(&self).has_unseen == 0);
        person_gets(&self, &other); // Nothing is left to be written.
        text_is(&self, "abc-def456789");
    }
    const blk_together_limits larger = {.size = sizeof(larger), .kept_bytes_max = 64};
    TEST_CHECK(blk_together_reserve(self.together, &larger) == BLK_OK);
    TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
    text_is(&self, "-456789");
    TEST_CHECK(blk_document_redo(self.document, NULL) == BLK_OK);
    text_is(&self, "abc-def456789");
    person_gets(&other, &self);
    text_is(&other, "abc-def456789");
    close(&self);
    close(&other);
}

static void test_wrong_messages_are_told(void) {
    person self;
    person other;
    open_with(&self, "text", 1, NULL);
    open_with(&other, "", 2, NULL);
    uint8_t bytes[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t size = 0;
    TEST_CHECK(blk_together_receive(self.together, bytes, 0, 0) == BLK_INVALID);
    TEST_CHECK(blk_together_send(self.together, bytes, 100, &size) == BLK_INVALID);
    TEST_CHECK(blk_together_send(self.together, bytes, sizeof(bytes), &size) == BLK_OK);
    TEST_CHECK(size <= 48);
    TEST_CHECK(blk_together_send(self.together, bytes, sizeof(bytes), &size) == BLK_NOTHING_TO_DO);
    uint64_t from = 0;
    TEST_CHECK(blk_together_missing(self.together, (blk_piece){.text = NULL}, &from, bytes,
                   sizeof(bytes), &size) == BLK_OK);
    TEST_CHECK(
        blk_together_message_kind(other.together, bytes, size) == BLK_TOGETHER_MESSAGE_EDITS);
    // It is of this person, who knows it.
    TEST_CHECK(blk_together_receive(self.together, bytes, size, 0) == BLK_NOTHING_TO_DO);
    bytes[0] = 2;
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_UNSUPPORTED);
    bytes[0] = 1;
    bytes[2] ^= 1U; // Another session.
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_INVALID);
    bytes[2] ^= 1U;
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_OK);
    TEST_CHECK(blk_together_step(other.together, 0, NULL) == BLK_OK);
    text_is(&other, "text");
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_NOTHING_TO_DO);
    // Somebody writes in the name of the other one.
    TEST_CHECK(edit(&self, 0, 0, "a") == BLK_OK);
    TEST_CHECK(blk_together_send(self.together, bytes, sizeof(bytes), &size) == BLK_OK);
    bk_wire_head head = bk_wire_head_read(bytes, (uint32_t)size);
    bytes[head.people_at] = 2;
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_INVALID);
    // A deletion of what is not a letter: it has a good form, and the step finds it.
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    bk_wire_write_head(&writer, BK_WIRE_EDITS, SESSION);
    bk_wire_write(&writer, 1);
    bk_wire_write_long(&writer, 3);
    const bk_wire_edit first = {.kind = BK_WIRE_DELETE, .size = 1, .other_count = 0};
    bk_wire_write_edit(&writer, &first);
    TEST_CHECK(blk_together_receive(other.together, bytes, writer.at, 77) == BLK_OK);
    blk_together_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_together_step(other.together, 0, &answer) == BLK_OK);
    TEST_CHECK(answer.waiting == 1 && answer.is_more == 0); // It may still come.
    blk_together_forget_waiting(other.together);
    TEST_CHECK(info_of(&other).messages == 0);
    writer.at = 0;
    bk_wire_write_head(&writer, BK_WIRE_EDITS, SESSION);
    bk_wire_write(&writer, 2);
    bk_wire_write_long(&writer, 3);
    bk_wire_write_long(&writer, 1);
    const bk_wire_edit text = {.kind = BK_WIRE_WRITE,
        .size = 2,
        .other = BK_WIRE_NOBODY,
        .key = 1,
        .text = (const uint8_t *)"\xC3\xA9"};
    bk_wire_write_edit(&writer, &text);
    bk_wire_write_bytes(&writer, text.text, 2);
    const bk_wire_edit half = {.kind = BK_WIRE_DELETE, .count = 2, .size = 1};
    bk_wire_write_edit(&writer, &half);
    TEST_CHECK(blk_together_receive(other.together, bytes, writer.at, 78) == BLK_OK);
    TEST_CHECK(blk_together_step(other.together, 0, &answer) == BLK_INVALID);
    TEST_CHECK(answer.tag == 78 && answer.changed == 1);
    TEST_CHECK(info_of(&other).messages == 0);
    text_is(&other, "\xC3\xA9text");
    close(&self);
    close(&other);
}

// One edit of somebody, in a message of its own.
static void person_gets_edit(const person *to, uint64_t number, const bk_wire_edit *one) {
    uint8_t bytes[128];
    bk_wire_writer writer = {.bytes = bytes, .size = sizeof(bytes)};
    bk_wire_write_head(&writer, BK_WIRE_EDITS, SESSION);
    bk_wire_write(&writer, 2);
    bk_wire_write_long(&writer, number);
    bk_wire_write_long(&writer, 1);
    bk_wire_write_edit(&writer, one);
    if (one->kind == BK_WIRE_WRITE) bk_wire_write_bytes(&writer, one->text, one->size);
    TEST_CHECK(blk_together_receive(to->together, bytes, writer.at, (uint32_t)number) == BLK_OK);
}

static void test_who_did_nothing_takes_no_place(void) {
    static const blk_together_limits limits = {
        .size = sizeof(limits), .people_max = 3, .messages_max = 4, .runs_max = 64};
    person self;
    open_with(&self, "\xC3\xA9 text", 1, &limits);
    const blk_together_info before = info_of(&self);
    TEST_CHECK(before.people == 1);
    const bk_wire_edit wrong[] = {
        {.kind = BK_WIRE_DELETE, .size = 1, .other = 1}, // Half a letter.
        {.kind = BK_WIRE_WRITE, .size = 1, .other = 1, .key = 9, .text = (const uint8_t *)"a"},
        {.kind = BK_WIRE_WRITE,
            .size = 1,
            .other = 1,
            .other_count = 3,
            .key = 2,
            .text = (const uint8_t *)"a"}, // Before the one that it is after.
        {.kind = BK_WIRE_DELETE, .size = 5, .other = 1, .other_count = 90}, // It did not come yet.
    };
    for (uint64_t number = 2; number < 260; number += 1) {
        person_gets_edit(&self, number, &wrong[number % 4U]);
        blk_together_answer answer = {.size = sizeof(answer)};
        const blk_result result = blk_together_step(self.together, 0, &answer);
        TEST_CHECK(result == BLK_INVALID || (result == BLK_OK && answer.waiting == 1));
        TEST_CHECK(info_of(&self).people == before.people);
        blk_together_forget_waiting(self.together);
    }
    TEST_CHECK(info_of(&self).runs == before.runs);
    // There is place for who does something, also after a refusal of the same number.
    const bk_wire_edit good = {.kind = BK_WIRE_WRITE,
        .size = 1,
        .other = BK_WIRE_NOBODY,
        .key = 1,
        .text = (const uint8_t *)"a"};
    person_gets_edit(&self, 2, &good);
    person_gets_edit(&self, 259, &good);
    TEST_CHECK(blk_together_step(self.together, 0, NULL) == BLK_OK);
    TEST_CHECK(info_of(&self).people == 3);
    text_is(&self, "aa\xC3\xA9 text");
    close(&self);
}

// A person writes at a place where a letter of theirs is already: no run is cut for it.
static void test_a_text_that_is_there_cuts_nothing(void) {
    person self;
    open_with(&self, "text", 1, NULL);
    const bk_wire_edit first = {.kind = BK_WIRE_WRITE,
        .size = 6,
        .other = BK_WIRE_NOBODY,
        .key = 1,
        .text = (const uint8_t *)"abcdef"};
    person_gets_edit(&self, 2, &first);
    TEST_CHECK(blk_together_step(self.together, 0, NULL) == BLK_OK);
    const uint32_t runs = info_of(&self).runs;
    for (uint32_t after = 0; after < 5; after += 1) {
        const bk_wire_edit again = {.kind = BK_WIRE_WRITE,
            .count = 6,
            .size = 1,
            .other = 0,
            .other_count = after,
            .key = after + 2U,
            .text = (const uint8_t *)"x"};
        person_gets_edit(&self, 2, &again);
        TEST_CHECK(blk_together_step(self.together, 0, NULL) == BLK_INVALID);
        TEST_CHECK(info_of(&self).runs == runs);
    }
    text_is(&self, "abcdeftext");
    close(&self);
}

static void test_cursors_go_with_the_text(void) {
    person self;
    person other;
    open_with(&self, "one two", 1, NULL);
    open_with(&other, "", 2, NULL);
    person_gets(&other, &self);
    uint8_t bytes[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t size = 0;
    const blk_selection mine[2] = {{.anchor = 4, .cursor = 7}, {.anchor = 0, .cursor = 0}};
    blk_together_cursors cursors = {.size = sizeof(cursors),
        .count = 2,
        .selections = mine,
        .name = (const uint8_t *)"me",
        .name_bytes = 2};
    TEST_CHECK(
        blk_together_cursors_write(self.together, &cursors, bytes, sizeof(bytes), &size) == BLK_OK);
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_OK);
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_together_receive(self.together, bytes, size, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(edit(&other, 1, 5, "--------") == BLK_OK); // "o--------wo".
    blk_together_present present = {.size = sizeof(present)};
    TEST_CHECK(blk_together_present_get(other.together, 0, &present) == BLK_OK);
    TEST_CHECK(present.person == 1 && present.selections == 2);
    TEST_CHECK(present.name_bytes == 2 && memcmp(present.name, "me", 2) == 0);
    TEST_CHECK(blk_together_present_get(other.together, 1, &present) == BLK_NOTHING_TO_DO);
    blk_selection found[2];
    TEST_CHECK(blk_together_selections(other.together, 0, found, 2) == 2);
    TEST_CHECK(found[0].anchor == 1 || found[0].anchor == 9);
    TEST_CHECK(found[0].cursor == 11);
    TEST_CHECK(found[1].anchor == 0 && found[1].cursor == 0);
    TEST_CHECK(blk_together_selections(other.together, 1, found, 2) == 0);
    TEST_CHECK(blk_together_gone(other.together, 1) == BLK_OK);
    TEST_CHECK(blk_together_gone(other.together, 1) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_together_selections(other.together, 0, found, 2) == 0);
    // What is out of the text, or a name that is too long.
    const blk_selection outside = {.anchor = 8, .cursor = 8};
    cursors.selections = &outside;
    cursors.count = 1;
    TEST_CHECK(blk_together_cursors_write(self.together, &cursors, bytes, sizeof(bytes), &size) ==
               BLK_INVALID);
    cursors.count = 0;
    cursors.name = bytes;
    cursors.name_bytes = BLK_TOGETHER_NAME_BYTES_MAX + 1U;
    TEST_CHECK(blk_together_cursors_write(self.together, &cursors, bytes, sizeof(bytes), &size) ==
               BLK_LIMIT_REACHED);
    close(&self);
    close(&other);
}

static void test_seen_says_how_much_room_it_needs(void) {
    person self;
    person other;
    open_with(&self, "one", 1, NULL);
    open_with(&other, "", 2, NULL);
    uint8_t seen[128];
    uint8_t bytes[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t size = 0;
    TEST_CHECK(blk_together_seen(other.together, seen, 1, &size) == BLK_LIMIT_REACHED);
    TEST_CHECK(size > 1 && size <= sizeof(seen));
    TEST_CHECK(blk_together_seen(other.together, seen, size, &size) == BLK_OK);
    TEST_CHECK(blk_together_message_kind(self.together, seen, size) == BLK_TOGETHER_MESSAGE_SEEN);
    TEST_CHECK(blk_together_receive(self.together, seen, size, 0) == BLK_INVALID); // For `missing`.
    const blk_piece theirs = {.text = seen, .text_bytes = size};
    uint64_t from = 0;
    uint64_t message_bytes = 0;
    TEST_CHECK(blk_together_missing(
                   self.together, theirs, &from, bytes, sizeof(bytes), &message_bytes) == BLK_OK);
    TEST_CHECK(blk_together_receive(other.together, bytes, message_bytes, 0) == BLK_OK);
    TEST_CHECK(blk_together_step(other.together, 0, NULL) == BLK_OK);
    text_is(&other, "one");
    TEST_CHECK(blk_together_missing(self.together, theirs, &from, bytes, sizeof(bytes),
                   &message_bytes) == BLK_NOTHING_TO_DO);
    from = UINT64_MAX;
    TEST_CHECK(blk_together_missing(self.together, theirs, &from, bytes, sizeof(bytes),
                   &message_bytes) == BLK_INVALID);
    close(&self);
    close(&other);
}

// Nobody asks for anything again here, so an edit that a step passes over is never seen.
static void test_a_step_that_stops_loses_nothing(void) {
    for (uint32_t work = 1; work < 6; work += 1) {
        person self;
        person other;
        open_with(&self, "some text", 1, NULL);
        open_with(&other, "", 2, NULL);
        for (uint32_t index = 0; index < 40; index += 1) {
            const uint32_t place = index % 7U;
            TEST_CHECK(edit(&self, place, place + (index % 3U), index % 4U == 0 ? "" : "ab") !=
                       BLK_INVALID);
            if (index % 5U == 1) TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
        }
        uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
        uint64_t size = 0;
        while (blk_together_send(self.together, message, sizeof(message), &size) == BLK_OK) {
            TEST_CHECK(blk_together_receive(other.together, message, size, 0) == BLK_OK);
        }
        blk_together_answer answer = {.is_more = 1};
        for (uint32_t step = 0; answer.is_more != 0; step += 1) {
            TEST_CHECK(step < 2000);
            answer = (blk_together_answer){.size = sizeof(answer)};
            TEST_CHECK(blk_together_step(other.together, work, &answer) == BLK_OK);
        }
        TEST_CHECK(answer.waiting == 0);
        TEST_CHECK(info_of(&other).messages == 0);
        uint8_t text[256] = {0};
        TEST_CHECK(blk_text_read(blk_document_text(self.document), 0, text, sizeof(text) - 1U,
                       &size) == BLK_OK);
        text_is(&other, (const char *)text);
        close(&self);
        close(&other);
    }
}

// Everything that the header does not name as the end of the name of somebody who is present. The
// sanitizer sees a name that is read after its memory is released.
static void test_a_name_stays_as_long_as_it_is_said(void) {
    person self;
    person other;
    open_with(&self, "one two", 1, NULL);
    open_with(&other, "", 2, NULL);
    person_gets(&other, &self);
    uint8_t cursors[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint8_t bytes[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t cursors_bytes = 0;
    uint64_t size = 0;
    const blk_selection place = {.anchor = 4, .cursor = 7};
    const blk_together_cursors mine = {.size = sizeof(mine),
        .count = 1,
        .selections = &place,
        .name = (const uint8_t *)"me",
        .name_bytes = 2};
    TEST_CHECK(blk_together_cursors_write(
                   self.together, &mine, cursors, sizeof(cursors), &cursors_bytes) == BLK_OK);
    TEST_CHECK(edit(&self, 0, 0, "more ") == BLK_OK);
    TEST_CHECK(blk_together_send(self.together, bytes, sizeof(bytes), &size) == BLK_OK);
    TEST_CHECK(blk_together_receive(other.together, bytes, size, 0) == BLK_OK);
    TEST_CHECK(blk_together_receive(other.together, cursors, cursors_bytes, 0) == BLK_OK);
    blk_together_present present = {.size = sizeof(present)};
    TEST_CHECK(blk_together_present_get(other.together, 0, &present) == BLK_OK);
    for (uint32_t call = 0; call < 12; call += 1) {
        uint64_t from = 0;
        blk_selection found;
        blk_together_present again = {.size = sizeof(again)};
        if (call == 0) TEST_CHECK(blk_together_step(other.together, 0, NULL) == BLK_OK);
        if (call == 1) TEST_CHECK(edit(&other, 0, 3, "") == BLK_OK);
        if (call == 2) TEST_CHECK(blk_document_undo(other.document, NULL) == BLK_OK);
        if (call == 3) TEST_CHECK(blk_document_redo(other.document, NULL) == BLK_OK);
        if (call == 4) blk_together_forget_waiting(other.together);
        if (call == 5) {
            TEST_CHECK(blk_together_send(other.together, bytes, sizeof(bytes), &size) == BLK_OK);
        }
        if (call == 6) {
            TEST_CHECK(blk_together_missing(other.together, (blk_piece){.text = NULL}, &from, bytes,
                           sizeof(bytes), &size) == BLK_OK);
        }
        if (call == 7) {
            TEST_CHECK(blk_together_seen(other.together, bytes, sizeof(bytes), &size) == BLK_OK);
        }
        if (call == 8) {
            TEST_CHECK(blk_together_cursors_write(
                           other.together, &mine, bytes, sizeof(bytes), &size) == BLK_OK);
        }
        if (call == 9) TEST_CHECK(blk_together_selections(other.together, 0, &found, 1) == 1);
        if (call == 10) TEST_CHECK(info_of(&other).present == 1);
        if (call == 11) {
            TEST_CHECK(blk_together_present_get(other.together, 0, &again) == BLK_OK);
            TEST_CHECK(again.name == present.name);
        }
        TEST_CHECK(present.name_bytes == 2 && memcmp(present.name, "me", 2) == 0);
    }
    // A reserve moves it, so it is asked again.
    const blk_together_limits larger = {.size = sizeof(larger), .runs_max = 1U << 17U};
    TEST_CHECK(blk_together_reserve(other.together, &larger) == BLK_OK);
    TEST_CHECK(blk_together_present_get(other.together, 0, &present) == BLK_OK);
    TEST_CHECK(present.name_bytes == 2 && memcmp(present.name, "me", 2) == 0);
    close(&self);
    close(&other);
}

// Texts come and go until the document has no room, as a snapshot holds what was deleted.
static blk_result step_with_snapshot(
    const person *self, const person *other, blk_together_answer *answer) {
    static char large[2501];
    static uint8_t message[4096];
    memset(large, 'a', sizeof(large) - 1U);
    blk_result result = BLK_OK;
    for (uint32_t turn = 0; result == BLK_OK; turn += 1) {
        TEST_CHECK(turn < 100);
        const bool is_there = blk_text_end(blk_document_text(self->document)).byte > 0;
        TEST_CHECK(edit(self, 0, is_there ? 2500 : 0, is_there ? "" : large) == BLK_OK);
        uint64_t size = 0;
        while (blk_together_send(self->together, message, sizeof(message), &size) == BLK_OK) {
            TEST_CHECK(blk_together_receive(other->together, message, size, 0) == BLK_OK);
        }
        result = blk_together_step(other->together, 0, answer);
    }
    return result;
}

static void test_a_snapshot_without_room_is_told(void) {
    // The first time it is released, and the second one the document gets more.
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        person self;
        person other;
        open_with(&self, "", 1, NULL);
        open_with(&other, "", 2, NULL);
        blk_snapshot *snapshot = NULL;
        TEST_CHECK(blk_snapshot_take(other.document, &snapshot) == BLK_OK);
        blk_together_answer answer = {.size = sizeof(answer)};
        TEST_CHECK(step_with_snapshot(&self, &other, &answer) == BLK_SNAPSHOT_HOLDS_MEMORY);
        TEST_CHECK(answer.full == BLK_TOGETHER_FULL_DOCUMENT && answer.missing_bytes > 0);
        TEST_CHECK(info_of(&other).has_unseen == 1);
        TEST_CHECK(answer.changed == 0); // Only this text came, and nothing of it is there.
        if (turn == 0) blk_snapshot_release(snapshot);
        if (turn == 1) {
            TEST_CHECK(blk_document_reserve(other.document, answer.missing_bytes) == BLK_OK);
        }
        TEST_CHECK(blk_together_step(other.together, 0, &answer) == BLK_OK);
        TEST_CHECK(answer.full == BLK_TOGETHER_FULL_NONE && answer.missing_bytes == 0);
        TEST_CHECK(answer.changed == 1);
        TEST_CHECK(info_of(&other).has_unseen == 0);
        TEST_CHECK(blk_text_end(blk_document_text(other.document)).byte ==
                   blk_text_end(blk_document_text(self.document)).byte);
        if (turn == 1) blk_snapshot_release(snapshot);
        close(&self);
        close(&other);
    }
}

// Somebody goes on with a word, after another person wrote just after it. The letters that come
// then have seen the ones of the other, so in the list of all that was done they go after them.
static void test_a_word_that_goes_on_can_be_given(void) {
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        person ana;
        person ben;
        open_with(&ana, "", 71, NULL);
        open_with(&ben, "", 42, NULL);
        TEST_CHECK(edit(&ana, 0, 0, "bread") == BLK_OK);
        person_gets(&ben, &ana);
        TEST_CHECK(edit(&ben, 5, 5, "x") == BLK_OK);
        if (turn == 0) TEST_CHECK(edit(&ben, 5, 6, "") == BLK_OK);
        person_gets(&ana, &ben);
        const blk_edit more = {
            .start = 5, .end = 5, .text = (const uint8_t *)"s, milk", .text_bytes = 7};
        const blk_command command = {
            .size = sizeof(command), .flags = BLK_COMMAND_CONTINUES, .edits = &more, .count = 1};
        TEST_CHECK(blk_document_edit(ana.document, &command, NULL) == BLK_OK);
        person_gets(&ben, &ana);
        const person *both[2] = {&ana, &ben};
        for (uint32_t index = 0; index < 2; index += 1) {
            person one;
            open_with(&one, "", 99, NULL);
            uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
            uint64_t at = 0;
            uint64_t size = 0;
            while (blk_together_missing(both[index]->together, (blk_piece){.text = NULL}, &at,
                       message, sizeof(message), &size) == BLK_OK) {
                TEST_CHECK(blk_together_receive(one.together, message, size, 0) == BLK_OK);
            }
            TEST_CHECK(blk_together_step(one.together, 0, NULL) == BLK_OK);
            TEST_CHECK(info_of(&one).messages == 0);
            text_is(&one, turn == 0 ? "breads, milk" : "breads, milkx");
            close(&one);
        }
        close(&ana);
        close(&ben);
    }
}

#define WRITERS_MAX 8U
#define WRITERS_FREE 3U // Runs. Joining needs two.
#define PASTED_BYTES UINT64_C(60000)

// A document without room for what the others go on writing: the word of each one of them has its
// first letter in the text, and the others wait in the module.
static void writers_open(person *self, person *writers, uint32_t count) {
    static char pasted[PASTED_BYTES + 1U];
    memset(pasted, 'p', PASTED_BYTES);
    const blk_together_limits limits = {.size = sizeof(limits), .runs_max = count + WRITERS_FREE};
    open_with(self, "", 71, &limits);
    for (uint32_t index = 0; index < count; index += 1) {
        const char letter[2] = {(char)('a' + index), 0};
        writers[index] = (person){.document = NULL};
        TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                           .allocator = app_allocator(&writers[index].memory),
                                           .text_bytes_max = 2U * PASTED_BYTES},
                       &writers[index].document) == BLK_OK);
        const blk_together_options options = options_of(&writers[index], 100U + index);
        TEST_CHECK(blk_together_create(&options, &writers[index].together) == BLK_OK);
        TEST_CHECK(edit(&writers[index], 0, 0, letter) == BLK_OK);
        person_gets(self, &writers[index]);
    }
    // All of it joins in one step, and is written in one command, which does not fit.
    for (uint32_t index = 0; index < count; index += 1) {
        const bool is_last = index + 1U == count;
        TEST_CHECK(edit(&writers[index], 1, 1, is_last ? pasted : "yz") == BLK_OK);
        person_sends(&writers[index], self);
    }
    blk_together_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_together_step(self->together, 4U * PASTED_BYTES, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.full == BLK_TOGETHER_FULL_DOCUMENT);
    TEST_CHECK(answer.is_more == 0);
    TEST_CHECK(blk_text_end(blk_document_text(self->document)).byte == count);
    TEST_CHECK(info_of(self).runs == count);
}

// Each word that is only half in the text is cut where that half ends, and needs one run more.
static void test_deleting_words_that_are_half_there(void) {
    for (uint32_t count = 1; count <= WRITERS_MAX; count += 1) {
        const uint32_t more_last = WRITERS_MAX + 2U;
        for (uint32_t more = 0; more <= more_last; more += 1) {
            person self;
            person writers[WRITERS_MAX];
            writers_open(&self, writers, count);
            const blk_together_limits limits = {
                .size = sizeof(limits), .runs_max = count + WRITERS_FREE + more};
            TEST_CHECK(blk_together_reserve(self.together, &limits) == BLK_OK);
            const blk_result result = edit(&self, 0, count, "");
            const uint64_t left = blk_text_end(blk_document_text(self.document)).byte;
            TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
            TEST_CHECK(left == (result == BLK_OK ? 0 : count));
            if (result != BLK_OK) TEST_CHECK(info_of(&self).full == BLK_TOGETHER_FULL_RUNS);
            if (more == 0) TEST_CHECK(result == BLK_LIMIT_REACHED);
            if (more == more_last) TEST_CHECK(result == BLK_OK);
            for (uint32_t index = 0; index < count; index += 1) close(&writers[index]);
            close(&self);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_what_makes_no_sense_is_refused),
        TEST_CASE(test_a_command_without_room_changes_nothing),
        TEST_CASE(test_an_undo_without_room_changes_nothing),
        TEST_CASE(test_an_undo_that_stops_in_the_middle),
        TEST_CASE(test_wrong_messages_are_told),
        TEST_CASE(test_who_did_nothing_takes_no_place),
        TEST_CASE(test_a_text_that_is_there_cuts_nothing),
        TEST_CASE(test_cursors_go_with_the_text),
        TEST_CASE(test_a_name_stays_as_long_as_it_is_said),
        TEST_CASE(test_seen_says_how_much_room_it_needs),
        TEST_CASE(test_a_step_that_stops_loses_nothing),
        TEST_CASE(test_a_snapshot_without_room_is_told),
        TEST_CASE(test_a_word_that_goes_on_can_be_given),
        TEST_CASE(test_deleting_words_that_are_half_there),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
