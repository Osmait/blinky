#include "together/wire.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The first byte of an edit has its kind, and these.
#define EDIT_KIND 3U
#define EDIT_STARTS 4U
#define EDIT_AFTER_OWN 8U
#define EDIT_FLAGS (EDIT_KIND | EDIT_STARTS | EDIT_AFTER_OWN)

// Reading ----------------------------------------------------------------------------------------

static uint32_t wire_left(const bk_wire_reader *reader) {
    BK_ASSERT(reader->bytes != NULL);
    BK_ASSERT(reader->at <= reader->size);
    return reader->size - reader->at;
}

static uint8_t wire_byte(bk_wire_reader *reader) {
    if (wire_left(reader) == 0) reader->is_wrong = true;
    if (reader->is_wrong) return 0;
    const uint8_t byte = reader->bytes[reader->at];
    reader->at += 1;
    BK_ASSERT(reader->at <= reader->size);
    return byte;
}

uint32_t bk_wire_read(bk_wire_reader *reader) {
    uint64_t number = 0;
    for (uint32_t index = 0; index < BK_WIRE_NUMBER_BYTES_MAX; index += 1) {
        const uint8_t byte = wire_byte(reader);
        number |= (uint64_t)(byte & 0x7FU) << (7U * index);
        if ((byte & 0x80U) != 0) continue;
        if (number > UINT32_MAX) break;
        return (uint32_t)number;
    }
    // It is too large, or it has no end. The bytes may all be zeros that say that it goes on.
    BK_ASSERT(reader->at <= reader->size);
    reader->is_wrong = true;
    return 0;
}

const uint8_t *bk_wire_read_bytes(bk_wire_reader *reader, uint32_t size) {
    if (wire_left(reader) < size) reader->is_wrong = true;
    if (reader->is_wrong) return NULL;
    const uint8_t *bytes = &reader->bytes[reader->at];
    reader->at += size;
    BK_ASSERT(reader->at <= reader->size);
    return bytes;
}

uint64_t bk_wire_read_long(bk_wire_reader *reader) {
    const uint8_t *bytes = bk_wire_read_bytes(reader, 8);
    BK_ASSERT((bytes == NULL) == reader->is_wrong);
    if (bytes == NULL) return 0;
    uint64_t number = 0;
    for (uint32_t index = 0; index < 8U; index += 1)
        number |= (uint64_t)bytes[index] << (8U * index);
    return number;
}

bk_wire_edit bk_wire_read_edit(bk_wire_reader *reader) {
    BK_ASSERT(reader->bytes != NULL);
    const uint8_t first = wire_byte(reader);
    if ((first & ~EDIT_FLAGS) != 0) reader->is_wrong = true;
    bk_wire_edit edit = {.kind = first & EDIT_KIND,
        .person = bk_wire_read(reader),
        .count = bk_wire_read(reader),
        .size = bk_wire_read(reader),
        .starts = (first & EDIT_STARTS) != 0,
        .is_after_own = (first & EDIT_AFTER_OWN) != 0};
    if (edit.is_after_own && edit.kind != BK_WIRE_WRITE) reader->is_wrong = true;
    if (edit.kind == BK_WIRE_DELETE) {
        edit.other = bk_wire_read(reader);
        edit.other_count = bk_wire_read(reader);
    } else if (edit.kind != BK_WIRE_WRITE) {
        edit.other = edit.person;
        edit.other_count = bk_wire_read(reader);
    } else {
        if (edit.is_after_own) {
            edit.other = edit.person;
            edit.other_count = edit.count - 1U;
        } else {
            const uint32_t other = bk_wire_read(reader);
            edit.other = other == 0 ? BK_WIRE_NOBODY : other - 1U;
            if (other != 0) edit.other_count = bk_wire_read(reader);
            edit.key = bk_wire_read(reader);
        }
        edit.text = bk_wire_read_bytes(reader, edit.size);
    }
    BK_ASSERT(reader->is_wrong || reader->at <= reader->size);
    return edit;
}

bk_wire_saving bk_wire_read_saving(bk_wire_reader *reader) {
    const uint32_t person = bk_wire_read(reader);
    if (person == 0) return (bk_wire_saving){.person = BK_WIRE_NOBODY};
    const bk_wire_saving saving = {
        .person = person - 1U, .count = bk_wire_read(reader), .value = bk_wire_read(reader)};
    BK_ASSERT(reader->is_wrong || reader->at <= reader->size);
    return saving;
}

bk_wire_head bk_wire_head_read(const uint8_t *bytes, uint32_t size) {
    BK_ASSERT(bytes != NULL);
    BK_ASSERT(size > BK_WIRE_HEAD_BYTES);
    bk_wire_reader reader = {.bytes = bytes, .size = size, .at = BK_WIRE_HEAD_BYTES};
    bk_wire_head head = {.kind = bytes[1], .people_count = bk_wire_read(&reader)};
    head.people_at = reader.at;
    head.body_at = reader.at + (8U * head.people_count);
    BK_ASSERT(!reader.is_wrong);
    BK_ASSERT(head.body_at <= size);
    return head;
}

