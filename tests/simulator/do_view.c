// What happens on the screen: the mouse, the folds, and what goes between the lines.
#include "simulator/simulator.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TURNS_MAX 4096U
#define GIVEN_MAX 6U
#define SAVED_MAX 32U
#define MARKS_MAX 32U
#define VIEW_ALLOWED                                                                               \
    (SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_LIMIT_REACHED) | SIM_BIT(BLK_INVALID))

/// An editor with a view, or NULL.
static sim_editor *view_any(sim *self) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[(first + index) % SIM_EDITORS_MAX];
        if (editor->editor != NULL && editor->view != NULL) return editor;
    }
    return NULL;
}

static uint32_t view_lines(const sim_editor *editor) {
    return (uint32_t)blk_text_end(blk_document_text(editor->of->document)).line + 1U;
}

// The view ----------------------------------------------------------------------------------------

/// Another size, another font, or a view where there was none.
void sim_do_view(sim *self) {
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    if (editor->view != NULL && kind < 3) {
        const blk_view_settings settings = sim_view_settings(self);
        const blk_result done = blk_view_settings_set(editor->view, &settings);
        if (done == BLK_OK) editor->settings = settings;
        sim_did(self, "blk_view_settings_set", done, 0);
        return;
    }
    // The window of Vim goes before its view.
    if (editor->window != 0) {
        TEST_CHECK(blk_vim_window_close(self->vim, editor->window) == BLK_OK);
    }
    if (editor->view != NULL) {
        sim_view_close(self, editor);
    } else {
        sim_view_open(self, editor);
    }
    if (editor->window != 0) {
        TEST_CHECK(blk_vim_window_open(self->vim, editor->of->document, editor->editor,
                       editor->view, &editor->window) == BLK_OK);
    }
    sim_done(self, "another view");
}

void sim_do_scroll(sim *self) {
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 2);
    if (kind == 0) {
        const uint64_t top = sim_choose(self, view_lines(editor) * 20U);
        sim_did(self, "blk_view_scroll_set",
            blk_view_scroll_set(editor->view, top, sim_choose(self, 300)),
            SIM_BIT(BLK_NEEDS_WIDTHS));
        return;
    }
    const uint32_t how = sim_choose(self, 7);
    const uint32_t flags = sim_choose(self, 8);
    const blk_range range = sim_range(self, editor->of);
    sim_did(self, "blk_view_reveal",
        blk_view_reveal(editor->view, range.start, range.end, how, flags),
        SIM_BIT(BLK_NEEDS_WIDTHS));
}

/// A click, a word or an area of the mouse, by its pixels.
void sim_do_click(sim *self) {
    static const uint32_t kinds[] = {BLK_DO_MOVE_TO, BLK_DO_WORD_SELECT, BLK_DO_LINE_SELECT,
        BLK_DO_CREATE_CURSOR, BLK_DO_COLUMN_SELECT, BLK_DO_LAST_MOVE_TO, BLK_DO_DROP_NOTHING};
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    const uint32_t kind = kinds[sim_choose(self, 7)];
    const uint32_t flags = sim_choose(self, 2);
    const int32_t x = (int32_t)sim_choose(self, 500) - 10;
    const int32_t y = (int32_t)sim_choose(self, 420) - 20;
    blk_view_hit hit = {.size = sizeof(hit)};
    blk_result done = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && done == BLK_NEEDS_WIDTHS; turn += 1) {
        done = blk_view_hit_get(editor->view, x, y, &hit);
        if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    }
    TEST_CHECK(done == BLK_OK);
    sim_place_check(editor->of, hit.place);
    TEST_CHECK(hit.line < view_lines(editor));
    sim_say(self, "  editor %u: click at %d,%d is %u", editor->number, x, y, (uint32_t)hit.place);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .place = hit.place,
        .aside = hit.aside,
        .visible = hit.visible};
    (void)sim_command(self, editor, &command);
}

void sim_do_hide(sim *self) {
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 3);
    const uint32_t line = sim_choose(self, view_lines(editor));
    const uint32_t count = 1U + sim_choose(self, view_lines(editor) - line);
    sim_say(self, "  editor %u: %u lines from %u", editor->number, count, line);
    if (kind == 2) {
        sim_did(self, "blk_view_lines_show", blk_view_lines_show(editor->view, line, count),
            VIEW_ALLOWED);
    } else {
        sim_did(self, "blk_view_lines_hide", blk_view_lines_hide(editor->view, line, count),
            VIEW_ALLOWED);
    }
}

