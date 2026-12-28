#include "together/network.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"
#include "together/letters_model.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define COPIES_MAX 4U
#define SESSION 0x5E55U
#define MESSAGES_MAX 512U
#define MESSAGE_BYTES 4096U
#define TEXT_MAX 2500U // Of all that is written, so that the model has room for it.
#define THINGS_LAST 2400U
#define PEOPLE_LAST 12U
#define RESERVED_LAST 33554432U

// Who changed how the text is saved, of all that a copy sent or got: the larger count, and then the
// larger person. It is learned from the messages, as the letters.
typedef struct saved_model {
    uint64_t person;
    uint32_t count;
    uint32_t value;
} saved_model;

typedef struct copy {
    app_memory *memory; // It does not move with the copy.
    blk_document *document;
    blk_together *together;
    uint32_t person; // In the numbers that were given.
    uint32_t end;    // Of the last text that this person wrote, if nobody moved it.
    saved_model saved[BK_WIRE_SAVING_COUNT];
} copy;

typedef struct message {
    uint8_t *bytes;
    uint32_t size;
    uint32_t to;
} message;

typedef struct network {
    const uint8_t *data;
    uint32_t size;
    uint32_t at;
    copy copies[COPIES_MAX + 1U]; // And somebody who comes at the end.
    uint32_t count;
    uint32_t people; // How many numbers were given.
    uint32_t written;
    bool is_small; // The limits.
    bool is_whole; // Nothing is lost, so nobody has to ask for it.
    bool is_list;  // They write mostly at the end, and see what the others wrote before.
    message messages[MESSAGES_MAX];
    uint32_t messages_count;
    letters_model model;
} network;

static uint32_t next(network *self, uint32_t below) {
    TEST_CHECK(below > 0);
    if (self->at >= self->size) return 0;
    uint32_t number = self->data[self->at];
    self->at += 1;
    if (below > 256U && self->at < self->size) {
        number = (number << 8U) | self->data[self->at];
        self->at += 1;
    }
    return number % below;
}

// The numbers are not in the order in which people come.
static uint64_t person_number(uint32_t person) {
    return (uint64_t)(person + 1U) * UINT64_C(0x9E3779B97F4A7C15);
}

// Copies -----------------------------------------------------------------------------------------

static void copy_open(network *self, copy *one, const char *text, uint32_t flags) {
    static const blk_together_limits small = {.size = sizeof(small),
        .runs_max = 4,
        .edits_max = 4,
        .kept_bytes_max = 4,
        .inbox_bytes_max = 64,
        .messages_max = 1,
        .writes_max = 2,
        .people_max = 1,
        .present_max = 1,
        .selections_max = 2};
    *one = (copy){.memory = calloc(1, sizeof(app_memory)), .person = self->people};
    TEST_CHECK(one->memory != NULL);
    self->people += 1;
    const blk_allocator allocator = app_allocator(one->memory);
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = allocator,
                                       .text = (const uint8_t *)text,
                                       .text_bytes = strlen(text),
                                       .text_bytes_max = self->is_small ? 32 : 65536},
                   &one->document) == BLK_OK);
    const blk_together_options options = {.size = sizeof(options),
        .flags = flags,
        .allocator = allocator,
        .document = one->document,
        .limits = self->is_small ? &small : NULL,
        .session = SESSION,
        .person = person_number(one->person)};
    TEST_CHECK(blk_together_create(&options, &one->together) == BLK_OK);
}

static void copy_close(copy *one) {
    TEST_CHECK(blk_document_destroy(one->document) == BLK_BUSY);
    TEST_CHECK(blk_together_destroy(one->together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(one->document) == BLK_OK);
    TEST_CHECK(one->memory->alive == 0);
    free(one->memory);
}

static blk_together_info copy_info(const copy *one) {
    blk_together_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_together_info_get(one->together, &info) == BLK_OK);
    return info;
}

