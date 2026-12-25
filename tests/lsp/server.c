#include "lsp/server.h"

#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/frame.h"
#include "lsp/json.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void server_open(server *self, uint32_t message_bytes_max, uint32_t requests_max) {
    const uint32_t flags = self->flags;
    (void)memset(self, 0, sizeof(*self));
    self->frame = bk_lsp_frame_create(self->body, SERVER_BYTES_MAX);
    const blk_lsp_options options = {.size = sizeof(options),
        .message_bytes_max = message_bytes_max,
        .values_max = 1024,
        .out_bytes_max = SERVER_BYTES_MAX,
        .requests_max = requests_max,
        .registrations_max = 4,
        .allocator = app_allocator(&self->memory),
        .flags = flags};
    TEST_CHECK(blk_lsp_create(&options, &self->lsp) == BLK_OK);
    TEST_CHECK(self->memory.allocations == 1);
}

void server_close(server *self) {
    TEST_CHECK(self->memory.allocations == 1);
    blk_lsp_destroy(self->lsp);
    TEST_CHECK(self->memory.alive == 0);
}

bool server_next(server *self) {
    uint32_t bytes = 0;
    const uint8_t *pending = blk_lsp_pending(self->lsp, &bytes);
    uint32_t taken = 0;
    if (bytes == 0) return false;
    const bk_lsp_framed framed = bk_lsp_frame_read(&self->frame, pending, bytes, &taken);
    TEST_CHECK(framed == BK_LSP_FRAMED_MESSAGE);
    TEST_CHECK(blk_lsp_sent(self->lsp, taken) == BLK_OK);
    self->json = (bk_json){.text = self->body,
        .nodes = self->nodes,
        .text_bytes = self->frame.body_bytes,
        .nodes_max = SERVER_VALUES_MAX};
    TEST_CHECK(bk_json_read(&self->json) == BK_JSON_OK);
    TEST_CHECK(bk_json_is_text(&self->json, server_at(self, "jsonrpc"), "2.0"));
    return true;
}

uint32_t server_at(const server *self, const char *path) {
    char key[64];
    uint32_t node = 0;
    while (path != NULL) {
        const char *point = strchr(path, '.');
        const size_t bytes = point == NULL ? strlen(path) : (size_t)(point - path);
        TEST_CHECK(bytes < sizeof(key));
        (void)memcpy(key, path, bytes);
        key[bytes] = '\0';
        node = bk_json_member(&self->json, node, key);
        path = point == NULL ? NULL : point + 1;
    }
    return node;
}

int64_t server_number(const server *self, const char *path) {
    int64_t number = 0;
    TEST_CHECK(bk_json_integer(&self->json, server_at(self, path), &number));
    return number;
}

void server_expect(server *self, const char *method) {
    TEST_CHECK(server_next(self));
    const uint32_t node = server_at(self, "method");
    if (method == NULL) {
        TEST_CHECK(node == BK_JSON_NONE);
    } else {
        TEST_CHECK(bk_json_is_text(&self->json, node, method));
    }
}

void server_say(server *self, const char *body) {
    char *stream = (char *)&self->stream[self->stream_bytes];
    const size_t room = sizeof(self->stream) - self->stream_bytes;
    const int32_t bytes = snprintf(
        stream, room, "Content-Length: %u\r\n\r\n%s", (uint32_t)strlen(body), body);
    TEST_CHECK(bytes > 0 && (size_t)bytes < room);
    for (int32_t at = 0; at < bytes; at += 1) {
        if (stream[at] == '\'') stream[at] = '"';
    }
    self->stream_bytes += (uint32_t)bytes;
}

blk_lsp_event server_event(server *self) {
    blk_lsp_event event = {.size = sizeof(event)};
    uint32_t at = 0;
    do {
        const uint32_t left = self->stream_bytes - at;
        const uint32_t part = self->part_max > 0 && self->part_max < left ? self->part_max : left;
        // The bytes are where they were only during the call.
        static uint8_t copy[sizeof(self->stream)];
        (void)memcpy(copy, &self->stream[at], part);
        uint64_t taken = 0;
        TEST_CHECK(blk_lsp_read(self->lsp, copy, part, &taken, &event) == BLK_OK);
        TEST_CHECK(taken <= part);
        (void)memset(copy, 0xFF, part);
        at += (uint32_t)taken;
    } while (event.kind == BLK_LSP_MORE && at < self->stream_bytes);
    self->stream_bytes -= at;
    (void)memmove(self->stream, &self->stream[at], self->stream_bytes);
    return event;
}

void server_start(server *self, const char *capabilities) {
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(self->lsp, &start) == BLK_OK);
    server_expect(self, "initialize");
    char body[2048];
    const int32_t bytes = snprintf(body, sizeof(body),
        "{'jsonrpc':'2.0','id':%d,'result':{'capabilities':%s}}",
        (int32_t)server_number(self, "id"), capabilities);
    TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(body));
    server_say(self, body);
    TEST_CHECK(server_event(self).kind == BLK_LSP_READY);
    server_expect(self, "initialized");
}

// Where a position is, counted as the server does, from the start and letter by letter.
static uint32_t server_place(const server *self, uint32_t node, uint32_t encoding,
    const uint8_t *text, uint32_t bytes_count) {
    int64_t line = 0;
    int64_t column = 0;
    TEST_CHECK(bk_json_integer(&self->json, bk_json_member(&self->json, node, "line"), &line));
    TEST_CHECK(
        bk_json_integer(&self->json, bk_json_member(&self->json, node, "character"), &column));
    uint32_t at = 0;
    for (; line > 0; line -= 1) {
        while (at < bytes_count && text[at] != '\n') at += 1;
        TEST_CHECK(at < bytes_count);
        at += 1;
    }
    while (column > 0) {
        TEST_CHECK(at < bytes_count && text[at] != '\n');
        const uint8_t first = text[at];
        const uint32_t bytes = first < 0x80U ? 1U
                                             : (first < 0xE0U ? 2U : (first < 0xF0U ? 3U : 4U));
        column -= encoding == BLK_ENCODING_UTF8
                      ? (int64_t)bytes
                      : (encoding == BLK_ENCODING_UTF16 && bytes == 4 ? 2 : 1);
        at += bytes;
    }
    TEST_CHECK(column == 0);
    return at;
}

void server_edit(const server *self, uint32_t change, uint32_t encoding, uint8_t *text,
    uint32_t *bytes, uint32_t bytes_max) {
    const bk_json *json = &self->json;
    const bk_json_node *fresh = &json->nodes[bk_json_member(json, change, "text")];
    const uint32_t range = bk_json_member(json, change, "range");
    uint32_t start = 0;
    uint32_t end = *bytes;
    if (range != BK_JSON_NONE) {
        start = server_place(self, bk_json_member(json, range, "start"), encoding, text, *bytes);
        end = server_place(self, bk_json_member(json, range, "end"), encoding, text, *bytes);
    }
    TEST_CHECK(start <= end && *bytes - end + start + fresh->count <= bytes_max);
    (void)memmove(&text[start + fresh->count], &text[end], *bytes - end);
    (void)memcpy(&text[start], &json->text[fresh->start], fresh->count);
    *bytes = *bytes - end + start + fresh->count;
}
