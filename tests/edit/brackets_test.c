#include "edit/brackets.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/tokens.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 400U
#define TOKENS_MAX 400U
#define NONE UINT32_MAX

typedef struct world {
    app_memory memory;
    bk_languages *languages;
    void *place;
    uint64_t bytes;
    bk_brackets brackets;
} world;

static void world_open(world *self, uint32_t line_bytes_max, const char *language) {
    self->memory = (app_memory){.allocations = 0};
    const blk_grammar *grammars[] = {blk_grammar_plaintext(), blk_grammar_vb()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 2, &self->languages) == BK_OK);
    bk_arena arena = bk_arena_measure();
    (void)bk_brackets_create(&arena, line_bytes_max);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->brackets = bk_brackets_create(&arena, line_bytes_max);
    bk_arena_seal(&arena);
    const bk_name name = {.text = (const uint8_t *)language, .size = (uint32_t)strlen(language)};
    const uint32_t found = bk_languages_find(self->languages, name);
    TEST_CHECK(found != BK_INDEX_NONE);
    bk_brackets_language(&self->brackets, self->languages, found);
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    bk_languages_destroy(self->languages);
}

static uint32_t name_of(const world *self, const char *text) {
    const bk_name name = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    const uint32_t found = bk_names_find(&self->languages->names, name);
    TEST_CHECK(found != BK_NAME_NONE);
    return found;
}

static bk_name text_of(const world *self, uint32_t name) {
    return bk_names_at(&self->languages->names, name);
}

// `RichEditBrackets` has each text once, without looking at capitals.
static void texts_for_electric_letters(void) {
    world self;
    world_open(&self, 64, "vb");
    const bk_brackets *brackets = &self.brackets;
    TEST_CHECK(brackets->rich_count > 8);
    for (uint32_t one = 0; one < brackets->rich_count; one += 1) {
        for (uint32_t other = one + 1U; other < brackets->rich_count; other += 1) {
            TEST_CHECK(!bk_brackets_is_same_text(text_of(&self, brackets->rich[one].name),
                text_of(&self, brackets->rich[other].name)));
        }
    }
    world_close(&self);
}

// Every line is one plain token, as when the text has no colours.
static const bk_tokens tokens_none = {.source = BK_TOKENS_NONE};

static bool open_of(
    world *self, const char *chars, const char *close, uint64_t place, uint64_t *open) {
    bk_document *document = app_document(&self->memory, chars, TEXT_MAX);
    const bk_reader reader = bk_document_reader(document);
    bk_tokens_ask ask = {.tokens = &tokens_none, .document = document};
    const bool found = bk_brackets_open_of(
        &self->brackets, &reader, &ask, name_of(self, close), place, open);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return found;
}

// Words need a boundary on each side. Capitals do not matter, as `getToken` of Monaco reads the
// text in lower case.
static void brackets_of_words(void) {
    world self;
    world_open(&self, 64, "vb");
    uint64_t open = 0;
    TEST_CHECK(open_of(&self, "if a\n  if b\n  end if\nend if", "end if", 14, &open));
    TEST_CHECK(open == 7);
    TEST_CHECK(open_of(&self, "if a\n  if b\n  end if\nend if", "end if", 21, &open));
    TEST_CHECK(open == 0);
    TEST_CHECK(!open_of(&self, "gif\nend if", "end if", 4, &open));
    TEST_CHECK(open_of(&self, "If a\nEnd IF", "end if", 5, &open));
    TEST_CHECK(open == 0);
    TEST_CHECK(open_of(&self, "If a if\nend if", "end if", 8, &open));
    TEST_CHECK(open == 5);
    world_close(&self);
}

// The model: the whole text as a string, its brackets found one letter at a time, and the stack
// that pairs them.
typedef struct model_token {
    uint32_t start;
    uint32_t end; // Of its pair, for one that opens: `NONE` while it is open.
    char letter;
    bool is_close;
    bool is_kept; // An open one deeper than the stack has room for is text.
} model_token;

typedef struct model {
    model_token tokens[TOKENS_MAX];
    uint32_t count;
} model;

static char model_open_of(char close) {
    if (close == ')') return '(';
    if (close == ']') return '[';
    return close == '}' ? '{' : 0;
}

static uint32_t model_closed(const model *self, const uint32_t *stack, uint32_t depth, char close) {
    for (uint32_t index = depth; index > 0; index -= 1) {
        if (self->tokens[stack[index - 1U]].letter == model_open_of(close)) return index - 1U;
    }
    return NONE;
}