// Doubles what has no room. The runs get one more, so that they are nearly always full.
static void copy_reserve(copy *one, uint32_t full, uint64_t missing_bytes) {
    const blk_together_info info = copy_info(one);
    blk_together_limits limits = {.size = sizeof(limits)};
    if (full == BLK_TOGETHER_FULL_RUNS) limits.runs_max = info.runs_max + 1U;
    if (full == BLK_TOGETHER_FULL_EDITS) limits.edits_max = 2U * info.edits_max;
    if (full == BLK_TOGETHER_FULL_KEPT) limits.kept_bytes_max = 2U * info.kept_bytes_max;
    if (full == BLK_TOGETHER_FULL_PEOPLE) limits.people_max = 2U * info.people_max;
    if (full == BLK_TOGETHER_FULL_INBOX) limits.inbox_bytes_max = 2U * info.inbox_bytes_max;
    if (full == BLK_TOGETHER_FULL_MESSAGES) limits.messages_max = 2U * info.messages_max;
    if (full == BLK_TOGETHER_FULL_PRESENT) limits.present_max = 2U * info.present_max;
    if (full == BLK_TOGETHER_FULL_WRITES) limits.writes_max = 2U * info.writes_max;
    if (full == BLK_TOGETHER_FULL_DOCUMENT) {
        TEST_CHECK(missing_bytes > 0);
        TEST_CHECK(blk_document_reserve(one->document, missing_bytes) == BLK_OK);
        return;
    }
    TEST_CHECK(full != BLK_TOGETHER_FULL_NONE && full != BLK_TOGETHER_FULL_COUNT);
    TEST_CHECK(blk_together_reserve(one->together, &limits) == BLK_OK);
}

static uint32_t copy_text(const copy *one, uint8_t *text) {
    uint64_t read = 0;
    TEST_CHECK(blk_text_read(blk_document_text(one->document), 0, text, MODEL_LETTERS_MAX, &read) ==
               BLK_OK);
    TEST_CHECK(read < MODEL_LETTERS_MAX);
    return (uint32_t)read;
}

static blk_document_info copy_document(const copy *one) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(one->document, &info) == BLK_OK);
    return info;
}

// False if it is another kind of message.
static bool saved_learn(saved_model *saved, const uint8_t *bytes, uint32_t size) {
    if (bk_wire_check(bytes, size, SESSION) != BK_WIRE_SAVING) return false;
    const bk_wire_head head = bk_wire_head_read(bytes, size);
    bk_wire_reader reader = {.bytes = bytes, .size = size, .at = head.body_at};
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        const bk_wire_saving said = bk_wire_read_saving(&reader);
        if (said.person == BK_WIRE_NOBODY) continue;
        const saved_model one = {.person = bk_wire_person(bytes, &head, said.person),
            .count = said.count,
            .value = said.value};
        saved_model *now = &saved[what];
        const bool is_same = one.count == now->count && one.person == now->person;
        TEST_CHECK(!is_same || one.value == now->value);
        const bool is_newer = one.count > now->count ||
                              (one.count == now->count && one.person > now->person);
        if (is_newer) *now = one;
    }
    return true;
}

static void saved_check(const copy *one, const blk_together_info *info) {
    TEST_CHECK(copy_document(one).newline == one->saved[BK_WIRE_SAVING_NEWLINE].value);
    TEST_CHECK(info->newline == one->saved[BK_WIRE_SAVING_NEWLINE].value);
    TEST_CHECK(info->has_mark == one->saved[BK_WIRE_SAVING_MARK].value);
}

static void copy_check(network *self, const copy *one) {
    static uint8_t asked[1024];
    static uint8_t expected[MODEL_LETTERS_MAX];
    static uint8_t text[MODEL_LETTERS_MAX];
    const blk_together_info info = copy_info(one);
    if (info.has_unsent != 0 || info.has_unseen != 0) return;
    saved_check(one, &info);
    uint64_t size = 0;
    TEST_CHECK(blk_together_seen(one->together, asked, sizeof(asked), &size) == BLK_OK);
    const model_seen seen = letters_model_seen(&self->model, asked, (uint32_t)size);
    const uint32_t text_bytes = copy_text(one, text);
    TEST_CHECK(letters_model_text(&self->model, &seen, expected) == text_bytes);
    TEST_CHECK(memcmp(text, expected, text_bytes) == 0);
}

