#include "api/lexer_app.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint64_t app_version(const lexer_app *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

static bool app_is_word(uint8_t letter) {
    return letter == '_' || (letter >= '0' && letter <= '9') ||
           ((letter | 32U) >= 'a' && (letter | 32U) <= 'z');
}

// What the name of a type of Monarch is for: the first of some words that is whole in it.
static uint32_t app_kind(const lexer_app *self, uint32_t type) {
    static const struct {
        const char *word;
        uint32_t kind;
    } known[] = {{"comment", BLK_CODE_COMMENT}, {"string", BLK_CODE_STRING},
        {"regex", BLK_CODE_REGEX}, {"regexp", BLK_CODE_REGEX}};
    const uint8_t *name = NULL;
    uint64_t bytes = 0;
    TEST_CHECK(blk_lexer_type(self->lexer, type, &name, &bytes) == BLK_OK);
    for (uint64_t start = 0; start < bytes;) {
        uint64_t end = start;
        while (end < bytes && app_is_word(name[end])) end += 1;
        for (uint32_t index = 0; index < 4U; index += 1) {
            const size_t size = strlen(known[index].word);
            if (size != end - start) continue;
            if (memcmp(&name[start], known[index].word, size) == 0) return known[index].kind;
        }
        start = end + 1U;
    }
    return BLK_CODE_PLAIN;
}

// The tokens of a line, from the state before it: one at least. Gives how many there are.
static uint32_t app_line(lexer_app *self, const uint8_t *text, uint32_t bytes, uint32_t *state,
    blk_code_token *tokens, uint32_t tokens_max) {
    static blk_token raw[LEXER_APP_TEXT_MAX];
    blk_line_colours line = {.size = sizeof(line),
        .state = *state,
        .text = text,
        .text_bytes = bytes,
        .tokens = raw,
        .tokens_max = LEXER_APP_TEXT_MAX};
    TEST_CHECK(blk_lexer_line(self->lexer, &line) == BLK_OK);
    *state = line.state;
    TEST_CHECK(tokens_max > 0 && line.tokens_count <= tokens_max);
    tokens[0] = (blk_code_token){.language = BLK_LANGUAGE_OF_TEXT, .has_brackets = 1};
    for (uint32_t index = 0; index < line.tokens_count; index += 1) {
        const bool is_known = raw[index].language < BLK_LANGUAGE_UNKNOWN;
        tokens[index] = (blk_code_token){.start = index == 0 ? 0 : raw[index].start,
            .language = is_known ? raw[index].language : BLK_LANGUAGE_OF_TEXT,
            .kind = app_kind(self, raw[index].type),
            .has_brackets = 1};
    }
    return line.tokens_count > 0 ? line.tokens_count : 1U;
}

// Reads the text and colours all of it.
static void app_colour(lexer_app *self) {
    uint64_t bytes = 0;
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, self->text, LEXER_APP_TEXT_MAX,
                   &bytes) == BLK_OK);
    TEST_CHECK(bytes == blk_text_end(blk_document_text(self->document)).byte);
    self->text_bytes = (uint32_t)bytes;
    blk_lexer_clear(self->lexer);
    uint32_t state = 0;
    TEST_CHECK(blk_lexer_start(self->lexer, self->language, &state) == BLK_OK);
    lexer_app_lines *all = &self->all;
    uint32_t start = 0;
    uint32_t count = 0;
    all->lines_count = 0;
    while (start <= self->text_bytes) {
        uint32_t end = start;
        while (end < self->text_bytes && self->text[end] != '\n') end += 1;
        self->line_start[all->lines_count] = start;
        self->states[all->lines_count] = state;
        all->line_first[all->lines_count] = count;
        count += app_line(self, &self->text[start], end - start, &state, &all->tokens[count],
            LEXER_APP_TEXT_MAX - count);
        all->lines_count += 1;
        start = end + 1U;
    }
    all->line_first[all->lines_count] = count;
    self->line_start[all->lines_count] = self->text_bytes + 1U;
}

// Whether two lines have the same tokens.
static bool app_line_is_same(
    const lexer_app_lines *a, uint32_t line_a, const lexer_app_lines *b, uint32_t line_b) {
    const uint32_t count = a->line_first[line_a + 1U] - a->line_first[line_a];
    if (count != b->line_first[line_b + 1U] - b->line_first[line_b]) return false;
    return memcmp(&a->tokens[a->line_first[line_a]], &b->tokens[b->line_first[line_b]],
               sizeof(blk_code_token) * count) == 0;
}

#define CHANGES_MAX 256U

// The line that `line` was in the text that the brackets have, or UINT32_MAX if an edit touched it.
// Several edits move the lines by different numbers, so it goes back over them one by one.
static uint32_t app_line_before(const blk_change *changes, uint32_t count, uint32_t line) {
    uint64_t at = line;
    for (uint32_t index = count; index > 0; index -= 1) {
        const blk_change *change = &changes[index - 1U];
        if (at < change->start.line) continue;
        if (at <= change->end_new.line) return UINT32_MAX;
        at = at - change->end_new.line + change->end_old.line;
    }
    TEST_CHECK(at < UINT32_MAX);
    return (uint32_t)at;
}