static void view_item_add(sim *self, sim_editor *editor, uint32_t kind, blk_mark *mark) {
    const blk_range range = sim_range(self, editor->of);
    if (kind == 0) {
        const blk_zone zone = {.size = sizeof(zone),
            .flags = sim_choose(self, 16),
            .place = range.start,
            .height = 1U + sim_choose(self, 100),
            .ordinal = (int32_t)sim_choose(self, 3) - 1};
        sim_did(
            self, "blk_view_zone_add", blk_view_zone_add(editor->view, &zone, mark), VIEW_ALLOWED);
    } else if (kind == 1) {
        const uint32_t height = (1U + sim_choose(self, 4)) * (BLK_ROW_PARTS / 2U);
        sim_did(self, "blk_view_tall_add",
            blk_view_tall_add(editor->view, range.start, range.end, height, mark), VIEW_ALLOWED);
    } else {
        // The long one takes some rows.
        const bool is_long = range.start % 3U == 0;
        const blk_hint hint = {.size = sizeof(hint),
            .marks = sim_choose(self, 8),
            .start = range.start,
            .end = range.end,
            .is_after = sim_choose(self, 2),
            .stops = sim_choose(self, 4),
            .text = sim_piece(
                is_long ? "a hint as the signature of a function, with (one: number)" : "hint")};
        editor->has_hints = true;
        sim_did(
            self, "blk_view_hint_add", blk_view_hint_add(editor->view, &hint, mark), VIEW_ALLOWED);
    }
}

/// Hints, room between two rows, and rows of another height.
void sim_do_item(sim *self) {
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 7);
    blk_mark *mark = &editor->items[sim_choose(self, SIM_MARKS_MAX)];
    if (kind < 3) {
        view_item_add(self, editor, kind, mark);
    } else if (kind == 3) {
        sim_did(
            self, "blk_view_zone_remove", blk_view_zone_remove(editor->view, *mark), VIEW_ALLOWED);
    } else if (kind == 4) {
        sim_did(
            self, "blk_view_tall_remove", blk_view_tall_remove(editor->view, *mark), VIEW_ALLOWED);
    } else if (kind == 5) {
        sim_did(
            self, "blk_view_hint_remove", blk_view_hint_remove(editor->view, *mark), VIEW_ALLOWED);
    } else {
        sim_did(self, "blk_view_zone_change",
            blk_view_zone_change(editor->view, *mark, 1U + sim_choose(self, 90)), VIEW_ALLOWED);
    }
}

/// The font changed, so all the widths are others, or the view measures some lines before.
void sim_do_widths(sim *self) {
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    if (sim_choose(self, 2) == 0) {
        blk_view_widths_clear(editor->view);
        sim_done(self, "blk_view_widths_clear");
        return;
    }
    (void)blk_view_step(editor->view);
    sim_done(self, "blk_view_step");
}

/// What an app paints beside the text, or reads aloud.
void sim_do_screen(sim *self) {
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    blk_ruler_mark marks[MARKS_MAX];
    (void)blk_view_ruler(editor->view, 1U + sim_choose(self, 300), 1, marks, MARKS_MAX);
    blk_reader_page page = {.size = sizeof(page)};
    const uint32_t rows = 1U + sim_choose(self, 12);
    blk_result done = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && done == BLK_NEEDS_WIDTHS; turn += 1) {
        done = blk_view_reader_page(editor->view, rows, &page);
        if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    }
    TEST_CHECK(done == BLK_OK);
    sim_range_check(editor->of, page.start, page.end);
    TEST_CHECK(page.selection.anchor >= page.start && page.selection.anchor <= page.end);
    TEST_CHECK(page.selection.cursor >= page.start && page.selection.cursor <= page.end);
    blk_range near[4];
    uint32_t count = 0;
    done = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < TURNS_MAX && done == BLK_NEEDS_WIDTHS; turn += 1) {
        done = blk_view_near(editor->view, sim_choose(self, 30), near, 4, &count);
        if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    }
    TEST_CHECK(done == BLK_OK);
    for (uint32_t index = 0; index < count && index < 4U; index += 1) {
        sim_range_check(editor->of, near[index].start, near[index].end);
    }
    const uint64_t place = sim_place(self, editor->of);
    blk_view_box box = {.size = sizeof(box)};
    done = blk_view_box_get(editor->view, place, 0, &box);
    if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    sim_did(self, "what is on the screen", done,
        SIM_BIT(BLK_NEEDS_WIDTHS) | SIM_BIT(BLK_NOTHING_TO_DO));
}