// The network ------------------------------------------------------------------------------------

static void network_put(network *self, uint32_t to, const uint8_t *bytes, uint32_t size) {
    if (self->messages_count == MESSAGES_MAX) { // It is lost.
        self->is_whole = false;
        return;
    }
    uint8_t *copied = malloc(size);
    TEST_CHECK(copied != NULL);
    memcpy(copied, bytes, size);
    self->messages[self->messages_count] = (message){.bytes = copied, .size = size, .to = to};
    self->messages_count += 1;
}

static void network_remove(network *self, uint32_t index) {
    free(self->messages[index].bytes);
    self->messages_count -= 1;
    self->messages[index] = self->messages[self->messages_count];
}

// Everything that a copy has to send, for each one of the others.
static void network_send(network *self, uint32_t from) {
    static uint8_t bytes[MESSAGE_BYTES];
    const uint32_t room = BLK_TOGETHER_MESSAGE_BYTES_MIN + next(self, 64);
    uint64_t size = 0;
    blk_result result = BLK_OK;
    while (result == BLK_OK) {
        result = blk_together_send(self->copies[from].together, bytes, room, &size);
        if (result != BLK_OK) break;
        TEST_CHECK(size <= room);
        if (!saved_learn(self->copies[from].saved, bytes, (uint32_t)size)) {
            TEST_CHECK(blk_together_message_kind(self->copies[from].together, bytes, size) ==
                       BLK_TOGETHER_MESSAGE_EDITS);
            letters_model_learn(&self->model, bytes, (uint32_t)size);
        }
        for (uint32_t to = 0; to < self->count; to += 1) {
            if (to != from) network_put(self, to, bytes, (uint32_t)size);
        }
    }
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
}

static void copy_receive(network *self, copy *one, const uint8_t *bytes, uint32_t size) {
    blk_result result = BLK_LIMIT_REACHED;
    for (uint32_t turn = 0; result == BLK_LIMIT_REACHED; turn += 1) {
        TEST_CHECK(turn < 64);
        result = blk_together_receive(one->together, bytes, size, 5);
        if (result == BLK_LIMIT_REACHED) copy_reserve(one, copy_info(one).full, 0);
    }
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    (void)saved_learn(one->saved, bytes, size);
    copy_check(self, one);
}

// It says that the text changed if it did, also when it stopped.
static blk_result copy_step_once(const copy *one, uint32_t work, blk_together_answer *answer) {
    const uint64_t version = copy_document(one).version;
    *answer = (blk_together_answer){.size = sizeof(*answer)};
    const blk_result result = blk_together_step(one->together, work, answer);
    TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
    TEST_CHECK((copy_document(one).version != version) == (answer->changed != 0));
    return result;
}

static void copy_step(network *self, copy *one, uint32_t work) {
    blk_together_answer answer;
    const blk_result result = copy_step_once(one, work, &answer);
    if (result == BLK_LIMIT_REACHED) copy_reserve(one, answer.full, answer.missing_bytes);
    copy_check(self, one);
}

// What another one has and this one does not, now.
static void copy_ask(network *self, uint32_t to, uint32_t from, bool is_at_once) {
    static uint8_t seen[1024];
    static uint8_t bytes[MESSAGE_BYTES];
    uint64_t seen_bytes = 0;
    TEST_CHECK(
        blk_together_seen(self->copies[to].together, seen, sizeof(seen), &seen_bytes) == BLK_OK);
    uint64_t at = 0;
    uint64_t size = 0;
    const uint32_t room = BLK_TOGETHER_MESSAGE_BYTES_MIN + next(self, 64);
    const blk_piece theirs = {.text = seen, .text_bytes = seen_bytes};
    while (blk_together_missing(self->copies[from].together, theirs, &at, bytes, room, &size) ==
           BLK_OK) {
        saved_model said[BK_WIRE_SAVING_COUNT] = {{.count = 0}};
        if (!saved_learn(said, bytes, (uint32_t)size)) {
            letters_model_learn(&self->model, bytes, (uint32_t)size);
        }
        if (is_at_once) {
            copy_receive(self, &self->copies[to], bytes, (uint32_t)size);
        } else {
            network_put(self, to, bytes, (uint32_t)size);
        }
    }
}

