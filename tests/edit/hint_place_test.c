#include "edit/hint_place.h"

#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_world.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void place_is(snippet_world *world, uint32_t at, bk_hint_home expected) {
    const bk_spot spot = {.line = {0}, .column = at};
    const bk_hint_home place = bk_hint_home_at(&world->editor, spot);
    TEST_CHECK(place.start == expected.start);
    TEST_CHECK(place.end == expected.end);
    TEST_CHECK(place.is_after == expected.is_after);
}

static void beside_a_word(void) {
    snippet_world world;
    snippet_world_open(&world, "let name = f(12);");
    place_is(&world, 8, (bk_hint_home){.start = 4, .end = 8, .is_after = true});
    place_is(&world, 4, (bk_hint_home){.start = 4, .end = 8});
    place_is(&world, 6, (bk_hint_home){.start = 4, .end = 6, .is_after = true});
    place_is(&world, 13, (bk_hint_home){.start = 13, .end = 15});
    snippet_world_close(&world);
}

// Without colours all of the line is one token.
static void without_a_word(void) {
    snippet_world world;
    snippet_world_open(&world, "a = ( );");
    place_is(&world, 6, (bk_hint_home){.start = 0, .end = 6, .is_after = true});
    snippet_world_close(&world);
    snippet_world_open(&world, "");
    place_is(&world, 0, (bk_hint_home){.start = 0, .end = 0});
    snippet_world_close(&world);
}

// `a`, ` `, `(`, a hard space, `  ` and `)`, which has nothing after it.
static void beside_a_token(void) {
    snippet_world world;
    snippet_world_open(&world, "+ (\xC2\xA0  )");
    const bk_token tokens[] = {{.start = 0, .language = BK_INDEX_NONE},
        {.start = 1, .language = BK_INDEX_NONE}, {.start = 2, .language = BK_INDEX_NONE},
        {.start = 3, .language = BK_INDEX_NONE}, {.start = 5, .language = BK_INDEX_NONE},
        {.start = 7, .language = BK_INDEX_NONE}};
    const uint32_t line_first[] = {0, 6};
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = world.document->version,
        .tokens = tokens,
        .line_first = line_first,
        .lines_count = 1};
    // Where a token of one letter starts, the one before it. But for the second one, as in Monaco.
    place_is(&world, 7, (bk_hint_home){.start = 5, .end = 7, .is_after = true});
    place_is(&world, 3, (bk_hint_home){.start = 2, .end = 3, .is_after = true});
    place_is(&world, 1, (bk_hint_home){.start = 1, .end = 2});
    place_is(&world, 0, (bk_hint_home){.start = 0, .end = 1});
    place_is(&world, 5, (bk_hint_home){.start = 5, .end = 7});
    place_is(&world, 6, (bk_hint_home){.start = 5, .end = 6, .is_after = true});
    place_is(&world, 8, (bk_hint_home){.start = 7, .end = 8, .is_after = true});
    snippet_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(beside_a_word),
        TEST_CASE(without_a_word),
        TEST_CASE(beside_a_token),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
