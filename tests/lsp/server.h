// A language server for the tests: it understands what the client sends, and says what the test
// tells it.
#pragma once

#define BLK_UNSTABLE

#include "blinky_lsp.h"
#include "lsp/frame.h"
#include "lsp/json.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define SERVER_BYTES_MAX (1U << 16U)
#define SERVER_VALUES_MAX 4096U

typedef struct server {
    app_memory memory;
    blk_lsp *lsp;
    bk_lsp_frame frame;
    bk_json json; // The last message of the client.
    bk_json_node nodes[SERVER_VALUES_MAX];
    uint8_t body[SERVER_BYTES_MAX];
    uint8_t stream[SERVER_BYTES_MAX * 2U]; // What the client has not read.
    uint32_t stream_bytes;
    uint32_t flags;    // Of the options of the client, said before it is opened.
    uint32_t part_max; // Of the bytes that the client gets at once. Zero is all of them.
} server;

/// With a client of `message_bytes_max`, zero for the usual one.
void server_open(server *self, uint32_t message_bytes_max, uint32_t requests_max);
void server_close(server *self);

/// The next message of the client, or false.
bool server_next(server *self);

/// The next message of the client is this method, or an answer if it is NULL.
void server_expect(server *self, const char *method);

/// The value of a path with points in the last message, or BK_JSON_NONE.
uint32_t server_at(const server *self, const char *path);
int64_t server_number(const server *self, const char *path);

/// Says something: the body of a message, where each `'` stands for a quote.
void server_say(server *self, const char *body);

/// The next event of the client.
blk_lsp_event server_event(server *self);

/// Starts the client, and answers it with these capabilities.
void server_start(server *self, const char *capabilities);

/// Does a change of the last message in a text, whole or with its place.
void server_edit(const server *self, uint32_t change, uint32_t encoding, uint8_t *text,
    uint32_t *bytes, uint32_t bytes_max);
