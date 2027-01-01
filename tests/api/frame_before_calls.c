// The calls of `frame_before_model.h`: a new one of the header that has to do with a view goes in
// the table at the end.
#include "api/frame_before_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/any_command.h"
#include "api/view_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SOME 24U

// What an app asks ------------------------------------------------------------------------------

static void info_get(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    blk_view_info info = {.size = sizeof(info)};
    before_did(answer, blk_view_info_get(self->world.view, &info));
    before_say(answer, info.rows_count);
    before_say(answer, info.height);
    before_say(answer, info.scroll_top);
    before_say(answer, info.width);
    before_say(answer, info.scroll_left);
    before_say(answer, info.columns_seen);
    before_say(answer, info.wrap_column);
    before_say(answer, info.page_size);
    before_say(answer, info.rows_seen);
}

static void guides_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_guide found[SOME];
    blk_guides guides = {.size = sizeof(guides),
        .flags = BLK_GUIDES_INDENTS | BLK_GUIDES_LIGHT_INDENT,
        .row_first = choice->of[0] % 16U,
        .rows_count = 1U + (choice->of[1] % 8U),
        .guides = found,
        .guides_max = SOME};
    before_did(answer, blk_view_guides(self->world.view, &guides));
    before_say(answer, guides.guides_count);
    for (uint32_t index = 0; index < guides.guides_count; index += 1) {
        before_say(answer, found[index].row);
        before_say(answer, found[index].level);
        before_say(answer, found[index].is_active);
        before_say(answer, found[index].x);
    }
}

static void hit_get(before_app *self, const before_choice *choice, before_answer *answer) {
    const int32_t x = (int32_t)(choice->of[0] % 64U) - 8;
    const int32_t y = (int32_t)choice->of[1] - 20;
    blk_view_hit hit = {.size = sizeof(hit)};
    before_did(answer, blk_view_hit_get(self->world.view, x, y, &hit));
    before_say(answer, hit.place);
    before_say(answer, hit.aside);
    before_say(answer, hit.visible);
    before_say(answer, hit.row);
    before_say(answer, hit.line);
    before_say(answer, hit.is_past_row);
    before_say(answer, hit.is_past_end);
    before_say(answer, hit.is_in_zone);
}

static void box_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_view_box box = {.size = sizeof(box)};
    const uint64_t place = before_place(self, choice->of[0]);
    before_did(answer, blk_view_box_get(self->world.view, place, 0, &box));
    before_say(answer, box.left);
    before_say(answer, box.top);
    before_say(answer, box.height);
    before_say(answer, box.row);
    before_say(answer, box.flags);
}

static void reader_page(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_reader_page page = {.size = sizeof(page)};
    before_did(answer, blk_view_reader_page(self->world.view, 1U + (choice->of[0] % 12U), &page));
    before_say(answer, page.rows_before);
    before_say(answer, page.start);
    before_say(answer, page.end);
    before_say(answer, page.skipped_start);
    before_say(answer, page.skipped_end);
    before_say(answer, page.is_last_line_empty);
}

static void letters_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_row_letter letters[SOME];
    uint32_t count = 0;
    before_did(
        answer, blk_view_letters(self->world.view, choice->of[0] % 16U, 0, letters, SOME, &count));
    before_say(answer, count);
    for (uint32_t index = 0; index < count && index < SOME; index += 1) {
        before_say(answer, letters[index].range.start);
        before_say(answer, letters[index].left);
        before_say(answer, letters[index].right);
    }
}

static void runs_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_row_run runs[SOME];
    uint32_t count = 0;
    before_did(answer, blk_view_runs(self->world.view, choice->of[0] % 16U, 0, runs, SOME, &count));
    before_say(answer, count);
    for (uint32_t index = 0; index < count && index < SOME; index += 1) {
        before_say(answer, runs[index].range.end);
        before_say(answer, runs[index].right);
    }
}

static void boxes_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_row_box boxes[SOME];
    uint32_t count = 0;
    const blk_row_range range = {.start = choice->of[1] % 8U, .end = 8U + (choice->of[2] % 32U)};
    before_did(
        answer, blk_view_boxes(self->world.view, choice->of[0] % 16U, range, boxes, SOME, &count));
    before_say(answer, count);
    for (uint32_t index = 0; index < count && index < SOME; index += 1) {
        before_say(answer, boxes[index].left);
        before_say(answer, boxes[index].right);
    }
}

