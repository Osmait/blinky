// What an app knows of a text that it does not read: the changes that it is told of. It shares no
// code with the core.
#include "simulator/simulator.h"

#include "blinky.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CHANGES_MAX 512U

uint64_t sim_hash(const uint8_t *bytes, uint64_t bytes_count) {
    uint64_t hash = 0xCBF29CE484222325U;
    for (uint64_t at = 0; at < bytes_count; at += 1) hash = (hash ^ bytes[at]) * 0x100000001B3U;
    return hash;
}

/// How long a letter is by its first byte, or zero if it cannot be there.
static uint32_t model_letter_bytes(uint8_t first) {
    if (first < 0x80U) return 1;
    if (first < 0xC2U || first > 0xF4U) return 0;
    return first < 0xE0U ? 2U : (first < 0xF0U ? 3U : 4U);
}

static void model_utf8_check(const uint8_t *text, uint32_t text_bytes) {
    uint32_t at = 0;
    while (at < text_bytes) {
        const uint32_t bytes = model_letter_bytes(text[at]);
        TEST_CHECK(bytes > 0 && bytes <= text_bytes - at);
        uint32_t point = bytes == 1 ? text[at] : text[at] & (0x7FU >> bytes);
        for (uint32_t index = 1; index < bytes; index += 1) {
            TEST_CHECK((text[at + index] & 0xC0U) == 0x80U);
            point = (point << 6U) | (text[at + index] & 0x3FU);
        }
        TEST_CHECK(bytes < 3 || point >= (bytes == 3 ? 0x800U : 0x10000U));
        TEST_CHECK(point <= 0x10FFFFU && (point < 0xD800U || point > 0xDFFFU));
        TEST_CHECK(text[at] != '\r'); // Inside there is only `\n`.
        at += bytes;
    }
}

/// Everything about a place, counted from the start.
static blk_place model_place(const uint8_t *text, uint64_t byte) {
    blk_place place = {.byte = byte};
    for (uint64_t at = 0; at < byte; at += 1) {
        place.line += text[at] == '\n' ? 1U : 0U;
        place.point += (text[at] & 0xC0U) != 0x80U ? 1U : 0U;
        place.unit += (text[at] & 0xC0U) == 0x80U ? 0U : (text[at] >= 0xF0U ? 2U : 1U);
    }
    return place;
}

static bool model_place_is(blk_place a, blk_place b) {
    return a.byte == b.byte && a.line == b.line && a.point == b.point && a.unit == b.unit;
}

/// Does the changes in the old text. `known` says which bytes are of it: the others were written
/// now, and nobody said what they are.
static uint32_t model_changes_do(
    uint8_t *text, uint8_t *known, uint32_t text_bytes, const blk_change *changes, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_change *change = &changes[index];
        TEST_CHECK(
            change->start.byte <= change->end_old.byte && change->end_old.byte <= text_bytes);
        TEST_CHECK(change->start.byte <= change->end_new.byte);
        const uint64_t after = text_bytes - change->end_old.byte;
        const uint64_t size = change->end_new.byte + after;
        TEST_CHECK(size <= 2 * (uint64_t)SIM_TEXT_MAX);
        (void)memmove(&text[change->end_new.byte], &text[change->end_old.byte], (size_t)after);
        (void)memmove(&known[change->end_new.byte], &known[change->end_old.byte], (size_t)after);
        (void)memset(
            &known[change->start.byte], 0, (size_t)(change->end_new.byte - change->start.byte));
        text_bytes = (uint32_t)size;
    }
    return text_bytes;
}

/// The text of now is the one of before with the changes.
static void model_changes_check(
    const sim_model *self, blk_document *document, const uint8_t *now, uint32_t now_bytes) {
    static blk_change changes[CHANGES_MAX];
    static uint8_t text[2 * (uint64_t)SIM_TEXT_MAX];
    static uint8_t known[2 * (uint64_t)SIM_TEXT_MAX];
    const uint32_t count = blk_document_changes(document, changes, CHANGES_MAX);
    if (count == 0 || count > CHANGES_MAX) return;
    // In two parts they are the same ones.
    static blk_change rest[CHANGES_MAX];
    const uint32_t first = now_bytes % (count + 1U);
    TEST_CHECK(blk_document_changes_from(document, first, rest, CHANGES_MAX) == count);
    TEST_CHECK(memcmp(rest, &changes[first], sizeof(rest[0]) * (count - first)) == 0);
    TEST_CHECK(model_place_is(changes[0].start, model_place(self->text, changes[0].start.byte)));
    TEST_CHECK(
        model_place_is(changes[0].end_old, model_place(self->text, changes[0].end_old.byte)));
    (void)memcpy(text, self->text, self->text_bytes);
    (void)memset(known, 1, self->text_bytes);
    TEST_CHECK(model_changes_do(text, known, self->text_bytes, changes, count) == now_bytes);
    for (uint32_t at = 0; at < now_bytes; at += 1) {
        TEST_CHECK(known[at] == 0 || text[at] == now[at]);
    }
    const blk_change *last = &changes[count - 1U];
    TEST_CHECK(model_place_is(last->start, model_place(now, last->start.byte)));
    TEST_CHECK(model_place_is(last->end_new, model_place(now, last->end_new.byte)));
}

