// An app that destroys things in a wrong order, with one object of each kind of `blinky.h` and its
// modules. It hears of it there: the call answers BLK_BUSY, or it stops the program. What is left
// goes on, and nobody reads memory that went back. The headers say which kinds there are, and one
// without a row here makes the test fail.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "api/whole_world.h"
#include "base/assert.h"
#include "blinky_large.h"
#include "blinky_lsp.h"
#include "blinky_together.h"
#include "blinky_vim.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define STOPPED 77 // How a process ends if a call of `destroy` stopped it.

// The rows are in an order that is good: each one goes before what it uses.
typedef enum kind {
    KIND_VIM,
    KIND_LSP,
    KIND_TOGETHER,
    KIND_LARGE_FIND,
    KIND_LARGE,
    KIND_STICKY,
    KIND_SMALLER,
    KIND_DIFF,
    KIND_NEXT_EDIT,
    KIND_SUGGESTIONS,
    KIND_SIGNATURES,
    KIND_FORMATTING,
    KIND_COMPLETION,
    KIND_PICKS,
    KIND_FOLDS,
    KIND_VIEW,
    KIND_FINDING,
    KIND_ECHOES,
    KIND_EDITOR,
    KIND_GROWING,
    KIND_DECORATIONS,
    KIND_GIVEN,
    KIND_INDENTS,
    KIND_BRACKETS,
    KIND_COLOURS,
    KIND_LEXER,
    KIND_LANGUAGES,
    KIND_HEADINGS,
    KIND_PATTERN,
    KIND_DOCUMENT,
    KINDS
} kind;

static const char *const names[KINDS] = {"vim", "lsp", "together", "large_find", "large", "sticky",
    "smaller", "diff", "next_edit", "suggestions", "signatures", "formatting", "completion",
    "picks", "folds", "view", "finding", "echoes", "editor", "growing", "decorations", "given",
    "document_indents", "document_brackets", "document_colours", "lexer", "languages", "headings",
    "pattern", "document"};

static struct {
    whole_world whole;
    blk_growing *growing;
    blk_echoes *echoes;
    blk_headings *headings;
    blk_pattern *pattern;
    blk_vim *vim;
    blk_lsp *lsp;
    blk_together *together;
    blk_large *large;
    blk_large_find *large_find;
    uint32_t window;
    uint32_t lsp_document;
    bool is_gone[KINDS];
    bool is_destroying;
} all;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

// They are made ----------------------------------------------------------------------------------

static blk_result file_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    const char *file = context;
    const uint64_t left = strlen(file) - byte;
    *read_bytes = bytes < left ? bytes : left;
    (void)memcpy(buffer, &file[byte], (size_t)*read_bytes);
    return BLK_OK;
}

static void modules_open(void) {
    static char file[] = "one\ntwo\n";
    const blk_allocator allocator = whole_world_allocator(&all.whole);
    blk_document *document = all.whole.world.document;
    const blk_vim_options vim = {.size = sizeof(vim), .allocator = allocator};
    TEST_CHECK(blk_vim_create(&vim, &all.vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(all.vim, document, all.whole.world.editor, all.whole.world.view,
                   &all.window) == BLK_OK);
    const blk_lsp_options lsp = {.size = sizeof(lsp), .allocator = allocator};
    TEST_CHECK(blk_lsp_create(&lsp, &all.lsp) == BLK_OK);
    TEST_CHECK(blk_lsp_document_open(all.lsp, document, piece("file:///a.c"), piece("c"),
                   &all.lsp_document) == BLK_OK);
    const blk_together_options together = {.size = sizeof(together),
        .flags = BLK_TOGETHER_STARTS,
        .allocator = allocator,
        .document = document,
        .session = 1,
        .person = 1};
    TEST_CHECK(blk_together_create(&together, &all.together) == BLK_OK);
    const blk_large_options large = {.size = sizeof(large),
        .allocator = allocator,
        .read = file_read,
        .read_context = file,
        .file_bytes = sizeof(file) - 1U};
    TEST_CHECK(blk_large_create(&large, &all.large) == BLK_OK);
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(all.large, 0, &place) == BLK_OK);
    TEST_CHECK(blk_large_find_create(all.large, &all.large_find) == BLK_OK);
}

