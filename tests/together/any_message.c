#include "together/any_message.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SESSION 0x1234U
#define ME 7U
#define PEOPLE 4U
#define STEPS_MAX 4096U

// The first byte of a message in the data: what it is, how much of its start is good, and what the
// person does after it. The second one is how many bytes come from the data.
#define ANY_KIND 3U // Zero is how the text is saved.
#define ANY_HEAD_SHIFT 2U
#define ANY_HEAD 3U
#define ANY_DOES_SHIFT 4U

typedef enum any_head {
    ANY_HEAD_NONE, // All the bytes are the ones of the data.
    ANY_HEAD_SESSION,
    ANY_HEAD_PEOPLE, // The people too, so what comes next is an edit.
    ANY_HEAD_ALL,    // All of the form is good, and the data says the numbers that it has.
} any_head;

#define ANY_EDIT_BYTES 7U // Of the data, for each edit.
#define ANY_EDITS_MAX 40U
#define ANY_TEXT_BYTES 12U
// From this one on, a byte is a number next to the largest one.
#define ANY_LARGE 0xF8U

typedef struct any_copy {
    app_memory memory;
    blk_document *document;
    blk_together *together;
} any_copy;

static void any_open(any_copy *self) {
    static const blk_together_limits limits = {.size = sizeof(limits),
        .runs_max = 8,
        .edits_max = 48,
        .kept_bytes_max = 24,
        .inbox_bytes_max = 512,
        .messages_max = 4,
        .writes_max = 4,
        .people_max = 3,
        .present_max = 2,
        .selections_max = 2};
    static const char text[] = "the text\n";
    *self = (any_copy){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = allocator,
                                       .text = (const uint8_t *)text,
                                       .text_bytes = strlen(text),
                                       .text_bytes_max = 4096},
                   &self->document) == BLK_OK);
    TEST_CHECK(blk_together_create(&(blk_together_options){.size = sizeof(blk_together_options),
                                       .flags = BLK_TOGETHER_STARTS,
                                       .allocator = allocator,
                                       .document = self->document,
                                       .limits = &limits,
                                       .session = SESSION,
                                       .person = ME},
                   &self->together) == BLK_OK);
}

