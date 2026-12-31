// What is measured. A row costs one line here, so whoever makes something faster adds the one that
// was slow, and whoever adds an operation adds its own.
#include "growth.h"

#include "blinky.h"
#include "blinky_together.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MARKS_EVERY 2U
#define COPIED_MAX 16384U // What the box of find takes, if nobody asks for more.

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

// Vim ---------------------------------------------------------------------------------------------

static void run_vim(growth_world *world, const growth_row *row) {
    growth_keys(world, row->letters);
}

/// An engine that closes pairs. With `flags`, as in an app that has neither colours nor brackets of
/// the document: then each question about a bracket is of the text. With `command`, there is a
/// bracket at the end that nothing opens.
static void prepare_pairs(growth_world *world, const growth_row *row) {
    if (row->flags != 0) {
        TEST_CHECK(blk_editor_brackets_set(world->editor, NULL) == BLK_OK);
        TEST_CHECK(blk_editor_colours_set(world->editor, NULL) == BLK_OK);
    }
    blk_vim_destroy(world->vim);
    const blk_vim_options options = {.size = sizeof(options),
        .flags = BLK_VIM_CLOSES_PAIRS,
        .allocator = app_allocator(&world->memory)};
    TEST_CHECK(blk_vim_create(&options, &world->vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(world->vim, world->document, world->editor, world->view,
                   &world->window) == BLK_OK);
    if (row->command != 0) growth_keys(world, "Go)<Esc>gg");
}

/// An engine whose jumps to a letter go on in the other lines that are seen.
static void prepare_finds(growth_world *world, const growth_row *row) {
    (void)row;
    blk_vim_destroy(world->vim);
    const blk_vim_options options = {.size = sizeof(options),
        .flags = BLK_VIM_FINDS_LINES,
        .allocator = app_allocator(&world->memory)};
    TEST_CHECK(blk_vim_create(&options, &world->vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(world->vim, world->document, world->editor, world->view,
                   &world->window) == BLK_OK);
}

/// A macro in `q` that writes a letter in this line and goes down.
static void prepare_macro(growth_world *world, const growth_row *row) {
    (void)row;
    growth_keys(world, "ggqqA;<Esc>jq");
}

/// Marks in all the columns of a line that changes, and jumps in many others.
static void prepare_marks(growth_world *world, const growth_row *row) {
    (void)row;
    for (uint32_t letter = 0; letter < 52U; letter += 1) {
        const uint32_t first = letter < 26U ? (uint32_t)'a' : (uint32_t)'A';
        const char keys[] = {'l', 'm', (char)(first + (letter % 26U)), 0};
        growth_keys(world, keys);
    }
    for (uint32_t jump = 0; jump < 100; jump += 1) growth_keys(world, "jlm'");
}

/// As many changes as `g;` knows, each one in its line.
static void prepare_changes(growth_world *world, const growth_row *row) {
    (void)row;
    for (uint32_t change = 0; change < 100; change += 1) growth_keys(world, "jlrZ");
}

// Find --------------------------------------------------------------------------------------------

static void prepare_find(growth_world *world, const growth_row *row) {
    const blk_finding_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world->memory)};
    TEST_CHECK(blk_finding_create(&options, &world->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(world->finding, world->editor) == BLK_OK);
    blk_view_finding_set(world->view, world->finding);
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING | row->flags,
        .text = piece_of(row->letters),
        .replacement = piece_of("longer")};
    TEST_CHECK(blk_finding_change(world->finding, &asked) == BLK_OK);
}

static void run_find(growth_world *world, const growth_row *row) {
    TEST_CHECK(blk_finding_do(world->finding, row->command, 0) == BLK_OK);
    while (blk_finding_step(world->finding, 100000) != 1) {
    }
}

static void run_search(growth_world *world, const growth_row *row) {
    prepare_find(world, row);
    run_find(world, row);
}

/// Some text of the document, longer when it is, and a frame after each part of the search: that
/// there are many parts is what a person waits for, however little each one does.
static void run_search_long(growth_world *world, const growth_row *row) {
    static uint8_t text[COPIED_MAX];
    uint64_t size = 0;
    TEST_CHECK(world->size <= COPIED_MAX);
    const blk_text *now = blk_document_text(world->document);
    TEST_CHECK(blk_text_read(now, 0, text, world->size, &size) == BLK_OK);
    TEST_CHECK(size == world->size);
    const blk_finding_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world->memory)};
    TEST_CHECK(blk_finding_create(&options, &world->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(world->finding, world->editor) == BLK_OK);
    const blk_finding_asked asked = {
        .size = sizeof(asked), .flags = row->flags, .text = {.text = text, .text_bytes = size}};
    TEST_CHECK(blk_finding_change(world->finding, &asked) == BLK_OK);
    // Small parts, and a frame after the last one too, so that one more or less is not a large part
    // of them: with one frame and then seven, what is four times as much looked like five.
    bool is_done = false;
    while (!is_done) {
        is_done = blk_finding_step(world->finding, 50) == 1;
        growth_frame(world);
    }
}

/// A text of one letter, and an eighth of it with another letter just before the end: each place
/// has nearly all of it (#672).
static void run_search_nearly(growth_world *world, const growth_row *row) {
    static uint8_t text[COPIED_MAX];
    uint64_t size = 0;
    TEST_CHECK(world->size <= COPIED_MAX);
    const blk_text *now = blk_document_text(world->document);
    TEST_CHECK(blk_text_read(now, 0, text, world->size / 8U, &size) == BLK_OK);
    TEST_CHECK(size > 2);
    text[size - 2U] = 'z';
    const blk_finding_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world->memory)};
    TEST_CHECK(blk_finding_create(&options, &world->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(world->finding, world->editor) == BLK_OK);
    const blk_finding_asked asked = {
        .size = sizeof(asked), .flags = row->flags, .text = {.text = text, .text_bytes = size}};
    TEST_CHECK(blk_finding_change(world->finding, &asked) == BLK_OK);
    while (blk_finding_step(world->finding, 200) != 1) growth_frame(world);
}

// The rest ----------------------------------------------------------------------------------------

static void run_folds(growth_world *world, const growth_row *row) {
    const uint32_t line = world->size / 20U * 10U; // Where a function starts.
    const blk_folds_command command = {.size = sizeof(command),
        .kind = row->command,
        .lines = &line,
        .lines_count = 1,
        .levels = 1};
    const blk_result result = blk_folds_do(world->folds, &command);
    if (result != BLK_OK) (void)fprintf(stderr, "%s: %s\n", row->name, blk_result_name(result));
    TEST_CHECK(result == BLK_OK);
}

static void prepare_folded(growth_world *world, const growth_row *row) {
    (void)row;
    const blk_folds_command command = {.size = sizeof(command), .kind = BLK_FOLDS_DO_FOLD_ALL};
    TEST_CHECK(blk_folds_do(world->folds, &command) == BLK_OK);
}

static void run_scroll(growth_world *world, const growth_row *row) {
    (void)row;
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(world->view, &info) == BLK_OK);
    TEST_CHECK(blk_view_scroll_set(world->view, info.height / 3U, 0) == BLK_OK);
}

/// Many zones in one place, as the lenses of a text that was deleted: they come, change and go.
/// With `flags`, before the first row. The change leaves them without height, so the text is seen.
static void run_zones(growth_world *world, const growth_row *row) {
    const uint32_t count = world->size;
    blk_mark *zones = malloc(count * sizeof(*zones));
    TEST_CHECK(zones != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_zone zone = {.size = sizeof(zone),
            .flags = row->flags,
            .height = 3,
            .ordinal = (int32_t)(index % 7U)};
        TEST_CHECK(blk_view_zone_add(world->view, &zone, &zones[index]) == BLK_OK);
    }
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(blk_view_zone_change(world->view, zones[index], 0) == BLK_OK);
    }
    growth_frame(world);
    for (uint32_t index = 1; index < count; index += 1) {
        TEST_CHECK(blk_view_zone_remove(world->view, zones[index]) == BLK_OK);
    }
    free(zones);
}

static void run_narrow(growth_world *world, const growth_row *row) {
    (void)row;
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_get(world->view, &settings) == BLK_OK);
    settings.width /= 4U;
    TEST_CHECK(blk_view_settings_set(world->view, &settings) == BLK_OK);
}

/// Half as many marks as the size, all over the text.
static void run_marks(growth_world *world, const growth_row *row) {
    (void)row;
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    const uint32_t count = world->size / MARKS_EVERY;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t start = bytes * index / count;
        const blk_decoration_options options = {.size = sizeof(options),
            .start = start,
            .end = start < bytes ? start + 1U : start,
            .decoration = {.look = 9, .paint = BLK_PAINT_BACK}};
        blk_mark mark;
        TEST_CHECK(blk_decorations_add(world->decorations, &options, &mark) == BLK_OK);
    }
}

/// Every line is one row, however long it is.
static void prepare_wide(growth_world *world, const growth_row *row) {
    (void)row;
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_get(world->view, &settings) == BLK_OK);
    settings.wrap = BLK_WRAP_OFF;
    TEST_CHECK(blk_view_settings_set(world->view, &settings) == BLK_OK);
}

/// A letter in each line, and each one is a step of undo. With the focus, it gives the cursors
/// back. Nothing wraps: each step would count some lines again, up to 8 KB of them, and hide the
/// rest.
static void prepare_steps(growth_world *world, const growth_row *row) {
    prepare_wide(world, row);
    blk_editor_focus_set(world->editor, 1);
    const blk_text *text = blk_document_text(world->document);
    for (uint32_t line = 0; line < world->size; line += 1) {
        blk_editor_command move = {.size = sizeof(move), .kind = BLK_DO_MOVE_TO};
        const blk_position start = {.line = line};
        TEST_CHECK(blk_text_position_find(text, start, BLK_ENCODING_UTF8, &move.place) == BLK_OK);
        TEST_CHECK(blk_editor_do(world->editor, &move, NULL) == BLK_OK);
        const blk_editor_command typed = {.size = sizeof(typed),
            .kind = BLK_DO_TYPE,
            .text = (const uint8_t *)"a",
            .text_bytes = 1};
        TEST_CHECK(blk_editor_do(world->editor, &typed, NULL) == BLK_OK);
    }
}

