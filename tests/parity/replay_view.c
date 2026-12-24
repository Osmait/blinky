#include "parity/replay_view.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/editor.h"
#include "edit/rows.h"
#include "test.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/cursor_rows.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/wrapping.h"

#include <stdint.h>
#include <string.h>

#define NARROW 10U

// `wordWrapBreakBeforeCharacters` and `wordWrapBreakAfterCharacters`: only what is in the tests.
static const char letters_before[] = "([{'\"";
static const char letters_after[] = " \t})]?|/&.,;";

static bk_rows_screen screen_told(void *context) {
    const replay_view *view = context;
    TEST_CHECK(view->is_open);
    return (bk_rows_screen){.first = view->screen_first, .last = view->screen_last};
}

void replay_view_open(
    replay_view *view, bk_document *document, uint32_t tab_size, uint8_t *memory) {
    replay_view_close(view);
    *view = (replay_view){.is_open = true};
    view->rules = (bk_line_rules){
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = tab_size},
        .indent = BK_WRAPPING_INDENT_SAME};
    TEST_CHECK(bk_wrapping_letters_set(&view->rules.letters, (const uint8_t *)letters_before,
                   (uint32_t)strlen(letters_before), (const uint8_t *)letters_after,
                   (uint32_t)strlen(letters_after)) == BK_OK);
    const bk_projection_limits limits = {
        .spans_max = 1024, .zones_max = 1, .tall_max = 1, .hints_max = 4, .hint_text_max = 64};
    bk_arena arena = bk_arena_open(memory, REPLAY_VIEW_BYTES);
    view->projection = bk_projection_create(&arena, &limits);
    TEST_CHECK(bk_projection_attach(&view->projection, document, &view->rules) == BK_OK);
    bk_cursor_rows_open(&view->rows, &view->projection, NULL);
    view->rows.rows.screen = screen_told;
}

void replay_view_close(replay_view *view) {
    if (view->is_open) bk_projection_detach(&view->projection);
    view->is_open = false;
}

void replay_view_follow(replay_view *view, bk_editor *editor) {
    TEST_CHECK(view->is_open);
    if (editor->rows == NULL) bk_editor_rows_set(editor, &view->rows.rows);
    const uint32_t tab_size = editor->settings.tab_size;
    if (view->rules.widths.tab_size == tab_size) return;
    view->rules.widths.tab_size = tab_size;
    bk_projection_rules_set(&view->projection, &view->rules);
}

void replay_view_wrap(replay_view *view, uint32_t columns, bk_wrapping_indent indent) {
    TEST_CHECK(view->is_open);
    view->rules.row_width = (uint64_t)columns * NARROW;
    view->rules.indent = indent;
    bk_projection_rules_set(&view->projection, &view->rules);
}

void replay_view_hide(replay_view *view, const uint32_t *lines, uint32_t areas_count) {
    TEST_CHECK(view->is_open);
    const bk_reader reader = bk_document_reader(view->projection.document);
    const uint32_t count = bk_line_count(&reader);
    TEST_CHECK(
        bk_projection_show(&view->projection, (bk_line){0}, count, BK_HIDDEN_BY_APP) == BK_OK);
    for (uint32_t area = 0; area < areas_count; area += 1) {
        const uint32_t first = lines[(size_t)2 * area];
        const uint32_t last = lines[((size_t)2 * area) + 1U];
        TEST_CHECK(first > 0 && first <= last);
        TEST_CHECK(bk_projection_hide(&view->projection, (bk_line){first - 1U}, last - first + 1U,
                       BK_HIDDEN_BY_APP) == BK_OK);
    }
}
