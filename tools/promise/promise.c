#include "promise.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define STATEMENTS_MAX 4096U
#define UNSTABLE "BLK_UNSTABLE"

// A header as statements without comments, each one in a line with single spaces.
typedef struct header {
    char text[PROMISE_BYTES_MAX * 2U];
    size_t used;
    const char *statements[STATEMENTS_MAX];
    uint32_t count;
    uint32_t refused; // Its lines of the preprocessor that change what an app gets.
} header;

static header headers[2];

static bool starts(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static const char *comment_end(const char *at) {
    BK_ASSERT(at[0] == '/');
    BK_ASSERT(at[1] == '/' || at[1] == '*');
    if (at[1] == '/') return at + strcspn(at, "\n");
    const char *end = strstr(at + 2, "*/");
    return end == NULL ? at + strlen(at) : end + 2;
}

static void add(header *self, char letter) {
    BK_ASSERT(self->used + 2U < sizeof(self->text));
    const bool is_space = strchr(" \t\r\n\\", letter) != NULL;
    const bool is_first = self->text[self->used] == '\0' &&
                          (self->used == 0 || self->text[self->used - 1U] == '\0');
    if (is_space && (is_first || self->text[self->used - 1U] == ' ')) return;
    self->text[self->used] = is_space ? ' ' : letter;
    self->used += 1;
    self->text[self->used] = '\0';
}

static void end_statement(header *self, const char *start) {
    BK_ASSERT(start >= self->text);
    BK_ASSERT(self->count < STATEMENTS_MAX);
    if (self->used > 0 && self->text[self->used - 1U] == ' ') {
        self->used -= 1;
        self->text[self->used] = '\0';
    }
    if (*start == '\0') return;
    self->statements[self->count] = start;
    self->count += 1;
    self->used += 1; // The end of this one.
    self->text[self->used] = '\0';
}

// Any other one may take a part out, as `#if 0`, give a number again, as `#undef`, or put the
// fields of a struct in other places, as `#pragma pack`.
static bool is_plain(const char *at) {
    static const char *const known[] = {"#define ", "#endif", "#include ", "#ifndef BLINKY_H\n"};
    BK_ASSERT(*at == '#');
    for (size_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        if (starts(at, known[index])) return true;
    }
    return false;
}

// The end of a line of the preprocessor. What is only for C++ is left out.
static const char *directive(header *self, const char *at) {
    const char *end = at + strcspn(at, "\n");
    BK_ASSERT(*at == '#');
    BK_ASSERT(end > at);
    if (starts(at, "#ifdef __cplusplus")) {
        const char *closing = strstr(at, "#endif");
        return closing == NULL ? at + strlen(at) : closing + strlen("#endif");
    }
    if (!is_plain(at)) {
        (void)fprintf(stderr, "not in the stable part: %.*s\n", (int)(end - at), at);
        self->refused += 1;
    }
    while (*end == '\n' && end[-1] == '\\') end += 1U + strcspn(end + 1U, "\n");
    if (!starts(at, "#define ")) return end;
    const char *start = &self->text[self->used];
    while (at < end && !starts(at, "//")) {
        add(self, *at);
        at += 1;
    }
    end_statement(self, start);
    return end;
}

static void header_read(header *self, const char *at) {
    *self = (header){.used = 0};
    BK_ASSERT(strlen(at) < PROMISE_BYTES_MAX);
    const char *start = self->text;
    uint32_t depth = 0;
    while (*at != '\0') {
        if (starts(at, "//") || starts(at, "/*")) {
            at = comment_end(at);
            continue;
        }
        if (*at == '#') {
            // What comes after may change in any version.
            if (starts(at, "#if defined(" UNSTABLE ")")) break;
            at = directive(self, at);
            start = &self->text[self->used];
            continue;
        }
        add(self, *at);
        if (*at == '{') depth += 1;
        if (*at == '}') depth -= 1;
        if (*at == ';' && depth == 0) {
            end_statement(self, start);
            start = &self->text[self->used];
        }
        at += 1;
    }
    BK_ASSERT(depth == 0);
}

static const char *find_same(const header *now, const char *statement) {
    BK_ASSERT(*statement != '\0');
    BK_ASSERT(now->count <= STATEMENTS_MAX);
    for (uint32_t index = 0; index < now->count; index += 1) {
        if (strcmp(now->statements[index], statement) == 0) return now->statements[index];
    }
    return NULL;
}

// The same struct, up to the `{`.
static const char *find_struct(const header *now, const char *statement) {
    const size_t bytes = strcspn(statement, "{") + 1U;
    BK_ASSERT(starts(statement, "typedef struct "));
    BK_ASSERT(bytes < strlen(statement));
    for (uint32_t index = 0; index < now->count; index += 1) {
        if (strncmp(now->statements[index], statement, bytes) == 0) return now->statements[index];
    }
    return NULL;
}

// The bytes of a field up to its name: what says how it is in memory.
static size_t type_bytes(const char *field, size_t bytes) {
    size_t at = bytes;
    BK_ASSERT(field[bytes] == ';');
    while (at > 0 && field[at - 1U] != ' ' && field[at - 1U] != '*') at -= 1;
    BK_ASSERT(at > 0);
    return at;
}

static bool field_is_kept(const char *old, const char *now) {
    const size_t old_bytes = strcspn(old, ";");
    const size_t now_bytes = strcspn(now, ";");
    BK_ASSERT(old[old_bytes] == ';');
    if (now[now_bytes] != ';') return false;
    if (old_bytes == now_bytes && strncmp(old, now, old_bytes) == 0) return true;
    // Its place was kept for something that did not have a name yet.
    const size_t type = type_bytes(old, old_bytes);
    if (strncmp(old + type, "reserved;", strlen("reserved;")) != 0) return false;
    const size_t bytes = type_bytes(now, now_bytes);
    const bool is_list = memchr(now, '[', now_bytes) != NULL;
    return !is_list && type == bytes && strncmp(old, now, type) == 0;
}

// What goes after the first `mark`, without the space that nearly always is there.
static const char *after(const char *text, char mark) {
    const char *at = strchr(text, mark);
    BK_ASSERT(at != NULL);
    at += 1;
    return *at == ' ' ? at + 1 : at;
}

static bool struct_is_kept(const char *old, const char *now) {
    old = after(old, '{');
    now = after(now, '{');
    const bool may_grow = starts(old, "uint32_t size;");
    while (*old != '}') {
        if (*now == '}' || !field_is_kept(old, now)) return false;
        old = after(old, ';');
        now = after(now, ';');
    }
    BK_ASSERT(*old == '}');
    return *now == '}' || may_grow;
}

uint32_t promise_broken(const char *old, const char *now) {
    BK_ASSERT(old != NULL);
    BK_ASSERT(now != NULL);
    header_read(&headers[0], old);
    header_read(&headers[1], now);
    uint32_t broken = headers[0].refused + headers[1].refused;
    for (uint32_t index = 0; index < headers[0].count; index += 1) {
        const char *statement = headers[0].statements[index];
        if (starts(statement, "#define BLK_VERSION_")) continue;
        const bool is_struct = starts(statement, "typedef struct ") &&
                               strchr(statement, '{') != NULL;
        const char *found = is_struct ? find_struct(&headers[1], statement)
                                      : find_same(&headers[1], statement);
        if (found != NULL && (!is_struct || struct_is_kept(statement, found))) continue;
        (void)fprintf(stderr, "promised, and not there any more: %s\n", statement);
        broken += 1;
    }
    return broken;
}