/// All of them, and all of them again.
static void run_steps(growth_world *world, const growth_row *row) {
    (void)row;
    static const uint32_t kinds[] = {BLK_DO_UNDO, BLK_DO_REDO};
    for (uint32_t way = 0; way < 2; way += 1) {
        const blk_editor_command back = {.size = sizeof(back), .kind = kinds[way]};
        uint32_t steps = 0;
        while (blk_editor_do(world->editor, &back, NULL) == BLK_OK) steps += 1;
        TEST_CHECK(steps == world->size);
    }
}

/// As `prepare_wide`, and the spaces of the indentation move as if they were tabs.
static void prepare_sticky(growth_world *world, const growth_row *row) {
    prepare_wide(world, row);
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(world->editor, &settings) == BLK_OK);
    settings.flags |= BLK_SETTING_STICKY_TAB_STOPS;
    TEST_CHECK(blk_editor_settings_set(world->editor, &settings) == BLK_OK);
}

/// All the text is inside of one comment.
static void prepare_commented(growth_world *world, const growth_row *row) {
    (void)row;
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    const blk_edit edits[2] = {
        {.start = 0, .end = 0, .text = (const uint8_t *)"/*", .text_bytes = 2},
        {.start = bytes, .end = bytes, .text = (const uint8_t *)"*/", .text_bytes = 2}};
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = 2};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
}

/// The text of the app has as many lines as there are cursors: one for each.
static void run_paste(growth_world *world, const growth_row *row) {
    blk_piece *pieces = malloc(world->size * sizeof(blk_piece));
    TEST_CHECK(pieces != NULL);
    for (uint32_t index = 0; index < world->size; index += 1) pieces[index] = piece_of("copied");
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_PASTE,
        .flags = row->flags,
        .texts = pieces,
        .texts_count = world->size};
    TEST_CHECK(blk_editor_do(world->editor, &command, NULL) == BLK_OK);
    free(pieces);
}

/// Five lines of the text changed. The other side is how it was.
static void run_diff(growth_world *world, const growth_row *row) {
    blk_snapshot *before = NULL;
    TEST_CHECK(blk_snapshot_take(world->document, &before) == BLK_OK);
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    blk_edit edits[5];
    for (uint32_t index = 0; index < 5U; index += 1) {
        const uint64_t place = bytes / 5U * index;
        edits[index] = (blk_edit){
            .start = place, .end = place, .text = (const uint8_t *)"new", .text_bytes = 3};
    }
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = 5};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    const blk_diff_options options = {.size = sizeof(options),
        .lines_max = 1U << 16U,
        .text_bytes_max = 1U << 22U,
        .allocator = app_allocator(&world->memory)};
    blk_diff *diff = NULL;
    TEST_CHECK(blk_diff_create(&options, &diff) == BLK_OK);
    const blk_diff_question question = {.size = sizeof(question),
        .flags = row->flags,
        .original = blk_snapshot_text(before),
        .modified = blk_document_text(world->document)};
    TEST_CHECK(blk_diff_open(diff, &question) == BLK_OK);
    while (blk_diff_run(diff, 100000) != 1) {
    }
    blk_diff_destroy(diff);
    blk_snapshot_release(before);
}

// Lists -------------------------------------------------------------------------------------------

#define LIST_EVERY 16U // Letters for each one.

/// All of one file, whose name is as long as the list, in another order.
static void run_references_sort(growth_world *world, const growth_row *row) {
    uint32_t count = world->size / LIST_EVERY;
    (void)row;
    blk_reference *list = calloc(count, sizeof(*list));
    char *name = malloc(count);
    TEST_CHECK(list != NULL && name != NULL);
    (void)memset(name, 'a', count);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t line = (uint32_t)((uint64_t)at * 7919U % count);
        list[at] = (blk_reference){.file = {.text = (const uint8_t *)name, .text_bytes = count},
            .line = line,
            .line_end = line,
            .id = at};
    }
    uint32_t left = count;
    TEST_CHECK(blk_references_sort(list, count, &left) == BLK_OK);
    TEST_CHECK(left == count);
    free(name);
    free(list);
}

/// From one to the next one, all around and back.
static void run_references(growth_world *world, const growth_row *row) {
    const uint32_t count = world->size / LIST_EVERY;
    (void)row;
    blk_reference *list = calloc(count, sizeof(*list));
    TEST_CHECK(list != NULL);
    for (uint32_t at = 0; at < count; at += 1) {
        list[at] = (blk_reference){
            .file = piece_of("file:///main.c"), .line = at, .line_end = at, .unit_end = 1};
    }
    for (uint32_t is_next = 0; is_next < 2; is_next += 1) {
        uint32_t current = 0;
        for (uint32_t step = 0; step < count; step += 1) {
            TEST_CHECK(blk_references_next(list, count, current, is_next, &current) == BLK_OK);
        }
        TEST_CHECK(current == 0);
    }
    free(list);
}

static void run_problems(growth_world *world, const growth_row *row) {
    const uint32_t count = world->size / LIST_EVERY;
    (void)row;
    blk_problem *list = calloc(count, sizeof(*list));
    TEST_CHECK(list != NULL);
    for (uint32_t at = 0; at < count; at += 1) {
        list[at] = (blk_problem){.start = at, .end = at, .severity = 1};
    }
    for (uint32_t is_next = 0; is_next < 2; is_next += 1) {
        blk_problems_question question = {.current = 0, .is_next = is_next};
        for (uint32_t step = 0; step < count; step += 1) {
            TEST_CHECK(blk_problems_next(list, count, &question, &question.current) == BLK_OK);
        }
        TEST_CHECK(question.current == 0);
    }
    free(list);
}

// All the options of a choice of a snippet, as an app that lists them. Many times: to put the
// snippet in is not what is looked at here.
static void run_options(growth_world *world, const growth_row *row) {
    const uint32_t count = world->size / LIST_EVERY;
    (void)row;
    // `${1|v,v|}`, with a zero after it.
    static const char start[] = "${1|";
    static const char end[] = "|}";
    const size_t options = 2U * (size_t)count - 1U;
    char *text = calloc(options + sizeof(start) + sizeof(end), 1);
    TEST_CHECK(text != NULL);
    for (size_t at = 0; start[at] != 0; at += 1) text[at] = start[at];
    for (size_t at = 0; at < options; at += 1) text[4U + at] = at % 2U == 0 ? 'v' : ',';
    for (size_t at = 0; end[at] != 0; at += 1) text[4U + options + at] = end[at];
    const blk_snippet snippet = {.size = sizeof(snippet), .text = piece_of(text)};
    TEST_CHECK(blk_editor_snippet(world->editor, &snippet, NULL) == BLK_OK);
    free(text);
    for (uint32_t time = 0; time < 100U; time += 1) {
        blk_piece option = {.text = NULL};
        for (uint32_t at = 0; at < count; at += 1) {
            TEST_CHECK(blk_editor_snippet_option(world->editor, at, &option) == BLK_OK);
        }
        TEST_CHECK(blk_editor_snippet_option(world->editor, count, &option) == BLK_INVALID);
    }
}

// Proposals ---------------------------------------------------------------------------------------

#define KEYS_EVERY 125U // For 16 of them, and four times as many.

/// A line of blanks with the cursor at its end, and nothing else: colours and a view read the line
/// for each letter.
static blk_editor *blanks_open(growth_world *world, blk_document **document) {
    char *blanks = malloc(world->size);
    TEST_CHECK(blanks != NULL);
    memset(blanks, ' ', world->size);
    const blk_document_options text = {.size = sizeof(text),
        .allocator = app_allocator(&world->memory),
        .text = (const uint8_t *)blanks,
        .text_bytes = world->size,
        .text_bytes_max = UINT64_C(2) * world->size};
    TEST_CHECK(blk_document_create(&text, document) == BLK_OK);
    free(blanks);
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world->memory), .document = *document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
    const blk_selection end = {world->size, world->size};
    TEST_CHECK(blk_editor_select(editor, &end, 1, NULL) == BLK_OK);
    blk_editor_focus_set(editor, 1);
    return editor;
}

static void letters_type(blk_editor *editor, blk_completion *completion, const char *letters) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)letters,
        .text_bytes = strlen(letters)};
    TEST_CHECK(blk_editor_do(editor, &command, NULL) == BLK_OK);
    uint32_t line = 0;
    TEST_CHECK(blk_completion_tick(completion, &line) == BLK_NOTHING_TO_DO);
}

/// Many letters with proposals that a point opens. `flags` is how quick suggestions are.
static void run_proposals(growth_world *world, const growth_row *row) {
    const blk_allocator allocator = app_allocator(&world->memory);
    blk_document *document = NULL;
    blk_editor *editor = blanks_open(world, &document);
    const blk_picks_options picks = {
        .size = sizeof(picks), .selection = BLK_PICKS_RECENT, .allocator = allocator};
    blk_picks *picked = NULL;
    TEST_CHECK(blk_picks_create(&picks, &picked) == BLK_OK);
    blk_completion_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_completion_settings_usual(&settings) == BLK_OK);
    settings.quick_plain = row->flags;
    settings.quick_strings = row->flags;
    settings.quick_comments = row->flags;
    const blk_completion_options options = {.size = sizeof(options),
        .items_max = 100,
        .allocator = allocator,
        .editor = editor,
        .picks = picked,
        .settings = &settings};
    blk_completion *completion = NULL;
    TEST_CHECK(blk_completion_create(&options, &completion) == BLK_OK);
    const blk_piece opens = piece_of(".");
    TEST_CHECK(blk_completion_sources_set(completion, &opens, 1) == BLK_OK);
    for (uint32_t key = 0; key < world->size / KEYS_EVERY; key += 1) {
        letters_type(editor, completion, row->letters);
    }
    blk_completion_destroy(completion);
    blk_picks_destroy(picked);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// Suggestions -------------------------------------------------------------------------------------

#define SUGGESTION_BYTES 8U
#define SUGGESTIONS_EVERY 125U // For 16 of them, and four times as many.
#define SUGGESTION_END 1000U

