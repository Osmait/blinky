// A server that says anything. The client ends, touches only what is its own, and what it reads can
// be written and read again.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ITEMS 8U
#define JSON_MAX (1U << 16U)

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

static const char text_first[] = "ab\n\xF0\x9F\x98\x80 \xC3\xB1x\nlast\n";
static uint8_t json[JSON_MAX];

static uint32_t least(uint32_t one, uint32_t other) {
    return one < other ? one : other;
}

// What two readers say of a range is in the text, and in its order.
static void range_check(const blk_text *text, uint64_t start, uint64_t end) {
    blk_place place = {.byte = 0};
    TEST_CHECK(start <= end);
    TEST_CHECK(blk_text_place(text, start, &place) == BLK_OK);
    TEST_CHECK(blk_text_place(text, end, &place) == BLK_OK);
}

static void read_places(const blk_lsp_answer *from) {
    blk_lsp_item items[ITEMS];
    blk_range ranges[ITEMS];
    blk_edit edits[ITEMS];
    blk_symbol symbols[ITEMS];
    blk_problem problems[ITEMS];
    blk_suggestion suggestions[ITEMS];
    uint32_t values[ITEMS];
    uint32_t count = 0;
    (void)blk_lsp_items_get(from, items, ITEMS, &count);
    for (uint32_t at = 0; at < least(count, ITEMS); at += 1) {
        range_check(from->text, items[at].start, items[at].end);
    }
    (void)blk_lsp_around_get(from, ranges, ITEMS, &count);
    for (uint32_t at = 0; at < least(count, ITEMS); at += 1) {
        range_check(from->text, ranges[at].start, ranges[at].end);
    }
    if (blk_lsp_edits_get(from, edits, ITEMS, &count) == BLK_OK) {
        // All that the server wants to do, or nothing.
        blk_lsp_value list = {.size = sizeof(list)};
        const bool is_there = blk_lsp_value_get(from->lsp, from->value, &list) == BLK_OK;
        const uint32_t kind = is_there ? list.kind : BLK_LSP_KIND_NULL;
        TEST_CHECK(count == (kind == BLK_LSP_KIND_LIST        ? list.count
                                : kind == BLK_LSP_KIND_OBJECT ? 1U
                                                              : 0U));
        for (uint32_t at = 0; at < count; at += 1) {
            range_check(from->text, edits[at].start, edits[at].end);
            TEST_CHECK(at == 0 || edits[at - 1U].end <= edits[at].start);
        }
    }
    if (blk_lsp_symbols_get(from, symbols, values, ITEMS, &count) == BLK_OK) {
        TEST_CHECK(blk_symbols_mark(symbols, count, NULL, 0) == BLK_OK);
    }
    (void)blk_lsp_problems_get(from, 0, problems, ITEMS, &count);
    TEST_CHECK(blk_problems_sort(problems, least(count, ITEMS), 0) == BLK_OK);
    (void)blk_lsp_suggestions_get(from, suggestions, ITEMS, &count);
    for (uint32_t at = 0; at < least(count, ITEMS); at += 1) {
        range_check(from->text, suggestions[at].start, suggestions[at].end);
        const blk_piece text = suggestions[at].text;
        TEST_CHECK(text.text_bytes == 0 || memchr(text.text, '\r', text.text_bytes) == NULL);
    }
}