static void model_read(model *self, const char *chars, uint32_t line_bytes_max) {
    self->count = 0;
    const uint32_t size = (uint32_t)strlen(chars);
    uint32_t line_start = 0;
    for (uint32_t at = 0; at <= size; at += 1) {
        if (at < size && chars[at] != '\n') continue;
        if (at - line_start <= line_bytes_max) {
            for (uint32_t place = line_start; place < at; place += 1) {
                const char letter = chars[place];
                if (strchr("()[]{}", letter) == NULL) continue;
                self->tokens[self->count] = (model_token){.start = place,
                    .end = NONE,
                    .letter = letter,
                    .is_close = model_open_of(letter) != 0};
                self->count += 1;
            }
        }
        line_start = at + 1U;
    }
    uint32_t stack[TOKENS_MAX];
    uint32_t depth = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        model_token *token = &self->tokens[index];
        if (!token->is_close) {
            token->is_kept = depth < BK_BRACKETS_DEPTH_MAX;
            if (token->is_kept) stack[depth++] = index;
            continue;
        }
        const uint32_t closed = model_closed(self, stack, depth, token->letter);
        if (closed == NONE) continue;
        for (uint32_t above = closed + 1U; above < depth; above += 1) {
            self->tokens[stack[above]].end = token->start;
        }
        self->tokens[stack[closed]].end = token->start + 1U;
        depth = closed;
    }
}

static bool model_open_at(const model *self, char close, uint32_t place, uint64_t *open) {
    bool found = false;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_token *token = &self->tokens[index];
        if (token->is_close || !token->is_kept || token->start > place) continue;
        if (token->letter != model_open_of(close) || token->end < place) continue;
        if (!found || token->start > *open) *open = token->start;
        found = true;
    }
    return found;
}

static bool model_unmatched_after(const model *self, char open, uint32_t place) {
    uint32_t stack[TOKENS_MAX];
    uint32_t depth = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_token *token = &self->tokens[index];
        if (!token->is_close) {
            if (token->is_kept) stack[depth++] = index;
            continue;
        }
        const uint32_t closed = model_closed(self, stack, depth, token->letter);
        if (closed != NONE) {
            depth = closed;
        } else if (token->start >= place && model_open_of(token->letter) == open) {
            return true;
        }
    }
    return false;
}

