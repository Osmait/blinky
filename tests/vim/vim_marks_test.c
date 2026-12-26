// The marks of Vim whose lines go away and come back, against a slow model that knows each line by
// its number.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim/jumps.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define KEYS_MAX 64U
#define TEXT_MAX 4096U

/// Some keys over six lines, from `a1` to `f6`. They end with a letter that is taken away where the
/// mark is, or where the cursor was if there is no mark.
typedef struct marks_row {
    const char *keys;
    const char *after;
    bool is_forgotten; // The message is E20.
} marks_row;

static bool marks_says_e20(vim_world *world) {
    const char says[] = "E20: Mark not set";
    const blk_vim_state state = vim_world_state(world);
    return state.message.text_bytes == sizeof(says) - 1U &&
           memcmp(state.message.text, says, sizeof(says) - 1U) == 0;
}

/// As Neovim 0.13.0 and Vim 9.2 do them.
static const marks_row marks_rows[] = {
    {"jmajdk:'a,'ad<CR>", "a1\nd4\ne5\nf6", true},
    {"jmaVd:1,'ad<CR>", "a1\nc3\nd4\ne5\nf6", true},
    {"jmajjmbkkVjjd:'a,'bs/$/X/<CR>", "a1\ne5\nf6", true},
    {"jmaddGp'ax", "a1\nc3\nd4\ne5\nf6\n2", true},
    {"jjmak:2,3d<CR>:'a,$s/$/!/<CR>", "a1\nd4\ne5\nf6", true},
    {"jma:%d<CR>u'aix<Esc>", "a1\nxb2\nc3\nd4\ne5\nf6", false},
    // Each way to take a line out.
    {"jma:g/b2/d<CR>'ax", "a1\n3\nd4\ne5\nf6", true},
    {"jjma:g/[bc]/d<CR>'ax", "a1\n4\ne5\nf6", true},
    {"Gma:g/f/d<CR>'ax", "a1\nb2\nc3\nd4\n5", true},
    {"jma:v/a1/d<CR>'ax", "1", true},
    {"jma:g/b2/normal dd<CR>'ax", "a1\n3\nd4\ne5\nf6", true},
    {"jmakVjjcq<Esc>'ax", "\nd4\ne5\nf6", true},
    {"jmaggvjjd'ax", "\nd4\ne5\nf6", true},
    {"jmaggvjjcq<Esc>'ax", "3\nd4\ne5\nf6", true},
    {"yyjmaVp'ax", "a1\n1\nc3\nd4\ne5\nf6", true},
    {"jmadip'ax", "", true},
    {"Gmadd'ax", "a1\nb2\nc3\nd4\n5", true},
    {"jix<Esc>dd`^x", "a1\n3\nd4\ne5\nf6", true},
    {"3Gggjjdd''x", "a1\nb2\n4\ne5\nf6", true},
    // In these it goes with its line, or stays in it.
    {"jmaggvjd'ax", "\nc3\nd4\ne5\nf6", false},
    {"jmacc<Esc>'aix<Esc>", "a1\nx\nc3\nd4\ne5\nf6", false},
    {"jma:2m0<CR>'ax", "2\na1\nc3\nd4\ne5\nf6", false},
    {"jmakJ'ax", "1 b2\nc3\nd4\ne5\nf6", false},
    {"jma:%s/\\n//<CR>'ax", "1b2c3d4e5f6", false},
    // The area and the last change are in the line that is left.
    {"jmaVd'<x", "a1\n3\nd4\ne5\nf6", false},
    {"jmaVd'>x", "a1\n3\nd4\ne5\nf6", false},
    {"jmaVd'[x", "a1\n3\nd4\ne5\nf6", false},
    {"jmaVd']x", "a1\n3\nd4\ne5\nf6", false},
    // Undo gives it back, in its column, and redo takes it away again.
    {"jlmaddu`ax", "a1\nb\nc3\nd4\ne5\nf6", false},
    {"jlmaddu<C-r>`ax", "a1\n3\nd4\ne5\nf6", true},
    {"jlmaddu<C-r>u`ax", "a1\nb\nc3\nd4\ne5\nf6", false},
    {"jmakvjdu<C-r>u'ax", "a1\n2\nc3\nd4\ne5\nf6", false},
    {"jma:2,3d<CR>:undo<CR>'ax", "a1\n2\nc3\nd4\ne5\nf6", false},
    {"jjma:g/[bc]/d<CR>u'ax", "a1\nb2\n3\nd4\ne5\nf6", false},
    {"jma:2,3m$<CR>:s/$/x/<CR>uu'ax", "a1\n2\nc3\nd4\ne5\nf6", false},
    {"jjmaggdddddduu'ax", "b2\n3\nd4\ne5\nf6", false},
    {"jjma:2,4s/.*/z/<CR>:2,4sort u<CR>u'ax", "a1\nz\n\nz\ne5\nf6", false},
    // One of a line that an undo takes away.
    {"onew<Esc>mau'ax", "1\nb2\nc3\nd4\ne5\nf6", true},
    {"Onew<Esc>mau'ax", "1\nb2\nc3\nd4\ne5\nf6", true},
    {"onew<Esc>mau<C-r>'ax", "a1\new\nb2\nc3\nd4\ne5\nf6", false},
    // Who sets it again keeps it there.
    {"jmaddjmau'ax", "a1\nb2\nc3\n4\ne5\nf6", false},
};

