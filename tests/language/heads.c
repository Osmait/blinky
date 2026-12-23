#include "language/heads.h"

#include "blinky.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky_grammars.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX (1U << 17U)
#define WORDS_INDEX 2U // In the list of languages.

static uint8_t text_now[TEXT_BYTES_MAX];
static app_memory languages_memory;
static bk_languages *languages;

const bk_languages *heads_languages(void) {
    if (languages != NULL) return languages;
    const blk_grammar *const grammars[] = {
        blk_grammar_csharp(), blk_grammar_python(), blk_grammar_plaintext()};
    const blk_allocator allocator = app_allocator(&languages_memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 3, &languages) == BK_OK);
    return languages;
}

bk_indents_rules heads_rules(uint32_t language, uint32_t tab_size) {
    if (language == HEADS_PLAIN) {
        return (bk_indents_rules){.language = BK_INDEX_NONE, .tab_size = tab_size};
    }
    TEST_CHECK(language <= HEADS_WORDS);
    return (bk_indents_rules){.languages = heads_languages(),
        .language = language == HEADS_WORDS ? WORDS_INDEX : language,
        .tab_size = tab_size};
}

const uint8_t *heads_text(const bk_document *document, uint32_t *size) {
    const bk_reader reader = bk_document_reader(document);
    TEST_CHECK(bk_reader_end(&reader).of[BK_SUM_BYTES] <= sizeof(text_now));
    *size = (uint32_t)bk_reader_copy(&reader, (bk_byte){0}, text_now, sizeof(text_now));
    return text_now;
}

static bool starts_with(const uint8_t *text, uint32_t size, const char *word) {
    const uint32_t length = (uint32_t)strlen(word);
    if (size < length || memcmp(text, word, length) != 0) return false;
    if (size == length) return true;
    const uint8_t next = text[length];
    const uint8_t low = next | 0x20U;
    return !((low >= 'a' && low <= 'z') || (next >= '0' && next <= '9') || next == '_');
}

// `computeIndentLevel`, and the marks of `csharp`: `^\s*#region\b` and `^\s*#endregion\b`.
static bk_head head_slowly(const bk_indents_rules *rules, const uint8_t *text, uint32_t size) {
    uint32_t depth = 0;
    uint32_t at = 0;
    while (at < size && (text[at] == ' ' || text[at] == '\t')) {
        depth += 1;
        while (text[at] == '\t' && depth % rules->tab_size != 0) depth += 1;
        at += 1;
    }
    if (at == size) return (bk_head){.kind = BK_HEAD_BLANK};
    bk_head head = {.kind = BK_HEAD_TEXT, .depth = depth};
    const bool has_marks = rules->languages != NULL && rules->language != WORDS_INDEX;
    if (has_marks && starts_with(&text[at], size - at, "#region")) {
        head.kind = BK_HEAD_OPENS;
    }
    if (has_marks && starts_with(&text[at], size - at, "#endregion")) {
        head.kind = BK_HEAD_CLOSES;
    }
    return head;
}

uint32_t heads_read(
    const bk_document *document, const bk_indents_rules *rules, bk_head *heads, uint32_t max) {
    uint32_t size = 0;
    const uint8_t *text = heads_text(document, &size);
    uint32_t lines = 0;
    uint32_t start = 0;
    for (uint32_t at = 0; at <= size; at += 1) {
        if (at < size && text[at] != '\n') continue;
        TEST_CHECK(lines < max);
        heads[lines] = head_slowly(rules, &text[start], at - start);
        lines += 1;
        start = at + 1U;
    }
    const bk_reader reader = bk_document_reader(document);
    TEST_CHECK(lines == bk_line_count(&reader));
    return lines;
}
