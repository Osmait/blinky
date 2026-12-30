// `gj` and `gk` in lines that wrap, with hints between their letters and marks that wrap apart from
// their letter. The model is the list of the rows where the view shows the cursor at some letter.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "odd.h"
#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RUNS 300U
#define MOVES 12U
#define TEXT_BYTES 1024U
#define PARTS_MAX 12U
#define HINTS_MAX 4U

typedef struct rows_place {
    uint32_t byte;
    uint32_t row; // Of all the text.
} rows_place;

typedef struct rows_model {
    rows_place places[TEXT_BYTES]; // Where the cursor may be, as they go in the text.
    uint32_t count;
} rows_model;

static uint32_t row_of(const vim_world *world, uint64_t place) {
    blk_view_box box = {.size = sizeof(box)};
    TEST_CHECK(blk_view_box_get(world->view, place, 0, &box) == BLK_OK);
    return box.row;
}

/// Clicks in every place, and the ones where the cursor stays are its places.
static void model_read(vim_world *world, uint32_t size, rows_model *model) {
    model->count = 0;
    for (uint32_t byte = 0; byte <= size; byte += 1) {
        const blk_selection at = {.anchor = byte, .cursor = byte};
        if (blk_editor_select(world->editor, &at, 1, NULL) != BLK_OK) continue;
        TEST_CHECK(blk_vim_window_follow(world->vim, world->window, 0) == BLK_OK);
        if (vim_world_state(world).cursor != byte) continue;
        const uint32_t row = row_of(world, byte);
        TEST_CHECK(model->count == 0 || model->places[model->count - 1U].row <= row);
        model->places[model->count] = (rows_place){.byte = byte, .row = row};
        model->count += 1;
    }
    TEST_CHECK(model->count > 0);
}

/// The row that is so many after another one, of the ones that have a place, or the last one.
static uint32_t model_go(const rows_model *model, uint32_t index, uint32_t count, bool is_down) {
    uint32_t at = index;
    uint32_t left = count;
    while (left > 0) {
        const uint32_t row = model->places[at].row;
        while (is_down && at + 1U < model->count && model->places[at].row == row) at += 1;
        while (!is_down && at > 0 && model->places[at].row == row) at -= 1;
        if (model->places[at].row == row) break;
        left -= 1;
    }
    return model->places[at].row;
}

/// The cursor is in the row that the model says.
static void check_row(vim_world *world, const char *keys, uint32_t from, uint32_t wanted) {
    const uint32_t cursor = (uint32_t)vim_world_state(world).cursor;
    const uint32_t row = row_of(world, cursor);
    if (row != wanted) {
        (void)fprintf(stderr, "%s from the row %u: the row %u, at %u, and not the row %u\n", keys,
            from, row, cursor, wanted);
    }
    TEST_CHECK(row == wanted);
}

static void hints_add(const vim_world *world, test_random *random, const rows_model *model) {
    static const char letters[] =
        ": Map<String, List<Integer>> and more of them, as a long type has";
    const uint32_t count = test_random_next(random) % (HINTS_MAX + 1U);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t place = model->places[test_random_next(random) % model->count].byte;
        const blk_hint hint = {.size = sizeof(hint),
            .start = place,
            .end = place,
            .stops = test_random_next(random) % 4U,
            .text = {.text = (const uint8_t *)letters,
                .text_bytes = 1U + (test_random_next(random) % (sizeof(letters) - 1U))}};
        blk_mark added = {0};
        TEST_CHECK(blk_view_hint_add(world->view, &hint, &added) == BLK_OK);
    }
}

static void each_row_with_a_place_is_a_step(void) {
    static rows_model model;
    test_random random = {.state = 769};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        char text[TEXT_BYTES];
        const uint32_t parts = 1U + (test_random_next(&random) % PARTS_MAX);
        const uint32_t size = odd_make(&random, parts, (uint8_t *)text, TEXT_BYTES - 1U);
        text[size] = 0;
        const uint32_t columns = 4U + (test_random_next(&random) % 24U);
        vim_world world;
        vim_world_open(
            &world, vim_piece(text), 0, (vim_world_size){.columns = columns, .rows = 30});
        model_read(&world, size, &model);
        hints_add(&world, &random, &model);
        model_read(&world, size, &model);
        for (uint32_t move = 0; move < MOVES; move += 1) {
            const uint32_t index = test_random_next(&random) % model.count;
            const uint32_t count = 1U + (test_random_next(&random) % 3U);
            const bool is_down = test_random_next(&random) % 2U == 0;
            char keys[8];
            (void)snprintf(keys, sizeof(keys), "%ug%c", count, is_down ? 'j' : 'k');
            vim_world_click(&world, model.places[index].byte);
            TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
            check_row(
                &world, keys, model.places[index].row, model_go(&model, index, count, is_down));
        }
        vim_world_close(&world);
    }
}

