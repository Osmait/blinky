// Every command, in every text, with every way to put many cursors: which of them cost more than
// the text grows. `growth_rows.c` has what somebody thought of, and this is the rest.
//
// Usage: growth_sweep KNOWN PART PARTS | growth_sweep --say PART PARTS | growth_sweep --wrong
//        growth_sweep --one 'COMMAND | TEXT | CURSORS'
//
// `--one` says what one of them costs in five sizes, for who corrects it.
//
// KNOWN has the ones that cost too much and wait for their correction, a line each. It is an error
// if one of them is right now, so that the file only gets shorter.
#include "growth.h"

#include "blinky.h"

#include "sweep_commands.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// So small that no line gets to the 10,000 bytes from which it is painted in another way. The large
// one has some 1,000 cursors, where what goes over all of them for each one is seen well.
#define SIZE 256U
#define TIMES 4U
// What costs too much is tried again with twice as much of everything. One that only has a step, as
// a list that starts to be read in another way, does not cost too much there.
#define SIZE_MAX_TRIED (SIZE * TIMES * 2U)
// Some 2 ms. Less is no wait, whatever it grows: a small text has less than a screen to paint. With
// 1,024 cursors, going over all of them for each one is more than this.
#define WORK_SMALL 1500000U
#define NAME_MAX 160U
#define KNOWN_MAX 4096U

typedef struct sweep_text {
    const char *name;
    growth_text kind;
    uint32_t lines; // One has lines of its own, and others are one line that is cut in so many.
} sweep_text;

static const sweep_text texts[] = {
    {"code", GROWTH_CODE, 0},
    {"blank lines", GROWTH_BLANK, 0},
    {"lines of blanks", GROWTH_BLANKS, 0},
    {"brackets inside of others", GROWTH_NEST, 0},
    {"a line of words", GROWTH_LONG, 1},
    {"a line of a word", GROWTH_LETTERS, 1},
    {"a line of blanks", GROWTH_SPACES, 1},
    {"a line of pairs", GROWTH_PAIRS, 1},
    {"three lines of words", GROWTH_LONG, 3},
    {"three lines of blanks", GROWTH_SPACES, 3},
};
#define TEXTS_COUNT (sizeof(texts) / sizeof(texts[0]))

typedef enum sweep_shape {
    SWEEP_ONE,
    SWEEP_EACH,
    SWEEP_BACK,
    SWEEP_TURNS, // One in each third of the text, and then the next one of each: no two are close.
    SWEEP_SELECTED, // Each one up to the next one, so that nothing is left between them.
    SWEEP_WORDS,    // A half of that: a word in each line, as after `Ctrl+Shift+L`.
    SWEEP_SHAPES,
} sweep_shape;

static const char *const shapes[SWEEP_SHAPES] = {
    "one cursor", "many", "many from the end", "many by turns", "many selections", "many words"};

// The keys of Vim have one cursor, and what is many is the count or the lines of `:g`.
#define SHAPES_OF(command) ((command)->keys == NULL ? (uint32_t)SWEEP_SHAPES : 1U)

typedef struct sweep_cell {
    const sweep_command *command;
    const sweep_text *text;
    sweep_shape shape;
} sweep_cell;

typedef struct cost {
    uint64_t action;
    uint64_t frame;
    uint64_t undo;
} cost;

// The cursors
// --------------------------------------------------------------------------------------

/// Where a unit of the text starts: a line, or a word or a letter of the only one.
static uint64_t place_of(const growth_world *world, const sweep_text *text, uint32_t unit) {
    const blk_text *now = blk_document_text(world->document);
    if (text->lines > 0) return blk_text_end(now).byte * unit / world->size;
    uint64_t start = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_text_line(now, unit, &start, &end) == BLK_OK);
    return start + (end - start > 4U ? 4U : end - start);
}

static uint32_t unit_of(sweep_shape shape, uint32_t index, uint32_t size) {
    if (shape == SWEEP_ONE) return size / 2U;
    if (shape == SWEEP_BACK) return size - 1U - index;
    if (shape != SWEEP_TURNS) return index;
    const uint32_t third = size / 3U;
    return index < third * 3U ? ((index % 3U) * third) + (index / 3U) : index;
}

static void cursors_put(growth_world *world, const sweep_text *text, sweep_shape shape) {
    static blk_selection places[SIZE_MAX_TRIED];
    const uint32_t count = shape == SWEEP_ONE ? 1U : world->size;
    TEST_CHECK(count <= SIZE_MAX_TRIED);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t unit = unit_of(shape, index, world->size);
        const uint64_t start = place_of(world, text, unit);
        const bool selects = shape == SWEEP_SELECTED || shape == SWEEP_WORDS;
        const bool has_more = selects && unit + 1U < world->size;
        const uint64_t next = has_more ? place_of(world, text, unit + 1U) : start;
        const uint64_t half = start + ((next - start) / 2U);
        places[index] = (blk_selection){
            .anchor = start, .cursor = shape == SWEEP_WORDS ? half : next};
    }
    TEST_CHECK(blk_editor_select(world->editor, places, count, NULL) == BLK_OK);
}