// The lines from `*start` to before `*end` have all the ones with other tokens than before.
static void app_other_lines(const lexer_app *self, uint32_t *start, uint32_t *end) {
    static blk_change changes[CHANGES_MAX];
    const lexer_app_lines *given = &self->given;
    const lexer_app_lines *before = &self->before;
    *start = 0;
    *end = given->lines_count;
    uint32_t count = 0;
    if (self->version != self->before_version) {
        if (blk_document_changes_since(self->document) != self->before_version) return;
        count = blk_document_changes(self->document, changes, CHANGES_MAX);
        if (count > CHANGES_MAX) return;
    }
    *start = given->lines_count;
    *end = 0;
    for (uint32_t line = 0; line < given->lines_count; line += 1) {
        const uint32_t was = app_line_before(changes, count, line);
        if (was < before->lines_count && app_line_is_same(given, line, before, was)) continue;
        if (*start > line) *start = line;
        *end = line + 1U;
    }
    if (*end == 0) *start = 0;
}

// The lines with tokens go to both, and the brackets hear which ones are not as they were.
static void app_give(lexer_app *self) {
    lexer_app_lines *given = &self->given;
    uint32_t count = 0;
    for (uint32_t line = 0; line < self->all.lines_count; line += 1) {
        given->line_first[line] = count;
        if (!self->is_shown[line]) continue;
        const uint32_t first = self->all.line_first[line];
        const uint32_t more = self->all.line_first[line + 1U] - first;
        memcpy(&given->tokens[count], &self->all.tokens[first], sizeof(blk_code_token) * more);
        count += more;
    }
    given->lines_count = self->all.lines_count;
    given->line_first[given->lines_count] = count;
    const blk_code_tokens tokens = {.size = sizeof(tokens),
        .lines_count = given->lines_count,
        .version = self->version,
        .tokens = given->tokens,
        .line_first = given->line_first,
        .inserted = self->inserted,
        .tokens_count = count,
        .inserted_count = self->inserted_count};
    TEST_CHECK(blk_editor_tokens_set(self->editor, &tokens) == BLK_OK);
    if (self->brackets == NULL) return;
    uint32_t start = 0;
    uint32_t end = 0;
    app_other_lines(self, &start, &end);
    TEST_CHECK(blk_document_brackets_tokens_set(self->brackets, &tokens, start, end) == BLK_OK);
    self->before = *given;
    self->before_version = self->version;
}

void lexer_app_follow(lexer_app *self) {
    const uint64_t version = app_version(self);
    if (self->has_version && version == self->version) return;
    self->version = version;
    self->has_version = true;
    self->inserted_count = 0;
    app_colour(self);
    for (uint32_t line = 0; line < self->all.lines_count; line += 1) {
        self->is_shown[line] = !self->is_lazy;
    }
    app_give(self);
}

void lexer_app_show_all(lexer_app *self) {
    lexer_app_follow(self);
    TEST_CHECK(self->all.lines_count > 0);
    for (uint32_t line = 0; line < self->all.lines_count; line += 1) self->is_shown[line] = true;
    app_give(self);
}

// As `getTokenTypeIfInsertingCharacter`: the line with the letter in it.
static uint32_t app_inserting(lexer_app *self, const blk_code_need *need) {
    static uint8_t line[LEXER_APP_TEXT_MAX + 8U];
    static blk_code_token tokens[LEXER_APP_TEXT_MAX];
    TEST_CHECK(need->letter < 0x80U); // The ones that the core asks for.
    const uint32_t start = self->line_start[need->line];
    const uint32_t bytes = self->line_start[need->line + 1U] - 1U - start;
    TEST_CHECK(need->column <= bytes);
    memcpy(line, &self->text[start], need->column);
    line[need->column] = (uint8_t)need->letter;
    memcpy(&line[need->column + 1U], &self->text[start + need->column], bytes - need->column);
    uint32_t state = self->states[need->line];
    const uint32_t count = app_line(self, line, bytes + 1U, &state, tokens, LEXER_APP_TEXT_MAX);
    uint32_t at = 0;
    while (at + 1U < count && tokens[at + 1U].start <= need->column) at += 1;
    return tokens[at].kind;
}

void lexer_app_answer(lexer_app *self) {
    // A sequence that is open changed the text.
    lexer_app_follow(self);
    blk_code_need need = {.size = sizeof(need)};
    TEST_CHECK(blk_editor_tokens_need(self->editor, &need) == BLK_OK);
    TEST_CHECK(need.line < self->all.lines_count);
    if (need.letter == 0) {
        // It does not ask twice.
        TEST_CHECK(!self->is_shown[need.line] || !self->is_lazy);
        self->is_shown[need.line] = true;
    } else {
        TEST_CHECK(self->inserted_count < LEXER_APP_INSERTED_MAX);
        self->inserted[self->inserted_count] = (blk_code_inserted){.line = need.line,
            .column = need.column,
            .letter = need.letter,
            .kind = app_inserting(self, &need)};
        self->inserted_count += 1;
    }
    app_give(self);
}

void lexer_app_open(lexer_app *self, const blk_allocator *allocator, const blk_languages *languages,
    uint32_t language) {
    TEST_CHECK(self->document != NULL);
    TEST_CHECK(self->editor != NULL);
    TEST_CHECK(blk_lexer_create(allocator, languages, &self->lexer) == BLK_OK);
    self->language = language;
    self->has_version = false;
    self->before.lines_count = 0;
    lexer_app_follow(self);
}

void lexer_app_close(lexer_app *self) {
    TEST_CHECK(blk_editor_tokens_set(self->editor, NULL) == BLK_OK);
    if (self->brackets != NULL) {
        TEST_CHECK(blk_document_brackets_tokens_set(self->brackets, NULL, 0, 0) == BLK_OK);
    }
    blk_lexer_destroy(self->lexer);
    self->lexer = NULL;
}
