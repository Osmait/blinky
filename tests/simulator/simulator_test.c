// Some seeds of the simulator, and what it found before. A seed that fails says the shortest list
// of actions, which goes here with its correction.
#include "base/seen.h"
#include "simulator/run.h"
#include "simulator/shrink.h"
#include "simulator/simulator.h"
#include "test.h"
#include "text/app.h"

#include "blinky.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SEEDS_EACH 12U
#define SHRINK_SECONDS 10U
// How `sim_words` chooses a long text: which kind it is, its lines, and the first one and the next.
#define LONG_KINDS 16U
#define LONG_KIND 15U
#define LONG_LINES 120U
#define LONG_CHOICES (UINT64_C(36) * LONG_LINES * LONG_KINDS) // All that it takes.

/// What was wrong, what the failure printed, and the situation of `src/base/seen.h` at the place of
/// its correction. A number of a run does something else when an action learns something, and a run
/// that does not get there any more passes and says nothing: it needs another one, that fails
/// without the correction. Or why it has none.
#define GETS_TO(name) BK_SITUATION_##name, NULL
#define HAS_NO_PLACE(why) BK_SITUATIONS_COUNT, why
static const struct {
    const char *what;
    const char *run;
    bk_situation situation;
    const char *why_none;
} found[] = {
    {"all of the first choices",
        "x0 edit:0 undo:0 type:0 vim_keys:0 find:0 find_go:0 complete:0 accept:0 server:0",
        HAS_NO_PLACE("it is of no error: with zeros everything is the first one")},
    {"the ruler had the cursors of before an edit of somebody else",
        "x3859a2d0c48f54df edit:9a676f7deb06e3d6 screen:0 history:d3f1b45 screen:0",
        GETS_TO(RULER_BEHIND)},
    {"the same, in the last line",
        "xe36e910dc3a70af3 edit:127f03628cb416a0 snapshot:0 type:0 accept:0 vim_click:0 command:0 "
        "paste:392b12bdf1 screen:e30ef",
        GETS_TO(RULER_BEHIND)},
    {"proposals for an editor that did not follow another window yet",
        "x9cd707 select:5947 edit:e type_apart:7e70", GETS_TO(PROPOSALS_BEHIND)},
    {"a letter over two linked ranges was lost", "x0 vim_click:406 link:857632 type:ef68dc2d695",
        GETS_TO(LINK_SHARED)},
    {"what to format after a paste started inside of a letter",
        "x7ec1b8aad7dc6d69 paste:ad history:0 vim_question:0 vim_line:0 vim_line:f window:0 "
        "vim_line:0 format:0 edit:0 paste:0 history:6 edit:0 vim_insert:0 link:0 edit:0 edit:1db9 "
        "history:6 paste:c5 format:0 signatures:0 undo:0 command:0 complete:0 edit:1b10307ea55df "
        "vim_line:6237960b type:0 format:a format:0 vim_question:0 format:0 vim_line:f6 "
        "paste:6ec312b94f8b5 type:0",
        GETS_TO(FORMAT_IN_LETTER)},
    {"a click while the count of an insert waits for room",
        "xd66 vim_keys:6fc vim_keys:0 vim_click:53f", GETS_TO(VIM_REPEAT_LEFT)},
    {"the first text of two edits was the one of the second", "x0 edits:2933067f7623",
        HAS_NO_PLACE("the simulator was wrong, and `sim_words_check` looks at it in each run")},
    {"the indentation of a paste had no room",
        "x56 close:7830c57d5ddb4699 sequence:ac sequence:eed", GETS_TO(SEQUENCE_FULL)},
    {"a command said nothing of a paste that waits",
        "x3145b sequence:17e command:14712c16c7677f9c history:7", GETS_TO(SEQUENCE_REFUSES)},
    {"a rename for a file that was closed and opened again",
        "x7 wait:5 ask:b server:e68a8f577107 edit:0 server:0 wait:8", GETS_TO(LSP_CLOSED_SINCE)},
    {"Vim read letters that the document had moved",
        "x9c53e7fcf74f7d45 room:0 suggest:d6a470 suggest:a9d2d69c6216766 vim_keys:22 format:0 "
        "suggest:8b4180 vim_keys:3b719c2a5fb1788b vim_keys:8b11c20ff2de edit:5e03d0 edit:0 "
        "vim_keys:7cee2831e7d891fe promise:8b44e00f8bb22136 room:e934",
        GETS_TO(LETTERS_MOVED)},
    {"a key between two rounds of replacing all ended their step of undo",
        "xf replace_all:0 command:0 command:0 wait:0", GETS_TO(REPLACE_SPLIT)},
    {"the proposals went away while the app typed a letter for the format", "x0 type_apart:10d",
        GETS_TO(PROPOSALS_WHILE_TYPING)},
    {"a proposal was accepted in an editor that had become read-only", "xe accept:b6",
        GETS_TO(ACCEPT_READ_ONLY)},
    {"a composition that wrote nothing deleted text when it ended",
        "xbeab1149da7f67ad format:0 vim_insert:0 compose:b8be05886c1f4f64 fits:0 find_go:0 "
        "select:0 vim_half:0",
        GETS_TO(COMPOSE_NOTHING)},
    {"the same, over a selection", "x0 close:1 occurrences:fd compose:fb25efe93e5d9080 wait:0",
        GETS_TO(COMPOSE_NOTHING_SELECTED)},
    {"a composition that ended while read-only went on when it could write again",
        "xe6978 type:0 compose:b0282d62a compose:2959dd5fc compose:0 type:0 setting:0 setting:43c "
        "compose:0 type:0 compose:0 compose:0 compose:0 setting:0 wait:0",
        GETS_TO(COMPOSE_READ_ONLY)},
    {"an occurrence of a find with a pattern, which is refused",
        "x0 setting:59c456c0 occurrences:2ba2007a069c503 command:8a5f17937e14467",
        HAS_NO_PLACE("the simulator was wrong: the command is refused, and it wanted it done")},
    {"an answer about the saved file while the text had more",
        "x2eb67620866cbfd0 open:0 link:d0d6cf link:0 fold:0 command:0 suggest:0",
        GETS_TO(LSP_SAVED_BEHIND)},
    {"a cursor before a hint of several rows was above the screen",
        "x7a1139dd42cb8478 type:73d edit:6 item:bf31d629afc25a35 type:e3",
        GETS_TO(HINT_ROWS_SHOWN)},
    {"undo after an arrow in a snippet took what was typed before it", "x0 vim_click_insert:9",
        GETS_TO(VIM_PLACES_STEP)},
    {"cursors that meet at a word do not move the screen, and the simulator wanted it",
        "x578af63af4594255 command:2ebe00027df06d40 sequence:1f3 compose_letter:8 "
        "command:8387335294c93ca9 type_apart:b edits:844cd9ad5f9c8de8 sequence:8 "
        "select:edabfe80028b4d40 command:1a03d5fd173af7c6",
        HAS_NO_PLACE("the simulator was wrong: it wanted a cursor on the screen")},
    {"an edit that came after another width and before its frame (#788)",
        "x0 edit:bf581f68c8ceb resize:f44d3c2a13d19cab", GETS_TO(NEXT_EDIT_GUESSED)},
    {"a replacement of all that was refused in the middle left only the first cursor",
        "x6aa9d614124119f8 select:44ab19d0dbcf1ebf snippet:26 snippet:0 find_go:0 find_go:9 "
        "complete:0 replace_all:41156adba9ca45c hide:0 command:0 complete:0",
        GETS_TO(REPLACE_CURSORS_BACK)},
    {"an empty register put whole in Replace mode, and then a line that breaks (#819)",
        "x60a03cc1231acf13 vim_phrase:355f7208 compose:56e73 next_edit:0 vim_line:645ae7 "
        "paste:bc78f97da4c23739 item:0 command:0 find:0 compose:77fb2 vim_app:0 type_pair:afe "
        "type_pair:f vim_phrase:fef7a833ac4ea642",
        GETS_TO(VIM_REPLACED_KEPT)},
    {"a snippet inside of another one, and an undo of another window, stopped the program",
        "xb9092b61eac797c wait:0 vim_insert:0 close:0 snippet:0 type:5dd6994ab7e2f71e history:b "
        "type:0 accept:b9f41f1259e50 vim_half:0 snippet:2ba6 wait:0",
        HAS_NO_PLACE("the step that was apart is not made any more")},
    {"a closing bracket that moves its line went in the step of undo of the app",
        "x39dd3b2bd0e6d00 vim_reader:3ee175ac59fe92 type:6ab877ca5955db3a",
        GETS_TO(ELECTRIC_APART)},
    {"a key was lost after the ones of another window had no room",
        "x1c2695940e0ad7d5 find:21 type:0 replace_all:b vim_keys:7dbd9377627af04f vim_half:ad4 "
        "edit:c3cc9cc vim_line:a5326 vim_phrase:3cabe45ce482c1d7 vim_keys:383a49d6178ea735 "
        "vim_half:b3b5d1f912d18800 vim_phrase:6b0a9dd3d type:318219 vim_half:ac1687c064b7ec4 "
        "edits:37f57ba28f57e93b vim_half:e85f64f2fb0e83b9 vim_phrase:0",
        GETS_TO(VIM_OTHER_IS_FULL)},
    {"what a person typed after a text of an input method went in the middle of it",
        "x0 vim_proposal:0",
        HAS_NO_PLACE("a text over an argument is not strange, and it is right by now")},
    {"a command that went on in another file joined the last step of undo there (#829)",
        "x0 open:0 window:b6f6f821a789f8b7 vim_shown:efb vim_shown:92b87f4bf4d29b4f",
        HAS_NO_PLACE("it is no strange case, and each step is its own by now")},
    {"one undo of a proposal left its import, if it had ended a snippet (#840)",
        "x0 snippet:9a741e5505266f94 accept:770839890c01cdd3", GETS_TO(ACCEPT_ENDS_SNIPPET)},
    {"a function that is accepted while another window of Vim waits, over selections that overlap",
        "x0 window:b32cacbc3f827ac9 select:ddc599a234fbf vim_question:e vim_proposal:2b",
        HAS_NO_PLACE("the simulator was wrong: its keys were refused, and it went on (#842)")},
    {"the blanks of an insert that ends because its window is shown",
        "xad780ec1912fa298 compose_letter:b5780 screen:456 compose_letter:0 find_go:4 history:0 "
        "command:1 find_go:0 find_go:0 vim_keys:339c536ca5aec1fa snapshot:0 "
        "vim_keys:c57be341c6bdf327",
        HAS_NO_PLACE("the simulator was wrong: they are of the step of that insert (#842)")},
    {"the next blank line was looked for after the last row, for ever (#835)",
        "xf07534 edit:be6c4c41d9c0 resize:6a8a28804790", GETS_TO(ROWS_FEWER)},
    {"an app could not say the options of a window while a command waited in another one (#828)",
        "xaa24129438e50aa7 vim_keys:1 vim_set:0", GETS_TO(VIM_OPTIONS_WHILE_WAITING)},
    {"what is typed after an edit of the app went in its step of undo (#797)",
        "x0 vim_insert:0 type_apart:0 vim_keys:0", GETS_TO(VIM_STEP_IS_CUT)},
    {"a place of a snippet that changes went in the step of undo of the app (#813)",
        "xf55399b3f396377b vim_insert:0 snippet:2418 type_apart:ecb3de403c7d4515 "
        "vim_keys:94e9b64aaa85c8e8",
        GETS_TO(TRANSFORM_APART)},
    {"a command of CTRL-O left a snippet, and the editor heard it only if it waited for room",
        "x0 vim_click_insert:120", GETS_TO(VIM_PLACES_LEFT)},
    {"undo wrote what it took back in the other linked range too (#803)",
        "x0 sequence:0 vim_keys:ab2a621003026631 link:0 history:c",
        GETS_TO(LINK_CHANGED_BY_OTHERS)},
    {"the cursor was not on the screen after the widths without room were forgotten (#817)",
        "x3d87293658c02ef1 compose_letter:b305cf accept:12ce8f4ba0274 close:0 accept:7cbf8e75 "
        "step:0 type:a",
        GETS_TO(SHOWN_AGAIN)},
    {"unusual line breaks went away in the step of undo of the app (#804)",
        "xa4d60a4f676b983c accept:37d58842d88bf564 command:ab33dea931df9d6c select:0 "
        "replace_all:b3a93612b277 command:d618 sequence:0 command:82d6d69ad79b4ecc vim_line:8 "
        "window:a02762fd8da3b142 type:fda55cda5fe57c76 undo:90 sequence:4f0a9 sequence:5 undo:0 "
        "type_apart:0 vim_phrase:ff92cb8be78d7d84 type_apart:0 command:533599f91348c7d5",
        GETS_TO(BREAKS_APART)},
    {"a text that changes while it waits for an answer (#824)",
        "x0 type:0 vim_phrase:0 vim_phrase:88b63d7fd46 paste:a4 promise:0 echoes:0 vim_line:0 "
        "find_go:0 history:0 undo:0 promise:0 view:0 open:0 server:0 edit:0 vim_insert:0",
        GETS_TO(LSP_LET_GO)},
    {"the late edits of one that was accepted with an empty list were of no use (#823)",
        "x0 accept:7c85d7609946f20d history:5",
        HAS_NO_PLACE("there is no strange case: a pointer was looked at, and not its count")},
    {"the late edits of a proposal went in the step of undo of the app (#802)",
        "x0 type:0 resize:0 replace_all:0 edit:0 complete:9 accept:2bafc8f7 fits:0 type:0 "
        "snapshot:0 find_go:0 "
        "edit:6 snapshot:0 type:b7a format:0 accept:c8 room:0 snapshot:0 next_edit:0 occurrences:0 "
        "edit:0",
        GETS_TO(LATE_EDITS_APART)},
    {"keys that waited in another window wrote, and this one is read-only",
        "x12530b24 vim_line:6e3fcba4 open:23e40a window:712017e01d03c10e vim_keys:ca "
        "vim_half:50f613672b7e80a2",
        HAS_NO_PLACE("the simulator was wrong: it did not know whose keys they were")},
    {"the proposals for a completion that ended were read as the edits of a formatter (#818)",
        "x0 type_apart:bf4775 edit:0 helpers:8bf12ae",
        HAS_NO_PLACE("the error was of the simulator")},
    {"the rows above the screen of Vim were counted again, and nobody scrolled (#818)",
        "x628118b775ac0f75 promise:8c7f25d3c3 promise:f3070d edit:2ef92b7f8be33377 "
        "edit:f69f95c681f4f21 edit:7938e7a3162a19d vim_keys:4a261458b1841ab view:62e824f68 "
        "vim_reader:ed5f9a63411f57c4",
        HAS_NO_PLACE("the error was of the simulator")},
    {"a command wrote and took it back, so nobody saw the number of the text of its redo",
        "x0 vim_line:47 history:b3b91b919bc", HAS_NO_PLACE("the error was of the simulator")},
    {"the lines of a `:g`, of a text that the app changed twice while it waited",
        "xfbc25d721083df89 type_pair:25dfa22802c66fab mark:296a6a791286778a "
        "find_go:1511007cedf19c9e vim_line:41c2e1a4da4b0c6f compose_letter:ad641cc2d6804550 "
        "vim_click:628e2b3404d8988c",
        GETS_TO(VIM_LINES_LOST)},
    {"a proposal that was refused left another cursor in an editor without the focus",
        "xd81a2c8ba9b7117f compose_letter:1f4 select:f50a0614a8119b0b setting:fbe4 "
        "accept:ce7db500139c5337",
        GETS_TO(BACK_WITHOUT_FOCUS)},
};