/// `count` suggestions that write another word, and `end` letters after it. All of them can be
/// seen.
static void suggestions_give(
    blk_suggestions *suggestions, uint32_t count, blk_range replaced, uint32_t end) {
    const uint32_t bytes = SUGGESTION_BYTES + end;
    char *text = malloc((size_t)count * bytes);
    blk_suggestion *list = malloc(count * sizeof(blk_suggestion));
    TEST_CHECK(text != NULL && list != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        char *own = &text[(size_t)index * bytes];
        char word[SUGGESTION_BYTES + 1U];
        TEST_CHECK(snprintf(word, sizeof(word), "v%07u", index) == (int)SUGGESTION_BYTES);
        memcpy(own, word, SUGGESTION_BYTES);
        memset(&own[SUGGESTION_BYTES], 'a', end);
        list[index] = (blk_suggestion){.start = replaced.start,
            .end = replaced.end,
            .text = {.text = (const uint8_t *)own, .text_bytes = bytes},
            .id = index};
    }
    TEST_CHECK(blk_suggestions_set(suggestions, list, count, 0) == BLK_OK);
    free(list);
    free(text);
}

static blk_suggestions *suggestions_open(growth_world *world, uint32_t count, uint32_t end) {
    const blk_suggestions_options options = {.size = sizeof(options),
        .mode = BLK_SUGGESTIONS_SUBWORD_SMART,
        .allocator = app_allocator(&world->memory),
        .editor = world->editor,
        .count_max = count,
        .text_bytes_max = count * (SUGGESTION_BYTES + end)};
    blk_suggestions *suggestions = NULL;
    TEST_CHECK(blk_suggestions_create(&options, &suggestions) == BLK_OK);
    return suggestions;
}

static void suggestions_are(blk_suggestions *suggestions, uint32_t count) {
    blk_suggestions_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_suggestions_state_get(suggestions, 0, &state) == BLK_OK);
    TEST_CHECK(state.count == count && state.id == 0 && state.parts_count == 1);
    TEST_CHECK(state.parts[0].text.text_bytes == SUGGESTION_BYTES);
}

/// As many as the size, all different.
static void run_suggestions(growth_world *world, const growth_row *row) {
    (void)row;
    blk_suggestions *suggestions = suggestions_open(world, world->size, 0);
    suggestions_give(suggestions, world->size, (blk_range){0, 0}, 0);
    suggestions_are(suggestions, world->size);
    blk_suggestions_destroy(suggestions);
}

/// One look at suggestions that are after the blanks of a line, or with `command` in their place.
static blk_suggestions *asked;

static void prepare_seen(growth_world *world, const growth_row *row) {
    const uint32_t count = world->size / SUGGESTIONS_EVERY;
    asked = suggestions_open(world, count, 0);
    const uint64_t end = world->size;
    suggestions_give(asked, count, (blk_range){row->command == 0 ? end : 0, end}, 0);
}

static void run_seen(growth_world *world, const growth_row *row) {
    (void)row;
    suggestions_are(asked, world->size / SUGGESTIONS_EVERY);
    blk_suggestions_destroy(asked);
}

/// A suggestion that writes the line again, as some servers do, and a word after it.
static void suggestion_of_a_line(const growth_world *world) {
    const uint32_t bytes = world->size + SUGGESTION_BYTES;
    char *text = malloc(bytes);
    TEST_CHECK(text != NULL);
    (void)memset(text, ' ', world->size);
    (void)memset(&text[world->size], 'v', SUGGESTION_BYTES);
    const blk_suggestion one = {
        .end = world->size, .text = {.text = (const uint8_t *)text, .text_bytes = bytes}};
    TEST_CHECK(blk_suggestions_set(asked, &one, 1, 0) == BLK_OK);
    free(text);
}

/// The same suggestion at many cursors in the blanks of one line. The main one is the last of them.
/// With `flags`, it has the line too.
static void prepare_ghosts(growth_world *world, const growth_row *row) {
    prepare_wide(world, row);
    const uint32_t count = world->size / 2U;
    blk_selection *places = malloc(count * sizeof(blk_selection));
    TEST_CHECK(places != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t place = (uint64_t)(count - index) * 2U;
        places[index] = (blk_selection){.anchor = place, .cursor = place};
    }
    TEST_CHECK(blk_editor_select(world->editor, places, count, NULL) == BLK_OK);
    free(places);
    asked = suggestions_open(world, 1, row->flags == 0 ? 0 : world->size);
    if (row->flags != 0) {
        suggestion_of_a_line(world);
    } else {
        suggestions_give(asked, 1, (blk_range){world->size, world->size}, 0);
    }
}

/// Paints it at each of them, or accepts it with `command`.
static void run_ghosts(growth_world *world, const growth_row *row) {
    const uint64_t count = blk_editor_selections(world->editor, NULL, 0);
    TEST_CHECK(count == world->size / 2U);
    for (uint32_t cursor = 0; cursor < count && row->command == 0; cursor += 1) {
        blk_suggestions_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_suggestions_state_get(asked, cursor, &state) == BLK_OK);
        TEST_CHECK(state.count == 1 && state.parts_count == 1);
    }
    if (row->command != 0) {
        TEST_CHECK(blk_suggestions_accept(asked, BLK_SUGGESTIONS_ALL, NULL, 0, NULL) == BLK_OK);
    }
    blk_suggestions_destroy(asked);
}

/// What Tab does with an edit, with many selections in the blanks around the only letter of a line.
static blk_next_edit *offered;

static void prepare_tab(growth_world *world, const growth_row *row) {
    (void)row;
    const uint32_t middle = world->size / 2U;
    const uint32_t count = middle / 2U;
    const blk_edit letter = {
        .start = middle, .end = middle, .text = (const uint8_t *)"x", .text_bytes = 1};
    const blk_command command = {.size = sizeof(command), .edits = &letter, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    blk_selection *places = malloc(count * sizeof(blk_selection));
    TEST_CHECK(places != NULL);
    // From the last one to the first one.
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t place = (uint64_t)(count - 1U - index) * 2U;
        places[index] = (blk_selection){.anchor = place, .cursor = place + 1U};
    }
    TEST_CHECK(blk_editor_select(world->editor, places, count, NULL) == BLK_OK);
    free(places);
    TEST_CHECK(blk_editor_selections(world->editor, NULL, 0) == count);
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world->memory),
        .editor = world->editor,
        .boxes_max = 64};
    TEST_CHECK(blk_next_edit_create(&options, &offered) == BLK_OK);
    const blk_suggestion edit = {.start = middle,
        .end = middle + 1U,
        .text = {.text = (const uint8_t *)"y", .text_bytes = 1},
        .id = 1};
    TEST_CHECK(blk_next_edit_set(offered, &edit) == BLK_OK);
}

static void run_tab(growth_world *world, const growth_row *row) {
    (void)world;
    (void)row;
    TEST_CHECK(blk_next_edit_key(offered) == BLK_KEY_ACCEPT);
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    TEST_CHECK(blk_next_edit_show(offered, 0, &shown) == BLK_OK);
    TEST_CHECK(shown.boxes_count > 0);
    blk_next_edit_destroy(offered);
}

/// They write a word before the same letters, and say those too.
static void run_suggestions_with_an_end(growth_world *world, const growth_row *row) {
    (void)row;
    const uint32_t count = world->size / SUGGESTIONS_EVERY;
    blk_suggestions *suggestions = suggestions_open(world, count, SUGGESTION_END);
    suggestions_give(suggestions, count, (blk_range){0, SUGGESTION_END}, SUGGESTION_END);
    suggestions_are(suggestions, count);
    blk_suggestions_destroy(suggestions);
}

// Many cursors ------------------------------------------------------------------------------------

static void prepare_command(growth_world *world, uint32_t kind) {
    const blk_editor_command command = {.size = sizeof(command), .kind = kind};
    TEST_CHECK(blk_editor_do(world->editor, &command, NULL) == BLK_OK);
}

static void prepare_indent(growth_world *world, const growth_row *row) {
    (void)row;
    prepare_command(world, BLK_DO_INDENT);
}

/// A line above, and one blank before the text: Outdent asks what Enter does in the one above.
static void prepare_below(growth_world *world, const growth_row *row) {
    (void)row;
    const size_t bytes = (size_t)world->size + 2U;
    char *above = malloc(bytes);
    TEST_CHECK(above != NULL);
    memset(above, 'a', world->size);
    above[world->size] = '\n';
    above[world->size + 1U] = ' ';
    const blk_edit edit = {.text = (const uint8_t *)above, .text_bytes = bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    free(above);
}

/// A letter with each cursor. It leaves the line in as many pieces as there are.
static void prepare_letter(growth_world *world, const growth_row *row) {
    (void)row;
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"a",
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(world->editor, &command, NULL) == BLK_OK);
}

/// By the bytes, as an app that has an order of its own.
static int32_t lines_by_app(
    void *context, const uint8_t *a, uint64_t a_bytes, const uint8_t *b, uint64_t b_bytes) {
    (void)context;
    const int32_t order = memcmp(a, b, a_bytes < b_bytes ? a_bytes : b_bytes);
    if (order != 0) return order;
    return a_bytes < b_bytes ? -1 : a_bytes > b_bytes;
}

#define LINE_EVERY 64U // Letters of a long line for each one of the others.