static void copy_step_all(network *self, copy *one) {
    blk_together_answer answer = {.is_more = 1};
    for (uint32_t turn = 0; answer.is_more != 0 || answer.full != 0; turn += 1) {
        TEST_CHECK(turn < 10000);
        const blk_result result = copy_step_once(one, 0, &answer);
        if (result == BLK_LIMIT_REACHED) copy_reserve(one, answer.full, answer.missing_bytes);
    }
    copy_check(self, one);
}

// What a person does -----------------------------------------------------------------------------

static uint32_t letter_start(const uint8_t *text, uint32_t size, uint32_t at) {
    while (at > 0 && at < size && (text[at] & 0xC0U) == 0x80U) at -= 1;
    return at;
}

static bool person_may_do(const network *self, const copy *one) {
    if (self->written >= TEXT_MAX) return false;
    uint32_t person = 0;
    while (
        person < self->model.people && self->model.numbers[person] != person_number(one->person)) {
        person += 1;
    }
    return person == self->model.people || self->model.counts[person] < THINGS_LAST;
}

// With more room each time that it is refused.
static void person_commands(copy *one, const blk_command *command) {
    blk_result result = BLK_LIMIT_REACHED;
    for (uint32_t turn = 0; result == BLK_LIMIT_REACHED; turn += 1) {
        TEST_CHECK(turn < 64);
        blk_answer answer = {.size = sizeof(answer)};
        result = blk_document_edit(one->document, command, &answer);
        if (result != BLK_LIMIT_REACHED) break;
        const bool is_document = answer.missing_bytes > 0;
        copy_reserve(one, is_document ? BLK_TOGETHER_FULL_DOCUMENT : copy_info(one).full,
            answer.missing_bytes);
    }
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
}

// Where somebody writes, from `place` on.
static uint32_t person_place(network *self, const copy *one, uint32_t place, uint32_t size) {
    TEST_CHECK(place <= size);
    if (!self->is_list) return place + next(self, size - place + 1U);
    // In the middle of a text, a key is much less than all that was written. At the end it is not.
    const uint32_t luck = next(self, 16);
    if (luck < 7) return size;
    if (luck < 14) return one->end >= place && one->end <= size ? one->end : size;
    return size > place ? size - 1U : size;
}

static void person_edits(network *self, copy *one, uint32_t flags) {
    static const char *const words[] = {
        "", "a", "bc", "\n", "\xC3\xA9", "\xF0\x9F\x98\x80x", "some words", "\n    "};
    static uint8_t text[MODEL_LETTERS_MAX];
    if (!person_may_do(self, one)) return;
    const uint32_t size = copy_text(one, text);
    blk_edit edits[3];
    const uint32_t wanted = 1U + (next(self, 4) == 0 ? next(self, 3) : 0);
    uint32_t count = 0;
    uint32_t place = 0;
    while (count < wanted && place <= size) {
        uint32_t start = person_place(self, one, place, size);
        start = letter_start(text, size, start);
        if (start < place) start = place;
        uint32_t end = start;
        if (next(self, 3) == 0)
            end = letter_start(text, size, start + next(self, size - start + 1U));
        if (end < start) end = start;
        const char *word = words[next(self, 8)];
        edits[count] = (blk_edit){
            .start = start, .end = end, .text = (const uint8_t *)word, .text_bytes = strlen(word)};
        one->end = start + (uint32_t)strlen(word);
        self->written += (uint32_t)strlen(word);
        count += 1;
        place = end + 1U;
        place = letter_start(text, size, place + 3U > size ? size + 1U : place + 3U);
        if (place <= end) place = end + 1U;
        if (place > size || letter_start(text, size, place) != place) break;
    }
    const blk_command command = {
        .size = sizeof(command), .flags = flags, .edits = edits, .count = count};
    person_commands(one, &command);
}