static void ruler_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_ruler_mark marks[SOME];
    const uint32_t height = 1U + choice->of[0];
    const uint32_t height_min = 1U + (choice->of[1] % 4U);
    uint32_t count = blk_view_ruler(self->world.view, height, height_min, marks, SOME);
    // It cannot say that some width is missing, and an app asks for it again after a frame.
    while (before_widths_give(self)) {
        count = blk_view_ruler(self->world.view, height, height_min, marks, SOME);
    }
    before_did(answer, count > 0 ? BLK_OK : BLK_NOTHING_TO_DO);
    before_say(answer, count);
    for (uint32_t index = 0; index < count && index < SOME; index += 1) {
        before_say(answer, marks[index].part.from);
        before_say(answer, marks[index].part.to);
    }
}

static void near_get(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_range ranges[SOME];
    uint32_t count = 0;
    before_did(answer, blk_view_near(self->world.view, choice->of[0] % 8U, ranges, SOME, &count));
    before_say(answer, count);
    for (uint32_t index = 0; index < count && index < SOME; index += 1) {
        before_say(answer, ranges[index].start);
        before_say(answer, ranges[index].end);
    }
}

static void sticky_frame(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    blk_frame frame = {.size = sizeof(frame)};
    uint32_t ends[BLK_STICKY_MAX] = {0};
    before_did(answer, blk_sticky_frame(self->sticky, &frame, ends));
    before_say(answer, frame.scroll_top);
    before_say(answer, frame.rows_count);
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        before_say(answer, frame.rows[index].line);
        before_say(answer, frame.rows[index].top);
        before_say(answer, ends[index]);
    }
}

// What an app orders ----------------------------------------------------------------------------

static void scroll_set(before_app *self, const before_choice *choice, before_answer *answer) {
    const uint64_t top = choice->of[0] == 255U ? UINT64_MAX : choice->of[0];
    before_did(answer, blk_view_scroll_set(self->world.view, top, choice->of[1] % 32U));
}

static void reveal(before_app *self, const before_choice *choice, before_answer *answer) {
    const uint64_t one = before_place(self, choice->of[0]);
    const uint64_t other = choice->of[1] % 2U == 0 ? one : before_place(self, choice->of[2]);
    before_did(answer,
        blk_view_reveal(self->world.view, one < other ? one : other, one < other ? other : one,
            choice->of[3] % (BLK_REVEAL_NEAR_TOP_OUTSIDE + 1U), choice->of[4] % 8U));
}

static uint32_t line_of(const before_app *self, uint32_t number) {
    blk_place place;
    const blk_text *text = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_place(text, before_place(self, number), &place) == BLK_OK);
    return (uint32_t)place.line;
}

static void lines_hide(before_app *self, const before_choice *choice, before_answer *answer) {
    before_did(answer, blk_view_lines_hide(self->world.view, line_of(self, choice->of[0]),
                           1U + (choice->of[1] % 4U)));
}

static void lines_show(before_app *self, const before_choice *choice, before_answer *answer) {
    before_did(answer, blk_view_lines_show(self->world.view, line_of(self, choice->of[0]),
                           1U + (choice->of[1] % 8U)));
}

static void hint_add(before_app *self, const before_choice *choice, before_answer *answer) {
    const uint64_t place = before_place(self, choice->of[0]);
    const blk_hint hint = {.size = sizeof(hint),
        .start = place,
        .end = place,
        .is_after = choice->of[1] % 2U,
        .stops = choice->of[2] % (BLK_STOPS_NONE + 1U),
        .text = {
            .text = (const uint8_t *)"hint of a type", .text_bytes = 1U + (choice->of[3] % 14U)}};
    before_did(answer,
        blk_view_hint_add(self->world.view, &hint, &self->hints[self->added % BEFORE_ITEMS]));
    self->added += 1;
}

static void hint_remove(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_mark hint = self->hints[choice->of[0] % BEFORE_ITEMS];
    before_did(answer, blk_view_hint_remove(self->world.view, hint));
}