static void any_close(any_copy *self) {
    TEST_CHECK(blk_together_destroy(self->together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static uint64_t any_text_bytes(const any_copy *self) {
    return blk_text_end(blk_document_text(self->document)).byte;
}

static blk_together_info any_info(const any_copy *self) {
    blk_together_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_together_info_get(self->together, &info) == BLK_OK);
    return info;
}

// Twice as much of what is full, up to some size.
static void any_reserve(const any_copy *self, uint32_t full) {
    const blk_together_info info = any_info(self);
    blk_together_limits limits = {.size = sizeof(limits)};
    if (full == BLK_TOGETHER_FULL_RUNS) limits.runs_max = 2U * info.runs_max;
    if (full == BLK_TOGETHER_FULL_EDITS) limits.edits_max = 2U * info.edits_max;
    if (full == BLK_TOGETHER_FULL_KEPT) limits.kept_bytes_max = 2U * info.kept_bytes_max;
    if (full == BLK_TOGETHER_FULL_PEOPLE) limits.people_max = 2U * info.people_max;
    if (full == BLK_TOGETHER_FULL_MESSAGES) limits.messages_max = 2U * info.messages_max;
    if (info.reserved_bytes > 1U << 20U) return;
    TEST_CHECK(blk_together_reserve(self->together, &limits) == BLK_OK);
}

static void any_step(const any_copy *self) {
    blk_together_answer answer = {.is_more = 1};
    for (uint32_t step = 0; answer.is_more != 0; step += 1) {
        TEST_CHECK(step < STEPS_MAX);
        answer = (blk_together_answer){.size = sizeof(answer)};
        const blk_result result = blk_together_step(self->together, 3, &answer);
        TEST_CHECK(result == BLK_OK || result == BLK_INVALID || result == BLK_LIMIT_REACHED);
        if (result == BLK_LIMIT_REACHED) return;
    }
    for (uint32_t index = 0; index < 2; index += 1) {
        blk_selection selections[2];
        const uint32_t count = blk_together_selections(self->together, index, selections, 2);
        for (uint32_t at = 0; at < count; at += 1) {
            TEST_CHECK(selections[at].anchor <= any_text_bytes(self));
            TEST_CHECK(selections[at].cursor <= any_text_bytes(self));
        }
    }
}

// How much of each one is here.
static void any_seen(const any_copy *self, uint32_t *seen) {
    uint8_t bytes[1024];
    uint64_t size = 0;
    TEST_CHECK(blk_together_seen(self->together, bytes, sizeof(bytes), &size) == BLK_OK);
    const bk_wire_head head = bk_wire_head_read(bytes, (uint32_t)size);
    bk_wire_reader reader = {.bytes = bytes, .size = (uint32_t)size, .at = head.body_at};
    for (uint32_t index = 0; index < PEOPLE; index += 1) seen[index] = 0;
    for (uint32_t index = 0; index < head.people_count; index += 1) {
        const uint64_t person = bk_wire_person(bytes, &head, index);
        const uint32_t count = bk_wire_read(&reader);
        TEST_CHECK(count > 0 || person == ME); // Who did nothing has no place.
        if (person >= ME && person < ME + PEOPLE) seen[person - ME] = count;
    }
}

static uint32_t any_number(uint8_t byte, uint32_t below) {
    return byte >= ANY_LARGE ? UINT32_MAX - (0xFFU - byte) : byte % below;
}

// An edit that is nearly the next one of somebody, with any numbers.
static void any_edit_write(bk_wire_writer *writer, const uint8_t *data, uint32_t *seen) {
    bk_wire_edit edit = {.kind = data[0] & 3U,
        .person = data[1] % PEOPLE,
        .starts = (data[0] & 4U) == 0,
        .size = any_number(data[2], ANY_TEXT_BYTES),
        .other_count = any_number(data[3], 32),
        .other = data[4] % (PEOPLE + 1U),
        .key = any_number(data[5], 16)};
    edit.count = seen[edit.person];
    if (data[6] >= 128U) edit.count += data[6] >= ANY_LARGE ? any_number(data[6], 1) : data[6] % 4U;
    if (edit.size == 0) edit.size = 1;
    if (edit.other == PEOPLE) edit.other = edit.kind == BK_WIRE_WRITE ? BK_WIRE_NOBODY : 0;
    const bool is_turn = edit.kind == BK_WIRE_OFF || edit.kind == BK_WIRE_ON;
    if (is_turn && data[3] < 128U) edit.other_count = 0;
    if (is_turn && data[2] < 128U && edit.other_count < edit.count) {
        edit.size = edit.count - edit.other_count; // Up to the last thing.
    }
    edit.is_after_own = edit.kind == BK_WIRE_WRITE && (data[0] & 8U) != 0;
    bk_wire_write_edit(writer, &edit);
    seen[edit.person] = edit.count + (is_turn ? 1U : edit.size);
    if (edit.kind != BK_WIRE_WRITE) return;
    // One of them has letters that may be cut.
    static const char *const texts[] = {"abc\ndefghijk", "ab\n\xC3\xA9\xF0\x9F\x98\x80xyz"};
    const uint32_t size = edit.size < ANY_TEXT_BYTES ? edit.size : ANY_TEXT_BYTES;
    bk_wire_write_bytes(writer, (const uint8_t *)texts[data[0] >> 7U], size);
}

// The cursors of somebody, next to any letters.
static void any_cursors_write(bk_wire_writer *writer, const uint8_t *data, uint32_t size) {
    const uint32_t places = size / 2U < 6U ? (size / 2U) & ~1U : 6U;
    bk_wire_write(writer, size > 0 ? data[0] : 0); // Their count.
    bk_wire_write(writer, 3);
    bk_wire_write_bytes(writer, (const uint8_t *)"a\xC3\xA9", 3);
    bk_wire_write(writer, places / 2U);
    for (uint32_t place = 0; place < places; place += 1) {
        const uint32_t person = data[0] % ((2U * PEOPLE) + 1U); // After its letter, or before it.
        bk_wire_write(writer, person);
        if (person > 0) bk_wire_write(writer, any_number(data[1], 32));
        data = &data[2];
    }
}

static void any_saving_write(bk_wire_writer *writer, const uint8_t *data, uint32_t size) {
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        const uint8_t byte = size > what ? data[what] : 0;
        const uint32_t count = any_number(byte, 32);
        const bool is_nobody = count == 0;
        bk_wire_write_saving(writer,
            &(bk_wire_saving){
                .person = is_nobody ? BK_WIRE_NOBODY : what, .count = count, .value = byte & 1U});
    }
}

static void any_edits_write(
    const any_copy *self, bk_wire_writer *writer, const uint8_t *data, uint32_t size) {
    uint32_t seen[PEOPLE];
    any_seen(self, seen);
    for (uint32_t edit = 0; size >= ANY_EDIT_BYTES && edit < ANY_EDITS_MAX; edit += 1) {
        any_edit_write(writer, data, seen);
        data = &data[ANY_EDIT_BYTES];
        size -= ANY_EDIT_BYTES;
    }
}

// It is the message with what another copy has too: all of what that one asks for is given.
static void any_missing(const any_copy *self, const uint8_t *bytes, uint32_t size) {
    static uint8_t answer[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    const blk_piece seen = {.text = bytes, .text_bytes = size};
    uint64_t from = 0;
    uint64_t answer_bytes = 0;
    blk_result result = BLK_OK;
    for (uint32_t turn = 0; result == BLK_OK; turn += 1) {
        TEST_CHECK(turn < STEPS_MAX);
        result = blk_together_missing(
            self->together, seen, &from, answer, sizeof(answer), &answer_bytes);
        TEST_CHECK(answer_bytes <= sizeof(answer));
    }
    const uint32_t kind = blk_together_message_kind(self->together, bytes, size);
    TEST_CHECK((result == BLK_INVALID) == (kind != BLK_TOGETHER_MESSAGE_SEEN));
}

// The bytes are in a block of just their size, so that nobody reads after the last one.
static void any_message(const any_copy *self, uint32_t first, const uint8_t *data, uint32_t size) {
    uint8_t start[BK_WIRE_HEAD_BYTES + 1U + (8U * PEOPLE) +
                  (ANY_EDITS_MAX * (BK_WIRE_EDIT_BYTES_MAX + ANY_TEXT_BYTES))];
    bk_wire_writer writer = {.bytes = start, .size = sizeof(start)};
    const uint32_t head = (first >> ANY_HEAD_SHIFT) & ANY_HEAD;
    const uint32_t said = first & ANY_KIND;
    const bool is_edits = said == BK_WIRE_SEEN && head == ANY_HEAD_ALL;
    const uint32_t kind = is_edits ? BK_WIRE_EDITS : said == 0 ? BK_WIRE_SAVING : said;
    const uint32_t people = kind == BK_WIRE_SAVING ? BK_WIRE_SAVING_COUNT : PEOPLE;
    if (head >= ANY_HEAD_SESSION) bk_wire_write_head(&writer, kind, SESSION);
    // The first one is whose cursors they are, and nobody takes their own.
    const uint32_t whose = kind == BK_WIRE_CURSORS || kind == BK_WIRE_SAVING
                               ? 1U + (size % (PEOPLE - 1U))
                               : 0;
    if (head >= ANY_HEAD_PEOPLE) bk_wire_write(&writer, people);
    for (uint32_t index = 0; head >= ANY_HEAD_PEOPLE && index < people; index += 1) {
        bk_wire_write_long(&writer, ME + ((index + whose) % PEOPLE));
    }
    if (head == ANY_HEAD_ALL) {
        if (kind == BK_WIRE_CURSORS) any_cursors_write(&writer, data, size);
        if (kind == BK_WIRE_SAVING) any_saving_write(&writer, data, size);
        if (kind == BK_WIRE_EDITS) any_edits_write(self, &writer, data, size);
        size = 0;
    }
    const uint32_t message_bytes = writer.at + size;
    if (message_bytes == 0) return;
    uint8_t *bytes = malloc(message_bytes);
    TEST_CHECK(bytes != NULL);
    memcpy(bytes, start, writer.at);
    memcpy(&bytes[writer.at], data, size);
    const uint32_t found = blk_together_message_kind(self->together, bytes, message_bytes);
    TEST_CHECK(found <= BLK_TOGETHER_MESSAGE_SAVING);
    const blk_result result = blk_together_receive(self->together, bytes, message_bytes, 5);
    TEST_CHECK(result != BLK_OK || found != BLK_TOGETHER_MESSAGE_WRONG);
    any_missing(self, bytes, message_bytes);
    free(bytes);
}

static void any_edit(const any_copy *self, uint32_t which) {
    const uint64_t size = any_text_bytes(self);
    const blk_edit edit = {.start = which % 2U == 0 ? size : 0,
        .end = size,
        .text = (const uint8_t *)"mine",
        .text_bytes = which % 3U == 0 ? 0 : 4};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const blk_result result = blk_document_edit(self->document, &command, NULL);
    TEST_CHECK(result != BLK_INVALID);
}

static void any_do(const any_copy *self, uint32_t action) {
    if (action < 4) any_edit(self, action);
    if (action == 4 || action == 5) (void)blk_document_undo(self->document, NULL);
    if (action == 6) (void)blk_document_redo(self->document, NULL);
    if (action == 7) blk_together_forget_waiting(self->together);
    if (action == 8) any_reserve(self, any_info(self).full);
    if (action == 9) {
        const uint32_t newline = 1U - any_info(self).newline;
        TEST_CHECK(blk_document_newline_set(self->document, newline, 0, NULL) == BLK_OK);
    }
    if (action == 10) {
        const uint32_t has_mark = 1U - any_info(self).has_mark;
        const blk_result result = blk_together_mark_set(self->together, has_mark);
        TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
    }
}

void any_message_run(const uint8_t *data, uint32_t size) {
    any_copy self;
    any_open(&self);
    uint32_t at = 0;
    while (size - at >= 2U) {
        const uint32_t first = data[at];
        const uint32_t left = size - at - 2U;
        const uint32_t bytes = data[at + 1U] < left ? data[at + 1U] : left;
        any_message(&self, first, &data[at + 2U], bytes);
        at += 2U + bytes;
        any_do(&self, first >> ANY_DOES_SHIFT);
        any_step(&self);
    }
    any_close(&self);
}