/// Cuts the only line in some, each one with a letter at its start.
static void lines_cut(growth_world *world, const sweep_text *text) {
    const uint64_t bytes = blk_text_end(blk_document_text(world->document)).byte;
    for (uint32_t line = text->lines - 1U; line > 0; line -= 1) {
        const uint64_t at = bytes * line / text->lines;
        const blk_edit edit = {
            .start = at, .end = at, .text = (const uint8_t *)"\nx", .text_bytes = 2};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
    }
}

/// A letter at each cursor: a text where somebody has typed is in many pieces, and a new one is
/// not.
static void letters_type(growth_world *world, const sweep_text *text) {
    const bool is_blank = text->kind == GROWTH_SPACES || text->kind == GROWTH_BLANKS;
    cursors_put(world, text, SWEEP_EACH);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .text = (const uint8_t *)(is_blank ? " " : "b"),
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(world->editor, &command, NULL) == BLK_OK);
}

// What it costs
// ------------------------------------------------------------------------------------

static uint64_t version_of(const growth_world *world) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    return info.version;
}

static void rest(growth_world *world) {
    growth_rest(world);
    growth_frame(world);
    growth_rest(world);
}

/// What it answers is not looked at: what has nothing to do, or has no room, has to say it soon
/// too.
static void command_run(growth_world *world, const sweep_command *command) {
    if (command->keys != NULL) {
        growth_keys(world, command->keys);
        return;
    }
    const char *text = command->text == NULL ? "" : command->text;
    const blk_editor_command asked = {.size = sizeof(asked),
        .kind = command->kind,
        .flags = command->flags,
        .way = command->way,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    (void)blk_editor_do(world->editor, &asked, NULL);
}

// The sample that has to be refused: a command that looks at the text again for each line of it.
static bool is_wrong_on_purpose;

static cost cost_of(const sweep_cell *cell, uint32_t size) {
    const growth_row row = {.name = "sweep", .text = cell->text->kind, .cursors = GROWTH_MIDDLE};
    growth_world world;
    growth_world_open(&world, &row, size);
    if (cell->text->lines > 1U) lines_cut(&world, cell->text);
    if (cell->shape != SWEEP_ONE) letters_type(&world, cell->text);
    cursors_put(&world, cell->text, cell->shape);
    rest(&world);
    const uint64_t version = version_of(&world);
    cost found = {0};
    growth_work_start();
    const uint32_t times = is_wrong_on_purpose ? size : 1U;
    for (uint32_t time = 0; time < times; time += 1) command_run(&world, cell->command);
    found.action = growth_work();
    growth_work_start();
    growth_frame(&world);
    found.frame = growth_work();
    rest(&world);
    if (version_of(&world) != version) {
        growth_work_start();
        (void)blk_document_undo(world.document, NULL);
        found.undo = growth_work();
        rest(&world);
    }
    growth_world_close(&world);
    return found;
}

static bool is_too_much(uint64_t small, uint64_t large) {
    return large > WORK_SMALL + (small * TIMES * 5U / 4U);
}

/// Writes what is wrong, as a line of KNOWN. False if nothing is.
static bool cell_check(const sweep_cell *cell, bool is_said, char *line) {
    const cost small = cost_of(cell, SIZE);
    const cost large = cost_of(cell, SIZE * TIMES);
    bool action = is_too_much(small.action, large.action);
    bool frame = is_too_much(small.frame, large.frame);
    bool undo = is_too_much(small.undo, large.undo);
    if (action || frame || undo) {
        const cost middle = cost_of(cell, SIZE * 2U);
        const cost huge = cost_of(cell, SIZE_MAX_TRIED);
        action = action && is_too_much(middle.action, huge.action);
        frame = frame && is_too_much(middle.frame, huge.frame);
        undo = undo && is_too_much(middle.undo, huge.undo);
    }
    const int bytes = snprintf(line, NAME_MAX, "%s | %s | %s |%s%s%s", cell->command->name,
        cell->text->name, shapes[cell->shape], action ? " action" : "", frame ? " frame" : "",
        undo ? " undo" : "");
    TEST_CHECK(bytes > 0 && (uint32_t)bytes < NAME_MAX);
    if (is_said && (action || frame || undo)) {
        (void)printf("%-90s %11llu x%-5.1f %11llu x%-5.1f %11llu x%-5.1f\n", line,
            (unsigned long long)large.action, (double)large.action / (double)(small.action + 1U),
            (unsigned long long)large.frame, (double)large.frame / (double)(small.frame + 1U),
            (unsigned long long)large.undo, (double)large.undo / (double)(small.undo + 1U));
    }
    return action || frame || undo;
}

// The known ones ----------------------------------------------------------------------------------

static char known[KNOWN_MAX][NAME_MAX];
static bool known_is_seen[KNOWN_MAX];
static uint32_t known_count;

static void known_read(const char *path) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    char line[NAME_MAX];
    while (fgets(line, sizeof(line), file) != NULL) {
        char *end = strchr(line, '\n');
        if (end != NULL) *end = 0;
        if (line[0] == '#' || line[0] == 0) continue;
        TEST_CHECK(known_count < KNOWN_MAX);
        memcpy(known[known_count], line, sizeof(line));
        known_count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
}

/// Whether a line is there, up to the last `|`: what is wrong of it has to be the same too.
static bool known_check(const char *line, bool is_wrong) {
    const char *last = strrchr(line, '|');
    TEST_CHECK(last != NULL);
    const size_t name = (size_t)(last - line);
    for (uint32_t index = 0; index < known_count; index += 1) {
        if (strncmp(known[index], line, name + 1U) != 0) continue;
        known_is_seen[index] = true;
        if (strcmp(known[index], line) == 0) return true;
        (void)printf("it is another now, so correct its line: %s\n    %s\n", known[index],
            is_wrong ? line : "nothing is wrong");
        return false;
    }
    if (is_wrong) (void)printf("it costs too much: %s\n", line);
    return !is_wrong;
}

static int sample_run(void) {
    char line[NAME_MAX];
    is_wrong_on_purpose = true;
    // A move with every cursor, which goes on having all of them.
    const sweep_cell cell = {&sweep_commands[3], &texts[0], SWEEP_EACH};
    if (known_check(line, cell_check(&cell, false, line))) return EXIT_SUCCESS;
    return EXIT_FAILURE;
}

/// The first cell whose name starts so.
static int one_say(const char *asked) {
    for (uint32_t index = 0; index < sweep_commands_count; index += 1) {
        const sweep_command *command = &sweep_commands[index];
        for (uint32_t at = 0; at < TEXTS_COUNT * SHAPES_OF(command); at += 1) {
            const sweep_cell cell = {
                command, &texts[at / SHAPES_OF(command)], (sweep_shape)(at % SHAPES_OF(command))};
            char name[NAME_MAX];
            (void)snprintf(name, sizeof(name), "%s | %s | %s |", command->name, cell.text->name,
                shapes[cell.shape]);
            if (strncmp(name, asked, strlen(asked)) != 0) continue;
            (void)printf("%s\n%8s %14s %14s %14s\n", name, "size", "action", "frame", "undo");
            for (uint32_t size = SIZE / 4U; size <= SIZE * TIMES; size *= 2U) {
                const cost found = cost_of(&cell, size);
                (void)printf("%8u %14llu %14llu %14llu\n", size, (unsigned long long)found.action,
                    (unsigned long long)found.frame, (unsigned long long)found.undo);
            }
            return EXIT_SUCCESS;
        }
    }
    (void)printf("there is nothing with the name %s\n", asked);
    return EXIT_FAILURE;
}

int main(int count, char **arguments) {
    if (count == 2 && strcmp(arguments[1], "--wrong") == 0) return sample_run();
    if (count == 3 && strcmp(arguments[1], "--one") == 0) return one_say(arguments[2]);
    TEST_CHECK(count == 4);
    const bool is_said = strcmp(arguments[1], "--say") == 0;
    if (!is_said) known_read(arguments[1]);
    const uint32_t part = (uint32_t)strtoul(arguments[2], NULL, 10);
    const uint32_t parts = (uint32_t)strtoul(arguments[3], NULL, 10);
    TEST_CHECK(part < parts);
    uint32_t number = 0;
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sweep_commands_count; index += 1) {
        const sweep_command *command = &sweep_commands[index];
        const uint32_t cells = TEXTS_COUNT * SHAPES_OF(command);
        for (uint32_t at = 0; at < cells; at += 1, number += 1) {
            // A prime, so that a part does not have only cells of one way to put the cursors.
            if ((number / 7U) % parts != part) continue;
            const sweep_cell now = {
                command, &texts[at / SHAPES_OF(command)], (sweep_shape)(at % SHAPES_OF(command))};
            char line[NAME_MAX];
            const bool is_wrong = cell_check(&now, is_said, line);
            if (!is_said && !known_check(line, is_wrong)) wrong += 1;
            (void)fflush(stdout);
        }
    }
    if (is_said) return EXIT_SUCCESS;
    (void)printf("%u are not as `%s` says\n", wrong, arguments[1]);
    return wrong == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
