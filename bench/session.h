// The keys and the edits of the measurements. The same seed gives the same ones, so another editor
// can be measured with them too: `bench/monaco.c` writes them for Monaco.
#pragma once

#include "blinky.h"

#include "corpus.h"
#include "test.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

#define SESSION_EDITS 50000U

typedef struct session {
    const corpus *text; // What is pasted comes from it.
    bk_document *document;
    test_random *random;
    uint32_t byte; // Where the next key goes.
    bool jumps;    // Each key is in another place.
} session;

/// From zero up to a limit, without it. Zero for no limit.
uint32_t session_below(test_random *random, uint32_t limit);
uint32_t session_text_bytes(const bk_document *document);

/// The closest place at a byte or before it.
uint32_t session_place_before(const bk_document *document, uint32_t byte);

/// The next key, and where the one after it goes. One in eight removes a letter.
blk_edit session_key(session *self, uint32_t turn);

/// What a person does in a long day: mostly keys, some words removed, and a paste now and then.
/// After it is in the document, `session_follow` has to be called.
blk_edit session_edit(session *self, uint32_t turn);

/// Whether that edit is undone together with the one before it.
bool session_continues(uint32_t turn);
void session_follow(session *self);