/// The app sorts the lines in an editor of its own, and the first one is longer than all the others
/// together.
static void run_sort_by_app(growth_world *world, const growth_row *row) {
    const uint32_t bytes = world->size * LINE_EVERY;
    (void)row;
    char *line = malloc(bytes);
    TEST_CHECK(line != NULL);
    (void)memset(line, 'z', bytes);
    line[bytes - 1U] = '\n';
    const blk_edit edit = {.text = (const uint8_t *)line, .text_bytes = bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    free(line);
    const blk_editor_options options = {.size = sizeof(options),
        .line_bytes_max = bytes,
        .text_bytes_max = 1U << 22U,
        .allocator = app_allocator(&world->memory),
        .document = world->document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(editor, &settings) == BLK_OK);
    settings.compare = lines_by_app;
    TEST_CHECK(blk_editor_settings_set(editor, &settings) == BLK_OK);
    const blk_editor_command sort = {.size = sizeof(sort), .kind = BLK_DO_SORT_LINES};
    TEST_CHECK(blk_editor_do(editor, &sort, NULL) == BLK_OK);
    blk_editor_destroy(editor);
}

// Two directions ----------------------------------------------------------------------------------

#define MIXED_EVERY 64U // Bytes of the line, with a letter from right to left at the start of them.
#define MIXED_ROW "\xd7\x90"

/// A short line, and the one of the text with letters from right to left in every row.
static void prepare_mixed(growth_world *world, const growth_row *row) {
    (void)row;
    const uint32_t bytes = (uint32_t)blk_text_end(blk_document_text(world->document)).byte;
    const uint32_t count = 1U + (bytes / MIXED_EVERY);
    blk_edit *edits = malloc(count * sizeof(blk_edit));
    TEST_CHECK(edits != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        const char *text = index == 0 ? "x\n" MIXED_ROW : MIXED_ROW;
        const uint64_t at = (uint64_t)index * MIXED_EVERY;
        edits[index] = (blk_edit){
            .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    }
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    free(edits);
}

/// Where the letters of every row are. The first line changed, so the colours are the old ones.
static void run_runs(growth_world *world, const growth_row *row) {
    (void)row;
    const blk_edit edit = {.start = 0, .end = 0, .text = (const uint8_t *)"/*", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(world->view, &info) == BLK_OK);
    uint32_t ordered = 0;
    for (uint32_t at = 0; at < info.rows_count; at += 1) {
        blk_row_run runs[8];
        uint32_t count = 0;
        TEST_CHECK(blk_view_runs(world->view, at, 0, runs, 8, &count) == BLK_OK);
        ordered += count > 1 ? 1U : 0U;
    }
    TEST_CHECK(ordered > info.rows_count / 2U);
}

/// One for each word of the line.
static void prepare_hinted(growth_world *world, const growth_row *row) {
    prepare_mixed(world, row);
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    const uint32_t count = world->size / MARKS_EVERY;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t at = 2U + ((bytes - 2U) / MIXED_EVERY / 2U * index / count * MIXED_EVERY);
        const blk_hint hint = {.size = sizeof(hint), .start = at, .end = at, .text = piece_of(":")};
        blk_mark mark;
        TEST_CHECK(blk_view_hint_add(world->view, &hint, &mark) == BLK_OK);
    }
}

static blk_given *given;

static void prepare_given(growth_world *world, const growth_row *row) {
    prepare_mixed(world, row);
    const uint32_t bytes = (uint32_t)blk_text_end(blk_document_text(world->document)).byte;
    const uint32_t count = world->size;
    const blk_allocator allocator = app_allocator(&world->memory);
    TEST_CHECK(blk_given_create(&allocator, world->document, count, 0, &given) == BLK_OK);
    TEST_CHECK(blk_view_given_set(world->view, 0, given) == BLK_OK);
    blk_given_token *tokens = malloc(count * sizeof(blk_given_token));
    TEST_CHECK(tokens != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t at = 4U + (2U * index);
        tokens[index] = (blk_given_token){.start = at, .end = at + 1U, .value = index};
    }
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = count,
        .version = info.version,
        .end = bytes,
        .tokens = tokens};
    uint32_t left_out = 0;
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK);
    TEST_CHECK(left_out == 0);
    free(tokens);
}

static void run_given(growth_world *world, const growth_row *row) {
    run_runs(world, row);
    TEST_CHECK(blk_view_given_set(world->view, 0, NULL) == BLK_OK);
    blk_given_destroy(given);
}

/// The line is one row, and the pairs of brackets have lines across.
static void prepare_wide_mixed(growth_world *world, const growth_row *row) {
    prepare_mixed(world, row);
    prepare_wide(world, row);
}

static void run_guides(growth_world *world, const growth_row *row) {
    (void)row;
    const uint32_t most = 2U * world->size;
    blk_guide *guides = malloc(most * sizeof(blk_guide));
    TEST_CHECK(guides != NULL);
    blk_guides asked_guides = {.size = sizeof(asked_guides),
        .flags = BLK_GUIDES_PAIRS | BLK_GUIDES_ACROSS,
        .rows_count = 2,
        .guides = guides,
        .guides_max = most};
    TEST_CHECK(blk_view_guides(world->view, &asked_guides) == BLK_OK);
    TEST_CHECK(asked_guides.guides_count >= world->size / 2U && asked_guides.has_more == 0);
    free(guides);
}

/// What an app asks to paint the marks of a row, and the cursors in it: where the letters of each
/// one are, and where each place is.
static void run_boxes(growth_world *world, const growth_row *row) {
    (void)row;
    const uint64_t line = 2; // After the short one.
    const uint32_t count = world->size / 2U;
    uint64_t boxes_count = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t at = 4U * index;
        blk_row_box boxes[4];
        uint32_t found = 0;
        TEST_CHECK(blk_view_boxes(world->view, 1, (blk_row_range){.start = at, .end = at + 3U},
                       boxes, 4, &found) == BLK_OK);
        boxes_count += found;
    }
    TEST_CHECK(boxes_count >= count);
    for (uint32_t index = 0; index < count; index += 1) {
        blk_view_box box = {.size = sizeof(box)};
        // The letters from right to left take two bytes, and no place is inside of one.
        const uint64_t place = line + (4ULL * index) + (index % (MIXED_EVERY / 4U) == 0 ? 0U : 3U);
        const blk_result result = blk_view_box_get(world->view, place, 0, &box);
        TEST_CHECK(result == BLK_OK || result == BLK_INVALID);
        TEST_CHECK(box.row == 1U || result == BLK_INVALID);
    }
}

/// Another line has a direction of its own, and the one of the text has marks.
static void prepare_directed(growth_world *world, const growth_row *row) {
    run_marks(world, row);
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    const blk_edit edit = {
        .start = bytes, .end = bytes, .text = (const uint8_t *)"\nend", .text_bytes = 4};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    const blk_decoration_options options = {.size = sizeof(options),
        .start = bytes + 2U,
        .end = bytes + 3U,
        .decoration = {.flags = BLK_DECORATION_FROM_RIGHT}};
    blk_mark mark;
    TEST_CHECK(blk_decorations_add(world->decorations, &options, &mark) == BLK_OK);
}

/// Each line goes to the side of its first letter.
static void prepare_by_text(growth_world *world, const growth_row *row) {
    (void)row;
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_get(world->view, &settings) == BLK_OK);
    settings.direction = BLK_DIRECTION_BY_TEXT;
    TEST_CHECK(blk_view_settings_set(world->view, &settings) == BLK_OK);
}

static void prepare_grown(growth_world *world, const growth_row *row) {
    prepare_letter(world, row);
    prepare_command(world, BLK_DO_GROW);
}

/// A command that has nothing to do there, or that cannot be done, and has to say it soon.
static void run_refused(growth_world *world, const growth_row *row) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = row->command, .flags = row->flags, .way = row->way};
    const blk_result result = blk_editor_do(world->editor, &command, NULL);
    TEST_CHECK(result == BLK_NOTHING_TO_DO || result == BLK_INVALID);
}

/// The cursor goes from the start of its line to the first word.
static void prepare_word(growth_world *world, const growth_row *row) {
    (void)row;
    prepare_command(world, BLK_DO_HOME);
}

/// A letter in each line and the cursors before it, so that Backspace leaves one line of them.
static void prepare_starts(growth_world *world, const growth_row *row) {
    prepare_letter(world, row);
    prepare_command(world, BLK_DO_LINE_START);
}

// Together ----------------------------------------------------------------------------------------

#define TOGETHER_MESSAGE 1024U

static blk_together *joined[2];
static blk_document *joined_document;

static blk_together *together_open(
    growth_world *world, blk_document *document, uint64_t person, uint32_t flags) {
    const blk_together_limits limits = {.size = sizeof(limits),
        .runs_max = 1U << 16U,
        .edits_max = 1U << 16U,
        .kept_bytes_max = 1U << 20U,
        .inbox_bytes_max = 1U << 20U};
    const blk_together_options options = {.size = sizeof(options),
        .flags = flags,
        .allocator = app_allocator(&world->memory),
        .document = document,
        .limits = &limits,
        .session = 1,
        .person = person};
    blk_together *made = NULL;
    TEST_CHECK(blk_together_create(&options, &made) == BLK_OK);
    return made;
}

/// The text is one that somebody wrote, and each line of it is cut by a letter that came later.
static void prepare_together(growth_world *world, const growth_row *row) {
    (void)row;
    const blk_text *text = blk_document_text(world->document);
    joined[0] = together_open(world, world->document, 1, BLK_TOGETHER_STARTS);
    for (uint32_t line = world->size; line > 0; line -= 1) {
        uint64_t at = 0;
        uint64_t end = 0;
        TEST_CHECK(blk_text_line(text, line - 1U, &at, &end) == BLK_OK);
        const blk_edit letter = {
            .start = end, .end = end, .text = (const uint8_t *)"x", .text_bytes = 1};
        const blk_command command = {.size = sizeof(command), .edits = &letter, .count = 1};
        TEST_CHECK(at <= end && blk_document_edit(world->document, &command, NULL) == BLK_OK);
    }
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world->memory),
        .text_bytes_max = 1U << 22U};
    TEST_CHECK(blk_document_create(&options, &joined_document) == BLK_OK);
    joined[1] = together_open(world, joined_document, 2, 0);
}

static void together_end(void) {
    for (uint32_t index = 0; index < 2; index += 1) {
        TEST_CHECK(blk_together_destroy(joined[index]) == BLK_OK);
    }
    TEST_CHECK(blk_document_destroy(joined_document) == BLK_OK);
}

