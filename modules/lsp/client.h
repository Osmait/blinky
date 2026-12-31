// The life of one server, and the requests that wait for an answer. Each message that comes gives
// one event, or none.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/frame.h"
#include "lsp/glance.h"
#include "lsp/json.h"
#include "lsp/offers.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_lsp_life {
    BK_LSP_IDLE,     // Nobody started it.
    BK_LSP_STARTING, // It was asked to start, and did not answer.
    BK_LSP_READY,
    BK_LSP_STOPPING, // It was asked to stop.
    BK_LSP_ENDING,   // It answered that it stops, and what waits for it fails.
    BK_LSP_STOPPED,  // The app knows that it ended, as it was asked or by itself.
    BK_LSP_LOST,     // It ended by itself, or nobody understands it, and the app has to know.
} bk_lsp_life;

/// A request of ours that waits.
typedef struct bk_lsp_request {
    uint64_t tag;
    uint32_t number; // Zero if the place is free.
    uint32_t method;
    uint32_t document; // What it asks about, or zero.
    uint32_t version;  // Of the document, when it was asked.
} bk_lsp_request;

/// A request of the server that waits for the app.
typedef struct bk_lsp_asked {
    uint32_t number; // The one that the app has. Zero if the place is free.
    uint32_t id_bytes;
    uint8_t id[BK_LSP_ID_BYTES_MAX]; // Of the server: a number as it is written, or a text.
    bool is_text;
    uint8_t reserved[3];
} bk_lsp_asked;

typedef struct bk_lsp_limits {
    uint32_t message_bytes;
    uint32_t values;
    uint32_t out_bytes;
    uint32_t requests; // The same for both sides.
    uint32_t registrations;
    bool gives_named; // All that a server asks or tells and is not of the protocol is for the app.
} bk_lsp_limits;

typedef struct bk_lsp_client {
    bk_lsp_frame frame;
    bk_json json; // Of the last message.
    bk_lsp_write write;
    bk_lsp_offers offers;
    bk_lsp_request *requests; // One more than `requests_max`, for `shutdown`.
    bk_lsp_asked *asked;
    uint32_t requests_max;
    bool gives_named;
    uint32_t number_last; // Of a request, ours or of the server. They are never used again.
    uint32_t answered;    // The request of ours that the last event answers, or zero.
    uint32_t ended; // The first places of `requests` that have no one once the server is gone.
    bk_lsp_life life;
} bk_lsp_client;

bk_lsp_client bk_lsp_client_create(bk_arena *arena, const bk_lsp_limits *limits);

/// Writes `initialize`. BK_INVALID if it was started before.
bk_result bk_lsp_client_start(bk_lsp_client *self, const blk_lsp_start *start);

/// Asks the server to stop. BK_NOTHING_TO_DO if it is not working.
bk_result bk_lsp_client_stop(bk_lsp_client *self);

/// Reads up to one event. `*taken` is how many bytes it read.
void bk_lsp_client_read(bk_lsp_client *self, const uint8_t *bytes, uint32_t bytes_count,
    uint32_t *taken, blk_lsp_event *event);

/// Writes a request up to its `params`, and `bk_lsp_client_asked` writes the rest and keeps it.
/// Between both the caller writes one value, in `self->write`.
bk_result bk_lsp_client_ask(bk_lsp_client *self, uint32_t method);
/// Of `request`, all but its number.
bk_result bk_lsp_client_asked(bk_lsp_client *self, const bk_lsp_request *request, uint32_t *number);

/// The same with a method that is not of the protocol. Its request has BLK_LSP_NONE in `method`.
bk_result bk_lsp_client_ask_named(bk_lsp_client *self, blk_piece name);

/// The same with a notification.
bk_result bk_lsp_client_tell(bk_lsp_client *self, uint32_t method);
void bk_lsp_client_tell_named(bk_lsp_client *self, blk_piece name);
bk_result bk_lsp_client_told(bk_lsp_client *self);

/// Whether the server has not answered it yet, and somebody wants that answer.
bool bk_lsp_client_waits(const bk_lsp_client *self, uint32_t number);

/// Its answer is not wanted any more. BK_NOTHING_TO_DO if it came already.
bk_result bk_lsp_client_cancel(bk_lsp_client *self, uint32_t number);

/// Answers a request of the server: `result` is JSON, and with an `error` that is not zero it is
/// the message. BK_NOTHING_TO_DO if it does not wait.
bk_result bk_lsp_client_reply(
    bk_lsp_client *self, uint32_t number, int32_t error, blk_piece result);

/// The process ended.
void bk_lsp_client_lose(bk_lsp_client *self);