// Goes on just after the last text, each one a step of its own: one run for several of them.
static void person_goes_on(network *self, copy *one) {
    static uint8_t text[MODEL_LETTERS_MAX];
    const uint32_t steps = 1U + next(self, 3);
    const uint32_t size = copy_text(one, text);
    uint64_t at = letter_start(text, size, person_place(self, one, 0, size));
    for (uint32_t step = 0; step < steps && person_may_do(self, one); step += 1) {
        const blk_edit edit = {
            .start = at, .end = at, .text = (const uint8_t *)"xy", .text_bytes = 2};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        person_commands(one, &command);
        self->written += 2;
        at += 2;
    }
}

static void person_undoes(network *self, copy *one, bool is_redo) {
    static uint8_t before[MODEL_LETTERS_MAX];
    static uint8_t after[MODEL_LETTERS_MAX];
    if (!person_may_do(self, one)) return;
    blk_result result = BLK_LIMIT_REACHED;
    for (uint32_t turn = 0; result == BLK_LIMIT_REACHED; turn += 1) {
        TEST_CHECK(turn < 64);
        const uint32_t size = copy_text(one, before);
        const blk_together_info info = copy_info(one);
        blk_answer answer = {.size = sizeof(answer)};
        result = is_redo ? blk_document_redo(one->document, &answer)
                         : blk_document_undo(one->document, &answer);
        if (result != BLK_LIMIT_REACHED) break;
        // Nor is something left for the next step to write.
        TEST_CHECK(copy_text(one, after) == size && memcmp(before, after, size) == 0);
        TEST_CHECK(copy_info(one).has_unseen == info.has_unseen);
        TEST_CHECK(copy_info(one).edits == info.edits);
        if (info.has_unseen != 0) {
            copy_step(self, one, 1);
            continue;
        }
        const bool is_document = answer.missing_bytes > 0;
        copy_reserve(one, is_document ? BLK_TOGETHER_FULL_DOCUMENT : copy_info(one).full,
            answer.missing_bytes);
    }
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
}

// Undoes some steps just after all that another one wrote, which left hardly any room.
static void person_takes_back(network *self, uint32_t index, uint32_t other) {
    copy *one = &self->copies[index];
    copy_ask(self, index, other, true);
    copy_step_all(self, one);
    const uint32_t steps = 1U + next(self, 4);
    for (uint32_t step = 0; step < steps; step += 1) person_undoes(self, one, false);
    if (next(self, 2) == 0) person_undoes(self, one, true);
}

// How the text is saved. What a document does by itself can be undone, as any other step.
static void person_saves(network *self, copy *one) {
    const uint32_t value = next(self, 2);
    if (next(self, 2) == 0) {
        const uint32_t flags = next(self, 2) == 0 ? 0 : BLK_COMMAND_CONTINUES;
        const blk_result result = blk_document_newline_set(one->document, value, flags, NULL);
        TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
    } else {
        const uint32_t before = copy_info(one).has_mark;
        const blk_result result = blk_together_mark_set(one->together, value);
        TEST_CHECK(result == (before == value ? BLK_NOTHING_TO_DO : BLK_OK));
        TEST_CHECK(copy_info(one).has_mark == value);
    }
}

