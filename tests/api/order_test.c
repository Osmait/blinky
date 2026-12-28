// What an app hears when it destroys something that others still use: a document answers BLK_BUSY,
// and the rest stop the program where the mistake is.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

#define SIZED(type) {.size = sizeof(type), .allocator = app_allocator(&memory)}

static app_memory memory;
static blk_document *document;
static blk_languages *languages;
static blk_editor *editor;
static blk_view *view;
static blk_document_colours *colours;
static blk_document_brackets *brackets;
static blk_document_indents *indents;

static void document_open(void) {
    memory = (app_memory){.allocations = 0};
    blk_document_options options = SIZED(blk_document_options);
    options.text = (const uint8_t *)"a (b)\n";
    options.text_bytes = 6;
    options.text_bytes_max = 4096;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
}

static void document_close(void) {
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

static void languages_open(void) {
    const blk_allocator allocator = app_allocator(&memory);
    const blk_grammar *const grammars[] = {blk_grammar_json()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
}

static void editor_open(void) {
    blk_editor_options options = SIZED(blk_editor_options);
    options.document = document;
    options.cursors_max = 4;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
}

static void view_open(void) {
    blk_view_options options = SIZED(blk_view_options);
    options.editor = editor;
    blk_view_settings settings = {.size = sizeof(settings)};
    options.settings = &settings;
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = 400;
    settings.height = 100;
    settings.row_height = 10;
    settings.narrow = 8;
    settings.wide = 16;
    settings.control = 8;
    TEST_CHECK(blk_view_create(&options, &view) == BLK_OK);
}

static void colours_open(void) {
    blk_document_colours_options options = SIZED(blk_document_colours_options);
    options.document = document;
    options.languages = languages;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
}

static void brackets_open(void) {
    blk_document_brackets_options options = SIZED(blk_document_brackets_options);
    options.document = document;
    TEST_CHECK(blk_document_brackets_create(&options, &brackets) == BLK_OK);
}

static void indents_open(void) {
    blk_document_indents_options options = SIZED(blk_document_indents_options);
    options.document = document;
    TEST_CHECK(blk_document_indents_create(&options, &indents) == BLK_OK);
}

static void a_document_with_an_editor_is_busy(void) {
    document_open();
    editor_open();
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    // Nothing happened: both of them go on.
    TEST_CHECK(blk_text_end(blk_document_text(document)).byte == 6);
    blk_selection all = {.anchor = 0, .cursor = 6};
    TEST_CHECK(blk_editor_select(editor, &all, 1, NULL) == BLK_OK);
    view_open();
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_view_destroy(view);
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_editor_destroy(editor);
    document_close();
}

static void a_document_with_colours_is_busy(void) {
    document_open();
    languages_open();
    colours_open();
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(languages);
    document_close();
}

static void a_document_with_who_follows_it_is_busy(void) {
    document_open();
    brackets_open();
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_document_brackets_destroy(brackets);
    indents_open();
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_document_indents_destroy(indents);
    const blk_allocator allocator = app_allocator(&memory);
    blk_decorations *decorations = NULL;
    TEST_CHECK(blk_decorations_create(&allocator, document, 4, &decorations) == BLK_OK);
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_decorations_destroy(decorations);
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, document, 4, 0, &given) == BLK_OK);
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_given_destroy(given);
    document_close();
}

// As a module that is over the public API does (#744).
static void who_keeps_something_says_it(void) {
    document_open();
    blk_document_use_start(document);
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);
    blk_document_use_end(document);
    editor_open();
    TEST_CHECK(blk_editor_document(editor) == document);
    view_open();
    TEST_CHECK(blk_view_editor(view) == editor);
    blk_view_use_start(view);
    blk_view_use_start(view);
    blk_view_use_end(view);
    blk_view_use_end(view);
    blk_view_destroy(view);
    blk_editor_use_start(editor);
    blk_editor_use_end(editor);
    blk_editor_destroy(editor);
    document_close();
}

// Each of these ends the process where it runs.

static void an_editor_that_is_used(void) {
    document_open();
    editor_open();
    blk_editor_use_start(editor);
    blk_editor_destroy(editor);
}

static void a_view_that_is_used(void) {
    document_open();
    editor_open();
    view_open();
    blk_view_use_start(view);
    blk_view_destroy(view);
}

static void an_end_without_its_start(void) {
    document_open();
    editor_open();
    blk_editor_use_end(editor);
}

static void colours_before_their_editor(void) {
    document_open();
    languages_open();
    colours_open();
    editor_open();
    TEST_CHECK(blk_editor_colours_set(editor, colours) == BLK_OK);
    blk_document_colours_destroy(colours);
}

static void brackets_before_their_editor(void) {
    document_open();
    brackets_open();
    editor_open();
    TEST_CHECK(blk_editor_brackets_set(editor, brackets) == BLK_OK);
    blk_document_brackets_destroy(brackets);
}

static void indents_before_their_editor(void) {
    document_open();
    indents_open();
    editor_open();
    TEST_CHECK(blk_editor_indents_set(editor, indents) == BLK_OK);
    blk_document_indents_destroy(indents);
}

static void growing_before_its_editor(void) {
    document_open();
    editor_open();
    const blk_allocator allocator = app_allocator(&memory);
    blk_growing *growing = NULL;
    TEST_CHECK(blk_growing_create(&allocator, 4, &growing) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(editor, growing, 0) == BLK_OK);
    blk_growing_destroy(growing);
}