uint64_t bk_wire_person(const uint8_t *bytes, const bk_wire_head *head, uint32_t index) {
    BK_ASSERT(index < head->people_count);
    bk_wire_reader reader = {
        .bytes = bytes, .size = head->body_at, .at = head->people_at + (8U * index)};
    const uint64_t number = bk_wire_read_long(&reader);
    BK_ASSERT(!reader.is_wrong);
    return number;
}

// Checking ---------------------------------------------------------------------------------------

static bool wire_text_is_good(const uint8_t *text, uint32_t size) {
    BK_ASSERT(text != NULL);
    // Inside of a document there is only `\n`.
    if (bk_utf8_find_byte(text, size, '\r') != size) return false;
    return bk_utf8_is_valid(text, size);
}

static bool wire_edit_is_good(const bk_wire_edit *edit, uint32_t people) {
    BK_ASSERT(edit->kind <= BK_WIRE_ON);
    BK_ASSERT(people <= BK_WIRE_PEOPLE_MAX);
    if (edit->person >= people || edit->size == 0) return false;
    const bool is_turn = edit->kind == BK_WIRE_OFF || edit->kind == BK_WIRE_ON;
    if (edit->count > UINT32_MAX - (is_turn ? 1U : edit->size)) return false;
    if (edit->other == BK_WIRE_NOBODY) return edit->key > 0 && edit->key <= UINT32_MAX - edit->size;
    if (edit->other >= people) return false;
    if (edit->kind == BK_WIRE_WRITE) {
        if (edit->is_after_own) return edit->count > 0;
        return edit->key > 0 && edit->key <= UINT32_MAX - edit->size;
    }
    if (edit->other_count > UINT32_MAX - edit->size) return false;
    // Nobody undoes what they did not do yet.
    return !is_turn || edit->other_count + edit->size <= edit->count;
}

static bool wire_edits_are_good(bk_wire_reader *reader, uint32_t people) {
    BK_ASSERT(!reader->is_wrong);
    if (people > BK_WIRE_PEOPLE_MAX) return false;
    // Each one takes some bytes, so this ends.
    while (wire_left(reader) > 0) {
        const bk_wire_edit edit = bk_wire_read_edit(reader);
        if (reader->is_wrong || !wire_edit_is_good(&edit, people)) return false;
        const bool has_text = edit.kind == BK_WIRE_WRITE;
        BK_ASSERT(has_text == (edit.text != NULL));
        if (has_text && !wire_text_is_good(edit.text, edit.size)) return false;
    }
    return true;
}

static bool wire_seen_is_good(bk_wire_reader *reader, uint32_t people) {
    BK_ASSERT(!reader->is_wrong);
    BK_ASSERT(people <= reader->size);
    for (uint32_t index = 0; index < people && !reader->is_wrong; index += 1) {
        (void)bk_wire_read(reader);
    }
    return !reader->is_wrong && wire_left(reader) == 0;
}

static bool wire_cursors_are_good(bk_wire_reader *reader, uint32_t people) {
    BK_ASSERT(!reader->is_wrong);
    if (people == 0 || people > BK_WIRE_PEOPLE_MAX) return false;
    (void)bk_wire_read(reader); // Its count.
    const uint32_t name_bytes = bk_wire_read(reader);
    if (name_bytes > BK_WIRE_NAME_BYTES_MAX) return false;
    const uint8_t *name = bk_wire_read_bytes(reader, name_bytes);
    if (reader->is_wrong || !bk_utf8_is_valid(name, name_bytes)) return false;
    const uint32_t selections = bk_wire_read(reader);
    if (selections > wire_left(reader)) return false; // Each one takes two bytes at least.
    for (uint32_t index = 0; index < 2U * selections && !reader->is_wrong; index += 1) {
        // All the people again are for a place before the letter.
        const uint32_t person = bk_wire_read(reader);
        if (person > 2U * people) return false;
        if (person > 0) (void)bk_wire_read(reader);
    }
    BK_ASSERT(reader->at <= reader->size);
    return !reader->is_wrong && wire_left(reader) == 0;
}

static bool wire_saving_is_good(bk_wire_reader *reader, uint32_t people) {
    BK_ASSERT(!reader->is_wrong);
    if (people == 0 || people > BK_WIRE_SAVING_COUNT) return false;
    for (uint32_t index = 0; index < BK_WIRE_SAVING_COUNT; index += 1) {
        const bk_wire_saving saving = bk_wire_read_saving(reader);
        if (reader->is_wrong) return false;
        if (saving.person == BK_WIRE_NOBODY) continue;
        if (saving.person >= people || saving.count == 0 || saving.value > 1U) return false;
    }
    return wire_left(reader) == 0;
}

// The first version that had a kind.
static uint8_t wire_version(uint32_t kind) {
    BK_ASSERT(BK_WIRE_SAVING > BK_WIRE_CURSORS);
    return kind == BK_WIRE_SAVING ? 2U : 1U;
}