/// Row by row to the last one, and back to the first one.
static void go_down_and_back(vim_world *world, const rows_model *model) {
    const uint32_t first = model->places[0].row;
    const uint32_t last = model->places[model->count - 1U].row;
    uint32_t row = first;
    vim_world_click(world, model->places[0].byte);
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        const bool is_down = turn == 0;
        const char *keys = is_down ? "gj" : "gk";
        while (row != (is_down ? last : first)) {
            uint32_t at = 0;
            while (model->places[at].row != row) at += 1;
            const uint32_t next = model_go(model, at, 1, is_down);
            TEST_CHECK(vim_world_keys(world, keys) == BLK_OK);
            check_row(world, keys, row, next);
            row = next;
        }
    }
}

/// #769. Thai, whose marks may start a row, and a hint that fills more than one.
static void every_row_is_a_step(void) {
    static const char thai[] =
        "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8\x99\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8\xA1\xE0"
        "\xB8\xB5\xE0\xB8\x9C\xE0\xB8\xB9\xE0\xB9\x89\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8"
        "\xA3\xE0\xB8\xB9\xE0\xB9\x89\xE0\xB9\x80\xE0\xB8\xA3\xE0\xB8\xB7\xE0\xB9\x88\xE0\xB8\xAD"
        "\xE0\xB8\x87\xE0\xB8\x99\xE0\xB8\xB5\xE0\xB9\x89\xE0\xB8\x94\xE0\xB8\xB5\xE0\xB8\x81\xE0"
        "\xB8\xA7\xE0\xB9\x88\xE0\xB8\xB2\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8\x84"
        "\xE0\xB8\xB4\xE0\xB8\x94\xE0\xB9\x84\xE0\xB8\xA7\xE0\xB9\x89\xE0\xB8\xA1\xE0\xB8\xB2\xE0"
        "\xB8\x81\xE0\xB9\x81\xE0\xB8\xA5\xE0\xB8\xB0\xE0\xB8\xA2\xE0\xB8\xB1\xE0\xB8\x87\xE0\xB9"
        "\x84\xE0\xB8\xA1\xE0\xB9\x88\xE0\xB9\x84\xE0\xB8\x94\xE0\xB9\x89\xE0\xB8\x9E\xE0\xB8\xB9"
        "\xE0\xB8\x94\xE0\xB8\x96\xE0\xB8\xB6\xE0\xB8\x87\xE0\xB9\x80\xE0\xB8\xA3\xE0\xB8\xB7\xE0"
        "\xB9\x88\xE0\xB8\xAD\xE0\xB8\x87\xE0\xB8\xAD\xE0\xB8\xB7\xE0\xB9\x88\xE0\xB8\x99";
    static const char code[] = "first line\nlet value = compute(one, two);\nlast line";
    static rows_model model;
    for (uint32_t columns = 6; columns <= 30U; columns += 1) {
        for (uint32_t kind = 0; kind < 2U; kind += 1) {
            const char *text = kind == 0 ? thai : code;
            const uint32_t size = (uint32_t)strlen(text);
            vim_world world;
            vim_world_open(
                &world, vim_piece(text), 0, (vim_world_size){.columns = columns, .rows = 30});
            const blk_hint hint = {.size = sizeof(hint),
                .start = 20,
                .end = 20,
                .text = vim_piece(": Map<String, List<Integer>>")};
            blk_mark added = {0};
            if (kind == 1) TEST_CHECK(blk_view_hint_add(world.view, &hint, &added) == BLK_OK);
            model_read(&world, size, &model);
            go_down_and_back(&world, &model);
            vim_world_close(&world);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_row_is_a_step), TEST_CASE(each_row_with_a_place_is_a_step)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
