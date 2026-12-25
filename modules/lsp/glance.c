#include "lsp/glance.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool glance_key_is(const bk_lsp_glance *self, const char *key, uint32_t key_bytes) {
    BK_ASSERT(key_bytes > 0);
    BK_ASSERT(key_bytes < sizeof(self->key));
    return self->key_bytes == key_bytes && bk_memory_is_equal(self->key, key, key_bytes);
}

static void glance_keep(bk_lsp_glance *self, uint8_t letter) {
    BK_ASSERT(self->is_id);
    BK_ASSERT(self->id_bytes <= BK_LSP_ID_BYTES_MAX);
    if (self->id_bytes == BK_LSP_ID_BYTES_MAX) {
        self->id_bytes = 0;
        self->is_id = false;
        return;
    }
    self->id[self->id_bytes] = letter;
    self->id_bytes += 1;
}

// A letter inside of a text.
static void glance_text(bk_lsp_glance *self, uint8_t letter) {
    BK_ASSERT(self->is_text);
    BK_ASSERT(!self->is_key || !self->is_id);
    if (self->is_id) glance_keep(self, letter);
    if (self->is_escape) {
        self->is_escape = false;
        return;
    }
    if (letter == '"') {
        self->is_text = false;
        return;
    }
    self->is_escape = letter == '\\';
    if (!self->is_key) return;
    // One that is longer is no key of these.
    if (self->key_bytes < sizeof(self->key)) self->key[self->key_bytes] = letter;
    if (self->key_bytes < sizeof(self->key)) self->key_bytes += 1;
}

static void glance_mark(bk_lsp_glance *self, uint8_t letter) {
    const bool is_top = self->depth == 1;
    BK_ASSERT(!self->is_text);
    switch (letter) {
    case '{':
    case '[':
        self->depth += self->depth < UINT32_MAX ? 1U : 0U;
        self->is_key = self->depth == 1;
        self->is_id = false; // A list or an object is no number, and what it has is not either.
        break;
    case '}':
    case ']':
        self->depth -= self->depth > 0 ? 1U : 0U;
        self->is_id = false;
        break;
    case ',':
        self->is_key = is_top;
        self->is_id = false;
        break;
    case ':':
        if (!is_top) break;
        self->is_key = false;
        self->is_id = glance_key_is(self, "id", 2);
        if (self->is_id) self->id_bytes = 0;
        if (glance_key_is(self, "method", 6)) self->has_method = true;
        break;
    default:
        BK_ASSERT(letter != '"');
        break;
    }
}

void bk_lsp_glance_read(bk_lsp_glance *self, const uint8_t *bytes, uint32_t bytes_count) {
    BK_ASSERT(bytes != NULL || bytes_count == 0);
    for (uint32_t at = 0; at < bytes_count; at += 1) {
        const uint8_t letter = bytes[at];
        if (self->is_text) {
            glance_text(self, letter);
        } else if (letter == '"') {
            self->is_text = true;
            if (self->is_id) glance_keep(self, letter);
            if (self->is_key) self->key_bytes = 0;
        } else if (letter == '{' || letter == '}' || letter == '[' || letter == ']' ||
                   letter == ',' || letter == ':') {
            glance_mark(self, letter);
        } else if (self->is_id && letter > ' ') {
            glance_keep(self, letter);
        }
    }
    BK_ASSERT(self->id_bytes <= BK_LSP_ID_BYTES_MAX);
}
