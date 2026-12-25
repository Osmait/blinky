// Insert and Replace mode, where the recorded cases have nothing.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Some keys over a text, and how it ends.
typedef struct typed_case {
    const char *text;
    const char *keys;
    const char *after;
    uint64_t cursor;
} typed_case;

static void check_typed(const typed_case *cases, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(cases[index].text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

/// What Neovim 0.13 does with each one, but for the key Insert: there the old letter of another
/// place does not come back.
static void replace_mode_gives_back_only_what_it_took(void) {
    static const char text[] = "h\xC3\xA9llo world\nsecond line";
    static const typed_case cases[] = {
        {text, "Rx<Right><BS>", "x\xC3\xA9llo world\nsecond line", 1},
        {text, "Rx<Insert>\xC3\xA9<Insert><BS>", "x\xC3\xA9\xC3\xA9llo world\nsecond line", 1},
        {text, "Rxy<Insert><BS><BS>\xC3\xA9<Insert><BS>", "\xC3\xA9llo world\nsecond line", 0},
        {text, "wRabc<Down><BS><BS><BS>", "h\xC3\xA9llo abcld\nsecond line", 19},
        {text, "wRabc<Left><Left><BS>", "h\xC3\xA9llo abcld\nsecond line", 7},
        {text, "wRabc<C-w>", "h\xC3\xA9llo world\nsecond line", 7},
        {text, "wRabc<C-u>", "h\xC3\xA9llo world\nsecond line", 7},
        {text, "wRabc<C-w><BS>", "h\xC3\xA9llo world\nsecond line", 6},
        {text, "wRab cd<C-w>", "h\xC3\xA9llo ab ld\nsecond line", 10},
        {text, "wRabcdefgh<C-u>", "h\xC3\xA9llo world\nsecond line", 7},
        {text, "wR<C-w>x", "x\xC3\xA9llo world\nsecond line", 1},
        {text, "wRab<C-t><BS><BS>", "\th\xC3\xA9llo world\nsecond line", 8},
        {text, "wRab<Del><BS><BS>", "h\xC3\xA9llo wold\nsecond line", 7},
        {text, "Rab<CR>cd<BS><BS><BS><BS><BS>", "h\xC3\xA9llo world\nsecond line", 0},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// As Vim 9.2 too.
static void replace_mode_goes_over_the_line_breaks(void) {
    static const typed_case cases[] = {
        {"one b a", ":set ai<CR>3lR<CR>x", "one\nx a", 5},
        {"one b a", ":set ai<CR>3lR<CR>x<BS><BS>z", "onezb a", 4},
        {"one b a", ":set ai<CR>3lR<CR>x<C-u><C-u>", "one b a", 3},
        {"one b a", ":set ai<CR>3lR<CR><BS><BS>", "one b a", 2},
        {"one b a", ":set noai<CR>3lR<CR>x", "one\nxb a", 5},
        {"abc\ndef", "jR<BS>X", "abcX\ndef", 4},
        {"abc\ndef", "jR<BS><BS>X<BS><BS>", "abc\ndef", 1},
        {"abc\ndef", "jRxy<C-w><C-w>X", "abcX\ndef", 4},
        {"abc\ndef", "jRxy<C-u><C-u>X", "abcX\ndef", 4},
    };
    check_typed(cases, sizeof(cases) / sizeof(cases[0]));
}

/// The app writes over what was typed, and Backspace only goes back.
static void replace_mode_forgets_what_the_app_changed(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("hello you"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "Rxyz") == BLK_OK);
    const blk_edit edit = {
        .start = 1, .end = 3, .text = (const uint8_t *)"\xC3\xA9", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "<BS>") == BLK_OK);
    vim_world_check(&world, "x\xC3\xA9lo you", 1);
    // One that is before goes on.
    TEST_CHECK(vim_world_keys(&world, "ab") == BLK_OK);
    const blk_edit before = {.text = (const uint8_t *)"> ", .text_bytes = 2};
    const blk_command adds = {.size = sizeof(adds), .edits = &before, .count = 1};
    TEST_CHECK(blk_document_edit(world.document, &adds, NULL) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "<BS><BS>") == BLK_OK);
    vim_world_check(&world, "> x\xC3\xA9lo you", 3);
    vim_world_close(&world);
}

#define MODEL_LETTERS 200U
#define MODEL_BYTES 1024U
#define MODEL_RUNS 300U
#define MODEL_KEYS 60U

/// A line of letters, and the ones that Replace mode took, the last one at the end.
typedef struct replace_model {
    const char *letters[MODEL_LETTERS];
    uint32_t count;
    const char *taken[MODEL_LETTERS]; // NULL if it was after the end of the line.
    uint32_t taken_count;
    uint32_t cursor;
    uint32_t first;     // CTRL-U stops once where the insert started.
    bool is_first_lost; // Backspace went before it, and it is a byte that nobody moves, as in Vim.
    bool has_changed;
} replace_model;

static void model_put(replace_model *model, uint32_t at, uint32_t gone, const char *letter) {
    const uint32_t added = letter == NULL ? 0U : 1U;
    TEST_CHECK(at + gone <= model->count);
    TEST_CHECK(model->count + added <= MODEL_LETTERS);
    (void)memmove(model->letters + at + added, model->letters + at + gone,
        (size_t)(model->count - at - gone) * sizeof(char *));
    if (letter != NULL) model->letters[at] = letter;
    model->count = model->count - gone + added;
}

static void model_back(replace_model *model) {
    if (model->cursor == 0) return;
    model->cursor -= 1;
    model->has_changed = true;
    if (model->cursor < model->first) model->is_first_lost = true;
    if (model->taken_count == 0) return;
    model->taken_count -= 1;
    model_put(model, model->cursor, 1, model->taken[model->taken_count]);
}

static void model_move(replace_model *model, uint32_t to) {
    if (to == model->cursor) return;
    model->cursor = to;
    const bool is_before = model->is_first_lost ? to == 0 : to <= model->first;
    if (is_before || !model->has_changed) {
        model->first = to;
        model->is_first_lost = false;
    }
    model->taken_count = 0;
}

static void model_line_back(replace_model *model) {
    const uint32_t to = model->first < model->cursor ? model->first : 0U;
    while (model->cursor > to) model_back(model);
    if (to < model->first) model->first = to;
    model->is_first_lost = false;
    model->has_changed = true;
}

/// Does one key at random in both.
static void model_step(replace_model *model, vim_world *world, test_random *random) {
    static const char *const letters[] = {"a", "\xC3\xA9", "\xF0\x9F\x98\x80", "b", " "};
    const char *letter = letters[test_random_next(random) % (sizeof(letters) / sizeof(letters[0]))];
    const char *keys = letter;
    const uint64_t choice = test_random_next(random) % 16U;
    if (choice < 7U) {
        const bool is_over = model->cursor < model->count;
        model->taken[model->taken_count] = is_over ? model->letters[model->cursor] : NULL;
        model->taken_count += 1;
        model_put(model, model->cursor, is_over ? 1U : 0U, letter);
        model->cursor += 1;
        model->has_changed = true;
    } else if (choice < 12U) {
        keys = "<BS>";
        model_back(model);
    } else if (choice == 12U) {
        keys = "<Left>";
        if (model->cursor > 0) model_move(model, model->cursor - 1U);
    } else if (choice == 13U) {
        keys = "<Right>";
        if (model->cursor < model->count) model_move(model, model->cursor + 1U);
    } else if (choice == 14U && !model->is_first_lost) {
        keys = "<C-u>";
        model_line_back(model);
    } else {
        // It is in Insert mode for one letter.
        TEST_CHECK(vim_world_keys(world, "<Insert>") == BLK_OK);
        TEST_CHECK(vim_world_keys(world, letter) == BLK_OK);
        keys = "<Insert>";
        model_put(model, model->cursor, 0, letter);
        model->cursor += 1;
        model->taken_count = 0;
        model->has_changed = true;
    }
    TEST_CHECK(vim_world_keys(world, keys) == BLK_OK);
}

/// Writes the letters one after another, and answers where the cursor is.
static uint64_t model_text(const replace_model *model, char *text) {
    size_t size = 0;
    uint64_t cursor = 0;
    for (uint32_t at = 0; at < model->count; at += 1) {
        const size_t bytes = strlen(model->letters[at]);
        if (at == model->cursor) cursor = size;
        TEST_CHECK(size + bytes < MODEL_BYTES);
        (void)memcpy(text + size, model->letters[at], bytes);
        size += bytes;
    }
    text[size] = 0;
    return model->cursor == model->count ? size : cursor;
}

static void replace_mode_is_as_a_list_of_letters(void) {
    static const char *const first[] = {"o", "\xC3\xB1", "n", " ", "\xE6\x97\xA5"};
    test_random random = {.state = 196};
    for (uint32_t run = 0; run < MODEL_RUNS; run += 1) {
        replace_model model = {.count = (uint32_t)(test_random_next(&random) % 12U)};
        char text[MODEL_BYTES];
        for (uint32_t at = 0; at < model.count; at += 1) {
            model.letters[at] = first[test_random_next(&random) % 5U];
        }
        (void)model_text(&model, text);
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set noautoindent") == BLK_OK); // For CTRL-U.
        TEST_CHECK(vim_world_keys(&world, "R") == BLK_OK);
        for (uint32_t key = 0; key < MODEL_KEYS; key += 1) {
            model_step(&model, &world, &random);
            const uint64_t cursor = model_text(&model, text);
            vim_world_check(&world, text, cursor);
        }
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(replace_mode_gives_back_only_what_it_took),
        TEST_CASE(replace_mode_goes_over_the_line_breaks),
        TEST_CASE(replace_mode_forgets_what_the_app_changed),
        TEST_CASE(replace_mode_is_as_a_list_of_letters)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