// Folds -------------------------------------------------------------------------------------------

static sim_editor *fold_any(sim *self) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[(first + index) % SIM_EDITORS_MAX];
        if (editor->editor != NULL && editor->folds != NULL) return editor;
    }
    return NULL;
}

#define FOLD_ALLOWED                                                                               \
    (SIM_BIT(BLK_BUSY) | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_LIMIT_REACHED) | SIM_CHANGES)

/// The ranges of the app, as the ones of a server.
static void fold_give(sim *self, const sim_editor *editor, uint64_t version) {
    blk_fold_given given[GIVEN_MAX];
    const uint32_t count = sim_choose(self, GIVEN_MAX + 1U);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t line = sim_choose(self, view_lines(editor));
        given[index] = (blk_fold_given){
            .start_line = line, .end_line = line + sim_choose(self, view_lines(editor) - line)};
    }
    sim_did(self, "blk_folds_give",
        blk_folds_give(editor->folds, version, count == 0 ? NULL : given, count),
        FOLD_ALLOWED | SIM_BIT(BLK_INVALID)); // Not everybody asks for them.
}

/// The steps that are left are done, unless something else is open.
static void fold_end(sim *self, sim_editor *editor) {
    uint32_t state = BLK_FOLDS_MORE;
    for (uint32_t turn = 0; turn < TURNS_MAX && state == BLK_FOLDS_MORE; turn += 1) {
        const blk_result done = blk_folds_step(editor->folds, &state);
        if (done != BLK_OK) {
            TEST_CHECK(done == BLK_BUSY && sim_is_busy(self, editor->of));
            return;
        }
    }
    TEST_CHECK(state != BLK_FOLDS_MORE);
    if (state != BLK_FOLDS_NEEDS_RANGES) return;
    fold_give(self, editor, editor->of->model.version);
    state = BLK_FOLDS_MORE;
    for (uint32_t turn = 0; turn < TURNS_MAX && state == BLK_FOLDS_MORE; turn += 1) {
        TEST_CHECK(blk_folds_step(editor->folds, &state) == BLK_OK);
    }
    TEST_CHECK(state == BLK_FOLDS_DONE);
}

void sim_do_fold(sim *self) {
    sim_editor *editor = fold_any(self);
    if (editor == NULL) return;
    if (sim_choose(self, 4) != 3) fold_end(self, editor);
    uint32_t line = sim_choose(self, view_lines(editor));
    // Most of the time, one where there is something to fold.
    blk_folds_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_folds_info_get(editor->folds, &info) == BLK_OK);
    blk_fold fold = {.start_line = line};
    if (info.count > 0 && sim_choose(self, 4) != 3) {
        TEST_CHECK(blk_folds_get(editor->folds, sim_choose(self, info.count), &fold) == BLK_OK);
    }
    line = fold.start_line;
    if (sim_choose(self, 3) == 2) {
        const blk_folds_press press = {.size = sizeof(press),
            .line = line,
            .where = sim_choose(self, 3),
            .is_around = sim_choose(self, 2),
            .is_recursive = sim_choose(self, 2)};
        sim_did(
            self, "blk_folds_press_do", blk_folds_press_do(editor->folds, &press), FOLD_ALLOWED);
        return;
    }
    const blk_folds_command command = {.size = sizeof(command),
        .kind = sim_choose(self, BLK_FOLDS_DO_GO_NEXT + 1U),
        .levels = sim_choose(self, 4),
        .lines_count = sim_choose(self, 2),
        .lines = &line};
    sim_say(self, "  editor %u: fold command %u at line %u", editor->number, command.kind, line);
    sim_did(self, "blk_folds_do", blk_folds_do(editor->folds, &command), FOLD_ALLOWED);
}

static void view_resize(sim *self, sim_editor *editor) {
    const blk_view_settings settings = sim_view_narrow(self, editor);
    const blk_result done = blk_view_settings_set(editor->view, &settings);
    if (done == BLK_OK) editor->settings = settings;
    sim_did(self, "blk_view_settings_set", done, 0);
}