/// All of it for somebody new, in many messages. With `command`, they join it too.
static void run_newcomer(growth_world *world, const growth_row *row) {
    uint8_t message[TOGETHER_MESSAGE];
    const blk_piece nothing = {.text = NULL};
    uint64_t from = 0;
    uint64_t size = 0;
    uint64_t told = 0;
    while (blk_together_missing(joined[0], nothing, &from, message, sizeof(message), &size) ==
           BLK_OK) {
        told += size;
        if (row->command == 0) continue;
        TEST_CHECK(blk_together_receive(joined[1], message, size, 0) == BLK_OK);
        blk_together_answer answer = {.is_more = 1};
        while (answer.is_more != 0) {
            answer = (blk_together_answer){.size = sizeof(answer)};
            TEST_CHECK(blk_together_step(joined[1], 0, &answer) == BLK_OK);
        }
    }
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    TEST_CHECK(told > bytes);
    TEST_CHECK(row->command == 0 || blk_text_end(blk_document_text(joined_document)).byte == bytes);
    together_end();
}

// The table ---------------------------------------------------------------------------------------

// The last argument starts with the name of the command, or of the function after `run_`.
#define ROW(name_, text_, cursors_, limit_, rest_)                                                 \
    .name = (name_), .text = GROWTH_##text_, .cursors = GROWTH_##cursors_,                         \
    .limit = GROWTH_##limit_, .limit_rest = GROWTH_##rest_