static void a_mark_goes_away_with_its_line(void) {
    static char text[TEXT_MAX];
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(marks_rows) / sizeof(marks_rows[0]); index += 1) {
        const marks_row *row = &marks_rows[index];
        vim_world world;
        vim_world_open(&world, vim_piece("a1\nb2\nc3\nd4\ne5\nf6"), 0, (vim_world_size){0});
        (void)vim_world_keys(&world, row->keys);
        // What comes after a mark that is not set is done where the cursor is.
        (void)vim_world_text(&world, text, sizeof(text));
        if (strcmp(text, row->after) != 0 || marks_says_e20(&world) != row->is_forgotten) {
            wrong += 1;
            (void)fprintf(stderr, "%s gives [%s], and not [%s]\n", row->keys, text, row->after);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

// The model --------------------------------------------------------------------------------------

#define LINES_MAX 256U
#define LETTERS 3U
#define STEPS_MAX 30U // The ones that the engine keeps are a few more.
#define RUNS 600U

/// A line has a number that no other one had, and its text is another number.
typedef struct model_line {
    uint32_t id;
    uint32_t text;
} model_line;

typedef struct model_mark {
    uint32_t id; // Zero if it is not set.
    uint32_t column;
    uint32_t stamp;
} model_mark;

typedef struct model_state {
    model_line lines[LINES_MAX];
    uint32_t count;
    model_mark marks[LETTERS];
} model_state;

typedef struct model {
    model_state states[STEPS_MAX + 1U];
    uint32_t now;
    uint32_t last; // The newest one that a redo can give.
    uint32_t next; // For numbers.
    uint32_t taken[LINES_MAX];
    uint32_t taken_count;
} model;

static model_state *model_now(model *self) {
    return &self->states[self->now];
}

/// The state after a new step of undo, which starts as the one before.
static model_state *model_step(model *self) {
    TEST_CHECK(self->now < STEPS_MAX);
    self->states[self->now + 1U] = self->states[self->now];
    self->now += 1;
    self->last = self->now;
    return model_now(self);
}

static bool model_has(const model_state *state, uint32_t id) {
    for (uint32_t row = 0; row < state->count; row += 1) {
        if (state->lines[row].id == id) return true;
    }
    return false;
}

static void model_take(model *self, model_state *state, uint32_t row, uint32_t count) {
    TEST_CHECK(row + count <= state->count);
    self->taken_count = count;
    for (uint32_t index = 0; index < count; index += 1) {
        self->taken[index] = state->lines[row + index].text;
        for (uint32_t mark = 0; mark < LETTERS; mark += 1) {
            if (state->marks[mark].id == state->lines[row + index].id) state->marks[mark].id = 0;
        }
    }
    (void)memmove(&state->lines[row], &state->lines[row + count],
        (state->count - row - count) * sizeof(model_line));
    state->count -= count;
}

static void model_put(
    model *self, model_state *state, uint32_t row, const uint32_t *texts, uint32_t count) {
    TEST_CHECK(state->count + count <= LINES_MAX);
    (void)memmove(
        &state->lines[row + count], &state->lines[row], (state->count - row) * sizeof(model_line));
    for (uint32_t index = 0; index < count; index += 1) {
        self->next += 1;
        state->lines[row + index] = (model_line){.id = self->next, .text = texts[index]};
    }
    state->count += count;
}

/// Undo or redo: the text is the one of that state. A mark that nobody set again is as it was
/// there, and another one stays if its line does.
static void model_go(model *self, uint32_t to) {
    const model_state before = *model_now(self);
    self->now = to;
    model_state *state = model_now(self);
    for (uint32_t index = 0; index < LETTERS; index += 1) {
        const model_mark *mark = &before.marks[index];
        const bool is_same = mark->stamp == state->marks[index].stamp;
        if (!is_same && model_has(state, mark->id)) state->marks[index] = *mark;
        state->marks[index].stamp = mark->stamp;
    }
}

// Both of them -----------------------------------------------------------------------------------

static void both_check(vim_world *world, model *self, const char *keys) {
    static char text[TEXT_MAX];
    static char want[TEXT_MAX];
    const model_state *state = model_now(self);
    const bk_vim_window *window = &world->vim->windows[world->window - 1U];
    uint32_t places[LETTERS];
    for (uint32_t index = 0; index < LETTERS; index += 1) places[index] = BK_VIM_NOWHERE;
    want[0] = 0;
    for (uint32_t row = 0; row < state->count; row += 1) {
        char line[16];
        (void)snprintf(line, sizeof(line), "%sL%u", row == 0 ? "" : "\n", state->lines[row].text);
        for (uint32_t index = 0; index < LETTERS; index += 1) {
            if (state->marks[index].id != state->lines[row].id) continue;
            places[index] = (uint32_t)strlen(want) + (row == 0 ? 0U : 1U) +
                            state->marks[index].column;
        }
        test_text_add(want, sizeof(want), line);
    }
    (void)vim_world_text(world, text, sizeof(text));
    bool is_right = strcmp(text, want) == 0;
    for (uint32_t index = 0; index < LETTERS; index += 1) {
        const uint32_t place = bk_vim_letter_mark(window, 'a' + index);
        if (place == places[index]) continue;
        (void)fprintf(
            stderr, "'%c is at %u and not at %u\n", (char)('a' + index), place, places[index]);
        is_right = false;
    }
    if (!is_right) (void)fprintf(stderr, "after %s\n[%s]\n[%s]\n", keys, text, want);
    TEST_CHECK(is_right);
}

/// Lines go out: with an operator, in Visual mode, with `:d`, or line by line with `:g`.
static void both_delete(model *self, char *keys, uint32_t row, uint32_t number) {
    static const char *const ways[][3] = {
        {"", "Gd", "j"}, {"", "GV", "jd"}, {":", ";+", "d<CR>"}, {":", ";+", "g/L/d<CR>"}};
    model_state *state = model_step(self);
    const uint32_t most = state->count - 1U - row < 3U ? state->count - 1U - row : 3U;
    const uint32_t more = most > 0 ? number % (most + 1U) : 0;
    if (more + 1U == state->count) { // One line has to stay.
        self->now -= 1U;
        self->last = self->now;
        (void)snprintf(keys, KEYS_MAX, "<Esc>");
        return;
    }
    if (more == 0) {
        (void)snprintf(keys, KEYS_MAX, "%uGdd", row + 1U);
    } else {
        const char *const *way = ways[number / 8U % 4U];
        (void)snprintf(keys, KEYS_MAX, "%s%u%s%u%s", way[0], row + 1U, way[1], more, way[2]);
    }
    model_take(self, state, row, more + 1U);
    // Each line of a `:g` was another delete, so the register has the last one.
    if (more > 0 && number / 8U % 4U == 3U) {
        self->taken[0] = self->taken[more];
        self->taken_count = 1;
    }
}

static void both_put(model *self, char *keys, uint32_t row, uint32_t number) {
    model_state *state = model_step(self);
    const bool is_after = number % 2U == 0;
    const uint32_t text = self->next + 1U;
    if (number % 4U < 2U && self->taken_count > 0) {
        (void)snprintf(keys, KEYS_MAX, "%uG%s", row + 1U, is_after ? "p" : "P");
        model_put(self, state, row + (is_after ? 1U : 0U), self->taken, self->taken_count);
        return;
    }
    (void)snprintf(keys, KEYS_MAX, "%uG%sL%u<Esc>", row + 1U, is_after ? "o" : "O", text);
    model_put(self, state, row + (is_after ? 1U : 0U), &text, 1);
}

/// `:m`, or a delete and a put that are one step of undo.
static void both_move(model *self, char *keys, uint32_t row, uint32_t number) {
    model_state *state = model_step(self);
    const uint32_t to = number / 2U % state->count; // In the lines without that one.
    const model_line line = state->lines[row];
    if (number % 2U == 0 || state->count < 3U) {
        if (to != row) (void)snprintf(keys, KEYS_MAX, ":%um%u<CR>", row + 1U, to + (to > row));
        if (to == row) (void)snprintf(keys, KEYS_MAX, "%uG", row + 1U);
        const uint32_t taken = self->taken_count;
        const uint32_t first = self->taken[0];
        model_mark marks[LETTERS];
        (void)memcpy(marks, state->marks, sizeof(marks));
        model_take(self, state, row, 1);
        model_put(self, state, to, &line.text, 1);
        state->lines[to].id = line.id;
        (void)memcpy(state->marks, marks, sizeof(marks));
        self->taken_count = taken;
        self->taken[0] = first;
        if (to != row) return;
        self->now -= 1U; // A step that changes nothing is not one.
        self->last = self->now;
        return;
    }
    (void)snprintf(keys, KEYS_MAX, ":%unormal ddggp<CR>", row + 1U);
    model_take(self, state, row, 1);
    model_put(self, state, 1, self->taken, 1);
}

static void both_mark(model *self, char *keys, uint32_t row, uint32_t number, uint32_t stamp) {
    model_state *state = model_now(self);
    const uint32_t mark = number % LETTERS;
    const uint32_t column = number / LETTERS % 2U;
    (void)snprintf(
        keys, KEYS_MAX, "%uG%s%c", row + 1U, column == 0 ? "0m" : "0lm", (char)('a' + mark));
    state->marks[mark] = (model_mark){.id = state->lines[row].id, .column = column, .stamp = stamp};
}

static void both_key(model *self, char *keys, test_random *random) {
    const uint32_t what = test_random_next(random) % 16U;
    const uint32_t number = test_random_next(random) >> 4U;
    const uint32_t row = (test_random_next(random) >> 4U) % model_now(self)->count;
    if (what < 4U) {
        both_mark(self, keys, row, number, test_random_next(random) | 1U);
    } else if (what < 7U && self->now > 0) {
        (void)snprintf(keys, KEYS_MAX, "u");
        model_go(self, self->now - 1U);
    } else if (what < 9U && self->now < self->last) {
        (void)snprintf(keys, KEYS_MAX, "<C-r>");
        model_go(self, self->now + 1U);
    } else if (self->now == STEPS_MAX) {
        (void)snprintf(keys, KEYS_MAX, "<Esc>");
    } else if (what < 12U) {
        both_delete(self, keys, row, number);
    } else if (what < 14U) {
        both_put(self, keys, row, number);
    } else {
        both_move(self, keys, row, number);
    }
}

static void each_mark_is_as_in_a_list_of_lines(void) {
    static model self;
    test_random random = {.state = 434};
    for (uint32_t run = 0; run < RUNS; run += 1) {
        self = (model){.next = 6};
        self.states[0].count = 6;
        for (uint32_t row = 0; row < 6U; row += 1) {
            self.states[0].lines[row] = (model_line){.id = row + 1U, .text = row + 1U};
        }
        vim_world world;
        vim_world_open(&world, vim_piece("L1\nL2\nL3\nL4\nL5\nL6"), 0, (vim_world_size){0});
        static char all[TEXT_MAX]; // The keys of this run.
        all[0] = 0;
        for (uint32_t step = 0; step < 60U; step += 1) {
            char keys[KEYS_MAX] = "";
            both_key(&self, keys, &random);
            test_text_add(all, sizeof(all), keys);
            test_text_add(all, sizeof(all), " ");
            TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
            both_check(&world, &self, all);
        }
        vim_world_close(&world);
    }
}

/// The marks of a step that is too old to be known are as the text leaves them.
static void an_old_step_leaves_the_marks(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("a1\nb2\nc3\nd4"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "jmajmbkdd") == BLK_OK);
    for (uint32_t step = 0; step < BK_VIM_UNDO_MARKS; step += 1) {
        TEST_CHECK(vim_world_keys(&world, "Gix<Esc>") == BLK_OK);
    }
    TEST_CHECK(vim_world_keys(&world, "33u") == BLK_OK);
    (void)vim_world_keys(&world, "'a");
    TEST_CHECK(marks_says_e20(&world));
    TEST_CHECK(vim_world_keys(&world, "'bx") == BLK_OK);
    vim_world_check(&world, "a1\nb2\n3\nd4", vim_world_state(&world).cursor);
    vim_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_mark_goes_away_with_its_line),
        TEST_CASE(each_mark_is_as_in_a_list_of_lines), TEST_CASE(an_old_step_leaves_the_marks)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