static void all_open(void) {
    whole_world *whole = &all.whole;
    whole_world_open(whole);
    const blk_allocator allocator = whole_world_allocator(whole);
    blk_editor *editor = whole->world.editor;
    blk_view *view = whole->world.view;
    TEST_CHECK(blk_growing_create(&allocator, 10000, &all.growing) == BLK_OK);
    const blk_echoes_options echoes = {.size = sizeof(echoes), .allocator = allocator};
    TEST_CHECK(blk_echoes_create(&echoes, &all.echoes) == BLK_OK);
    TEST_CHECK(blk_echoes_open(all.echoes, editor) == BLK_OK);
    const blk_headings_options headings = {
        .size = sizeof(headings), .flags = BLK_HEADINGS_MARKS, .allocator = allocator};
    TEST_CHECK(blk_headings_create(&headings, &all.headings) == BLK_OK);
    TEST_CHECK(blk_pattern_create(&allocator, &all.pattern) == BLK_OK);
    // Everything that may use another one does.
    TEST_CHECK(blk_editor_language_set(editor, whole->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, whole->colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(editor, whole->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(editor, all.growing, 0) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(view, whole->decorations) == BLK_OK);
    TEST_CHECK(blk_view_given_set(view, 0, whole->given) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(view, 0, all.echoes) == BLK_OK);
    blk_view_finding_set(view, whole->finding);
    modules_open();
}

// They are destroyed -----------------------------------------------------------------------------

static blk_result document_part_destroy(kind which) {
    whole_world *whole = &all.whole;
    if (which == KIND_DOCUMENT) return blk_document_destroy(whole->world.document);
    if (which == KIND_DECORATIONS) blk_decorations_destroy(whole->decorations);
    if (which == KIND_GIVEN) blk_given_destroy(whole->given);
    if (which == KIND_INDENTS) blk_document_indents_destroy(whole->indents);
    if (which == KIND_BRACKETS) blk_document_brackets_destroy(whole->brackets);
    if (which == KIND_COLOURS) blk_document_colours_destroy(whole->colours);
    if (which == KIND_LEXER) blk_lexer_destroy(whole->lexer);
    if (which == KIND_LANGUAGES) blk_languages_destroy(whole->languages);
    if (which == KIND_GROWING) blk_growing_destroy(all.growing);
    if (which == KIND_HEADINGS) blk_headings_destroy(all.headings);
    if (which == KIND_PATTERN) blk_pattern_destroy(all.pattern);
    return BLK_OK;
}

static blk_result editor_part_destroy(kind which) {
    whole_world *whole = &all.whole;
    if (which == KIND_STICKY) blk_sticky_destroy(whole->sticky);
    if (which == KIND_SMALLER) blk_smaller_destroy(whole->smaller);
    if (which == KIND_DIFF) blk_diff_destroy(whole->diff);
    if (which == KIND_NEXT_EDIT) blk_next_edit_destroy(whole->next_edit);
    if (which == KIND_SUGGESTIONS) blk_suggestions_destroy(whole->suggestions);
    if (which == KIND_SIGNATURES) blk_signatures_destroy(whole->signatures);
    if (which == KIND_FORMATTING) blk_formatting_destroy(whole->formatting);
    if (which == KIND_COMPLETION) blk_completion_destroy(whole->completion);
    if (which == KIND_PICKS) blk_picks_destroy(whole->picks);
    if (which == KIND_FOLDS) blk_folds_destroy(whole->folds);
    if (which == KIND_VIEW) blk_view_destroy(whole->world.view);
    if (which == KIND_FINDING) blk_finding_destroy(whole->finding);
    if (which == KIND_ECHOES) blk_echoes_destroy(all.echoes);
    if (which == KIND_EDITOR) blk_editor_destroy(whole->world.editor);
    return BLK_OK;
}

static void destroy(kind which) {
    all.is_destroying = true;
    blk_result result = BLK_OK;
    if (which == KIND_VIM) {
        blk_vim_destroy(all.vim);
    } else if (which == KIND_LSP) {
        blk_lsp_destroy(all.lsp);
    } else if (which == KIND_TOGETHER) {
        result = blk_together_destroy(all.together);
    } else if (which == KIND_LARGE_FIND) {
        result = blk_large_find_destroy(all.large_find);
    } else if (which == KIND_LARGE) {
        result = blk_large_destroy(all.large);
    } else if (which <= KIND_EDITOR) {
        result = editor_part_destroy(which);
    } else {
        result = document_part_destroy(which);
    }
    TEST_CHECK(result == BLK_OK || result == BLK_BUSY);
    all.is_gone[which] = result == BLK_OK;
    all.is_destroying = false;
}

// What is left is used ---------------------------------------------------------------------------

static void document_use(void) {
    whole_world *whole = &all.whole;
    blk_document *document = whole->world.document;
    const blk_edit edit = {.text = (const uint8_t *)"a", .text_bytes = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    if (!all.is_gone[KIND_COLOURS]) (void)blk_document_colours_run(whole->colours, 10);
    if (!all.is_gone[KIND_BRACKETS]) (void)blk_document_brackets_run(whole->brackets, 10);
    if (!all.is_gone[KIND_INDENTS]) (void)blk_document_indents_run(whole->indents, 10);
    if (!all.is_gone[KIND_GIVEN]) blk_given_clear(whole->given);
    if (!all.is_gone[KIND_DECORATIONS]) {
        blk_decoration_options one = {.size = sizeof(one)};
        TEST_CHECK(blk_decorations_get(whole->decorations, whole->decoration, &one) == BLK_OK);
    }
    if (!all.is_gone[KIND_LEXER]) {
        uint32_t state = 0;
        TEST_CHECK(blk_lexer_start(whole->lexer, 0, &state) == BLK_OK);
    }
    if (!all.is_gone[KIND_HEADINGS]) {
        blk_heading heading = {.is_mark = 0};
        TEST_CHECK(blk_headings_open(all.headings, whole_world_text(whole), NULL, 0) == BLK_OK);
        TEST_CHECK(blk_headings_next(all.headings, 100, &heading) == BLK_NOTHING_TO_DO);
    }
    if (!all.is_gone[KIND_PATTERN]) {
        TEST_CHECK(blk_pattern_set(all.pattern, (const uint8_t *)"a+", 2, 0) == BLK_OK);
    }
}

static void proposals_use(void) {
    whole_world *whole = &all.whole;
    if (!all.is_gone[KIND_COMPLETION]) {
        blk_completion_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_completion_state_get(whole->completion, &state) == BLK_OK);
    }
    if (!all.is_gone[KIND_PICKS]) (void)blk_picks_count(whole->picks);
    if (!all.is_gone[KIND_SIGNATURES]) {
        blk_signatures_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_signatures_state_get(whole->signatures, &state) == BLK_OK);
    }
    if (!all.is_gone[KIND_FORMATTING]) {
        blk_formatting_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_formatting_state_get(whole->formatting, &state) == BLK_OK);
    }
    if (!all.is_gone[KIND_SUGGESTIONS]) {
        blk_suggestions_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_suggestions_state_get(whole->suggestions, 0, &state) == BLK_OK);
    }
    if (!all.is_gone[KIND_NEXT_EDIT]) {
        blk_next_edit_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_next_edit_state_get(whole->next_edit, &state) == BLK_OK);
    }
}