uint32_t bk_wire_check(const uint8_t *bytes, uint64_t size, uint64_t session) {
    BK_ASSERT(bytes != NULL || size == 0);
    if (size <= BK_WIRE_HEAD_BYTES || size > UINT32_MAX / 2U) return BK_WIRE_WRONG;
    bk_wire_reader reader = {.bytes = bytes, .size = (uint32_t)size, .at = 2};
    if (bytes[0] != wire_version(bytes[1])) return BK_WIRE_WRONG;
    if (bk_wire_read_long(&reader) != session) return BK_WIRE_WRONG;
    BK_ASSERT(reader.at == BK_WIRE_HEAD_BYTES);
    const uint32_t people = bk_wire_read(&reader);
    if (reader.is_wrong || people > wire_left(&reader) / 8U) return BK_WIRE_WRONG;
    for (uint32_t index = 0; index < people; index += 1) {
        if (bk_wire_read_long(&reader) == 0) return BK_WIRE_WRONG;
    }
    bool is_good = false;
    if (bytes[1] == BK_WIRE_EDITS) is_good = wire_edits_are_good(&reader, people);
    if (bytes[1] == BK_WIRE_SEEN) is_good = wire_seen_is_good(&reader, people);
    if (bytes[1] == BK_WIRE_CURSORS) is_good = wire_cursors_are_good(&reader, people);
    if (bytes[1] == BK_WIRE_SAVING) is_good = wire_saving_is_good(&reader, people);
    return is_good ? bytes[1] : BK_WIRE_WRONG;
}

// Writing ----------------------------------------------------------------------------------------

void bk_wire_write_bytes(bk_wire_writer *writer, const uint8_t *bytes, uint32_t size) {
    BK_ASSERT(writer->at <= writer->size);
    BK_ASSERT(size <= writer->size - writer->at);
    bk_memory_copy(&writer->bytes[writer->at], bytes, size);
    writer->at += size;
}

void bk_wire_write(bk_wire_writer *writer, uint32_t number) {
    uint8_t bytes[BK_WIRE_NUMBER_BYTES_MAX];
    uint32_t count = 0;
    while (number >= 0x80U) {
        BK_ASSERT(count + 1U < BK_WIRE_NUMBER_BYTES_MAX);
        bytes[count] = (uint8_t)(0x80U | (number & 0x7FU));
        count += 1;
        number >>= 7U;
    }
    bytes[count] = (uint8_t)number;
    BK_ASSERT(count < BK_WIRE_NUMBER_BYTES_MAX);
    bk_wire_write_bytes(writer, bytes, count + 1U);
}

void bk_wire_write_long(bk_wire_writer *writer, uint64_t number) {
    uint8_t bytes[8];
    BK_ASSERT(writer->bytes != NULL);
    for (uint32_t index = 0; index < 8U; index += 1)
        bytes[index] = (uint8_t)(number >> (8U * index));
    bk_wire_write_bytes(writer, bytes, 8);
    BK_ASSERT(writer->at >= 8);
}

void bk_wire_write_head(bk_wire_writer *writer, uint32_t kind, uint64_t session) {
    BK_ASSERT(writer->at == 0);
    BK_ASSERT(kind >= BK_WIRE_EDITS);
    BK_ASSERT(kind <= BK_WIRE_SAVING);
    const uint8_t first[2] = {wire_version(kind), (uint8_t)kind};
    bk_wire_write_bytes(writer, first, 2);
    bk_wire_write_long(writer, session);
}

void bk_wire_write_edit(bk_wire_writer *writer, const bk_wire_edit *edit) {
    BK_ASSERT(edit->kind <= BK_WIRE_ON);
    BK_ASSERT(edit->size > 0);
    uint32_t first = edit->kind;
    if (edit->starts) first |= EDIT_STARTS;
    if (edit->is_after_own) first |= EDIT_AFTER_OWN;
    const uint8_t byte = (uint8_t)first;
    bk_wire_write_bytes(writer, &byte, 1);
    bk_wire_write(writer, edit->person);
    bk_wire_write(writer, edit->count);
    bk_wire_write(writer, edit->size);
    if (edit->is_after_own) return;
    if (edit->kind == BK_WIRE_WRITE) {
        bk_wire_write(writer, edit->other == BK_WIRE_NOBODY ? 0 : edit->other + 1U);
        if (edit->other != BK_WIRE_NOBODY) bk_wire_write(writer, edit->other_count);
        bk_wire_write(writer, edit->key);
        return;
    }
    if (edit->kind == BK_WIRE_DELETE) bk_wire_write(writer, edit->other);
    bk_wire_write(writer, edit->other_count);
}

void bk_wire_write_saving(bk_wire_writer *writer, const bk_wire_saving *saving) {
    const bool is_nobody = saving->person == BK_WIRE_NOBODY;
    BK_ASSERT(is_nobody || saving->count > 0);
    BK_ASSERT(saving->value <= 1U);
    bk_wire_write(writer, is_nobody ? 0 : saving->person + 1U);
    if (is_nobody) return;
    bk_wire_write(writer, saving->count);
    bk_wire_write(writer, saving->value);
}
