// The process of a language server, for the example of the terminal: starts it, moves the bytes
// between it and `blinky_lsp`, and answers what any server asks an app.
#pragma once

#ifndef BLK_UNSTABLE
#define BLK_UNSTABLE
#endif
#include "blinky.h"
#include "blinky_lsp.h"

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

#define SERVER_BYTES 65536U
#define SERVER_PATH 4096U

typedef struct server {
    blk_lsp *lsp; // NULL without a server.
    pid_t process;
    int in;  // Where it reads, or -1. Nothing here waits for it.
    int out; // Where it writes, or -1.
    bool is_ready;
    // The app gets BLK_LSP_ASKED with BLK_LSP_WORKSPACE_APPLY_EDIT, and replies. Without it the
    // server is told that nothing was edited.
    bool edits_files;
    uint32_t bytes_count;
    uint8_t bytes[SERVER_BYTES]; // Read and not used.
} server;

/// Runs a command with its arguments apart with blanks, in a folder. False if it cannot.
bool server_start(
    server *self, const blk_allocator *allocator, const char *command, const char *folder);

/// The same for a file of so many bytes. All of its text goes to the server when it opens, so the
/// client has room for it, and not only the usual one.
bool server_start_for(server *self, const blk_allocator *allocator, const char *command,
    const char *folder, uint64_t text_bytes);

/// The next thing that happened, without waiting for it. False if there is nothing else.
bool server_next(server *self, blk_lsp_event *event);

/// Whether something waits to be sent.
bool server_is_sending(const server *self);

/// Waits for so many milliseconds, or until the server says something or can read more.
void server_wait(const server *self, int milliseconds);

/// Asks it to end, and ends it if it does not. The documents are closed before.
void server_end(server *self);

/// The address of a path, as `file:///home/a/b%20c`. False if it does not fit.
bool server_address(const char *path, char *address, uint32_t address_max);