static void model_compare(world *self, const char *chars, uint32_t line_bytes_max) {
    static model expected;
    model_read(&expected, chars, line_bytes_max);
    bk_document *document = app_document(&self->memory, chars, TEXT_MAX);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t size = (uint32_t)strlen(chars);
    bk_tokens_ask ask = {.tokens = &tokens_none, .document = document};
    static const char *const closes[] = {")", "]", "}"};
    static const char *const opens[] = {"(", "[", "{"};
    bk_brackets_last last[3] = {{.is_known = false}};
    for (uint32_t place = 0; place <= size; place += 1) {
        for (uint32_t kind = 0; kind < 3U; kind += 1) {
            uint64_t want = 0;
            uint64_t have = 0;
            const bool wants = model_open_at(&expected, closes[kind][0], place, &want);
            const uint32_t close = name_of(self, closes[kind]);
            TEST_CHECK(
                bk_brackets_open_of(&self->brackets, &reader, &ask, close, place, &have) == wants);
            if (wants) TEST_CHECK(have == want);
            const uint32_t open = name_of(self, opens[kind]);
            TEST_CHECK(bk_brackets_unmatched_after(&self->brackets, &reader, &ask, open, place,
                           &last[kind]) == model_unmatched_after(&expected, opens[kind][0], place));
        }
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Random texts of a few lines, some of them longer than the copy of a line.
static void brackets_as_the_model_has_them(void) {
    world self;
    world_open(&self, 12, "plaintext");
    static const char letters[] = "()[]{}x\n";
    test_random random = {.state = 11};
    char chars[64] = {0};
    for (uint32_t round = 0; round < 500U; round += 1) {
        const uint32_t size = test_random_next(&random) % (uint32_t)(sizeof(chars) - 1U);
        for (uint32_t at = 0; at < size; at += 1) {
            chars[at] = letters[test_random_next(&random) % (uint32_t)(sizeof(letters) - 1U)];
        }
        chars[size] = 0;
        model_compare(&self, chars, 12);
    }
    world_close(&self);
}

// Monaco has no tree of brackets for a text of more letters than the limit: nothing is unmatched.
static void a_huge_text_has_nothing_unmatched(void) {
    world self;
    world_open(&self, 128, "plaintext");
    const uint32_t size = BK_BRACKETS_UNITS_MAX;
    char *chars = malloc((size_t)size + 2U);
    TEST_CHECK(chars != NULL);
    for (uint32_t at = 0; at < size; at += 1) chars[at] = at % 100U == 99U ? '\n' : 'x';
    chars[0] = '}';
    chars[size] = '\0';
    for (uint32_t more = 0; more < 2U; more += 1) {
        bk_document *document = app_document(&self.memory, chars, (uint64_t)size + 1U);
        const bk_reader reader = bk_document_reader(document);
        bk_tokens_ask ask = {.tokens = &tokens_none, .document = document};
        const uint32_t open = name_of(&self, "{");
        TEST_CHECK(bk_brackets_unmatched_after(&self.brackets, &reader, &ask, open, 0,
                       &(bk_brackets_last){.is_known = false}) == (more == 0));
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
        chars[size] = 'x';
        chars[size + 1U] = '\0';
    }
    free(chars);
    world_close(&self);
}

// Deeper than the stack: an open bracket there is text, and its close closes one above.
static void deep_brackets_are_text(void) {
    world self;
    world_open(&self, TEXT_MAX, "plaintext");
    static char chars[TEXT_MAX];
    const uint32_t depth = BK_BRACKETS_DEPTH_MAX + 10U;
    for (uint32_t at = 0; at < depth; at += 1) {
        chars[at] = '(';
        chars[depth + 1U + at] = ')';
    }
    chars[depth] = 'x';
    chars[2U * depth + 1U] = 0;
    model_compare(&self, chars, TEXT_MAX);
    world_close(&self);
}

// Only plain tokens with `containsBalancedBrackets` have brackets, as the tokenizer of the bracket
// tree reads them, and a bracket is inside one token. Lines whose tokens are not ready stop the
// question, which says what it needs. A closing bracket after a place waits until every line is
// right, and does not ask.
static void brackets_only_in_plain_tokens(void) {
    world self;
    world_open(&self, 64, "plaintext");
    // `{` `"}"` `}`, then a line of a language whose tokens have no brackets.
    bk_document *document = app_document(&self.memory, "{ \"}\" }\n}", TEXT_MAX);
    const bk_reader reader = bk_document_reader(document);
    bk_token all[4] = {
        {.language = BK_INDEX_NONE, .has_brackets = true},
        {.start = 2, .language = BK_INDEX_NONE, .kind = BK_CODE_STRING, .has_brackets = true},
        {.start = 5, .language = BK_INDEX_NONE, .has_brackets = true},
        {.language = BK_INDEX_NONE, .has_brackets = false},
    };
    const uint32_t first[3] = {0, 3, 4};
    bk_tokens given = {.source = BK_TOKENS_GIVEN,
        .version = document->version,
        .tokens = all,
        .line_first = first,
        .lines_count = 2,
        .is_complete = true};
    bk_tokens_ask ask = {.tokens = &given, .document = document};
    const uint32_t open = name_of(&self, "{");
    const uint32_t close = name_of(&self, "}");
    // The `}` of the string is text: the one after it closes the first `{`.
    uint64_t opened = UINT64_MAX;
    TEST_CHECK(bk_brackets_open_of(&self.brackets, &reader, &ask, close, 6, &opened));
    TEST_CHECK(opened == 0);
    // The `}` of the last line is text too.
    TEST_CHECK(!bk_brackets_unmatched_after(
        &self.brackets, &reader, &ask, open, 0, &(bk_brackets_last){.is_known = false}));
    // With brackets, it closes nothing; until the tokens are complete, nothing is unmatched.
    all[3].has_brackets = true;
    TEST_CHECK(bk_brackets_unmatched_after(
        &self.brackets, &reader, &ask, open, 0, &(bk_brackets_last){.is_known = false}));
    given.is_complete = false;
    TEST_CHECK(!bk_brackets_unmatched_after(
        &self.brackets, &reader, &ask, open, 0, &(bk_brackets_last){.is_known = false}));
    TEST_CHECK(!ask.has_need);
    // Without the tokens of the last line, a pair stops there and says so.
    given.lines_count = 1;
    TEST_CHECK(!bk_brackets_open_of(&self.brackets, &reader, &ask, close, 8, &opened));
    TEST_CHECK(ask.has_need && ask.need.line == 1 && ask.need.letter == 0);
    // Without tokens, the same line is plain, and its `}` closes nothing.
    given.is_complete = true;
    ask = (bk_tokens_ask){.tokens = &given, .document = document, .is_without_tokens = true};
    TEST_CHECK(bk_brackets_unmatched_after(
        &self.brackets, &reader, &ask, open, 0, &(bk_brackets_last){.is_known = false}));
    TEST_CHECK(!ask.has_need);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    world_close(&self);
}

// Each token has the brackets of its own language, and one closes only what its language opened.
static void brackets_of_each_language(void) {
    world self;
    world_open(&self, 64, "plaintext");
    const uint32_t vb = bk_languages_find(
        self.languages, (bk_name){.text = (const uint8_t *)"vb", .size = 2});
    bk_document *document = app_document(&self.memory, "( if ( end if )", TEXT_MAX);
    const bk_reader reader = bk_document_reader(document);
    bk_token all[3] = {{.language = BK_INDEX_NONE, .has_brackets = true},
        {.start = 1, .language = vb, .has_brackets = true},
        {.start = 13, .language = BK_INDEX_NONE, .has_brackets = true}};
    const uint32_t first[2] = {0, 3};
    const bk_tokens given = {.source = BK_TOKENS_GIVEN,
        .version = document->version,
        .tokens = all,
        .line_first = first,
        .lines_count = 1,
        .is_complete = true};
    bk_tokens_ask ask = {.tokens = &given, .document = document};
    bk_brackets *brackets = &self.brackets;
    uint64_t open = 0;
    // `end if` is a bracket only where the language is Visual Basic.
    const uint32_t end_if = name_of(&self, "end if");
    TEST_CHECK(!bk_brackets_open_of(brackets, &reader, &ask, end_if, 0, &open));
    TEST_CHECK(bk_brackets_open_of(brackets, &reader, &ask, end_if, 7, &open));
    TEST_CHECK(open == 2);
    // The last `)` closes the first `(`, and not the one of the other language.
    const uint32_t close = name_of(&self, ")");
    TEST_CHECK(bk_brackets_open_of(brackets, &reader, &ask, close, 14, &open));
    TEST_CHECK(open == 0);
    TEST_CHECK(bk_brackets_open_of(brackets, &reader, &ask, close, 6, &open));
    TEST_CHECK(open == 5);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    world_close(&self);
}

// Only the lines up to the one of the place are read: the ones after it need no tokens. And if one
// of those is not ready there is no answer, though a bracket before it may be the one.
static void open_brackets_need_the_lines_before(void) {
    world self;
    world_open(&self, 64, "plaintext");
    bk_document *document = app_document(&self.memory, "{\n}\nx", TEXT_MAX);
    const bk_reader reader = bk_document_reader(document);
    const bk_token all[3] = {{.language = BK_INDEX_NONE, .has_brackets = true},
        {.language = BK_INDEX_NONE, .has_brackets = true}, {.language = BK_INDEX_NONE}};
    const uint32_t first[4] = {0, 1, 2, 3};
    bk_tokens given = {.source = BK_TOKENS_GIVEN,
        .version = document->version,
        .tokens = all,
        .line_first = first,
        .lines_count = 2};
    const uint32_t close = name_of(&self, "}");
    bk_tokens_ask ask = {.tokens = &given, .document = document};
    uint64_t open = UINT64_MAX;
    TEST_CHECK(bk_brackets_open_of(&self.brackets, &reader, &ask, close, 3, &open));
    TEST_CHECK(open == 0);
    TEST_CHECK(!ask.has_need);
    given.lines_count = 1;
    TEST_CHECK(!bk_brackets_open_of(&self.brackets, &reader, &ask, close, 3, &open));
    TEST_CHECK(ask.has_need && ask.need.line == 1);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(texts_for_electric_letters),
        TEST_CASE(brackets_of_words),
        TEST_CASE(brackets_as_the_model_has_them),
        TEST_CASE(a_huge_text_has_nothing_unmatched),
        TEST_CASE(deep_brackets_are_text),
        TEST_CASE(brackets_only_in_plain_tokens),
        TEST_CASE(brackets_of_each_language),
        TEST_CASE(open_brackets_need_the_lines_before),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
