// Reading a text: the one of a document as it is now, or the one of a snapshot.
#include "module.h"

#include "web.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

const blk_text *WEB_EXPORT(web_document_text)(web_document *self) {
    return blk_document_text(self->document);
}

blk_snapshot *WEB_EXPORT(web_snapshot_take)(web_document *self) {
    blk_snapshot *snapshot = NULL;
    if (blk_snapshot_take(self->document, &snapshot) != BLK_OK) return NULL;
    self->snapshots += 1U;
    return snapshot;
}

const blk_text *WEB_EXPORT(web_snapshot_text)(const blk_snapshot *snapshot) {
    return blk_snapshot_text(snapshot);
}

void WEB_EXPORT(web_snapshot_release)(web_document *self, blk_snapshot *snapshot) {
    blk_snapshot_release(snapshot);
    self->snapshots -= 1U;
}

void WEB_EXPORT(web_text_end)(const blk_text *text) {
    const blk_place end = blk_text_end(text);
    web.numbers[0] = (double)end.byte;
    web.numbers[1] = (double)end.line;
    web.numbers[2] = (double)end.point;
    web.numbers[3] = (double)end.unit;
}

// How many of these bytes are whole letters. The text is UTF-8, so only the last one can be cut.
static uint32_t whole_letters(const uint8_t *text, uint32_t bytes) {
    for (uint32_t back = 1; back <= 4U && back <= bytes; back += 1) {
        const uint8_t first = text[bytes - back];
        if ((first & 0xC0U) == 0x80U) continue;
        uint32_t size = 1;
        if (first >= 0xC0U) size = first >= 0xF0U ? 4U : first >= 0xE0U ? 3U : 2U;
        return size > back ? bytes - back : bytes;
    }
    return bytes;
}

uint32_t WEB_EXPORT(web_text_read)(const blk_text *text, double start, double end) {
    const uint64_t from = web_place_of(start);
    const uint64_t to = web_place_of(end);
    if (from >= to) return 0;
    const uint64_t wanted = to - from < WEB_BUFFER_BYTES ? to - from : WEB_BUFFER_BYTES;
    uint64_t copied = 0;
    if (blk_text_read(text, from, web_buffer(), wanted, &copied) != BLK_OK) return 0;
    if (copied > 0 && (web_buffer()[0] & 0xC0U) == 0x80U) return 0; // Inside of a letter.
    return whole_letters(web_buffer(), (uint32_t)copied);
}

blk_result WEB_EXPORT(web_text_line)(const blk_text *text, uint32_t line) {
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_result result = blk_text_line(text, line, &start, &end);
    web.numbers[0] = (double)start;
    web.numbers[1] = (double)end;
    return result;
}

double WEB_EXPORT(web_text_place)(const blk_text *text, uint32_t line, uint32_t column) {
    uint64_t byte = 0;
    const blk_position position = {.line = line, .column = column};
    (void)blk_text_position_find(text, position, BLK_ENCODING_UTF16, &byte);
    return (double)byte;
}

blk_result WEB_EXPORT(web_text_position)(const blk_text *text, double place) {
    blk_position position = {.line = 0};
    const blk_result result = blk_text_position_of(
        text, web_place_of(place), BLK_ENCODING_UTF16, &position);
    web.numbers[0] = (double)position.line;
    web.numbers[1] = (double)position.column;
    return result;
}

uint32_t WEB_EXPORT(web_text_save)(
    const blk_text *text, uint32_t newline, uint32_t flags, uint32_t is_first) {
    static blk_save save;
    if (is_first != 0) save = (blk_save){.size = sizeof(save), .newline = newline, .flags = flags};
    uint64_t written = 0;
    const blk_result result = blk_text_save(text, &save, web_buffer(), WEB_BUFFER_BYTES, &written);
    return result == BLK_OK ? (uint32_t)written : 0;
}