static void zone_add(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_zone zone = {.size = sizeof(zone),
        .flags = choice->of[1] % 16U & ~BLK_ZONE_IN_ROWS,
        .place = before_place(self, choice->of[0]),
        .height = 1U + (choice->of[2] % 60U)};
    before_did(answer,
        blk_view_zone_add(self->world.view, &zone, &self->zones[self->added % BEFORE_ITEMS]));
    self->added += 1;
}

static void zone_change(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_mark zone = self->zones[choice->of[0] % BEFORE_ITEMS];
    before_did(answer, blk_view_zone_change(self->world.view, zone, 1U + (choice->of[1] % 60U)));
}

static void zone_remove(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_mark zone = self->zones[choice->of[0] % BEFORE_ITEMS];
    before_did(answer, blk_view_zone_remove(self->world.view, zone));
}

static void tall_add(before_app *self, const before_choice *choice, before_answer *answer) {
    const uint64_t one = before_place(self, choice->of[0]);
    const uint64_t other = before_place(self, choice->of[1]);
    before_did(answer,
        blk_view_tall_add(self->world.view, one < other ? one : other, one < other ? other : one,
            BLK_ROW_PARTS * (1U + (choice->of[2] % 3U)), &self->talls[self->added % BEFORE_ITEMS]));
    self->added += 1;
}

static void tall_remove(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_mark tall = self->talls[choice->of[0] % BEFORE_ITEMS];
    before_did(answer, blk_view_tall_remove(self->world.view, tall));
}

static void settings_set(before_app *self, const before_choice *choice, before_answer *answer) {
    static const uint32_t wraps[] = {
        BLK_WRAP_ON, BLK_WRAP_ON, BLK_WRAP_ON, BLK_WRAP_OFF, BLK_WRAP_COLUMN, BLK_WRAP_BOUNDED};
    blk_view_settings *settings = &self->world.settings;
    settings->height = (1U + (choice->of[4] % 8U)) * (uint32_t)WORLD_ROW;
    // With another height and nothing else, no line has other rows.
    if (choice->of[7] % 8U < 6U) {
        settings->wrap = wraps[choice->of[1] % 6U];
        settings->width = (1U + (choice->of[0] % 32U)) * (uint32_t)WORLD_COLUMN;
        settings->wrap_column = 1U + (choice->of[2] % 16U);
        settings->wrap_indent = choice->of[3] % (BLK_WRAP_INDENT_ONE + 1U);
        settings->space_top = choice->of[5] % 4U == 3U ? 7U : 0;
        settings->bar_width = choice->of[5] % 8U == 2U ? 5U : 0;
        settings->bar_height = choice->of[6] % 8U == 2U ? 5U : 0;
        settings->rows_around = choice->of[6] % 4U == 3U ? 2U : 0;
        settings->flags &= BLK_VIEW_MEASURES_LETTERS;
        if (choice->of[7] % 4U == 3U) settings->flags |= BLK_VIEW_PAST_LAST_LINE;
    }
    before_did(answer, blk_view_settings_set(self->world.view, settings));
}

// Another font: each letter is asked for again.
static void widths_clear(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    blk_view_widths_clear(self->world.view);
    before_did(answer, BLK_OK);
}

static void editor_settings_set(
    before_app *self, const before_choice *choice, before_answer *answer) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    before_did(answer, blk_editor_settings_get(self->world.editor, &settings));
    settings.tab_size = 1U + (choice->of[0] % 8U);
    before_did(answer, blk_editor_settings_set(self->world.editor, &settings));
}

static void answer_say(before_answer *answer, const blk_editor_answer *given) {
    before_say(answer, given->cursors_left_out);
    before_say(answer, given->is_open);
    before_say(answer, given->text_done);
    before_say(answer, given->is_edited);
}

static void editor_do(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_piece word = before_word(choice->of[3]);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = any_command(&any_commands_of_view, choice->of[0], choice->of[1]),
        .flags = choice->of[2] % 4U == 3U ? BLK_HOW_SELECTING : 0,
        .count = choice->of[4] % 8U,
        .place = before_place(self, choice->of[5]),
        .from = before_place(self, choice->of[6]),
        .text = word.text,
        .text_bytes = word.text_bytes};
    blk_editor_answer given = {.size = sizeof(given)};
    before_did(answer, blk_editor_do(self->world.editor, &command, &given));
    answer_say(answer, &given);
}