static void read_others(const blk_lsp_answer *from) {
    blk_lsp_file_edit files[ITEMS];
    blk_reference references[ITEMS];
    blk_fold_given folds[ITEMS];
    blk_server_edit token_edits[ITEMS];
    blk_proposal proposals[ITEMS];
    blk_action actions[ITEMS];
    uint32_t numbers[ITEMS];
    uint8_t words[64];
    uint32_t count = 0;
    uint32_t flag = 0;
    if (blk_lsp_files_get(from, files, ITEMS, &count) == BLK_OK) {
        for (uint32_t at = 0; at < count; at += 1) TEST_CHECK(files[at].address.text != NULL);
    }
    (void)blk_lsp_references_get(from, references, ITEMS, &count);
    TEST_CHECK(blk_references_sort(references, least(count, ITEMS), &flag) == BLK_OK);
    (void)blk_lsp_folds_get(from, folds, ITEMS, &count);
    (void)blk_lsp_numbers_get(from, numbers, ITEMS, &count);
    (void)blk_lsp_token_edits_get(from, token_edits, ITEMS, &count, numbers, ITEMS);
    (void)blk_lsp_proposals_get(from, proposals, ITEMS, &count, &flag);
    for (uint32_t at = 0; at < least(count, ITEMS); at += 1) {
        TEST_CHECK(proposals[at].insert.text != NULL);
        TEST_CHECK(proposals[at].kind < BLK_PROPOSAL_KINDS);
    }
    (void)blk_lsp_actions_get(from, actions, ITEMS, &count);
    blk_lsp_signatures signatures = {.size = sizeof(signatures)};
    TEST_CHECK(blk_lsp_signatures_get(from, &signatures) == BLK_OK);
    const blk_piece address = {.text = (const uint8_t *)"file:///a/b.c", .text_bytes = 13};
    const blk_piece language = {.text = (const uint8_t *)"c", .text_bytes = 1};
    TEST_CHECK(blk_lsp_pattern_has(from, address) <= 1);
    TEST_CHECK(blk_lsp_selector_score(from, address, language) <= 10);
    TEST_CHECK(signatures.count == 0 || signatures.active < signatures.count);
    const blk_result read = blk_lsp_words_get(from, words, sizeof(words), &count, &flag);
    TEST_CHECK((read == BLK_LIMIT_REACHED) == (count > sizeof(words)));
    uint32_t all = 0;
    (void)blk_lsp_words_get(from, NULL, 0, &all, &flag);
    TEST_CHECK(all == count);
}

// A value written as JSON is a value that another client reads, and writes the same.
static void write_again(const blk_lsp *lsp, const blk_lsp_event *event) {
    static app_memory memory;
    static uint8_t again[JSON_MAX];
    static uint8_t message[JSON_MAX + 128U];
    uint32_t bytes = 0;
    const blk_result written = blk_lsp_value_json(lsp, event->value, json, sizeof(json), &bytes);
    TEST_CHECK((written == BLK_LIMIT_REACHED) == (bytes > sizeof(json)));
    if (written != BLK_OK) return;
    uint32_t needed = 0;
    TEST_CHECK(
        blk_lsp_value_json(lsp, event->value, again, bytes / 2U, &needed) == BLK_LIMIT_REACHED);
    TEST_CHECK(needed == bytes);
    blk_lsp *other = NULL;
    const blk_lsp_options options = {.size = sizeof(options),
        .message_bytes_max = JSON_MAX,
        .values_max = 4096,
        .out_bytes_max = 16384,
        .documents_max = 1,
        .allocator = app_allocator(&memory)};
    TEST_CHECK(blk_lsp_create(&options, &other) == BLK_OK);
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(other, &start) == BLK_OK);
    const char *head = "{\"method\":\"window/logMessage\",\"params\":{\"a\":";
    const int32_t head_bytes = snprintf((char *)message, 128, "Content-Length: %u\r\n\r\n%s",
        (uint32_t)strlen(head) + bytes + 2U, head);
    (void)memcpy(&message[head_bytes], json, bytes);
    (void)memcpy(&message[(uint32_t)head_bytes + bytes], "}}", 2);
    uint64_t taken = 0;
    blk_lsp_event told = {.size = sizeof(told)};
    const uint64_t all = (uint64_t)head_bytes + bytes + 2U;
    TEST_CHECK(blk_lsp_read(other, message, all, &taken, &told) == BLK_OK);
    TEST_CHECK(taken == all);
    if (told.kind == BLK_LSP_TOLD) {
        uint32_t again_bytes = 0;
        const uint32_t value = blk_lsp_value_of(other, told.value, "a");
        TEST_CHECK(blk_lsp_value_json(other, value, again, sizeof(again), &again_bytes) == BLK_OK);
        TEST_CHECK(again_bytes == bytes && memcmp(again, json, bytes) == 0);
    } else {
        // One more level, or the values around it, may be too much.
        TEST_CHECK(told.kind == BLK_LSP_SKIPPED);
    }
    blk_lsp_destroy(other);
    TEST_CHECK(memory.alive == 0);
}

typedef struct feed {
    blk_lsp *lsp;
    const blk_text *text;
    bool is_lost;
    bool writes_again;
} feed;

// Every part of what an event has is read as everything.
static void event_read(const feed *self, const blk_lsp_event *event) {
    static const char *const keys[] = {
        "items", "changes", "edits", "data", "value", "a", "range", "pattern", "registrations"};
    blk_lsp_answer from = {.lsp = self->lsp, .text = self->text, .place = 1, .value = event->value};
    read_places(&from);
    read_others(&from);
    for (uint32_t at = 0; at < sizeof(keys) / sizeof(keys[0]); at += 1) {
        from.value = blk_lsp_value_of(self->lsp, event->value, keys[at]);
        if (from.value == BLK_LSP_NONE) continue;
        read_places(&from);
        read_others(&from);
    }
    if (self->writes_again) write_again(self->lsp, event);
}

