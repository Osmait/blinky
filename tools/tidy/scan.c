#include "scan.h"

#include "base/assert.h"
#include "tidy.h"

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef enum scan_state {
    SCAN_CODE,
    SCAN_COMMENT_LINE,
    SCAN_COMMENT_BLOCK,
    SCAN_STRING,
    SCAN_LETTER,
} scan_state;

static scan_state scan_enter(const char *at) {
    if (at[0] == '/' && at[1] == '/') return SCAN_COMMENT_LINE;
    if (at[0] == '/' && at[1] == '*') return SCAN_COMMENT_BLOCK;
    if (at[0] == '"') return SCAN_STRING;
    if (at[0] == '\'') return SCAN_LETTER;
    return SCAN_CODE;
}

static bool scan_leaves(scan_state state, const char *start, const char *at) {
    if (state == SCAN_COMMENT_LINE) return at[0] == '\n';
    if (state == SCAN_COMMENT_BLOCK) return at >= start + 3 && at[-1] == '*' && at[0] == '/';
    if (state == SCAN_STRING) return at > start && at[0] == '"';
    if (state == SCAN_LETTER) return at > start && at[0] == '\'';
    return false;
}

void scan_code_only(const char *text, char *code) {
    const size_t length = strlen(text);
    BLK_ASSERT(length < TIDY_TEXT_SIZE_BYTES_MAX);
    BLK_ASSERT(code != NULL);

    scan_state state = SCAN_CODE;
    const char *start = text;
    for (size_t index = 0; index < length; index += 1) {
        const char *at = &text[index];
        if (state == SCAN_CODE) {
            state = scan_enter(at);
            start = at;
            code[index] = state == SCAN_CODE ? *at : ' ';
            continue;
        }
        code[index] = *at == '\n' ? '\n' : ' ';
        const bool literal = state == SCAN_STRING || state == SCAN_LETTER;
        if (literal && at > start && *at == '\\' && index + 1 < length) {
            index += 1;
            code[index] = text[index] == '\n' ? '\n' : ' ';
            continue;
        }
        if (scan_leaves(state, start, at)) state = SCAN_CODE;
    }
    code[length] = '\0';
}

static bool scan_is_name(char letter) {
    return isalnum((unsigned char)letter) != 0 || letter == '_';
}

const char *scan_word(const char *text, const char *word) {
    const size_t length = strlen(word);
    BLK_ASSERT(length > 0);
    for (const char *at = strstr(text, word); at != NULL; at = strstr(at + 1, word)) {
        const bool starts = at == text || !scan_is_name(at[-1]);
        if (starts && !scan_is_name(at[length])) return at;
    }
    return NULL;
}

bool scan_starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

bool scan_ends_with(const char *text, const char *suffix) {
    const size_t text_length = strlen(text);
    const size_t suffix_length = strlen(suffix);
    if (suffix_length > text_length) return false;
    return strcmp(text + (text_length - suffix_length), suffix) == 0;
}

size_t scan_line_length(const char *line) {
    return strcspn(line, "\n");
}

const char *scan_line_next(const char *line) {
    const char *end = strchr(line, '\n');
    return end == NULL || end[1] == '\0' ? NULL : end + 1;
}