static void simulator_found(void) {
    for (size_t index = 0; index < sizeof(found) / sizeof(found[0]); index += 1) {
        static sim_run run;
        TEST_CHECK(sim_run_read(&run, found[index].run));
        TEST_CHECK(
            (found[index].situation == BK_SITUATIONS_COUNT) == (found[index].why_none != NULL));
        TEST_CHECK(sim_run_judge_found(&run, found[index].what, found[index].situation));
    }
}

/// A run that does not get to its situation is said, although nothing in it fails. Only the builds
/// that know where it gets to can say it.
static void simulator_found_is_lost(void) {
    static sim_failure failure;
    static sim_run run;
    TEST_CHECK(sim_run_read(&run, found[0].run));
    TEST_CHECK(sim_run_try(&run, &failure));
    const bool has_arrived = sim_run_arrive(&run, BK_SITUATION_VIM_PLACES_STEP, &failure);
#ifdef BLK_SEEN
    TEST_CHECK(!has_arrived);
    TEST_CHECK(strstr(failure.what, "the run gets to VIM_PLACES_STEP") != NULL);
#else
    TEST_CHECK(has_arrived);
#endif
}

/// The numbers that make `sim_words` give a long text of so many lines, from the line `first` on.
static uint64_t simulator_long(uint32_t lines, uint32_t first) {
    return LONG_KIND + (LONG_KINDS * (lines - 1U + (LONG_LINES * (uint64_t)first)));
}

