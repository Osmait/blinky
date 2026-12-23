// The cases of `renameSymbolProcessor.test.ts` of Monaco, and what they leave out.
#include "features/rename_guess.h"

#include "base/arena.h"
#include "edit/editor.h"
#include "edit/snippet_world.h"
#include "edit/tokens.h"
#include "features/suggestions.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (1U << 22U)
#define TOKENS_MAX 32U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

static bk_rename_guess guess_open(void) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    return bk_rename_guess_create(&arena);
}

static bool is_name_letter(char letter) {
    return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || letter == '_' ||
           (letter >= '0' && letter <= '9');
}

// Each name of a line is a token, and so is what is between two of them.
static void tokens_of(snippet_world *world, const char *text, bk_token *tokens, uint32_t *first) {
    uint32_t count = 0;
    uint32_t lines = 0;
    uint32_t line_start = 0;
    first[0] = 0;
    for (uint32_t at = 0; at == 0 || text[at - 1U] != '\0'; at += 1) {
        const bool is_start = at == line_start;
        const bool is_other = !is_start &&
                              is_name_letter(text[at]) != is_name_letter(text[at - 1U]);
        const bool is_end = text[at] == '\n' || text[at] == '\0';
        if (is_start || (is_other && !is_end)) {
            TEST_CHECK(count < TOKENS_MAX);
            tokens[count] = (bk_token){.start = at - line_start, .language = BK_INDEX_NONE};
            count += 1U;
        }
        if (!is_end) continue;
        lines += 1U;
        first[lines] = count;
        line_start = at + 1U;
    }
    world->editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = world->document->version,
        .tokens = tokens,
        .line_first = first,
        .lines_count = lines};
}

static bool run(
    bk_rename_guess *self, snippet_world *world, uint32_t start, uint32_t end, const char *with) {
    const bk_suggestion_edit edit = {.start = {start},
        .end = {end},
        .text = {.text = (const uint8_t *)with, .size = (uint32_t)strlen(with)}};
    return bk_rename_guess_run(self, &world->editor, &edit);
}

static bool is_text(bk_name name, const char *text) {
    return name.size == strlen(text) && memcmp(name.text, text, name.size) == 0;
}

typedef struct rename_case {
    const char *text;
    uint32_t start;
    uint32_t end;
    const char *with;
    const char *name_old; // NULL if it is no rename.
    const char *name_new;
    uint32_t place;
} rename_case;

static void cases_of_monaco(void) {
    static const rename_case list[] = {
        {"const foo = 1;", 6, 9, "bar", "foo", "bar", 6},
        {"const fooABC = 1;", 6, 9, "bazz", "fooABC", "bazzABC", 6},
        {"const fooABC = 1;", 0, 17, "const bazzABC = 1;", "fooABC", "bazzABC", 6},
        {"foo", 3, 3, ".map(x => x);", NULL, NULL, 0},
        {"foo", 0, 3, "foo.map(x => x);", NULL, NULL, 0},
        {"foo", 3, 3, ".map(x=>x);", NULL, NULL, 0},
        {"foo", 0, 3, ".map(x=>x);", NULL, NULL, 0},
        {"const ABCfoo = 1;", 9, 12, "bazz", "ABCfoo", "ABCbazz", 6},
        {"const ABCfoo = 1;", 0, 17, "const ABCbazz = 1;", "ABCfoo", "ABCbazz", 6},
        {"const abcfooxyz = 1;", 0, 20, "const ABCfooXYZ = 1;", "abcfooxyz", "ABCfooXYZ", 6},
        {"const abcfooxyz = 1;", 6, 15, "ABCfooXYZ", "abcfooxyz", "ABCfooXYZ", 6},
        {"const foo bar = 1;", 6, 13, "faz baz", NULL, NULL, 0},
        {"const foo bar = 1;", 0, 17, "const faz baz = 1", NULL, NULL, 0},
        {"const w = 1;", 7, 7, "idth", "w", "width", 6},
    };
    bk_rename_guess self = guess_open();
    for (uint32_t index = 0; index < sizeof(list) / sizeof(list[0]); index += 1) {
        const rename_case *one = &list[index];
        snippet_world world;
        bk_token tokens[TOKENS_MAX];
        uint32_t first[4];
        snippet_world_open(&world, one->text);
        tokens_of(&world, one->text, tokens, first);
        if (strstr(one->text, "foo bar") != NULL) {
            // The tests of Monaco say that both names are one token.
            tokens[2].start = 6;
            tokens[3].start = 13;
            first[1] = 4;
        }
        const bool is_rename = run(&self, &world, one->start, one->end, one->with);
        TEST_CHECK(is_rename == (one->name_old != NULL));
        if (is_rename) {
            TEST_CHECK(is_text(self.name_old, one->name_old));
            TEST_CHECK(is_text(self.name_new, one->name_new));
            TEST_CHECK(self.place.at == one->place);
            TEST_CHECK(self.parts_count == 1 && self.parts[0].is_name);
            const bk_suggestion_edit *edit = &self.parts[0].edit;
            TEST_CHECK(edit->start.at == one->place);
            TEST_CHECK(edit->end.at == one->place + (uint32_t)strlen(one->name_old));
            TEST_CHECK(is_text(edit->text, one->name_new));
        }
        snippet_world_close(&world);
    }
}

