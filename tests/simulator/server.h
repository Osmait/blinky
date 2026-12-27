// The made-up language server of the simulator, and what the app asked it.
#pragma once

#include "simulator/simulator.h"

#include "blinky_lsp.h"
#include "lsp/server.h"

#include <stdbool.h>
#include <stdint.h>

#define SIM_SERVER_TEXTS 4U
#define SIM_SERVER_REQUESTS 8U

/// The text of a document, as the server was told.
typedef struct sim_server_text {
    bool is_open;
    uint32_t number;
    uint32_t text_bytes;
    uint8_t text[SERVER_BYTES_MAX];
} sim_server_text;

typedef struct sim_server_request {
    uint32_t id;
    uint32_t method;
    // The texts that the server had then, by their numbers. Zero is none.
    uint32_t numbers[SIM_SERVER_TEXTS];
    uint64_t hashes[SIM_SERVER_TEXTS];
} sim_server_request;

/// What the app asked, until its answer comes.
typedef struct sim_server_asked {
    uint32_t request; // Of the client, or zero.
    uint32_t method;
    uint32_t editor;       // The number of who asked.
    uint32_t core_request; // Of the proposals, the arguments or the format.
    uint32_t document;
    uint64_t hash; // Of the text then.
    uint64_t version;
    uint64_t place;
    uint64_t sources;
} sim_server_asked;

typedef struct sim_server {
    server wire;
    uint32_t age; // Another number for each server that starts.
    uint32_t part_max;
    bool is_stopping;   // The app asked it to end.
    bool reads_file;    // It does not ask for what changes: it has the text of the last save.
    bool has_cancelled; // An answer of what nobody waits for is skipped if it is broken.
    sim_server_text texts[SIM_SERVER_TEXTS];
    sim_server_request requests[SIM_SERVER_REQUESTS];
    sim_server_asked asked[SIM_SERVER_REQUESTS];
} sim_server;

/// Tells the server what changed in a document.
void sim_server_tell(sim *self, sim_document *of);
/// What the app does with something that the server said.
void sim_answer_take(sim *self, const blk_lsp_event *event);