static void editor_use(void) {
    whole_world *whole = &all.whole;
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"(",
        .text_bytes = 1};
    if (!all.is_gone[KIND_EDITOR]) {
        TEST_CHECK(blk_editor_do(whole->world.editor, &type, NULL) == BLK_OK);
    }
    if (!all.is_gone[KIND_FOLDS]) {
        uint32_t state = 0;
        (void)blk_folds_step(whole->folds, &state);
    }
    if (!all.is_gone[KIND_FINDING]) (void)blk_finding_step(whole->finding, 100);
    if (!all.is_gone[KIND_ECHOES]) (void)blk_echoes_step(all.echoes, 100);
    if (!all.is_gone[KIND_VIEW]) (void)view_world_frame(&whole->world);
    if (!all.is_gone[KIND_STICKY]) {
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_sticky_frame(whole->sticky, &frame, NULL) == BLK_OK);
    }
}

static void modules_use(void) {
    if (!all.is_gone[KIND_VIM]) {
        // The end of the text and the one of the screen: it asks the document and the view.
        TEST_CHECK(blk_vim_keys(all.vim, all.window, piece("<Esc>GLx"), 0, 0) == BLK_OK);
    }
    if (!all.is_gone[KIND_LSP]) {
        TEST_CHECK(blk_lsp_document_changed(all.lsp, all.lsp_document) == BLK_OK);
    }
    if (!all.is_gone[KIND_TOGETHER]) {
        blk_together_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_together_info_get(all.together, &info) == BLK_OK);
    }
    if (!all.is_gone[KIND_LARGE]) {
        uint64_t place = 0;
        TEST_CHECK(blk_large_show(all.large, 4, &place) == BLK_OK);
    }
}