/// The same number is the same text, for ever.
static void model_content_check(sim_model *self) {
    const uint64_t hash = sim_hash(self->text, self->text_bytes);
    const uint32_t kept = self->contents_count < SIM_CONTENTS_MAX ? self->contents_count
                                                                  : SIM_CONTENTS_MAX;
    for (uint32_t index = 0; index < kept; index += 1) {
        if (self->contents[index].content != self->content) continue;
        TEST_CHECK(self->contents[index].text_bytes == self->text_bytes);
        TEST_CHECK(self->contents[index].hash == hash);
        return;
    }
    const uint32_t at = self->contents_count % SIM_CONTENTS_MAX;
    self->contents[at].content = self->content;
    self->contents[at].text_bytes = self->text_bytes;
    self->contents[at].hash = hash;
    self->contents_count += 1;
}

static uint32_t model_read(blk_document *document, uint8_t *bytes, uint32_t bytes_max) {
    const blk_text *text = blk_document_text(document);
    const blk_place end = blk_text_end(text);
    uint64_t copied = 0;
    TEST_CHECK(end.byte <= bytes_max);
    TEST_CHECK(blk_text_read(text, 0, bytes, bytes_max, &copied) == BLK_OK);
    TEST_CHECK(copied == end.byte);
    TEST_CHECK(model_place_is(end, model_place(bytes, end.byte)));
    return (uint32_t)copied;
}

bool sim_content_is_after(uint32_t content, uint32_t other) {
    return content != other && content - other < UINT32_MAX / 2U;
}

void sim_model_open(sim_model *self, const blk_document *document, blk_piece text) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(text.text_bytes <= SIM_TEXT_MAX);
    self->version = info.version;
    self->content = info.content;
    self->content_last = info.content;
    self->contents_count = 0;
    self->is_too_long = false;
    self->text_bytes = (uint32_t)text.text_bytes;
    self->first_bytes = self->text_bytes;
    if (self->text_bytes > 0) {
        (void)memcpy(self->text, text.text, self->text_bytes);
        (void)memcpy(self->first, text.text, self->text_bytes);
    }
    model_content_check(self);
}

/// Each change takes one number at most. A call may write something and take it back, as `:d|u` of
/// Vim, and nobody saw the number that is there again after a redo.
static uint32_t model_content_last(const sim_model *self, const blk_document_info *info) {
    const uint32_t most = self->content_last + (uint32_t)(info->version - self->version);
    const bool is_most = info->content == most || sim_content_is_after(info->content, most);
    return is_most ? info->content : most - 1U;
}

void sim_model_follow(sim_model *self, blk_document *document) {
    static uint8_t now[SIM_TEXT_MAX];
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    TEST_CHECK(info.version >= self->version);
    self->is_too_long = blk_text_end(blk_document_text(document)).byte > SIM_TEXT_MAX;
    if (self->is_too_long) return;
    const uint32_t now_bytes = model_read(document, now, sizeof(now));
    const bool is_same = now_bytes == self->text_bytes && memcmp(now, self->text, now_bytes) == 0;
    if (info.version == self->version || info.content == self->content) TEST_CHECK(is_same);
    if (info.version == self->version) return;
    // An app that saw the version from before the changes missed nothing.
    if (blk_document_changes_since(document) == self->version && !is_same) {
        model_changes_check(self, document, now, now_bytes);
    }
    model_utf8_check(now, now_bytes);
    (void)memcpy(self->text, now, now_bytes);
    self->text_bytes = now_bytes;
    self->content_last = model_content_last(self, &info);
    self->version = info.version;
    self->content = info.content;
    model_content_check(self);
}
