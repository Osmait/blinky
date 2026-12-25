// How the lines of a document start, as an app sees it.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES 3000U

static blk_document_indents_options options_usual(view_world *world) {
    return (blk_document_indents_options){.size = sizeof(blk_document_indents_options),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&world->memory),
        .document = world->document};
}

static void they_are_read_by_parts(void) {
    static view_world world;
    static char lines[LINES + 1U];
    for (uint32_t at = 0; at < LINES; at += 1) {
        lines[at] = '\n';
    }
    view_world_open(&world, lines, NULL);
    const blk_document_indents_options options = options_usual(&world);
    blk_document_indents *indents = NULL;
    TEST_CHECK(blk_document_indents_create(&options, &indents) == BLK_OK);
    TEST_CHECK(blk_document_indents_run(indents, 0) == 0);
    TEST_CHECK(blk_document_indents_run(indents, 1024) == 0);
    TEST_CHECK(blk_document_indents_run(indents, 100000) == 1);
    TEST_CHECK(blk_document_indents_run(indents, 1) == 1);
    TEST_CHECK(blk_editor_indents_set(world.editor, indents) == BLK_OK);
    // An edit reads what it touches.
    TEST_CHECK(view_world_run(&world, BLK_DO_TYPE, "x") == BLK_OK);
    TEST_CHECK(blk_document_indents_run(indents, 1) == 1);
    TEST_CHECK(blk_editor_indents_set(world.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(indents);
    view_world_close(&world);
}

static void options_that_are_wrong(void) {
    static view_world world;
    view_world_open(&world, "a", NULL);
    const blk_document_indents_options good = options_usual(&world);
    blk_document_indents_options wrong[9];
    for (uint32_t at = 0; at < 9; at += 1) {
        wrong[at] = good;
    }
    wrong[0].size -= 1;
    wrong[1].reserved = 1;
    wrong[2].document = NULL;
    wrong[3].allocator.allocate = NULL;
    wrong[4].allocator.release = NULL;
    wrong[5].allocator = (blk_allocator){.context = NULL};
    wrong[6].line_bytes_max = 100;
    wrong[7].line_bytes_max = UINT32_MAX;
    wrong[8].lines_max = UINT32_MAX;
    blk_document_indents *indents = NULL;
    for (uint32_t at = 0; at < 9; at += 1) {
        const blk_result expected = at == 1 ? BLK_UNSUPPORTED : BLK_INVALID;
        TEST_CHECK(blk_document_indents_create(&wrong[at], &indents) == expected);
    }
    TEST_CHECK(indents == NULL);
    view_world_close(&world);
}

static void another_language(void) {
    static view_world world;
    view_world_open(&world, "a", NULL);
    const blk_allocator allocator = app_allocator(&world.memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
    blk_document_indents_options options = options_usual(&world);
    options.languages = languages;
    options.language = 1;
    blk_document_indents *indents = NULL;
    TEST_CHECK(blk_document_indents_create(&options, &indents) == BLK_INVALID);
    options.language = 0;
    TEST_CHECK(blk_document_indents_create(&options, &indents) == BLK_OK);
    TEST_CHECK(blk_document_indents_run(indents, 1) == 1);
    TEST_CHECK(blk_document_indents_language_set(indents, 1) == BLK_INVALID);
    TEST_CHECK(blk_document_indents_language_set(indents, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    TEST_CHECK(blk_document_indents_language_set(indents, 0) == BLK_OK);
    blk_document_indents_destroy(indents);
    // Without languages there is only the one of nobody.
    const blk_document_indents_options without = options_usual(&world);
    TEST_CHECK(blk_document_indents_create(&without, &indents) == BLK_OK);
    TEST_CHECK(blk_document_indents_language_set(indents, 0) == BLK_INVALID);
    TEST_CHECK(blk_document_indents_language_set(indents, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_indents_destroy(indents);
    blk_languages_destroy(languages);
    view_world_close(&world);
}

static void of_another_document(void) {
    static view_world world;
    static view_world other;
    view_world_open(&world, "a", NULL);
    view_world_open(&other, "b", NULL);
    const blk_document_indents_options options = options_usual(&other);
    blk_document_indents *indents = NULL;
    TEST_CHECK(blk_document_indents_create(&options, &indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(world.editor, indents) == BLK_INVALID);
    TEST_CHECK(blk_editor_indents_set(other.editor, indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(other.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(indents);
    view_world_close(&other);
    view_world_close(&world);
}

typedef struct spoken {
    const blk_languages *languages;
    uint32_t language;
} spoken;

// What takes a language, all with the same pair of values.
typedef struct speakers {
    view_world world;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_headings *headings;
} speakers;

static void speakers_give(speakers *self, spoken of, blk_result expected) {
    const blk_allocator allocator = app_allocator(&self->world.memory);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .language = of.language,
        .allocator = allocator,
        .languages = of.languages,
        .document = self->world.document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == expected);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = allocator,
        .languages = of.languages,
        .document = self->world.document,
        .language = of.language};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == expected);
    blk_document_indents_options indents = options_usual(&self->world);
    indents.languages = of.languages;
    indents.language = of.language;
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == expected);
    TEST_CHECK(blk_editor_language_set(self->world.editor, of.languages, of.language) == expected);
    const blk_headings_options headings = {.size = sizeof(headings),
        .flags = BLK_HEADINGS_REGIONS | BLK_HEADINGS_MARKS,
        .allocator = allocator};
    TEST_CHECK(blk_headings_create(&headings, &self->headings) == BLK_OK);
    const blk_text *text = blk_document_text(self->world.document);
    TEST_CHECK(blk_headings_open(self->headings, text, of.languages, of.language) == expected);
}

static void speakers_close(speakers *self) {
    blk_headings_destroy(self->headings);
    if (self->indents != NULL) blk_document_indents_destroy(self->indents);
    if (self->brackets != NULL) blk_document_brackets_destroy(self->brackets);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    view_world_close(&self->world);
}

// Nothing of a language is there: no region, no pair, no comment and no type.
static void speakers_are_plain(speakers *self) {
    blk_heading heading;
    TEST_CHECK(blk_headings_next(self->headings, 10000, &heading) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_editor_colours_set(self->world.editor, self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->world.editor, self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, self->indents) == BLK_OK);
    view_world_cursor(&self->world, 14);
    static const char *const typed[] = {"(", "\n", "\"", "}", ")"};
    for (uint32_t text = 0; text < 5U; text += 1) {
        TEST_CHECK(view_world_run(&self->world, BLK_DO_TYPE, typed[text]) == BLK_OK);
        TEST_CHECK(blk_document_colours_run(self->colours, 100) == 1);
        TEST_CHECK(blk_document_brackets_run(self->brackets, 100) == 1);
        TEST_CHECK(blk_document_indents_run(self->indents, 100) == 1);
        (void)view_world_frame(&self->world);
    }
    TEST_CHECK(view_world_run(&self->world, BLK_DO_LINE_COMMENT, NULL) == BLK_NOTHING_TO_DO);
    const blk_frame frame = view_world_frame(&self->world);
    view_world_row_is(&frame, 0, "// #region One(");
    view_world_row_is(&frame, 1, "\"})");
    blk_bracket_pair pair;
    TEST_CHECK(blk_document_brackets_pair(self->brackets, BLK_BRACKET_BESIDE, 14, &pair) ==
               BLK_NOTHING_TO_DO);
    for (uint32_t piece = 0; piece < frame.pieces_count; piece += 1) {
        TEST_CHECK(frame.pieces[piece].token == BLK_PIECE_NO_TYPE);
    }
    TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->world.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->world.editor, NULL) == BLK_OK);
}

// An app keeps one pair of values for each file, and gives it to all of them (#301).
static void a_text_without_a_language(void) {
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
    const spoken without[] = {
        {NULL, 0}, {NULL, BLK_LANGUAGE_UNKNOWN}, {languages, BLK_LANGUAGE_UNKNOWN}};
    for (uint32_t index = 0; index < 3U; index += 1) {
        static speakers self;
        self = (speakers){.colours = NULL};
        view_world_open(&self.world, "// #region One\n", NULL);
        speakers_give(&self, without[index], BLK_OK);
        speakers_are_plain(&self);
        speakers_close(&self);
    }
    // Any other number is one of them.
    static const uint32_t wrong[] = {
        1, BLK_LANGUAGE_UNKNOWN - 1U, BLK_LANGUAGE_UNKNOWN + 1U, UINT32_MAX};
    for (uint32_t index = 0; index < 4U; index += 1) {
        static speakers self;
        self = (speakers){.colours = NULL};
        view_world_open(&self.world, "a", NULL);
        speakers_give(&self, (spoken){languages, wrong[index]}, BLK_INVALID);
        speakers_close(&self);
    }
    blk_languages_destroy(languages);
    TEST_CHECK(memory.alive == 0);
}

#define NUMBERS_MAX 8192U
#define GRAMMARS 4U
#define TRIES 160U

// A grammar with some of its numbers changed. Small ones are the places of other things.
static blk_grammar grammar_changed(const blk_grammar *good, test_random *random) {
    static uint32_t numbers[NUMBERS_MAX];
    TEST_CHECK(good->numbers_count <= NUMBERS_MAX);
    memcpy(numbers, good->numbers, sizeof(uint32_t) * good->numbers_count);
    const uint32_t changes = 1U + ((test_random_next(random) >> 8U) % 3U);
    for (uint32_t change = 0; change < changes; change += 1) {
        const uint32_t number = test_random_next(random) >> 8U;
        // Half of them are in the head, which has the rules of the language.
        const uint32_t places = number % 2U == 0 ? 64U : good->numbers_count;
        numbers[(number >> 1U) % places] = (test_random_next(random) >> 8U) % 24U;
    }
    blk_grammar changed = *good;
    changed.numbers = numbers;
    return changed;
}

// Everything that reads the rules of a language: colours, brackets, folds and what is typed.
static void language_use(const blk_languages *languages) {
    static view_world world;
    view_world_open(
        &world, "// #region a\nif (a) {\n  b[1] = `c`;\n}\n// #endregion\n\n\"é\" 'd", NULL);
    const blk_allocator allocator = app_allocator(&world.memory);
    const blk_document_colours_options colours_options = {.size = sizeof(colours_options),
        .allocator = allocator,
        .languages = languages,
        .document = world.document};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&colours_options, &colours) == BLK_OK);
    const blk_document_brackets_options brackets_options = {.size = sizeof(brackets_options),
        .allocator = allocator,
        .colours = colours,
        .document = world.document};
    blk_document_brackets *brackets = NULL;
    TEST_CHECK(blk_document_brackets_create(&brackets_options, &brackets) == BLK_OK);
    blk_document_indents_options indents_options = options_usual(&world);
    indents_options.languages = languages;
    indents_options.language = 0;
    blk_document_indents *indents = NULL;
    TEST_CHECK(blk_document_indents_create(&indents_options, &indents) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(world.editor, languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(world.editor, colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(world.editor, brackets) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(world.editor, indents) == BLK_OK);
    static const uint64_t places[] = {0, 21, 35, 60};
    static const char *const typed[] = {"\n", "{", "\n", "}", "\""};
    for (uint32_t at = 0; at < 4U; at += 1) {
        view_world_cursor(&world, places[at]);
        for (uint32_t text = 0; text < 5U; text += 1) {
            (void)view_world_run(&world, BLK_DO_TYPE, typed[text]);
            (void)blk_document_colours_run(colours, 100);
            (void)blk_document_brackets_run(brackets, 100);
            TEST_CHECK(blk_document_indents_run(indents, 100) == 1);
        }
    }
    TEST_CHECK(blk_editor_indents_set(world.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(world.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(world.editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_indents_destroy(indents);
    blk_document_brackets_destroy(brackets);
    blk_document_colours_destroy(colours);
    view_world_close(&world);
}

// The data of a grammar is refused, or everything that uses it goes on (#168).
static void a_grammar_changed_by_chance(void) {
    const blk_grammar *const all[GRAMMARS] = {
        blk_grammar_typescript(), blk_grammar_python(), blk_grammar_css(), blk_grammar_json()};
    test_random random = {.state = 168};
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    uint32_t good = 0;
    for (uint32_t turn = 0; turn < TRIES; turn += 1) {
        const blk_grammar changed = grammar_changed(all[turn % GRAMMARS], &random);
        const blk_grammar *const grammars[] = {&changed};
        blk_languages *languages = NULL;
        const blk_result result = blk_languages_create(&allocator, grammars, 1, &languages);
        TEST_CHECK(result == BLK_OK || result == BLK_INVALID || result == BLK_UNSUPPORTED);
        if (result != BLK_OK) continue;
        good += 1;
        language_use(languages);
        blk_languages_destroy(languages);
    }
    TEST_CHECK(good > TRIES / 8U);
    TEST_CHECK(good < TRIES);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(they_are_read_by_parts),
        TEST_CASE(options_that_are_wrong),
        TEST_CASE(another_language),
        TEST_CASE(of_another_document),
        TEST_CASE(a_text_without_a_language),
        TEST_CASE(a_grammar_changed_by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