static void editor_select(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_selection some[3];
    const uint32_t count = 1U + (choice->of[0] % 3U);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t place = before_place(self, choice->of[1U + (2U * index)]);
        const uint32_t other = choice->of[2U + (2U * index)];
        some[index] = (blk_selection){
            .anchor = other % 2U == 0 ? place : before_place(self, other), .cursor = place};
    }
    blk_editor_answer given = {.size = sizeof(given)};
    before_did(answer, blk_editor_select(self->world.editor, some, count, &given));
    answer_say(answer, &given);
}

static blk_edit edit_of(const before_app *self, const before_choice *choice) {
    const uint64_t one = before_place(self, choice->of[0]);
    const uint64_t other = choice->of[1] % 2U == 0 ? one : before_place(self, choice->of[1]);
    const blk_piece word = before_word(choice->of[2]);
    return (blk_edit){.start = one < other ? one : other,
        .end = one < other ? other : one,
        .text = word.text,
        .text_bytes = choice->of[3] % 4U == 3U ? 0 : word.text_bytes};
}

static void editor_edit(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_edit edit = edit_of(self, choice);
    blk_editor_answer given = {.size = sizeof(given)};
    before_did(answer, blk_editor_edit(self->world.editor, &edit, 1, &given));
    answer_say(answer, &given);
}

static void editor_snippet(before_app *self, const before_choice *choice, before_answer *answer) {
    static const char *const texts[] = {"$1a", "a\n${1:b}\n$1$0", "${1|one,two|} $2"};
    const char *text = texts[choice->of[0] % 3U];
    const blk_snippet snippet = {.size = sizeof(snippet),
        .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)}};
    blk_editor_answer given = {.size = sizeof(given)};
    before_did(answer, blk_editor_snippet(self->world.editor, &snippet, &given));
    answer_say(answer, &given);
}

static void document_edit(before_app *self, const before_choice *choice, before_answer *answer) {
    // With two edits before anybody asks for its selections, an editor goes over both at once, and
    // one that the first edit left empty selects what the second one writes. No view does that.
    (void)blk_editor_selections(self->world.editor, NULL, 0);
    const blk_edit edit = edit_of(self, choice);
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    before_did(answer, blk_document_edit(self->world.document, &command, NULL));
}

static void folds_ready(before_app *self) {
    while (blk_document_indents_run(self->indents, UINT32_MAX) != 1U) {
    }
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE && blk_folds_step(self->folds, &state) == BLK_OK) {
    }
}

static void folds_step(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    folds_ready(self);
    blk_folds_info info = {.size = sizeof(info)};
    before_did(answer, blk_folds_info_get(self->folds, &info));
    before_say(answer, info.count);
}

static void folds_settings_set(
    before_app *self, const before_choice *choice, before_answer *answer) {
    const uint32_t flags = choice->of[0] % 2U == 0 ? 0 : BLK_FOLDS_OFF;
    before_did(answer, blk_folds_settings_set(self->folds, flags, 64));
    folds_ready(self);
}

static void folds_do(before_app *self, const before_choice *choice, before_answer *answer) {
    folds_ready(self);
    const blk_folds_command command = {.size = sizeof(command),
        .kind = choice->of[0] % (BLK_FOLDS_DO_GO_NEXT + 1U),
        .levels = choice->of[1] % 3U};
    before_did(answer, blk_folds_do(self->folds, &command));
}

static void folds_press_do(before_app *self, const before_choice *choice, before_answer *answer) {
    folds_ready(self);
    const blk_folds_press press = {.size = sizeof(press),
        .line = line_of(self, choice->of[0]),
        .where = choice->of[1] % (BLK_FOLDS_PRESS_AFTER + 1U),
        .is_around = choice->of[2] % 2U,
        .is_recursive = choice->of[3] % 2U};
    before_did(answer, blk_folds_press_do(self->folds, &press));
}