#define DO(name_, text_, cursors_, limit_, rest_, ...)                                             \
    {ROW(name_, text_, cursors_, limit_, rest_), .command = BLK_DO_##__VA_ARGS__}
#define RUN(name_, text_, cursors_, limit_, rest_, ...)                                            \
    {ROW(name_, text_, cursors_, limit_, rest_), .run = run_##__VA_ARGS__}
/// It has a file of its own, so the text of the table stays as it was.
#define LARGE(name_, run_)                                                                         \
    {ROW(name_, SAME, START, AS_MUCH, AS_MUCH), .run = growth_large_##run_, .is_still = true}
#define TYPED .flags = BLK_HOW_KEYBOARD, .letters

// Lists ------------------------------------------------------------------------------------------

/// The marks of one line that repeats the letters of the row, and none of them is a heading.
static void run_headings(growth_world *world, const growth_row *row) {
    const size_t letters = strlen(row->letters);
    const size_t text_bytes = letters * world->size;
    uint8_t *text = malloc(text_bytes);
    TEST_CHECK(text != NULL);
    for (size_t at = 0; at < text_bytes; at += 1) text[at] = (uint8_t)row->letters[at % letters];
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world->memory),
        .text = text,
        .text_bytes = text_bytes,
        .text_bytes_max = text_bytes};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_headings_options marks = {.size = sizeof(marks),
        .flags = BLK_HEADINGS_MARKS,
        .allocator = app_allocator(&world->memory),
        .pattern = piece_of("x|(?<label>\\*/)")};
    blk_headings *headings = NULL;
    TEST_CHECK(blk_headings_create(&marks, &headings) == BLK_OK);
    TEST_CHECK(
        blk_headings_open(headings, blk_document_text(document), world->languages, 0) == BLK_OK);
    blk_heading heading;
    TEST_CHECK(blk_headings_next(headings, UINT32_MAX, &heading) == BLK_NOTHING_TO_DO);
    blk_headings_destroy(headings);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    free(text);
}

/// Symbols and problems that are all in the same place. `command` is how many symbols there are one
/// inside of another before the next one starts again outside.
static void run_outline(growth_world *world, const growth_row *row) {
    blk_symbol *symbols = malloc(world->size * sizeof(*symbols));
    blk_outline_mark *marks = malloc(world->size * sizeof(*marks));
    TEST_CHECK(symbols != NULL && marks != NULL);
    for (uint32_t index = 0; index < world->size; index += 1) {
        symbols[index] = (blk_symbol){.start = 0, .end = 10, .depth = index % row->command};
        marks[index] = (blk_outline_mark){.start = 0, .end = 10, .severity = 8};
    }
    TEST_CHECK(blk_symbols_mark(symbols, world->size, marks, world->size) == BLK_OK);
    TEST_CHECK(symbols[row->command - 1U].marks == world->size);
    free(marks);
    free(symbols);
}

const growth_row growth_rows[] = {
    // One cursor in a text of any size. Later the folds are joined again, some steps for each one.
    DO("type a letter", CODE, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "a"),
    DO("type a letter at the start", CODE, START, HARDLY, AS_MUCH, TYPE, TYPED = "a"),
    DO("type a letter at the end", CODE, END, HARDLY, AS_MUCH, TYPE, TYPED = "a"),
    DO("type a line break", CODE, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "\n"),
    DO("type a bracket", CODE, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "{"),
    DO("type a quote", CODE, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "\""),
    DO("open a comment", CODE, START, HARDLY, AS_MUCH, TYPE, TYPED = "/* "),
    DO("type in a comment", COMMENT, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "a"),
    DO("type between blank lines", BLANK, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "a"),
    DO("break a blank line", BLANK, MIDDLE, HARDLY, AS_MUCH, TYPE, TYPED = "\n"),
    DO("type inside of many brackets", NEST, MIDDLE, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("close inside of many brackets", NEST, MIDDLE, AS_MUCH, AS_MUCH, TYPE, TYPED = "}"),
    DO("delete to the left", CODE, MIDDLE, HARDLY, AS_MUCH, DELETE_LEFT),
    DO("delete a line", CODE, MIDDLE, HARDLY, AS_MUCH, DELETE_LINES),
    DO("move a line down", CODE, MIDDLE, HARDLY, AS_MUCH, MOVE_LINES, .flags = BLK_HOW_DOWN),
    DO("down", CODE, MIDDLE, HARDLY, HARDLY, DOWN),
    DO("a page down", CODE, MIDDLE, HARDLY, HARDLY, DOWN, .flags = BLK_HOW_PAGED),
    DO("to the bottom", CODE, MIDDLE, HARDLY, HARDLY, BOTTOM),
    DO("to the bracket", CODE, START, HARDLY, HARDLY, BRACKET_JUMP),
    DO("to the bracket of all", NEST, START, HARDLY, HARDLY, BRACKET_JUMP),
    DO("to the next blank line", CODE, MIDDLE, AS_MUCH, HARDLY, BLANK_AFTER),
    DO("grow the selection", CODE, MIDDLE, HARDLY, HARDLY, GROW),
    // One long line.
    DO("type in a long line", LONG, MIDDLE, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("break a long line", LONG, MIDDLE, AS_MUCH, AS_MUCH, TYPE, TYPED = "\n"),
    DO("a word left in a long line", LONG, MIDDLE, AS_MUCH, HARDLY, WORD_LEFT),
    DO("delete a word of a long line", LONG, MIDDLE, AS_MUCH, AS_MUCH, WORD_DELETE_LEFT),
    DO("type in a long word", LETTERS, MIDDLE, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("delete a long word", LETTERS, END, AS_MUCH, AS_MUCH, WORD_DELETE_LEFT),
    DO("grow in a long line", LONG, MIDDLE, AS_MUCH, HARDLY, GROW),
    // The whole text. The language has no `indentationRules`, so nothing indents it by them.
    DO("type over all", CODE, ALL, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("put brackets around all", CODE, ALL, AS_MUCH, AS_MUCH, TYPE, TYPED = "("),
    DO("indent all", CODE, ALL, AS_MUCH, AS_MUCH, INDENT),
    DO("outdent all", CODE, ALL, AS_MUCH, AS_MUCH, OUTDENT),
    DO("comment all", CODE, ALL, AS_MUCH, AS_MUCH, LINE_COMMENT),
    DO("a comment around all", CODE, ALL, AS_MUCH, AS_MUCH, BLOCK_COMMENT),
    DO("trim all", CODE, ALL, AS_MUCH, AS_MUCH, TRIM_WHITESPACE),
    DO("sort all", CODE, ALL, AS_MUCH, AS_MUCH, SORT_LINES),
    DO("delete the lines that are repeated", SAME, ALL, AS_MUCH, AS_MUCH, DELETE_DUPLICATES),
    RUN("sort by the app, with a long line", SAME, START, AS_MUCH, AS_MUCH, sort_by_app),
    DO("turn the lines around", CODE, ALL, AS_MUCH, AS_MUCH, REVERSE_LINES),
    DO("join all", CODE, ALL, AS_MUCH, AS_MUCH, JOIN_LINES),
    DO("copy all the lines", CODE, ALL, AS_MUCH, AS_MUCH, COPY_LINES, .flags = BLK_HOW_DOWN),
    DO("all in capitals", CODE, ALL, AS_MUCH, AS_MUCH, CASE, .way = BLK_CASE_UPPER),
    DO("all in snake case", CODE, ALL, AS_MUCH, AS_MUCH, CASE, .way = BLK_CASE_SNAKE),
    DO("tabs for the spaces of all", CODE, ALL, AS_MUCH, AS_MUCH, INDENTATION_TO_TABS),
    DO("a cursor at the end of each line", CODE, ALL, AS_MUCH, AS_MUCH, ADD_LINE_ENDS),
    // A cursor in each line.
    DO("type with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("break with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "\n"),
    DO("a quote with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "\""),
    DO("a bracket with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "("),
    DO("close with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "}"),
    DO("tab with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, TAB),
    DO("delete with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, DELETE_LEFT),
    DO("delete words with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, WORD_DELETE_RIGHT),
    DO("delete the lines of many cursors", CODE, LINES, AS_MUCH, AS_MUCH, DELETE_LINES),
    DO("move the lines of many cursors", CODE, LINES, AS_MUCH, AS_MUCH, MOVE_LINES),
    DO("comment with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, LINE_COMMENT),
    DO("a line after many cursors", CODE, LINES, AS_MUCH, AS_MUCH, LINE_AFTER),
    DO("indent with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, INDENT),
    DO("change the case with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, CASE,
        .way = BLK_CASE_UPPER),
    DO("copy the lines of many cursors", CODE, LINES, AS_MUCH, AS_MUCH, COPY_LINES,
        .flags = BLK_HOW_DOWN),
    DO("many cursors to the right", CODE, LINES, AS_MUCH, HARDLY, RIGHT),
    DO("many cursors down", CODE, LINES, AS_MUCH, HARDLY, DOWN),
    DO("many cursors to the word", CODE, LINES, AS_MUCH, HARDLY, WORD_RIGHT),
    DO("many cursors to their brackets", CODE, LINES, AS_MUCH, HARDLY, BRACKET_JUMP),
    DO("many cursors grow", CODE, LINES, AS_MUCH, HARDLY, GROW),
    DO("many cursors in blank lines", BLANK, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("tab in many blank lines", BLANK, LINES, AS_MUCH, AS_MUCH, TAB),
    DO("many cursors inside of brackets", NEST, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("many cursors break inside of brackets", NEST, LINES, AS_MUCH, AS_MUCH, TYPE, TYPED = "\n"),
    RUN("paste with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, paste),
    DO("paste a whole line with many cursors", CODE, LINES, AS_MUCH, AS_MUCH, PASTE,
        .flags = BLK_HOW_WHOLE_LINE_TEXT, .letters = "copied\n"),
    // Many cursors in one line.
    DO("many cursors in one line", LONG, WORDS, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("a quote with many in one line", LONG, WORDS, AS_MUCH, AS_MUCH, TYPE, TYPED = "\""),
    DO("break with many in one line", LONG, WORDS, AS_MUCH, AS_MUCH, TYPE, TYPED = "\n"),
    DO("delete words with many in one line", LONG, WORDS, AS_MUCH, AS_MUCH, WORD_DELETE_LEFT),
    DO("many in one line to the word", LONG, WORDS, AS_MUCH, HARDLY, WORD_RIGHT),
    DO("many in one line down", LONG, WORDS, AS_MUCH, HARDLY, DOWN),
    DO("many in one word to the next", LETTERS, WORDS, AS_MUCH, HARDLY, WORD_RIGHT),
    DO("many in one word to its end", LETTERS, WORDS, AS_MUCH, HARDLY, WORD_RIGHT,
        .way = BLK_WORD_END),
    DO("many in one word to its start", LETTERS, WORDS, AS_MUCH, HARDLY, WORD_LEFT),
    DO("many in one word to its next part", LETTERS, WORDS, AS_MUCH, HARDLY, WORD_RIGHT,
        .way = BLK_WORD_PART),
    DO("many in one word to its last part", LETTERS, WORDS, AS_MUCH, HARDLY, WORD_LEFT,
        .way = BLK_WORD_PART),
    DO("many in one word delete to its start", LETTERS, WORDS, AS_MUCH, AS_MUCH, WORD_DELETE_LEFT),
    DO("many in one word delete to its end", LETTERS, WORDS, AS_MUCH, AS_MUCH, WORD_DELETE_RIGHT),
    DO("many in one word delete its parts", LETTERS, WORDS, AS_MUCH, AS_MUCH, WORD_DELETE_LEFT,
        .way = BLK_WORD_PART),
    DO("many in one word delete it", LETTERS, WORDS, AS_MUCH, AS_MUCH, DELETE_WORD),
    DO("many between blanks to the word", SPACES, WORDS, AS_MUCH, HARDLY, WORD_LEFT),
    DO("many between blanks delete them", SPACES, WORDS, AS_MUCH, AS_MUCH, WORD_DELETE_LEFT,
        .flags = BLK_HOW_SPACING),
    DO("many between blanks delete all", SPACES, WORDS, AS_MUCH, AS_MUCH, DELETE_WORD),
    DO("many between signs to the word", SIGNS, WORDS, AS_MUCH, HARDLY, WORD_RIGHT,
        .way = BLK_WORD_ACCESSIBLE),
    DO("many in one line grow", LONG, WORDS, AS_MUCH, HARDLY, GROW),
    // Every cursor is in the indentation of the same line, which is one row.
    DO("many in the blanks left by stops", SPACES, WORDS, AS_MUCH, AS_MUCH, LEFT,
        .prepare = prepare_sticky),
    DO("many in the blanks right by stops", SPACES, WORDS, AS_MUCH, AS_MUCH, RIGHT,
        .prepare = prepare_sticky),
    DO("many in the blanks home", SPACES, WORDS, AS_MUCH, AS_MUCH, HOME, .prepare = prepare_wide),
    DO("many in the blanks end", SPACES, WORDS, AS_MUCH, AS_MUCH, END, .prepare = prepare_wide),
    DO("many in the blanks half a line left", SPACES, WORDS, AS_MUCH, AS_MUCH, LEFT_HALF,
        .prepare = prepare_wide),
    DO("many in the blanks half a line right", SPACES, WORDS, AS_MUCH, AS_MUCH, RIGHT_HALF,
        .prepare = prepare_wide),
    DO("many in the blanks the first text", SPACES, WORDS, AS_MUCH, AS_MUCH, ROW_FIRST_TEXT,
        .prepare = prepare_wide),
    DO("many in the blanks the last text", SPACES, WORDS, AS_MUCH, AS_MUCH, ROW_LAST_TEXT,
        .prepare = prepare_wide),
    DO("many in the blanks delete left", SPACES, WORDS, AS_MUCH, AS_MUCH, DELETE_LEFT,
        .prepare = prepare_wide),
    DO("many in the blanks delete right by stops", SPACES, WORDS, AS_MUCH, AS_MUCH, DELETE_RIGHT,
        .prepare = prepare_sticky),
    DO("many after a letter the last text", ENDS, WORDS, AS_MUCH, AS_MUCH, ROW_LAST_TEXT),
    DO("many after a letter to the blank line", ENDS, WORDS, AS_MUCH, HARDLY, BLANK_BEFORE),
    DO("many to the blank line after them", BLOCKS, LINES, AS_MUCH, HARDLY, BLANK_AFTER),
    DO("many to the blank line before them", BLOCKS, LINES, AS_MUCH, HARDLY, BLANK_BEFORE),
    DO("many in one line comment it", LONG, WORDS, AS_MUCH, AS_MUCH, LINE_COMMENT),
    DO("many in one line indent it", LONG, WORDS, AS_MUCH, AS_MUCH, INDENT),
    DO("a comment for each one in one line", LONG, WORDS, AS_MUCH, AS_MUCH, BLOCK_COMMENT),
    DO("the same without colours", LONG, WORDS, AS_MUCH, AS_MUCH, BLOCK_COMMENT,
        .flags = BLK_HOW_WITHOUT_TOKENS),
    DO("many inside of one comment", LETTERS, WORDS, AS_MUCH, AS_MUCH, BLOCK_COMMENT,
        .prepare = prepare_commented),
    DO("many in the only line down", LONG, WORDS, AS_MUCH, HARDLY, DOWN, .prepare = prepare_wide),
    DO("outdent what many in one line indented", LONG, WORDS, AS_MUCH, AS_MUCH, OUTDENT,
        .prepare = prepare_indent),
    DO("outdent many in one line below another", PAIRS, WORDS, AS_MUCH, AS_MUCH, OUTDENT,
        .prepare = prepare_below),
    DO("a line before each one in one line", LONG, WORDS, AS_MUCH, AS_MUCH, LINE_BEFORE),
    DO("a quote with many after a letter", SPACES, WORDS, AS_MUCH, AS_MUCH, TYPE,
        .prepare = prepare_letter, TYPED = "\""),
    DO("a bracket with many after a letter", SPACES, WORDS, AS_MUCH, AS_MUCH, TYPE,
        .prepare = prepare_letter, TYPED = "("),
    DO("many grow after a letter", SPACES, WORDS, AS_MUCH, HARDLY, GROW, .prepare = prepare_letter),
    DO("many shrink after a letter", SPACES, WORDS, AS_MUCH, HARDLY, SHRINK,
        .prepare = prepare_grown),
    DO("the next match of many in one word", LETTERS, WORDS, AS_MUCH, HARDLY, ADD_NEXT_MATCH),
    DO("the next match of many between blanks", SPACES, WORDS, AS_MUCH, HARDLY, ADD_NEXT_MATCH,
        .is_still = true),
    RUN("capitals for many in one word", LETTERS, WORDS, AS_MUCH, HARDLY, refused,
        .command = BLK_DO_CASE, .way = BLK_CASE_UPPER, .is_still = true),
    RUN("snake case for many in one word", LETTERS, WORDS, AS_MUCH, HARDLY, refused,
        .command = BLK_DO_CASE, .way = BLK_CASE_SNAKE, .is_still = true),
    RUN("capitals for many between blanks", SPACES, WORDS, AS_MUCH, HARDLY, refused,
        .command = BLK_DO_CASE, .way = BLK_CASE_UPPER, .is_still = true),
    DO("break with many after a letter", LONG, WORDS, AS_MUCH, AS_MUCH, TYPE,
        .prepare = prepare_letter, TYPED = "\n"),
    DO("paste two lines with many after a letter", LONG, WORDS, AS_MUCH, AS_MUCH, PASTE,
        .prepare = prepare_letter, TYPED = "p\nq"),
    DO("join many lines into one", BLANK, LINES, AS_MUCH, AS_MUCH, DELETE_LEFT,
        .prepare = prepare_starts),
    DO("type with many cursors given backwards", CODE, BACK, AS_MUCH, AS_MUCH, TYPE, TYPED = "a"),
    DO("many blank lines down in Ruby", BLANKS, LINES, AS_MUCH, AS_MUCH, MOVE_LINES,
        .flags = BLK_HOW_DOWN, .is_ruby = true),
    DO("many blank lines up in Ruby", BLANKS, LINES, AS_MUCH, AS_MUCH, MOVE_LINES, .is_ruby = true),
    DO("a quote for many between blanks", SPACES, WORDS, AS_MUCH, AS_MUCH, TYPE, TYPED = "\""),
    DO("take out many pairs of one line", PAIRS, WORDS, AS_MUCH, AS_MUCH, BRACKET_REMOVE,
        .is_in_turns = true),
    DO("all the matches", SAME, MIDDLE, AS_MUCH, AS_MUCH, SELECT_MATCHES, .prepare = prepare_word),
    // Find.
    RUN("many zones in a line", CODE, START, AS_MUCH, HARDLY, zones, .is_still = true),
    RUN("many zones before the first row", CODE, START, AS_MUCH, HARDLY, zones,
        .flags = BLK_ZONE_IS_FIRST, .is_still = true),
    RUN("undo and redo of many steps", CODE, START, AS_MUCH, AS_MUCH, steps,
        .prepare = prepare_steps),
    RUN("search", CODE, MIDDLE, AS_MUCH, HARDLY, search, .letters = "value", .is_still = true),
    RUN("search a long text", CODE, MIDDLE, AS_MUCH, HARDLY, search_long,
        .flags = BLK_FINDING_MATCHING_CASE, .is_still = true),
    RUN("search a long text in any case", CODE, MIDDLE, AS_MUCH, HARDLY, search_long,
        .is_still = true),
    RUN("search what is nearly in every place", LETTERS, MIDDLE, AS_MUCH, HARDLY, search_nearly,
        .flags = BLK_FINDING_MATCHING_CASE, .is_still = true),
    RUN("search what is nearly in every place in any case", LETTERS, MIDDLE, AS_MUCH, HARDLY,
        search_nearly, .is_still = true),
    RUN("search a pattern", CODE, MIDDLE, AS_MUCH, HARDLY, search, .flags = BLK_FINDING_REGEX,
        .letters = "\\w+\\d(?=\\()", .is_still = true),
    RUN("search a pattern over lines", BLANK, MIDDLE, AS_MUCH, HARDLY, search,
        .flags = BLK_FINDING_REGEX, .letters = "\\n+x", .is_still = true),
    RUN("search in a long word", LETTERS, MIDDLE, AS_MUCH, HARDLY, search,
        .flags = BLK_FINDING_REGEX, .letters = "a+b", .is_still = true),
    RUN("the next match", CODE, MIDDLE, HARDLY, HARDLY, find, .prepare = prepare_find,
        .command = BLK_FINDING_NEXT, .letters = "value"),
    RUN("replace one", CODE, MIDDLE, AS_MUCH, AS_MUCH, find, .prepare = prepare_find,
        .command = BLK_FINDING_REPLACE, .letters = "value"),
    RUN("replace all", CODE, MIDDLE, AS_MUCH, AS_MUCH, find, .prepare = prepare_find,
        .command = BLK_FINDING_REPLACE_ALL, .letters = "value"),
    RUN("replace all of a line", LONG, MIDDLE, AS_MUCH, AS_MUCH, find, .prepare = prepare_find,
        .command = BLK_FINDING_REPLACE_ALL, .letters = "word"),
    RUN("select all the matches", CODE, MIDDLE, AS_MUCH, AS_MUCH, find, .prepare = prepare_find,
        .command = BLK_FINDING_SELECT_ALL, .letters = "value"),
    // Folds, the view and marks.
    RUN("fold all", CODE, MIDDLE, AS_MUCH, AS_MUCH, folds, .command = BLK_FOLDS_DO_FOLD_ALL),
    RUN("unfold all", CODE, MIDDLE, AS_MUCH, AS_MUCH, folds, .prepare = prepare_folded,
        .command = BLK_FOLDS_DO_UNFOLD_ALL),
    RUN("fold one", CODE, MIDDLE, HARDLY, AS_MUCH, folds, .command = BLK_FOLDS_DO_FOLD),
    DO("type with all folded", CODE, START, HARDLY, AS_MUCH, TYPE, .prepare = prepare_folded,
        TYPED = "a"),
    RUN("scroll", CODE, START, HARDLY, HARDLY, scroll),
    RUN("scroll in a long line", LONG, START, AS_MUCH, HARDLY, scroll),
    RUN("another width", CODE, START, AS_MUCH, AS_MUCH, narrow),
    RUN("many marks", CODE, START, AS_MUCH, HARDLY, marks, .is_still = true),
    DO("type before many marks", CODE, START, HARDLY, AS_MUCH, TYPE, .prepare = run_marks,
        TYPED = "a"),
    DO("type over many marks", CODE, ALL, AS_MUCH, AS_MUCH, TYPE, .prepare = run_marks,
        TYPED = "a"),
    RUN("diff", CODE, START, AS_MUCH, AS_MUCH, diff),
    RUN("diff of equal lines", SAME, START, AS_MUCH, AS_MUCH, diff, .flags = BLK_DIFF_MOVES),
    // Lists of the app.
    RUN("go through all the references", CODE, START, AS_MUCH, HARDLY, references,
        .is_still = true),
    RUN("sort the references of one file", CODE, START, AS_MUCH, HARDLY, references_sort,
        .is_still = true),
    RUN("go through all the problems", CODE, START, AS_MUCH, HARDLY, problems, .is_still = true),
    RUN("list the options of a snippet", CODE, START, AS_MUCH, AS_MUCH, options),
    // Proposals and suggestions.
    RUN("letters that open no proposals", CODE, START, AS_MUCH, HARDLY, proposals,
        .flags = BLK_QUICK_OFF, .letters = "x", .is_still = true),
    RUN("numbers that open no proposals", CODE, START, AS_MUCH, HARDLY, proposals,
        .flags = BLK_QUICK_ON, .letters = "1", .is_still = true),
    RUN("many suggestions", CODE, START, AS_MUCH, HARDLY, suggestions, .is_still = true),
    RUN("suggestions with the same end", LETTERS, START, AS_MUCH, HARDLY, suggestions_with_an_end,
        .is_still = true),
    RUN("suggestions after many blanks", SPACES, END, AS_MUCH, HARDLY, seen,
        .prepare = prepare_seen, .is_still = true),
    RUN("a suggestion at many between blanks", SPACES, END, AS_MUCH, HARDLY, ghosts,
        .prepare = prepare_ghosts, .is_still = true),
    RUN("accept it at many between blanks", SPACES, END, AS_MUCH, AS_MUCH, ghosts,
        .prepare = prepare_ghosts, .command = 1),
    RUN("a suggestion of a whole line at many", SPACES, END, AS_MUCH, HARDLY, ghosts,
        .prepare = prepare_ghosts, .flags = 1, .is_still = true),
    RUN("accept a whole line at many", SPACES, END, AS_MUCH, AS_MUCH, ghosts,
        .prepare = prepare_ghosts, .flags = 1, .command = 1),
    RUN("suggestions over many blanks", SPACES, END, AS_MUCH, HARDLY, seen, .prepare = prepare_seen,
        .command = 1, .is_still = true),
    RUN("Tab with an edit and many in the blanks", SPACES, MIDDLE, AS_MUCH, AS_MUCH, tab,
        .prepare = prepare_tab, .is_still = true),
    // Text from right to left. The first ones have lines that are ordered row by row.
    RUN("order rows with old colours", SIGNS, START, AS_MUCH, AS_MUCH, runs,
        .prepare = prepare_mixed, .bidi = 1000),
    RUN("order rows with hints", SIGNS, START, AS_MUCH, AS_MUCH, runs, .prepare = prepare_hinted,
        .bidi = 1000),
    RUN("order rows with given tokens", SIGNS, START, AS_MUCH, AS_MUCH, given,
        .prepare = prepare_given, .bidi = 1000),
    RUN("guides of a row in two directions", APART, START, AS_MUCH, AS_MUCH, guides,
        .prepare = prepare_wide_mixed, .bidi = 100000, .is_still = true),
    RUN("boxes and cursors of a row in two directions", SIGNS, START, AS_MUCH, AS_MUCH, boxes,
        .prepare = prepare_wide_mixed, .bidi = 100000, .is_still = true),
    DO("many left, and a line has a direction", LONG, WORDS, AS_MUCH, HARDLY, LEFT,
        .prepare = prepare_directed, .bidi = 10000),
    DO("many left in a line without letters", SIGNS, WORDS, AS_MUCH, HARDLY, LEFT,
        .prepare = prepare_by_text, .bidi = 20000),
    // Vim.
    RUN("Vim: x", CODE, MIDDLE, HARDLY, AS_MUCH, vim, .letters = "x"),
    RUN("Vim: dd", CODE, MIDDLE, HARDLY, AS_MUCH, vim, .letters = "dd"),
    RUN("Vim: insert", CODE, MIDDLE, HARDLY, AS_MUCH, vim, .letters = "iab<Esc>"),
    RUN("Vim: G", CODE, START, HARDLY, HARDLY, vim, .letters = "G"),
    RUN("Vim: w with a count", CODE, START, AS_MUCH, HARDLY, vim, .letters = "#w"),
    RUN("Vim: } with a count", BLANK, START, AS_MUCH, HARDLY, vim, .letters = "#}",
        .is_still = true),
    RUN("Vim: ( with a count", CODE, END, AS_MUCH, HARDLY, vim, .letters = "#(", .is_still = true),
    RUN("Vim: gj with a count", LONG, START, HARDLY, HARDLY, vim, .letters = "100gj"),
    RUN("Vim: % of all", NEST, START, AS_MUCH, HARDLY, vim, .letters = "$%"),
    RUN("Vim: f to no letter that is seen", CODE, MIDDLE, HARDLY, HARDLY, vim, .letters = "f~",
        .prepare = prepare_finds, .is_still = true),
    RUN("Vim: ggdG", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "ggdG"),
    RUN("Vim: yank and put all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "ggyGP"),
    RUN("Vim: a letter many times", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "#ia<Esc>"),
    RUN("Vim: many lines", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "#oa<Esc>"),
    RUN("Vim: put many times", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "yl#p"),
    RUN("Vim: indent all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "gg=G"),
    RUN("Vim: indent many brackets", NEST, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "gg=G"),
    RUN("Vim: shift all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "gg<gt>G"),
    RUN("Vim: join all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "ggVGJ"),
    RUN("Vim: capitals", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "ggVGU"),
    RUN("Vim: a block", CODE, START, AS_MUCH, AS_MUCH, vim, .letters = "<C-v>GIab<Esc>"),
    RUN("Vim: format all", SAME, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "gggqG"),
    RUN("Vim: numbers of all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "ggVGg<C-a>"),
    RUN("Vim: :s of all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = ":%s/value/x/g<CR>"),
    RUN("Vim: :s that joins all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/^ *\\|\\n/x/g<CR>"),
    RUN("Vim: :s that sees the line before", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/value\\|\\(x.*\\n\\)\\@<lt>= /x/<CR>"),
    RUN("Vim: undo of all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/value/x/g<CR>u<C-r>u"),
    RUN("Vim: the last line back", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/value/s//x/g<CR>UU"),
    RUN("Vim: to a moment and back", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/value/x/g<CR>:%s/x/y/g<CR>:earlier 1h<CR>:later 1h<CR>g-g+"),
    RUN("Vim: :s of a long line", LONG, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":s/word/x/g<CR>"),
    RUN("Vim: :s of all, asking", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/value/x/gc<CR>a"),
    RUN("Vim: :g deletes", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = ":g/value/d<CR>"),
    RUN("Vim: :g runs keys", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/value/normal Ab<CR>"),
    RUN("Vim: :normal of all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = ":%normal Ab<CR>"),
    RUN("Vim: :normal of all, with the last line again", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":s/$/b/<CR>:%normal @:<CR>"),
    RUN("Vim: :normal of all with many marks", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .prepare = prepare_marks, .letters = ":%normal Ib<CR>"),
    RUN("Vim: :s of a long line with many marks", LONG, START, AS_MUCH, AS_MUCH, vim,
        .prepare = prepare_marks, .letters = ":s/word/x/g<CR>"),
    RUN("Vim: :normal of all after many changes", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .prepare = prepare_changes, .letters = ":%normal Ib<CR>"),
    RUN("Vim: g; to the first of many changes", CODE, MIDDLE, HARDLY, HARDLY, vim,
        .prepare = prepare_changes, .letters = "G99g;"),
    // Which halves make a flag depends on all the ones before, and each step back asks for it.
    RUN("Vim: b over flags", FLAGS, END, AS_MUCH, AS_MUCH, vim, .letters = "b"),
    RUN("Vim: ge over flags", FLAGS, END, AS_MUCH, AS_MUCH, vim, .letters = "ge"),
    RUN("Vim: F over flags", FLAGS, END, AS_MUCH, AS_MUCH, vim, .letters = "Fx"),
    RUN("Vim: h over flags with a count", FLAGS, END, AS_MUCH, AS_MUCH, vim, .letters = "#h"),
    RUN("Vim: a quote before flags", FLAGS, END, AS_MUCH, AS_MUCH, vim,
        .letters = "A\"<Esc>I\"<Esc>$hci\"a<Esc>"),
    RUN("Vim: a bracket before flags", FLAGS, END, AS_MUCH, AS_MUCH, vim, .letters = "[("),
    RUN("Vim: gF in a long line", LONG, END, AS_MUCH, AS_MUCH, vim, .letters = "gF"),
    RUN("Vim: gx of all lines", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "ggVGgx"),
    RUN("Vim: a pair in each line", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%normal A(x)<CR>", .prepare = prepare_pairs),
    RUN("Vim: a pair in each line, without colours", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%normal A(x)<CR>", .prepare = prepare_pairs, .flags = 1),
    RUN("Vim: a pair in each line before a bracket", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%normal A(x)<CR>", .prepare = prepare_pairs, .flags = 1, .command = 1),
    // As many keys as rows: showing the block to the editor before each one would cost both.
    RUN("Vim: many keys in a block after a pair", CODE, START, AS_MUCH, AS_MUCH, vim,
        .letters = "Oa(<Esc>qq0q<C-v>G#@q<Esc>", .prepare = prepare_pairs),
    RUN("Vim: :sort", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = ":sort<CR>"),
    RUN("Vim: :m of all lines", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = ":g/^/m0<CR>"),
    RUN("Vim: :m of all lines to the end", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/m$<CR>"),
    RUN("Vim: :co of all lines to the end", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/co$<CR>"),
    RUN("Vim: :retab of all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/^/\\t/<CR>:retab! 3<CR>"),
    RUN("Vim: :retab of all with nothing to do", CODE, MIDDLE, AS_MUCH, HARDLY, vim,
        .letters = ":retab<CR>", .is_still = true),
    RUN("Vim: :retab of a long line", LONG, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":s/ /\\t/g<CR>:retab 5<CR>"),
    RUN("Vim: :retab in each line", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/.retab! 2<CR>"),
    RUN("Vim: a letter in a line much longer than 'textwidth'", LONG, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":set tw=80<CR>$ax<Esc>"),
    RUN("Vim: a letter many times with 'textwidth'", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":set tw=80<CR>#ia<Esc>"),
    RUN("Vim: words many times with 'textwidth'", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":set tw=80<CR>#iab cd <Esc>"),
    RUN("Vim: gw of all", CODE, START, AS_MUCH, AS_MUCH, vim, .letters = ":set tw=30<CR>gwG"),
    RUN("Vim: gw of one paragraph", CODE, START, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/^\\s*$/x/<CR>gg:set tw=200<CR>gwG", .has_long_lines = true),
    RUN("Vim: gw of a comment", CODE, START, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/^/\\/\\/ x/<CR>gg:set tw=30 cms=\\/\\/%s<CR>gwG"),
    RUN("Vim: gw of a long line", LONG, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":set tw=80<CR>gwgw"),
    RUN("Vim: lines of a comment many times", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":set tw=9 fo+=ro cms=/*\\ %s\\ */<CR>o/*<Esc>#oab cd ef<Esc>"),
    RUN("Vim: :put of all", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":%y a<CR>:0iput a<CR>"),
    RUN("Vim: :put in each line", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .letters = "yl:g/^/put<CR>"),
    RUN("Vim: :put of the last insert in each line", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = "ix<Esc>:g/^/put .<CR>"),
    RUN("Vim: :g deletes the last line each time", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/$d<CR>"),
    RUN("Vim: :g deletes to a register that grows", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/d A<CR>"),
    RUN("Vim: :g deletes with keys to a register that grows", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/normal \"Add<CR>"),
    RUN("Vim: a small register grows before a large one", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = "gg\"ayy:%y b<CR>:g/^/y A<CR>"),
    RUN("Vim: :g inside of another", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/value/g/other/s/other/x/<CR>"),
    RUN("Vim: the inside of a tag in each line", TAGS, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/normal dit<CR>"),
    RUN("Vim: a tag in each line", TAGS, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .letters = ":g/^/normal dat<CR>"),
    RUN("Vim: tags in values without an end", QUOTES, END, AS_MUCH, HARDLY, vim, .letters = "dit",
        .is_still = true),
    RUN("Vim: a macro many times", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim, .prepare = prepare_macro,
        .letters = "#@q"),
    RUN("Vim: a macro with a count that is too large", CODE, MIDDLE, AS_MUCH, AS_MUCH, vim,
        .prepare = prepare_macro, .letters = "99999@q"),
    RUN("together: all for somebody new", CODE, START, AS_MUCH, HARDLY, newcomer,
        .prepare = prepare_together, .is_still = true),
    RUN("together: somebody new joins it", CODE, START, AS_MUCH, HARDLY, newcomer,
        .prepare = prepare_together, .command = 1, .is_still = true),
    RUN("Vim: search what is not there", CODE, MIDDLE, AS_MUCH, HARDLY, vim,
        .letters = "/nowhere<CR>", .is_still = true),
    // A file of many pages, with as many steps of undo.
    LARGE("large file: save after a deletion", saved),
    LARGE("large file: it grows after a deletion", grown),
    LARGE("large file: replace one in each page", replaced),
    LARGE("large file: delete with a full undo", erased),
    LARGE("large file: find back in one letter", back),

    // What an app asks of a text or of its own lists.
    RUN("marks without a name in one line", CODE, START, AS_MUCH, HARDLY, headings, .letters = "x",
        .is_still = true),
    RUN("marks that only end a comment", CODE, START, AS_MUCH, HARDLY, headings, .letters = "/**/",
        .is_still = true),
    RUN("problems of symbols in one place", CODE, START, AS_MUCH, HARDLY, outline, .command = 1,
        .is_still = true),
    RUN("problems of symbols with one inside", CODE, START, AS_MUCH, HARDLY, outline, .command = 2,
        .is_still = true),
};
const uint32_t growth_rows_count = sizeof(growth_rows) / sizeof(growth_rows[0]);

// Each of these costs too much on purpose, in one of the three things that are counted. A guard
// that lets them go guards nothing.

static void read_all(const growth_world *world, uint32_t times) {
    const blk_text *text = blk_document_text(world->document);
    static uint8_t part[1U << 16U];
    for (uint32_t time = 0; time < times; time += 1) {
        for (uint64_t at = 0; at < blk_text_end(text).byte; at += sizeof(part)) {
            uint64_t size = 0;
            TEST_CHECK(blk_text_read(text, at, part, sizeof(part), &size) == BLK_OK);
        }
    }
}

static void run_read_for_each(growth_world *world, const growth_row *row) {
    (void)row;
    read_all(world, world->size);
}

static void run_read_once(growth_world *world, const growth_row *row) {
    (void)row;
    read_all(world, 1);
}

const growth_row growth_wrong[] = {
    RUN("read all the text for each line", CODE, START, AS_MUCH, AS_MUCH, read_for_each,
        .is_still = true),
    RUN("read all the text in what is always the same", CODE, START, HARDLY, HARDLY, read_once,
        .is_still = true),
    DO("delete all as if it were one letter", CODE, ALL, HARDLY, AS_MUCH, DELETE_LEFT),
    DO("leave for later what grows", CODE, START, HARDLY, HARDLY, TYPE, TYPED = "/* "),
    // As if one call read all the lines, and not the ones that it was told.
    RUN("leave so much in each line that one call does more", CODE, START, AS_MUCH, AS_MUCH, vim,
        .letters = ":%s/^\\s*$/x/<CR>gg:set tw=200<CR>gwG"),
    // These cost what they say, but nobody would see that they do nothing, or that they do.
    DO("look for all the matches of blanks", SAME, MIDDLE, AS_MUCH, AS_MUCH, SELECT_MATCHES),
    DO("type and say that nothing changes", CODE, START, HARDLY, AS_MUCH, TYPE, TYPED = "a",
        .is_still = true),
};
const uint32_t growth_wrong_count = sizeof(growth_wrong) / sizeof(growth_wrong[0]);
