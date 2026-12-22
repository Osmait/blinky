#include "corpus.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct corpus_kind {
    const char *name;
    const char *const *words;
    uint32_t words_count;
    uint32_t line_words_max; // Zero if there is only one line.
    const char *space;
    const char *line_break;
    bool is_indented;
} corpus_kind;

static const char *const words_code[] = {"static", "const", "uint32_t", "value", "=", "return",
    "if", "(index", "<", "count)", "{", "}", "self->items[index]", "+=", "1;", "//", "the",
    "/* note */", "\"text\"", "function_with_a_long_name(argument,"};
static const char *const words_cjk[] = {"\xE4\xBD\xA0\xE5\xA5\xBD", "\xE4\xB8\x96\xE7\x95\x8C",
    "\xE7\xBC\x96\xE8\xBE\x91\xE5\x99\xA8", "\xEF\xBC\x8C", "\xE3\x80\x82",
    "\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF", "editor",
    "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"};
static const char *const words_emoji[] = {"\xF0\x9F\x98\x80", "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD",
    "ok", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB", "\xE2\x9D\xA4\xEF\xB8\x8F", "ni\xC3\xB1o",
    "\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4", "text"};
static const char *const words_short[] = {"a", "{", "}", "x;", "end", "1,"};

#define WORDS(list) .words = (list), .words_count = sizeof(list) / sizeof((list)[0])

static const corpus_kind kinds[] = {
    {.name = "code", WORDS(words_code), 14, " ", "\n", true},
    {.name = "cjk", WORDS(words_cjk), 20, "", "\n", false},
    {.name = "emoji", WORDS(words_emoji), 14, " ", "\n", false},
    {.name = "crlf", WORDS(words_code), 14, " ", "\r\n", true},
    {.name = "huge_line", WORDS(words_code), 0, " ", "", false},
    {.name = "short_lines", WORDS(words_short), 2, " ", "\n", false},
};

static const corpus_kind *kind_find(const char *name) {
    for (uint32_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index += 1) {
        if (strcmp(kinds[index].name, name) == 0) return &kinds[index];
    }
    test_fail("a kind of text", name, 0);
}

static bool corpus_add(corpus *self, uint32_t size_bytes_max, const char *text) {
    const uint32_t size_bytes = (uint32_t)strlen(text);
    if (size_bytes > size_bytes_max - self->size_bytes) return false;
    memcpy(self->text + self->size_bytes, text, size_bytes);
    self->size_bytes += size_bytes;
    return true;
}

corpus corpus_create(const char *kind, uint32_t size_bytes) {
    const corpus_kind *chosen = kind_find(kind);
    test_random random = {.state = 1};
    corpus self = {.text = malloc(size_bytes), .size_bytes = 0};
    TEST_CHECK(self.text != NULL);
    uint32_t words_left = 0;
    bool has_room = true;
    while (has_room) {
        const char *word = chosen->words[test_random_next(&random) % chosen->words_count];
        has_room = corpus_add(&self, size_bytes, word);
        if (has_room) has_room = corpus_add(&self, size_bytes, chosen->space);
        if (!has_room || chosen->line_words_max == 0) continue;
        if (words_left > 0) {
            words_left -= 1;
            continue;
        }
        words_left = test_random_next(&random) % chosen->line_words_max;
        has_room = corpus_add(&self, size_bytes, chosen->line_break);
        const uint32_t indent = chosen->is_indented ? test_random_next(&random) % 4U : 0;
        for (uint32_t level = 0; level < indent && has_room; level += 1) {
            has_room = corpus_add(&self, size_bytes, "    ");
        }
    }
    // To the exact size, so that kinds are compared with each other.
    memset(self.text + self.size_bytes, ' ', size_bytes - self.size_bytes);
    self.size_bytes = size_bytes;
    return self;
}

corpus corpus_read(const char *path, uint32_t size_bytes) {
    TEST_CHECK(size_bytes > 0);
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    corpus self = {.text = malloc(size_bytes), .size_bytes = size_bytes};
    TEST_CHECK(self.text != NULL);
    TEST_CHECK(fread(self.text, 1, size_bytes, file) == size_bytes);
    TEST_CHECK(fclose(file) == 0);
    // Back to the start of the last letter, which may be cut.
    self.size_bytes -= 1;
    // The analyzer does not see that the size is also the one that was allocated.
    // NOLINTNEXTLINE(clang-analyzer-security.ArrayBound)
    while (self.size_bytes > 0 && (self.text[self.size_bytes] & 0xC0U) == 0x80U) {
        self.size_bytes -= 1;
    }
    return self;
}

uint32_t corpus_place(const corpus *self, uint32_t byte) {
    uint32_t place = byte;
    while (place > 0 && (self->text[place] & 0xC0U) == 0x80U) place -= 1;
    return place;
}

void corpus_destroy(corpus *self) {
    free(self->text);
    *self = (corpus){.text = NULL};
}