static void languages_before_their_lexer(void) {
    document_open();
    languages_open();
    const blk_allocator allocator = app_allocator(&memory);
    blk_lexer *lexer = NULL;
    TEST_CHECK(blk_lexer_create(&allocator, languages, &lexer) == BLK_OK);
    blk_languages_destroy(languages);
}

static void languages_before_their_colours(void) {
    document_open();
    languages_open();
    colours_open();
    blk_languages_destroy(languages);
}

static void languages_before_their_editor(void) {
    document_open();
    languages_open();
    editor_open();
    TEST_CHECK(blk_editor_language_set(editor, languages, 0) == BLK_OK);
    blk_languages_destroy(languages);
}

static void decorations_before_their_view(void) {
    document_open();
    editor_open();
    view_open();
    const blk_allocator allocator = app_allocator(&memory);
    blk_decorations *decorations = NULL;
    TEST_CHECK(blk_decorations_create(&allocator, document, 4, &decorations) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(view, decorations) == BLK_OK);
    blk_decorations_destroy(decorations);
}

static void given_before_their_view(void) {
    document_open();
    editor_open();
    view_open();
    const blk_allocator allocator = app_allocator(&memory);
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, document, 4, 0, &given) == BLK_OK);
    TEST_CHECK(blk_view_given_set(view, 0, given) == BLK_OK);
    blk_given_destroy(given);
}

static void finding_before_its_view(void) {
    document_open();
    editor_open();
    view_open();
    blk_finding_options options = SIZED(blk_finding_options);
    blk_finding *finding = NULL;
    TEST_CHECK(blk_finding_create(&options, &finding) == BLK_OK);
    blk_view_finding_set(view, finding);
    blk_finding_destroy(finding);
}

static void echoes_before_their_view(void) {
    document_open();
    editor_open();
    view_open();
    blk_echoes_options options = SIZED(blk_echoes_options);
    blk_echoes *echoes = NULL;
    TEST_CHECK(blk_echoes_create(&options, &echoes) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(view, 0, echoes) == BLK_OK);
    blk_echoes_destroy(echoes);
}

static void an_editor_before_its_finding(void) {
    document_open();
    editor_open();
    blk_finding_options options = SIZED(blk_finding_options);
    blk_finding *finding = NULL;
    TEST_CHECK(blk_finding_create(&options, &finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(finding, editor) == BLK_OK);
    blk_editor_destroy(editor);
}

static void an_editor_before_its_suggestions(void) {
    document_open();
    editor_open();
    blk_suggestions_options options = SIZED(blk_suggestions_options);
    options.editor = editor;
    blk_suggestions *suggestions = NULL;
    TEST_CHECK(blk_suggestions_create(&options, &suggestions) == BLK_OK);
    blk_editor_destroy(editor);
}

static void a_view_before_its_sticky_lines(void) {
    document_open();
    editor_open();
    view_open();
    blk_sticky_options options = SIZED(blk_sticky_options);
    options.view = view;
    blk_sticky *sticky = NULL;
    TEST_CHECK(blk_sticky_create(&options, &sticky) == BLK_OK);
    blk_view_destroy(view);
}

static void picks_before_their_proposals(void) {
    document_open();
    editor_open();
    blk_picks_options asked = SIZED(blk_picks_options);
    blk_picks *picks = NULL;
    TEST_CHECK(blk_picks_create(&asked, &picks) == BLK_OK);
    blk_completion_options options = SIZED(blk_completion_options);
    options.editor = editor;
    options.picks = picks;
    blk_completion *completion = NULL;
    TEST_CHECK(blk_completion_create(&options, &completion) == BLK_OK);
    blk_picks_destroy(picks);
}

static void the_wrong_order_stops_the_app(void) {
    static void (*const wrong[])(void) = {colours_before_their_editor, brackets_before_their_editor,
        indents_before_their_editor, growing_before_its_editor, languages_before_their_lexer,
        languages_before_their_colours, languages_before_their_editor,
        decorations_before_their_view, given_before_their_view, finding_before_its_view,
        echoes_before_their_view, an_editor_before_its_finding, an_editor_before_its_suggestions,
        a_view_before_its_sticky_lines, picks_before_their_proposals, an_editor_that_is_used,
        a_view_that_is_used, an_end_without_its_start};
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        TEST_CHECK_ASSERTS(wrong[index], "bk_users_has_any");
    }
}

// Leaving something is enough: an app may change its colours while the editor lives.
static void what_an_editor_left_may_go(void) {
    document_open();
    languages_open();
    colours_open();
    editor_open();
    TEST_CHECK(blk_editor_language_set(editor, languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, colours) == BLK_OK);
    // Tokens of the app go in the place of the colours.
    TEST_CHECK(blk_editor_tokens_set(editor, NULL) == BLK_OK);
    blk_document_colours_destroy(colours);
    TEST_CHECK(blk_editor_language_set(editor, NULL, 0) == BLK_OK);
    blk_languages_destroy(languages);
    blk_editor_destroy(editor);
    document_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_document_with_an_editor_is_busy),
        TEST_CASE(a_document_with_colours_is_busy),
        TEST_CASE(a_document_with_who_follows_it_is_busy),
        TEST_CASE(who_keeps_something_says_it),
        TEST_CASE(the_wrong_order_stops_the_app),
        TEST_CASE(what_an_editor_left_may_go),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