/// A key that goes over rows which nobody measured, with a cursor more. It measures them as it
/// goes, and then there may be fewer than when it started, and that cursor after the last one.
static void view_walk(sim *self, sim_editor *editor) {
    static const uint32_t kinds[] = {BLK_DO_BLANK_AFTER, BLK_DO_DOWN, BLK_DO_BLANK_AFTER, BLK_DO_UP,
        BLK_DO_BLANK_BEFORE, BLK_DO_COLUMN_DOWN, BLK_DO_COLUMN_UP, BLK_DO_BOTTOM};
    const uint32_t kind = kinds[sim_choose(self, sizeof(kinds) / sizeof(kinds[0]))];
    const uint64_t end = editor->of->model.text_bytes;
    const blk_editor_command add = {.size = sizeof(add),
        .kind = BLK_DO_CREATE_CURSOR,
        .place = sim_choose(self, 2) == 0 ? end : sim_place(self, editor->of)};
    (void)sim_command(self, editor, &add);
    if (self->has_ended) return;
    const blk_editor_command walk = {.size = sizeof(walk),
        .kind = kind,
        .count = sim_choose(self, 4),
        .flags = sim_choose(self, 4) == 3 ? BLK_HOW_PAGED : 0U};
    sim_say(self, "  editor %u: command %u", editor->number, kind);
    (void)sim_command(self, editor, &walk);
}

/// A window that somebody makes wider or narrower, away from the start of the text. What comes next
/// does not wait for its frame, so most lines have other rows and only a guess says how many.
void sim_do_resize(sim *self) {
    sim_editor *editor = view_any(self);
    if (editor == NULL) return;
    view_resize(self, editor);
    if (self->has_ended) return;
    const uint64_t top = sim_choose(self, view_lines(editor) * 40U);
    sim_did(self, "blk_view_scroll_set", blk_view_scroll_set(editor->view, top, 0),
        SIM_BIT(BLK_NEEDS_WIDTHS));
    if (self->has_ended) return;
    self->is_unpainted = true;
    view_resize(self, editor);
    // Such as the edit that somebody had asked for.
    if (!self->has_ended && sim_choose(self, 2) == 0) sim_next_edit_come(self, editor);
    if (self->has_ended || sim_choose(self, 2) == 0) return;
    if (editor->folds != NULL && sim_choose(self, 2) == 0) {
        const blk_folds_command all = {.size = sizeof(all), .kind = BLK_FOLDS_DO_FOLD_ALL};
        fold_end(self, editor);
        sim_did(self, "blk_folds_do", blk_folds_do(editor->folds, &all), FOLD_ALLOWED);
    }
    view_walk(self, editor);
    if (!self->has_ended) view_resize(self, editor);
    if (!self->has_ended) view_walk(self, editor);
}

/// The app keeps the folds, gives others, or changes how they are.
void sim_do_fold_app(sim *self) {
    sim_editor *editor = fold_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 5);
    if (kind == 0) {
        sim_did(self, "blk_folds_reveal", blk_folds_reveal(editor->folds), FOLD_ALLOWED);
    } else if (kind == 1) {
        const uint32_t flags = sim_choose(self, 16);
        const uint32_t limit = 1U + sim_choose(self, 64);
        const blk_result done = blk_folds_settings_set(editor->folds, flags, limit);
        uint32_t limit_now = 0;
        const uint32_t flags_now = blk_folds_settings_get(editor->folds, &limit_now);
        TEST_CHECK(done != BLK_OK || (flags_now == flags && limit_now == limit));
        sim_did(self, "blk_folds_settings_set", done, FOLD_ALLOWED | SIM_BIT(BLK_INVALID));
    } else if (kind == 2) {
        blk_fold_saved saved[SAVED_MAX];
        const uint32_t count = blk_folds_save(editor->folds, saved, SAVED_MAX);
        if (count > SAVED_MAX) return;
        sim_did(self, "blk_folds_restore",
            blk_folds_restore(editor->folds, saved, count, sim_choose(self, 2)), FOLD_ALLOWED);
    } else if (kind == 3) {
        fold_give(self, editor, editor->of->model.version - (sim_choose(self, 4) / 3U));
    } else {
        blk_folds_forget_given(editor->folds);
        sim_done(self, "blk_folds_forget_given");
    }
}