/// The first text of two is as it was after the second one, be that one longer or shorter (#478).
static void simulator_texts_stay(void) {
    static sim self;
    static const uint32_t lines[][2] = {{1, 1}, {1, 100}, {100, 1}, {7, 7}};
    for (size_t index = 0; index < sizeof(lines) / sizeof(lines[0]); index += 1) {
        const uint64_t second = simulator_long(lines[index][1], 1);
        sim_choices_set(
            &self, simulator_long(lines[index][0], 0) + (LONG_CHOICES * second), UINT64_MAX);
        const blk_piece text = sim_words(&self);
        static uint8_t before[SIM_TEXTS_BYTES];
        TEST_CHECK(text.text_bytes > 0 && text.text_bytes <= sizeof(before));
        (void)memcpy(before, text.text, (size_t)text.text_bytes);
        const blk_piece other = sim_words(&self);
        TEST_CHECK(other.text_bytes > 0 && other.text != text.text);
        TEST_CHECK(memcmp(before, text.text, (size_t)text.text_bytes) == 0);
        sim_words_check(&self);
    }
}

#define CHOICES_OF 256U
#define CHOICES_TURNS 100U // Many more than what fits in the number of a step.
#define CHOICES_STEPS 64U

/// Whatever an action chose before, what it chooses then may be any one, and not always the first.
/// With zero it is always the first one.
static void choices_check(uint64_t choices_max, const uint64_t *numbers) {
    static sim self;
    uint32_t others[CHOICES_TURNS] = {0};
    for (uint32_t step = 0; step < CHOICES_STEPS; step += 1) {
        sim_choices_set(&self, numbers[step], choices_max);
        for (uint32_t turn = 0; turn < CHOICES_TURNS; turn += 1) {
            if (sim_choose(&self, CHOICES_OF) != 0) others[turn] += 1;
        }
    }
    for (uint32_t turn = 0; turn < CHOICES_TURNS; turn += 1) {
        TEST_CHECK(others[turn] > CHOICES_STEPS / 2U);
    }
    sim_choices_set(&self, 0, choices_max);
    for (uint32_t turn = 0; turn < CHOICES_TURNS; turn += 1) {
        TEST_CHECK(sim_choose(&self, CHOICES_OF) == 0);
    }
}