// The same name in two places, and something else after them.
static void several_changes(void) {
    static const char text[] = "let w = 1;\nf(w, 20);";
    bk_rename_guess self = guess_open();
    snippet_world world;
    bk_token tokens[TOKENS_MAX];
    uint32_t first[4];
    snippet_world_open(&world, text);
    tokens_of(&world, text, tokens, first);
    TEST_CHECK(run(&self, &world, 0, 20, "let size = 1;\nf(size, 20, 3);"));
    TEST_CHECK(is_text(self.name_old, "w") && is_text(self.name_new, "size"));
    TEST_CHECK(self.place.at == 4);
    TEST_CHECK(self.parts_count == 3);
    TEST_CHECK(self.parts[0].is_name && self.parts[1].is_name && !self.parts[2].is_name);
    TEST_CHECK(self.parts[1].edit.start.at == 13 && self.parts[1].edit.end.at == 14);
    TEST_CHECK(is_text(self.parts[2].edit.text, ", 3"));
    // The second one gets another name, so it is something else.
    TEST_CHECK(run(&self, &world, 0, 20, "let size = 1;\nf(count, 20);"));
    TEST_CHECK(is_text(self.name_new, "size"));
    TEST_CHECK(self.parts[0].is_name);
    for (uint32_t index = 1; index < self.parts_count; index += 1) {
        TEST_CHECK(!self.parts[index].is_name);
    }
    snippet_world_close(&world);
}

static void what_is_no_name(void) {
    static const char text[] = "a foo b";
    bk_rename_guess self = guess_open();
    snippet_world world;
    bk_token tokens[TOKENS_MAX];
    uint32_t first[4];
    snippet_world_open(&world, text);
    tokens_of(&world, text, tokens, first);
    TEST_CHECK(run(&self, &world, 2, 5, "bar"));
    // In a comment.
    tokens[2].kind = BK_CODE_COMMENT;
    TEST_CHECK(!run(&self, &world, 2, 5, "bar"));
    // Without colours all of the line is one token.
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_NONE};
    TEST_CHECK(!run(&self, &world, 2, 5, "bar"));
    // Nothing changes.
    TEST_CHECK(!run(&self, &world, 2, 5, "foo"));
    TEST_CHECK(self.parts_count == 0);
    snippet_world_close(&world);
}

static void lines_too_long(void) {
    static char text[BK_RENAME_GUESS_BYTES_MAX + 2U];
    bk_rename_guess self = guess_open();
    snippet_world world;
    memset(text, 'a', BK_RENAME_GUESS_BYTES_MAX + 1U);
    snippet_world_open(&world, text);
    TEST_CHECK(!run(&self, &world, 0, 1, "b"));
    TEST_CHECK(self.parts_count == 0);
    snippet_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(cases_of_monaco),
        TEST_CASE(several_changes),
        TEST_CASE(what_is_no_name),
        TEST_CASE(lines_too_long),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
