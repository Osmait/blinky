// How the lines of a document start, as an app sees it.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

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
    wrong[5].language = 0; // Of no languages.
    wrong[6].line_bytes_max = 100;
    wrong[7].line_bytes_max = UINT32_MAX;
    wrong[8].lines_max = UINT32_MAX;
    blk_document_indents *indents = NULL;
    for (uint32_t at = 0; at < 9; at += 1) {
        TEST_CHECK(blk_document_indents_create(&wrong[at], &indents) == BLK_INVALID);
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

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(they_are_read_by_parts),
        TEST_CASE(options_that_are_wrong),
        TEST_CASE(another_language),
        TEST_CASE(of_another_document),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