static void simulator_choices_last(void) {
    uint8_t bytes[8U + (CHOICES_STEPS * 6U)];
    uint64_t numbers[CHOICES_STEPS];
    uint64_t numbers_later[CHOICES_STEPS];
    test_random random = {.state = 3};
    for (uint32_t step = 0; step < CHOICES_STEPS; step += 1) {
        numbers_later[step] = test_random_next(&random);
        numbers[step] = (numbers_later[step] << 32U) | test_random_next(&random);
    }
    choices_check(UINT64_MAX, numbers);
    choices_check(UINT32_MAX, numbers_later);
    // Each step of the fuzzer has fewer bytes.
    for (size_t index = 0; index < sizeof(bytes); index += 1) {
        bytes[index] = (uint8_t)test_random_next(&random);
    }
    const sim_run given = sim_run_of_bytes(bytes, sizeof(bytes));
    TEST_CHECK(given.steps_count == CHOICES_STEPS);
    for (uint32_t step = 0; step < CHOICES_STEPS; step += 1) {
        numbers[step] = given.steps[step].choices;
    }
    choices_check(UINT64_MAX, numbers);
}

#define NUMBERS 8U

/// What an editor answers to one command. Nothing but the way may be wrong.
static blk_result simulator_ask(uint32_t kind, uint32_t way) {
    static const char text[] = "abc\ndef\n";
    app_memory memory = {.allocations = 0};
    const blk_document_options document_options = {.size = sizeof(document_options),
        .allocator = app_allocator(&memory),
        .text = (const uint8_t *)text,
        .text_bytes = sizeof(text) - 1U,
        .text_bytes_max = 65536};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&document_options, &document) == BLK_OK);
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = app_allocator(&memory), .document = document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
    const blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .way = way, .place = 5};
    const blk_result result = blk_editor_do(editor, &command, NULL);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    return result;
}