// An app that goes to a place opens the fold that has it. By chance alone there is hardly ever one.
static void folds_reveal(before_app *self, const before_choice *choice, before_answer *answer) {
    folds_ready(self);
    const blk_folds_command all = {.size = sizeof(all), .kind = BLK_FOLDS_DO_FOLD_ALL};
    if (choice->of[1] % 4U != 0) (void)blk_folds_do(self->folds, &all);
    const uint64_t place = before_place(self, choice->of[0]);
    const blk_selection one = {.anchor = place, .cursor = place};
    const blk_result selected = blk_editor_select(self->world.editor, &one, 1, NULL);
    before_did(answer, blk_folds_reveal(self->folds));
    before_did(answer, selected);
}

static void finding_change(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING | (choice->of[1] % 2U == 0 ? BLK_FINDING_MOVING : 0U),
        .text = before_word(choice->of[0]),
        .replacement = before_word(choice->of[2])};
    before_did(answer, blk_finding_change(self->finding, &asked));
    while (blk_finding_step(self->finding, UINT32_MAX) == 0) {
    }
}

static void finding_do(before_app *self, const before_choice *choice, before_answer *answer) {
    static const uint32_t usual[] = {BLK_FINDING_NEXT, BLK_FINDING_PREVIOUS, BLK_FINDING_GO,
        BLK_FINDING_REPLACE, BLK_FINDING_REPLACE_ALL, BLK_FINDING_SELECT_ALL};
    before_did(
        answer, blk_finding_do(self->finding, usual[choice->of[0] % 6U], choice->of[1] % 4U));
    while (blk_finding_step(self->finding, UINT32_MAX) == 0) {
    }
    blk_finding_state state = {.size = sizeof(state)};
    before_did(answer, blk_finding_get(self->finding, &state));
    before_say(answer, state.count);
    before_say(answer, state.at);
    (void)blk_finding_moved(self->finding);
}

static void echoes_go(before_app *self, const before_choice *choice, before_answer *answer) {
    before_did(answer, blk_echoes_of_word(self->echoes));
    while (blk_echoes_step(self->echoes, UINT32_MAX) == 0) {
    }
    before_did(answer, blk_echoes_go(self->echoes, choice->of[0] % 2U));
}

// The next edit ---------------------------------------------------------------------------------

static void next_say(before_app *self, before_answer *answer) {
    blk_next_edit_state state = {.size = sizeof(state)};
    before_did(answer, blk_next_edit_state_get(self->next_edit, &state));
    before_say(answer, state.pieces_count);
    before_say(answer, state.is_near);
}

static blk_suggestion suggestion_of(const before_app *self, const before_choice *choice) {
    const blk_edit edit = edit_of(self, choice);
    return (blk_suggestion){.start = edit.start,
        .end = edit.end,
        .text = {.text = edit.text, .text_bytes = edit.text_bytes},
        .id = choice->of[4]};
}

static void next_edit_set(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_suggestion one = suggestion_of(self, choice);
    before_did(answer, blk_next_edit_set(self->next_edit, &one));
    next_say(self, answer);
}

static void next_edit_offer(before_app *self, const before_choice *choice, before_answer *answer) {
    const blk_offer offer = {.size = sizeof(offer),
        .flags = BLK_OFFER_ASKED ^ (choice->of[5] % 16U),
        .edit = suggestion_of(self, choice),
        .label = before_place(self, choice->of[6])};
    // Without some width of the screen it is not known if it is seen, and Tab goes there first. So
    // the same one comes again.
    blk_result result = blk_next_edit_offer(self->next_edit, &offer);
    while (before_widths_give(self)) result = blk_next_edit_offer(self->next_edit, &offer);
    before_did(answer, result);
    next_say(self, answer);
    before_say(answer, blk_next_edit_key(self->next_edit));
}

static void next_edit_key(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    const uint32_t key = blk_next_edit_key(self->next_edit);
    before_did(answer, key != BLK_KEY_NONE ? BLK_OK : BLK_NOTHING_TO_DO);
    before_say(answer, key);
}