// The selections of one of them, for another one.
static void person_moves(network *self, uint32_t from, uint32_t to) {
    static uint8_t text[MODEL_LETTERS_MAX];
    static uint8_t bytes[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    copy *one = &self->copies[from];
    const uint32_t size = copy_text(one, text);
    blk_selection selections[3];
    for (uint32_t index = 0; index < 3; index += 1) {
        selections[index].anchor = letter_start(text, size, next(self, size + 1U));
        selections[index].cursor = letter_start(text, size, next(self, size + 1U));
    }
    uint64_t message_bytes = 0;
    const blk_together_cursors cursors = {.size = sizeof(cursors),
        .count = next(self, 4),
        .selections = selections,
        .name = (const uint8_t *)"name",
        .name_bytes = 4};
    TEST_CHECK(blk_together_cursors_write(
                   one->together, &cursors, bytes, sizeof(bytes), &message_bytes) == BLK_OK);
    copy_receive(self, &self->copies[to], bytes, (uint32_t)message_bytes);
    if (next(self, 8) == 0) {
        TEST_CHECK(
            blk_together_gone(self->copies[to].together, person_number(one->person)) == BLK_OK);
    }
}

static void cursors_check(const copy *one) {
    static uint8_t text[MODEL_LETTERS_MAX];
    const uint32_t size = copy_text(one, text);
    blk_together_present present = {.size = sizeof(present)};
    for (uint32_t index = 0; blk_together_present_get(one->together, index, &present) == BLK_OK;
        index += 1) {
        blk_selection selections[4];
        TEST_CHECK(present.name_bytes == 4 && memcmp(present.name, "name", 4) == 0);
        const uint32_t count = blk_together_selections(one->together, index, selections, 4);
        TEST_CHECK(count <= present.selections);
        for (uint32_t at = 0; at < count; at += 1) {
            TEST_CHECK(selections[at].anchor <= size && selections[at].cursor <= size);
            const uint32_t cursor = (uint32_t)selections[at].cursor;
            TEST_CHECK(letter_start(text, size, cursor) == cursor);
        }
    }
}

// Somebody closes the program and opens it again, with another number and what they had.
static void person_comes_back(network *self, uint32_t index) {
    static uint8_t bytes[MESSAGE_BYTES];
    if (self->people >= PEOPLE_LAST) return;
    copy *one = &self->copies[index];
    network_send(self, index);
    copy old = *one;
    copy_step_all(self, &old);
    copy_open(self, one, "", 0);
    uint64_t at = 0;
    uint64_t size = 0;
    while (blk_together_missing(old.together, (blk_piece){.text = NULL}, &at, bytes, sizeof(bytes),
               &size) == BLK_OK) {
        copy_receive(self, one, bytes, (uint32_t)size);
    }
    copy_step_all(self, one);
    static uint8_t before[MODEL_LETTERS_MAX];
    static uint8_t after[MODEL_LETTERS_MAX];
    const uint32_t text_bytes = copy_text(&old, before);
    TEST_CHECK(copy_text(one, after) == text_bytes && memcmp(before, after, text_bytes) == 0);
    copy_close(&old);
}

static void network_deliver(network *self) {
    if (self->messages_count == 0) return;
    const uint32_t index = next(self, self->messages_count);
    const message *one = &self->messages[index];
    const uint32_t luck = self->is_whole ? 1U + next(self, 7) : next(self, 8);
    if (luck != 0) copy_receive(self, &self->copies[one->to], one->bytes, one->size);
    if (luck < 6) network_remove(self, index); // If not, it comes again.
}

static void network_deliver_all(network *self) {
    while (self->messages_count > 0) {
        const message *last = &self->messages[self->messages_count - 1U];
        copy_receive(self, &self->copies[last->to], last->bytes, last->size);
        network_remove(self, self->messages_count - 1U);
    }
}

// A good network for a moment: what this one did is seen by all before anybody writes again.
static void network_catch_up(network *self, uint32_t from) {
    network_send(self, from);
    network_deliver_all(self);
    for (uint32_t index = 0; index < self->count; index += 1) {
        copy_step_all(self, &self->copies[index]);
    }
}

static void network_act(network *self) {
    const uint32_t index = next(self, self->count);
    copy *one = &self->copies[index];
    const uint32_t other = (index + 1U + next(self, self->count - 1U)) % self->count;
    const uint32_t action = next(self, 26);
    if (action < 6) {
        person_edits(self, one, action < 3 ? BLK_COMMAND_CONTINUES : 0);
    } else if (action < 8) {
        person_undoes(self, one, action == 7);
    } else if (action == 20) {
        person_goes_on(self, one);
    } else if (action == 21) {
        person_takes_back(self, index, other);
    } else if (action < 12) {
        network_deliver(self);
    } else if (action < 15) {
        copy_step(self, one, 1U + next(self, 16));
    } else if (action == 15) {
        copy_ask(self, index, other, false);
    } else if (action == 16) {
        person_moves(self, index, other);
    } else if (action == 17 && !self->is_whole) {
        person_comes_back(self, index);
    } else if (action == 18 && !self->is_whole) {
        blk_together_forget_waiting(one->together);
    } else if (action == 19) {
        // Also when nothing is full, but not without end.
        const uint32_t which = 1U + next(self, 3);
        if (copy_info(one).reserved_bytes < RESERVED_LAST) copy_reserve(one, which, 0);
    } else if (action >= 24) {
        person_saves(self, one);
    } else {
        network_send(self, index);
    }
    if (next(self, 4) != 0) network_send(self, index);
    if (self->is_list && next(self, 8) != 0) network_catch_up(self, index);
    cursors_check(&self->copies[other]);
    copy_check(self, one);
}

// A copy has all that was ever done, and nothing waits.
static void network_is_equal(network *self, uint32_t index) {
    static uint8_t seen_bytes[1024];
    const copy *one = &self->copies[index];
    const blk_together_info info = copy_info(one);
    TEST_CHECK(info.has_unsent == 0 && info.has_unseen == 0 && info.messages == 0);
    uint64_t size = 0;
    TEST_CHECK(blk_together_seen(one->together, seen_bytes, sizeof(seen_bytes), &size) == BLK_OK);
    const model_seen seen = letters_model_seen(&self->model, seen_bytes, (uint32_t)size);
    for (uint32_t person = 0; person < self->model.people; person += 1) {
        TEST_CHECK(seen.counts[person] == self->model.counts[person]);
    }
    copy_check(self, one); // And so its text is the one of the others.
    for (uint32_t what = 0; what < BK_WIRE_SAVING_COUNT; what += 1) {
        const saved_model *first = &self->copies[0].saved[what];
        TEST_CHECK(one->saved[what].person == first->person);
        TEST_CHECK(one->saved[what].count == first->count);
        TEST_CHECK(one->saved[what].value == first->value);
    }
    cursors_check(one);
}

// If something was lost, all of them ask for what they do not have. Then they are equal.
static void network_end(network *self) {
    for (uint32_t index = 0; index < self->count; index += 1) network_send(self, index);
    if (self->is_whole) network_deliver_all(self);
    for (uint32_t index = 0; self->is_whole && index < self->count; index += 1) {
        copy_step_all(self, &self->copies[index]);
        network_is_equal(self, index);
    }
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        for (uint32_t index = 1; index < self->count; index += 1) {
            // To the first one, and from it.
            const uint32_t to = turn == 0 ? 0 : index;
            const uint32_t from = turn == 0 ? index : 0;
            copy_ask(self, to, from, true);
            copy_step_all(self, &self->copies[to]);
        }
    }
    for (uint32_t index = 0; index < self->count; index += 1) network_is_equal(self, index);
}