/// Each command runs with whatever way it is given, and has all of its ways.
static void simulator_ways(void) {
    for (uint32_t kind = 0; kind <= BLK_DO_LINE_BREAK; kind += 1) {
        uint32_t given = 0;
        uint32_t taken = 0;
        for (uint32_t number = 0; number < NUMBERS; number += 1) {
            given |= 1U << sim_way(kind, number);
            const blk_result result = simulator_ask(kind, number);
            TEST_CHECK(result != BLK_INVALID);
            if (result != BLK_UNSUPPORTED) taken |= 1U << number;
        }
        TEST_CHECK(given == taken);
    }
    // There are no more.
    TEST_CHECK(simulator_ask(BLK_DO_LINE_BREAK + 1U, 0) == BLK_UNSUPPORTED);
    for (uint32_t index = 0; index < sim_often_count; index += 1) {
        TEST_CHECK(sim_often[index] <= BLK_DO_LINE_BREAK);
    }
}

/// What is written is what was read.
static void simulator_run_written(void) {
    static sim_run other;
    static char text[SIM_RUN_TEXT_BYTES];
    const sim_run run = sim_run_of_seed(1);
    sim_run_write(&run, text, sizeof(text));
    TEST_CHECK(sim_run_read(&other, text));
    TEST_CHECK(other.setup == run.setup && other.steps_count == run.steps_count);
    TEST_CHECK(memcmp(other.steps, run.steps, sizeof(run.steps[0]) * run.steps_count) == 0);
    TEST_CHECK(!sim_run_read(&other, "x1 nothing:1"));
    TEST_CHECK(!sim_run_read(&other, "x1 edit:z"));
}

static void simulator_seeds(uint32_t part) {
    for (uint32_t index = 0; index < SEEDS_EACH; index += 1) {
        const uint64_t seed = 1U + ((uint64_t)part * SEEDS_EACH) + index;
        char name[64];
        (void)snprintf(name, sizeof(name), "seed %" PRIu64, seed);
        const sim_run run = sim_run_of_seed(seed);
        TEST_CHECK(sim_run_judge(&run, name, SHRINK_SECONDS));
    }
}

static void simulator_seeds_1(void) {
    simulator_seeds(0);
}

static void simulator_seeds_2(void) {
    simulator_seeds(1);
}

static void simulator_seeds_3(void) {
    simulator_seeds(2);
}

static void simulator_seeds_4(void) {
    simulator_seeds(3);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(simulator_seeds_1),
        TEST_CASE(simulator_seeds_2),
        TEST_CASE(simulator_seeds_3),
        TEST_CASE(simulator_seeds_4),
        TEST_CASE(simulator_found),
        TEST_CASE(simulator_found_is_lost),
        TEST_CASE(simulator_texts_stay),
        TEST_CASE(simulator_choices_last),
        TEST_CASE(simulator_ways),
        TEST_CASE(simulator_run_written),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
