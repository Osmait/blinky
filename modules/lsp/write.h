// Writes messages for a language server, one after another, in the room of what goes out. The app
// takes them from its start as it sends them.
//
// A message is written whole or not at all: if something does not fit, `bk_lsp_write_end` takes out
// all of it and says so. What is written between both never has to look.
#pragma once

#include "lsp/json.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_lsp_write {
    uint8_t *bytes; // Of whoever creates it.
    uint32_t bytes_max;
    uint32_t start;  // What was sent already is before it.
    uint32_t end;    // Of the last whole message.
    uint32_t at;     // Of the message that is being written.
    uint32_t head;   // Where its body starts.
    uint64_t wanted; // The bytes since it was opened, also the ones that did not fit.
    bool is_open;    // Between begin and end.
    bool is_full;    // Something did not fit.
    bool needs_comma;
} bk_lsp_write;

bk_lsp_write bk_lsp_write_create(uint8_t *bytes, uint32_t bytes_max);

/// One that is open already and has no head, for JSON that is no message. `at` is how much it
/// wrote, and `wanted` how much it takes if it did not fit.
bk_lsp_write bk_lsp_write_plain(uint8_t *bytes, uint32_t bytes_max);

void bk_lsp_write_begin(bk_lsp_write *self);

/// False if it did not fit, and then nothing of it is there.
bool bk_lsp_write_end(bk_lsp_write *self);

/// Takes out what was written since `bk_lsp_write_begin`.
void bk_lsp_write_cancel(bk_lsp_write *self);

/// `{`, `}`, `[` or `]`. Commas are written alone.
void bk_lsp_write_mark(bk_lsp_write *self, char mark);

/// The key of an object, without letters that need an escape.
void bk_lsp_write_key(bk_lsp_write *self, const char *key);

/// Valid UTF-8.
void bk_lsp_write_text(bk_lsp_write *self, const uint8_t *text, uint64_t bytes);

/// How many bytes a part of a text takes, with its escapes.
uint64_t bk_lsp_write_text_bytes(const uint8_t *text, uint64_t bytes);

/// Letters as they are, which is only for what is no JSON.
void bk_lsp_write_letters(bk_lsp_write *self, const uint8_t *text, uint64_t bytes);

/// A string made of several parts: open, as many parts as there are, and close.
void bk_lsp_write_text_open(bk_lsp_write *self);
void bk_lsp_write_text_part(bk_lsp_write *self, const uint8_t *text, uint64_t bytes);
void bk_lsp_write_text_close(bk_lsp_write *self);

void bk_lsp_write_name(bk_lsp_write *self, const char *text);
void bk_lsp_write_integer(bk_lsp_write *self, int64_t value);

/// `true`, `false`, `null`, or JSON that somebody wrote already.
void bk_lsp_write_raw(bk_lsp_write *self, const uint8_t *json, uint64_t bytes);
void bk_lsp_write_bool(bk_lsp_write *self, bool value);

/// A value that was read, with all that it has inside. All of it counts in `wanted`.
void bk_lsp_write_value(bk_lsp_write *self, const bk_json *json, uint32_t node);

/// What waits to be sent. It is valid until something else is written.
const uint8_t *bk_lsp_write_pending(const bk_lsp_write *self, uint32_t *bytes);

/// Nothing waits, so all of the room is for the next message. One that does not fit never will.
bool bk_lsp_write_is_quiet(const bk_lsp_write *self);

/// The first `bytes` of what waits were sent.
void bk_lsp_write_sent(bk_lsp_write *self, uint32_t bytes);