// Somebody who has nothing gets the whole session, and any of the others can give it.
static void somebody_comes(network *self, uint32_t from) {
    const uint32_t index = self->count;
    copy_open(self, &self->copies[index], "", 0);
    copy_ask(self, index, from, true);
    copy_step_all(self, &self->copies[index]);
    network_is_equal(self, index);
    copy_close(&self->copies[index]);
}

void network_run(const uint8_t *data, uint32_t size) {
    network *self = calloc(1, sizeof(*self));
    TEST_CHECK(self != NULL);
    self->data = data;
    self->size = size;
    self->count = 2U + next(self, COPIES_MAX - 1U);
    self->is_small = next(self, 2) == 0;
    self->is_whole = next(self, 2) == 0;
    self->is_list = next(self, 2) == 0;
    static const char *const texts[] = {"", "The first\ntext \xC3\xA9 of all.\n",
        "\xEF\xBB\xBFThe first\r\ntext \xC3\xA9 of all.\r\n"};
    const char *text = texts[next(self, 3)];
    for (uint32_t index = 0; index < self->count; index += 1) {
        copy_open(self, &self->copies[index], index == 0 ? text : "",
            index == 0 ? BLK_TOGETHER_STARTS : 0);
    }
    self->written = (uint32_t)strlen(text);
    network_send(self, 0);
    while (self->at < self->size) network_act(self);
    network_end(self);
    for (uint32_t index = 0; index < self->count; index += 1) somebody_comes(self, index);
    while (self->messages_count > 0) network_remove(self, 0);
    for (uint32_t index = 0; index < self->count; index += 1) copy_close(&self->copies[index]);
    free(self);
}