static void next_edit_show(before_app *self, const before_choice *choice, before_answer *answer) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    before_did(answer, blk_next_edit_show(self->next_edit, choice->of[0] % 32U, &shown));
    before_say(answer, shown.way);
    before_say(answer, shown.side);
    before_say(answer, shown.room_place);
    before_say(answer, shown.room_line);
    before_say(answer, shown.room_height);
    before_say(answer, shown.room_width);
    before_say(answer, shown.line);
    before_say(answer, shown.is_first);
    before_say(answer, shown.boxes_count);
    for (uint32_t index = 0; index < shown.boxes_count; index += 1) {
        const blk_next_edit_box *box = &shown.boxes[index];
        before_say(answer, box->kind);
        before_say(answer, box->top);
        before_say(answer, box->left);
        before_say(answer, box->width);
        before_say(answer, box->height);
        before_say(answer, box->text_bytes);
    }
}

static void next_edit_jump(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    before_did(answer, blk_next_edit_jump(self->next_edit));
    before_say(answer, blk_next_edit_key(self->next_edit));
}

static void next_edit_accept(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    blk_editor_answer given = {.size = sizeof(given)};
    before_did(answer, blk_next_edit_accept(self->next_edit, &given));
    answer_say(answer, &given);
}

static void next_edit_reject(before_app *self, const before_choice *choice, before_answer *answer) {
    (void)choice;
    before_did(answer, blk_next_edit_reject(self->next_edit));
}

#define CALL(name_, run_) {.name = (name_), .run = (run_)}
#define QUIET(name_, run_) {.name = (name_), .run = (run_), .is_quiet = true}
const before_call before_calls[] = {
    CALL("blk_view_info_get", info_get),
    CALL("blk_view_guides", guides_get),
    CALL("blk_view_hit_get", hit_get),
    CALL("blk_view_box_get", box_get),
    CALL("blk_view_reader_page", reader_page),
    CALL("blk_view_letters", letters_get),
    CALL("blk_view_runs", runs_get),
    CALL("blk_view_boxes", boxes_get),
    CALL("blk_view_ruler", ruler_get),
    CALL("blk_view_near", near_get),
    CALL("blk_sticky_frame", sticky_frame),
    CALL("blk_view_scroll_set", scroll_set),
    CALL("blk_view_reveal", reveal),
    QUIET("blk_view_lines_hide", lines_hide),
    QUIET("blk_view_lines_show", lines_show),
    QUIET("blk_view_hint_add", hint_add),
    QUIET("blk_view_hint_remove", hint_remove),
    QUIET("blk_view_zone_add", zone_add),
    QUIET("blk_view_zone_change", zone_change),
    QUIET("blk_view_zone_remove", zone_remove),
    QUIET("blk_view_tall_add", tall_add),
    QUIET("blk_view_tall_remove", tall_remove),
    QUIET("blk_view_settings_set", settings_set),
    QUIET("blk_view_widths_clear", widths_clear),
    QUIET("blk_editor_settings_set", editor_settings_set),
    CALL("blk_editor_do", editor_do),
    CALL("blk_editor_select", editor_select),
    QUIET("blk_editor_edit", editor_edit),
    CALL("blk_editor_snippet", editor_snippet),
    QUIET("blk_document_edit", document_edit),
    CALL("blk_folds_step", folds_step),
    QUIET("blk_folds_settings_set", folds_settings_set),
    CALL("blk_folds_do", folds_do),
    CALL("blk_folds_press_do", folds_press_do),
    CALL("blk_folds_reveal", folds_reveal),
    CALL("blk_finding_change", finding_change),
    CALL("blk_finding_do", finding_do),
    CALL("blk_echoes_go", echoes_go),
    CALL("blk_next_edit_set", next_edit_set),
    CALL("blk_next_edit_offer", next_edit_offer),
    CALL("blk_next_edit_key", next_edit_key),
    CALL("blk_next_edit_show", next_edit_show),
    CALL("blk_next_edit_jump", next_edit_jump),
    CALL("blk_next_edit_accept", next_edit_accept),
    CALL("blk_next_edit_reject", next_edit_reject),
};
const uint32_t before_calls_count = sizeof(before_calls) / sizeof(before_calls[0]);
uint32_t before_calls_good[sizeof(before_calls) / sizeof(before_calls[0])];