// Every order ------------------------------------------------------------------------------------

static _Noreturn void assert_heard(
    void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    if (all.is_destroying) _exit(STOPPED);
    (void)printf("%s:%u: %s\n", file, line, condition);
    (void)fflush(NULL);
    _exit(EXIT_FAILURE);
}

// What goes before `wrong` in the good order is destroyed, but for `last`, so nobody else uses it.
// Then `wrong` goes, and what is left is used and goes in its order.
static void order_run(kind wrong, kind last) {
    bk_assert_handler_set(assert_heard, NULL);
    if (wrong == KIND_EDITOR) {
        // A window that has no view, or the view would be what stops it.
        const view_world *world = &all.whole.world;
        TEST_CHECK(blk_vim_window_close(all.vim, all.window) == BLK_OK);
        TEST_CHECK(blk_vim_window_open(
                       all.vim, world->document, world->editor, NULL, &all.window) == BLK_OK);
    }
    for (uint32_t which = 0; which < (uint32_t)wrong; which += 1) {
        if (which != (uint32_t)last) destroy((kind)which);
    }
    destroy(wrong);
    if (!all.is_gone[KIND_DOCUMENT]) document_use();
    editor_use();
    proposals_use();
    modules_use();
    for (uint32_t which = 0; which < KINDS; which += 1) {
        if (all.is_gone[which]) continue;
        destroy((kind)which);
        TEST_CHECK(all.is_gone[which]);
    }
    TEST_CHECK(all.whole.world.memory.alive == 0);
}

static bool order_stops(kind wrong, kind last) {
    (void)fflush(NULL);
    const pid_t child = fork();
    TEST_CHECK(child >= 0);
    if (child == 0) {
        order_run(wrong, last);
        _exit(EXIT_SUCCESS);
    }
    int32_t status = 0;
    TEST_CHECK(waitpid(child, &status, 0) == child);
    const bool is_heard = WIFEXITED(status) &&
                          (WEXITSTATUS(status) == STOPPED || WEXITSTATUS(status) == 0);
    if (!is_heard) (void)printf("destroy %s before %s\n", names[wrong], names[last]);
    TEST_CHECK(is_heard);
    return WEXITSTATUS(status) == STOPPED;
}

static void every_two_in_a_wrong_order_are_heard(void) {
    const test_part part = test_part_asked();
    all_open();
    uint32_t stopped = 0;
    for (uint32_t pair = part.at; pair < KINDS * KINDS; pair += part.count) {
        const kind wrong = (kind)(pair / KINDS);
        const kind last = (kind)(pair % KINDS);
        // With both the same, nothing that uses it is left: it is a good order.
        const bool stops = order_stops(wrong, last);
        TEST_CHECK(!stops || wrong != last);
        stopped += stops ? 1U : 0U;
    }
    TEST_CHECK(stopped > 0);
}

// Every kind has a row ---------------------------------------------------------------------------

static void header_check(const char *header) {
    static const char end[] = "_destroy(";
    char path[512];
    const int32_t length = snprintf(
        path, sizeof(path), "%s/include/%s", TEST_SOURCE_FOLDER, header);
    TEST_CHECK(length > 0 && (size_t)length < sizeof(path));
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    char line[512];
    uint32_t found = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        char *start = strstr(line, "blk_");
        char *stop = strstr(line, end);
        if (line[0] == '/' || stop == NULL) continue;
        if (strncmp(line, "blk_result ", 11) == 0) start = &line[11];
        TEST_CHECK(start != NULL && start < stop);
        *stop = '\0';
        uint32_t row = 0;
        while (row < KINDS && strcmp(&start[4], names[row]) != 0) row += 1;
        if (row == KINDS) (void)printf("%s has no row\n", start);
        TEST_CHECK(row < KINDS);
        found += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(found > 0);
}

// The ones of `blinky_treesitter.h` only use each other, and `tests/treesitter/module_test.c` has
// the only wrong order of them.
static void every_kind_has_a_row(void) {
    static const char *const headers[] = {
        "blinky.h", "blinky_large.h", "blinky_lsp.h", "blinky_together.h", "blinky_vim.h"};
    for (uint32_t index = 0; index < sizeof(headers) / sizeof(headers[0]); index += 1) {
        header_check(headers[index]);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_kind_has_a_row),
        TEST_CASE(every_two_in_a_wrong_order_are_heard),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
