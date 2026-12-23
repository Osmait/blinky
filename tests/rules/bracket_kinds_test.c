#include "rules/bracket_kinds.h"

#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_name text(const char *chars) {
    return (bk_name){.text = (const uint8_t *)chars, .size = (uint32_t)strlen(chars)};
}

static bk_languages *languages_open(app_memory *memory) {
    const blk_grammar *grammars[] = {
        blk_grammar_plaintext(), blk_grammar_vb(), blk_grammar_html(), blk_grammar_abap()};
    const blk_allocator allocator = app_allocator(memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, grammars, 4, &languages) == BK_OK);
    return languages;
}

static uint32_t kind_of(const bk_languages *languages, uint32_t language, const char *chars) {
    const uint32_t name = bk_names_find(&languages->names, text(chars));
    TEST_CHECK(name != BK_NAME_NONE);
    return bk_bracket_kind_of(languages, language, name);
}

// `toLowerCase` of the ASCII letters, and nothing else.
static void texts_are_the_same_without_capitals(void) {
    TEST_CHECK(bk_brackets_is_same_text(text("End If"), text("end if")));
    TEST_CHECK(bk_brackets_is_same_text(text(""), text("")));
    TEST_CHECK(!bk_brackets_is_same_text(text("end"), text("end if")));
    TEST_CHECK(!bk_brackets_is_same_text(text("\xc3\x89"), text("\xc3\xa9")));
    TEST_CHECK(!bk_brackets_is_same_text(text("["), text("{")));
}

// They go from the greatest to the smallest, as the pattern of Monaco has them.
static void kinds_are_in_order(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    uint32_t next = 1;
    for (uint32_t language = 0; language < languages->count; language += 1) {
        const bk_bracket_list *list = &languages->bracket_kinds.lists[language];
        TEST_CHECK(list->first == next);
        next += list->count;
        for (uint32_t kind = list->first; kind < next; kind += 1) {
            const bk_bracket_kind *own = bk_bracket_kind_at(languages, kind);
            TEST_CHECK(own->language == language);
            TEST_CHECK(own->index == kind - list->first);
            TEST_CHECK(own->same == kind);
            const bk_name name = bk_names_at(&languages->names, own->name);
            TEST_CHECK(own->size == name.size);
            if (kind == list->first) continue;
            const bk_name before = bk_names_at(
                &languages->names, bk_bracket_kind_at(languages, kind - 1U)->name);
            const uint32_t size = before.size < name.size ? before.size : name.size;
            const int order = memcmp(before.text, name.text, size);
            TEST_CHECK(order > 0 || (order == 0 && before.size > name.size));
        }
    }
    TEST_CHECK(next == languages->bracket_kinds.count);
    TEST_CHECK(languages->bracket_kinds.lists[1].count > 8);
    bk_languages_destroy(languages);
}

// Who closes what, and with which colour: `<` has none unless the language says so.
static void kinds_close_others(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    const bk_bracket_kind *open = bk_bracket_kind_at(languages, kind_of(languages, 2, "{"));
    const bk_bracket_kind *close = bk_bracket_kind_at(languages, kind_of(languages, 2, "}"));
    TEST_CHECK(!open->is_close && close->is_close && !open->is_doubtful);
    TEST_CHECK(bk_bracket_closes(close, open));
    TEST_CHECK(bk_bracket_closes_coloured(close, open));
    const bk_bracket_kind *less = bk_bracket_kind_at(languages, kind_of(languages, 2, "<"));
    const bk_bracket_kind *more = bk_bracket_kind_at(languages, kind_of(languages, 2, ">"));
    TEST_CHECK(less->is_doubtful && !bk_bracket_closes(close, less));
    TEST_CHECK(bk_bracket_closes(more, less) && !bk_bracket_closes_coloured(more, less));
    // The same text of another language is another bracket.
    const bk_bracket_kind *other = bk_bracket_kind_at(languages, kind_of(languages, 0, "{"));
    TEST_CHECK(other != open && !bk_bracket_closes(close, other));
    TEST_CHECK(!bk_bracket_closes_coloured(close, other));
    TEST_CHECK(kind_of(languages, 0, "end if") == BK_BRACKET_NONE);
    bk_languages_destroy(languages);
}

typedef struct found {
    uint32_t start;
    const char *text;
} found;

static void find_all(
    const bk_languages *languages, const char *line, const found *all, uint32_t count) {
    bk_bracket_part part = {.line = (const uint8_t *)line, .end = (uint32_t)strlen(line)};
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t start = 0;
        const uint32_t kind = bk_bracket_next(languages, 1, &part, &start);
        TEST_CHECK(kind != BK_BRACKET_NONE && kind == kind_of(languages, 1, all[index].text));
        TEST_CHECK(start == all[index].start);
        TEST_CHECK(part.from == start + strlen(all[index].text));
    }
    uint32_t start = 0;
    TEST_CHECK(bk_bracket_next(languages, 1, &part, &start) == BK_BRACKET_NONE);
    TEST_CHECK(part.from == part.end);
}

// Words need a boundary on the sides where they have a letter, and capitals do not matter. The
// longest text wins.
static void brackets_in_a_line(void) {
    app_memory memory = {.allocations = 0};
    bk_languages *languages = languages_open(&memory);
    find_all(languages, "if (a) End If",
        (const found[]){{0, "if"}, {3, "("}, {5, ")"}, {7, "end if"}}, 4);
    find_all(languages, "gif ifs _if if_ (if", (const found[]){{16, "("}, {17, "if"}}, 2);
    find_all(languages, "end iff\xc3\xa9if\xc3\xa9", (const found[]){{9, "if"}}, 1);
    find_all(languages, "", NULL, 0);
    find_all(languages, "x y z", NULL, 0);
    bk_languages_destroy(languages);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(texts_are_the_same_without_capitals),
        TEST_CASE(kinds_are_in_order),
        TEST_CASE(kinds_close_others),
        TEST_CASE(brackets_in_a_line),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
