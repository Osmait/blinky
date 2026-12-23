#include "language/lookalikes.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define FOUND_MAX 64U

static const bk_lookalike_options usual = {.has_invisible = true, .has_ambiguous = true};

static uint32_t looks_read(
    const char *text, const bk_lookalike_options *options, uint32_t step, bk_lookalike *found) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t to = bk_reader_end(&reader).of[BK_SUM_BYTES];
    bk_lookalikes lookalikes = bk_lookalikes_open(&reader, (bk_line){0});
    uint32_t count = 0;
    while (true) {
        uint32_t bytes = step;
        const bk_lookalikes_state state = bk_lookalikes_next(
            &reader, options, &lookalikes, to, &bytes, &found[count]);
        if (state == BK_LOOKALIKES_DONE) break;
        if (state == BK_LOOKALIKES_MORE) TEST_CHECK(bytes == 0);
        if (state == BK_LOOKALIKES_FOUND) count += 1;
        TEST_CHECK(count < FOUND_MAX);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return count;
}

// `starts` has a letter for each one that is found: `a` is the first byte of the text.
static void finds(const char *text, const bk_lookalike_options *options, const char *starts) {
    static const uint32_t steps[] = {UINT32_MAX, 1, 5};
    for (uint32_t step = 0; step < 3U; step += 1) {
        bk_lookalike found[FOUND_MAX];
        TEST_CHECK(looks_read(text, options, steps[step], found) == strlen(starts));
        for (uint32_t index = 0; index < strlen(starts); index += 1) {
            TEST_CHECK(found[index].start == (uint32_t)starts[index] - (uint32_t)'a');
            TEST_CHECK(found[index].end > found[index].start);
        }
    }
}

#define MATH_U "\xF0\x9D\x91\x88"     // U+1D448
#define MATH_THETA "\xF0\x9D\x9C\x83" // U+1D703
#define MATH_A "\xF0\x9D\x90\x80"     // U+1D400
#define FACE "\xF0\x9F\x98\x80"
#define CYRILLIC_A "\xD0\xB0"
#define CYRILLIC_ZHE "\xD0\xB6"
#define NO_BREAK "\xC2\xA0"
#define ZERO_WIDTH "\xE2\x80\x8B"

// `unicodeTextModelHighlighter.test.ts`.
static void the_cases_of_monaco(void) {
    const bk_lookalike_options invisible = usual;
    finds("\n\tFor" NO_BREAK "\xC3\xA5" NO_BREAK "gi" NO_BREAK "et" NO_BREAK "eksempel\n",
        &invisible, "fjnr");
    static const uint32_t some[] = {0xB0, 0x2018, 0x1D448, 0x1D703};
    const bk_lookalike_options foreign = {.allowed = some,
        .allowed_count = 4,
        .has_foreign = true,
        .has_invisible = true,
        .has_ambiguous = true};
    finds(MATH_U "\n" MATH_U "a", &foreign, "");
    finds(MATH_U MATH_THETA "\n\xE2\x80\x98\xC2\xB0", &foreign, "");
    finds(MATH_U FACE FACE, &foreign, "ei");
    static const uint32_t one[] = {0x1D448};
    const bk_lookalike_options ambiguous = {
        .allowed = one, .allowed_count = 1, .has_ambiguous = true};
    finds("a" MATH_U MATH_A "b", &ambiguous, "f");
}

static void words_of_another_alphabet(void) {
    finds(CYRILLIC_A, &usual, "a");
    finds("x" CYRILLIC_A, &usual, "b");
    finds(CYRILLIC_ZHE CYRILLIC_A, &usual, "");       // It is a word of that alphabet.
    finds(CYRILLIC_ZHE CYRILLIC_A "x", &usual, "c");  // Mixed with ASCII it is not.
    finds(CYRILLIC_ZHE " " CYRILLIC_A, &usual, "d");  // Each word by itself.
    finds(".5" CYRILLIC_A CYRILLIC_ZHE, &usual, "c"); // The first one after a number is alone.
    const bk_lookalike_options russian = {
        .languages = bk_lookalike_language("ru", 2), .has_invisible = true, .has_ambiguous = true};
    TEST_CHECK(russian.languages != 0);
    finds("x" CYRILLIC_A, &russian, "");
    finds("x" ZERO_WIDTH, &russian, "b");
}

static void what_one_letter_is(void) {
    uint32_t like = 0;
    TEST_CHECK(bk_lookalike_of(&usual, 0x430, &like) == BK_LOOKALIKE_AMBIGUOUS);
    TEST_CHECK(like == 'a');
    TEST_CHECK(bk_lookalike_of(&usual, 'a', &like) == BK_LOOKALIKE_NONE);
    TEST_CHECK(like == 0);
    TEST_CHECK(bk_lookalike_of(&usual, 0x200B, &like) == BK_LOOKALIKE_INVISIBLE);
    TEST_CHECK(bk_lookalike_of(&usual, '\t', &like) == BK_LOOKALIKE_NONE);
    const uint32_t russian = bk_lookalike_language("ru", 2);
    TEST_CHECK((bk_lookalike_usual_in(&usual, 0x430) & russian) != 0);
    TEST_CHECK((bk_lookalike_usual_in(&usual, 0x430) & bk_lookalike_language("es", 2)) == 0);
    TEST_CHECK(bk_lookalike_language("", 0) == 0);
    TEST_CHECK(bk_lookalike_language("r", 1) == 0);
    TEST_CHECK(bk_lookalike_language("rus", 3) == 0);
    TEST_CHECK(bk_lookalike_language("pt-BR", 5) != 0);
    // Each one has a name, and the name says which one it is.
    for (uint32_t bits = bk_lookalike_languages(); bits != 0; bits &= bits - 1U) {
        const uint32_t language = bits & (~bits + 1U);
        const char *name = bk_lookalike_language_name(language);
        TEST_CHECK(bk_lookalike_language(name, (uint32_t)strlen(name)) == language);
    }
}

// A word is only known up to some bytes, and nothing breaks at the ends of what is looked at.
static void very_long_words(void) {
    static char text[8192];
    for (uint32_t shift = 0; shift < 4U; shift += 1) {
        text[0] = 0;
        (void)memset(text, ' ', shift);
        text[shift] = 0;
        while (strlen(text) < 6000U) test_text_add(text, sizeof(text), CYRILLIC_ZHE CYRILLIC_A);
        finds(text, &usual, "");
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_cases_of_monaco),
        TEST_CASE(words_of_another_alphabet),
        TEST_CASE(what_one_letter_is),
        TEST_CASE(very_long_words),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