static void feed_bytes(feed *self, const uint8_t *bytes, uint64_t count) {
    while (count > 0) {
        blk_lsp_event event = {.size = sizeof(event)};
        uint64_t taken = 0;
        TEST_CHECK(blk_lsp_read(self->lsp, bytes, count, &taken, &event) == BLK_OK);
        TEST_CHECK(taken <= count);
        TEST_CHECK(event.kind == BLK_LSP_MORE || taken > 0 || event.kind == BLK_LSP_FAILED ||
                   event.kind == BLK_LSP_LOST);
        // It is lost once, and nothing comes after it.
        TEST_CHECK(!self->is_lost || (event.kind == BLK_LSP_MORE && taken == count));
        bytes += taken;
        count -= taken;
        if (event.kind == BLK_LSP_LOST) self->is_lost = true;
        if (event.kind == BLK_LSP_ASKED) {
            (void)blk_lsp_reply(self->lsp, event.request, 0, (blk_piece){.text = NULL});
        }
        if (event.value != BLK_LSP_NONE) event_read(self, &event);
        // What goes out is not for anybody here.
        uint32_t pending = 0;
        (void)blk_lsp_pending(self->lsp, &pending);
        TEST_CHECK(blk_lsp_sent(self->lsp, pending) == BLK_OK);
    }
}

// A body with the header that it needs.
static void feed_body(feed *self, const uint8_t *body, uint32_t bytes) {
    char header[64];
    const int32_t size = snprintf(header, sizeof(header), "Content-Length: %u\r\n\r\n", bytes);
    feed_bytes(self, (const uint8_t *)header, (uint64_t)size);
    feed_bytes(self, body, bytes);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static app_memory memory;
    if (size_bytes < 2 || size_bytes > 16384) return -1;
    const uint8_t flags = data[0];
    const uint32_t part = 1U + data[1];
    feed self = {.lsp = NULL, .writes_again = (flags & 1U) != 0};
    const blk_lsp_options options = {.size = sizeof(options),
        .message_bytes_max = (flags & 2U) != 0 ? 1024 : 32768,
        .values_max = (flags & 4U) != 0 ? 64 : 4096,
        .out_bytes_max = 16384,
        .requests_max = 4,
        .registrations_max = 4,
        .documents_max = 2,
        .allocator = app_allocator(&memory),
        .flags = (flags & 32U) != 0 ? BLK_LSP_GIVES_NAMED : 0};
    TEST_CHECK(blk_lsp_create(&options, &self.lsp) == BLK_OK);
    const blk_document_options document_options = {.size = sizeof(document_options),
        .allocator = app_allocator(&memory),
        .text = (const uint8_t *)text_first,
        .text_bytes = sizeof(text_first) - 1U,
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&document_options, &document) == BLK_OK);
    self.text = blk_document_text(document);
    const blk_lsp_start start = {
        .size = sizeof(start), .flags = (flags & 64U) != 0 ? BLK_LSP_ASKS_PROBLEMS : 0};
    TEST_CHECK(blk_lsp_start_server(self.lsp, &start) == BLK_OK);
    static const char ready[] = "{\"id\":1,\"result\":{\"capabilities\":{\"hoverProvider\":true}}}";
    if ((flags & 8U) != 0) feed_body(&self, (const uint8_t *)ready, sizeof(ready) - 1U);
    const uint8_t *rest = &data[2];
    size_t left = size_bytes - 2U;
    if ((flags & 16U) != 0) {
        // As it comes, in parts.
        for (; left > 0; left -= least((uint32_t)left, part)) {
            feed_bytes(&self, rest, least((uint32_t)left, part));
            rest += least((uint32_t)left, part);
        }
    } else {
        // A message in each line, so that the fuzzer does not have to count.
        while (left > 0) {
            const uint8_t *line = memchr(rest, '\n', left);
            const size_t bytes = line == NULL ? left : (size_t)(line - rest);
            feed_body(&self, rest, (uint32_t)bytes);
            rest += line == NULL ? bytes : bytes + 1U;
            left -= line == NULL ? bytes : bytes + 1U;
        }
    }
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    blk_lsp_destroy(self.lsp);
    TEST_CHECK(memory.alive == 0);
    return 0;
}
