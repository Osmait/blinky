// The tests of Monaco about the cursor, as `oracle/cursor.mjs` recorded them and
// `oracle/cursor-steps.mjs` wrote their steps. After each step the text and the selections are
// compared. A test with a step that is not here yet is counted apart, with the reason.
#include "parity/cursor_play.h"

#include "base/result.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "json.h"
#include "known.h"
#include "parity/replay_view.h"
#include "test.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void step_act(const json *record, uint32_t step, uint32_t kind) {
    const bool is_text = json_is_text(record, kind, "text");
    const bool is_newline = json_is_text(record, kind, "newline_is");
    if (!is_text && !is_newline && !json_is_text(record, kind, "indentation")) {
        for (uint32_t index = 0; index < MODELS_MAX; index += 1)
            playing.models[index].is_new = false;
    }
    if (is_text) {
        play_text_step(record, step);
    } else if (is_newline) {
        play_newline_is_step(record, step);
    } else if (json_is_text(record, kind, "indentation")) {
        play_indentation_step(record, step);
    } else if (json_is_text(record, kind, "model")) {
        play_model_step(record, step);
    } else if (json_is_text(record, kind, "editor")) {
        play_editor_step(record, step);
    } else if (json_is_text(record, kind, "command")) {
        editor_slot *slot = play_editor_of(record, step);
        bk_do command;
        TEST_CHECK(play_command_read(record, step, &slot->editor, &command));
        play_do(&slot->editor, &command);
    } else if (json_is_text(record, kind, "hide")) {
        play_hide_step(record, step);
    } else if (json_is_text(record, kind, "screen")) {
        play_screen_step(record, step);
    } else if (json_is_text(record, kind, "hints")) {
        play_hints_step(record, step);
    } else if (json_is_text(record, kind, "input_mode")) {
        play_input_mode_step(record, step);
    } else if (json_is_text(record, kind, "type")) {
        play_type_step(record, step);
    } else if (json_is_text(record, kind, "paste")) {
        play_paste_step(record, step);
    } else if (json_is_text(record, kind, "cut")) {
        play_cut_step(record, step);
    } else if (json_is_text(record, kind, "options")) {
        play_options_step(record, step);
    } else if (json_is_text(record, kind, "shift")) {
        play_shift_step(record, step);
    } else if (json_is_text(record, kind, "made")) {
        play_made_step(record, step);
    } else if (json_is_text(record, kind, "threw")) {
        // Monaco threw, as for edits that overlap, and changed nothing; the step after says so.
        if (playing.last != BK_INVALID) play_fail("a command that Monaco refused");
    } else if (json_is_text(record, kind, "composing")) {
        play_composing_step(record, step);
    } else if (json_is_text(record, kind, "compose")) {
        play_compose_step(record, step);
    } else if (json_is_text(record, kind, "undo") || json_is_text(record, kind, "redo")) {
        play_model_undo_step(record, step, json_is_text(record, kind, "redo"));
    } else if (json_is_text(record, kind, "select")) {
        play_select_step(record, step);
    } else if (json_is_text(record, kind, "model_edits")) {
        play_model_edits_step(record, step);
    } else if (json_is_text(record, kind, "edits")) {
        play_edits_step(record, step);
    } else if (json_is_text(record, kind, "set")) {
        play_set_step(record, step);
    } else if (json_is_text(record, kind, "newline")) {
        play_newline_step(record, step);
    } else if (json_is_text(record, kind, "cursors")) {
        play_cursors_step(record, step);
    } else if (json_is_text(record, kind, "dispose")) {
        play_dispose_step(record, step);
    } else if (json_is_text(record, kind, "language_is")) {
        play_language_is_step(record, step);
    } else {
        play_find_act(record, step, kind);
    }
}

// With BLINKY_REPLAY_TRACE: the cursors of each editor after a step, and what it keeps.
static void step_trace(void) {
    for (uint32_t play_at = 0; play_at < EDITORS_MAX; play_at += 1) {
        editor_slot *slot = &playing.editors[play_at];
        if (slot->memory == NULL) continue;
        bk_editor *editor = &slot->editor;
        const uint32_t count = bk_editor_selections(editor, play_selections, CURSORS_MAX);
        printf("  after %u, %s, snippets %u, closed %u:", playing.step, slot->name,
            editor->snippets.ones_count, editor->closed.count);
        for (uint32_t index = 0; index < count; index += 1) {
            int64_t got[4];
            play_spot_write(editor, play_selections[index].anchor, &got[0], &got[1]);
            play_spot_write(editor, play_selections[index].place, &got[2], &got[3]);
            printf(" [%lld, %lld, %lld, %lld]", (long long)got[0], (long long)got[1],
                (long long)got[2], (long long)got[3]);
        }
        printf("\n");
        (void)fflush(stdout); // What was played stays when a check stops it.
    }
}

static void step_play(const json *record, uint32_t step) {
    const uint32_t kind = play_at(record, step, 0);
    const bool is_state = play_step_is_state(record, kind);
    if (!is_state) play_reveals_end();
    if (!is_state) play_same_check(record);
    if (!is_state) play_tokens_give();
    for (uint32_t index = 0; index < EDITORS_MAX && !is_state; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (slot->view.is_open) replay_view_follow(&slot->view, &slot->editor);
    }
    if (json_is_text(record, kind, "tokens")) play_tokens_step(record, step);
    if (json_is_text(record, kind, "line_tokens")) play_line_tokens_step(record, step);
    if (json_is_text(record, kind, "complete")) play_complete_step(record, step);
    if (json_is_text(record, kind, "far")) play_far_step(record, step);
    if (json_is_text(record, kind, "inserted")) play_inserted_step(record, step);
    if (json_is_text(record, kind, "reveals")) play_reveals_step(record, step);
    step_act(record, step, kind);
    if (getenv("BLINKY_REPLAY_TRACE") != NULL) step_trace();
    // The answers and the lines read were for that step.
    if (!is_state) playing.is_far = false;
    for (uint32_t index = 0; index < MODELS_MAX && !is_state; index += 1) {
        model *of = &playing.models[index];
        of->inserted_count = 0;
        of->has_complete_now = false;
        if (of->read_count == 0) continue;
        of->read_count = 0;
        play_tokens_build(record, of);
    }
}

// Several programs may play the file, each one a part of it: with BLINKY_REPLAY_PART as `1/4`, the
// tests 1, 5, 9...
typedef struct replay_part {
    uint32_t first;
    uint32_t parts;
} replay_part;

static replay_part part_read(void) {
    const char *written = getenv("BLINKY_REPLAY_PART");
    if (written == NULL) return (replay_part){.first = 0, .parts = 1};
    TEST_CHECK(strlen(written) == 3);
    TEST_CHECK(written[1] == '/');
    const replay_part part = {
        .first = (uint32_t)(written[0] - '0'), .parts = (uint32_t)(written[2] - '0')};
    TEST_CHECK(part.parts > 0 && part.parts < 10);
    TEST_CHECK(part.first < part.parts);
    return part;
}

typedef struct totals {
    uint32_t lines; // Of the file, also the ones of other parts.
    uint32_t tests;
    uint32_t played;
    uint32_t failed;
    uint32_t declared; // Of `is_declared`.
} totals;

// What happened with each test, a line each: its file, its title and `played`, `failed` or why it
// was not played. `oracle/ledger.mjs` reads it from `parity/recorded/cursor-states.tsv`, which
// has to be the same.
#define RECORDED TEST_PARITY_FOLDER "/recorded/cursor.jsonl"

static char states[1U << 20U];

static uint32_t states_bytes;

static void state_add(const json *record, const char *title, const char *state) {
    char file[128];
    const uint32_t size = json_text(record, json_member(record, 0, "file"), file, 127);
    file[size < 127U ? size : 127U] = '\0';
    const int written = snprintf(
        &states[states_bytes], sizeof(states) - states_bytes, "%s\t%s\t%s\n", file, title, state);
    TEST_CHECK(written > 0);
    TEST_CHECK((uint32_t)written < sizeof(states) - states_bytes);
    states_bytes += (uint32_t)written;
}

static void test_play(const json *record, totals *counts, bool is_recorded) {
    static char title[256];
    const uint32_t size = json_text(record, json_member(record, 0, "title"), title, 255);
    title[size < 255 ? size : 255] = '\0';
    const uint32_t steps = json_member(record, 0, "steps");
    counts->tests += 1;
    if (!play_test_known(record, steps)) {
        state_add(record, title, play_reason_last);
        return;
    }
    playing.title = title;
    playing.has_failed = false;
    playing.is_recorded = is_recorded;
    playing.is_on_purpose = false;
    playing.did = BK_DO_TYPE;
    playing.had_many = false;
    playing.had_shared = false;
    playing.has_put_back = false;
    playing.is_unsupported = false;
    playing.is_by_rows = false;
    play_is_overtyping = false;
    playing.step = 0;
    play_languages_open(record, steps);
    items each = play_items_of(record, steps);
    for (uint32_t step = play_items_next(record, &each); step != JSON_NONE;
        step = play_items_next(record, &each)) {
        step_play(record, step);
        playing.step += 1;
    }
    play_reveals_end();
    play_same_check(record);
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1)
        play_editor_close(&playing.editors[index]);
    for (uint32_t index = 0; index < MODELS_MAX; index += 1)
        play_model_close(&playing.models[index]);
    play_languages_close();
    if (playing.is_unsupported) {
        state_add(record, title, "unsupported: the regular expressions of find (5a)");
        return;
    }
    counts->played += 1;
    if (playing.has_failed && playing.is_on_purpose) {
        counts->declared += 1;
        return;
    }
    const bool is_as_known = is_recorded && known_check(title, playing.has_failed);
    if (is_as_known && playing.has_failed) {
        char state[80];
        const int bytes = snprintf(
            state, sizeof(state), "different at step %u: docs/DIVERGENCES.md", playing.failed_step);
        TEST_CHECK(bytes > 0 && (uint32_t)bytes < sizeof(state));
        state_add(record, title, state);
        return;
    }
    if (is_recorded ? !is_as_known : playing.has_failed) counts->failed += 1;
    state_add(record, title,
        playing.has_failed   ? "failed"
        : playing.is_by_rows ? "played by rows"
                             : "played");
}

// With BLINKY_REPLAY_STATES, the states go to that file. Without it, the ones of the recorded
// tests have to be the ones that were written.
static bool states_check(const char *path, replay_part part, uint32_t lines) {
    const char *written = getenv("BLINKY_REPLAY_STATES");
    if (written != NULL) {
        FILE *file = fopen(written, "w");
        TEST_CHECK(file != NULL);
        TEST_CHECK(fwrite(states, 1, states_bytes, file) == states_bytes);
        TEST_CHECK(fclose(file) == 0);
        return true;
    }
    if (strcmp(path, RECORDED) != 0) return true;
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/cursor-states.tsv", "r");
    TEST_CHECK(file != NULL);
    static char kept[1024];
    uint32_t kept_lines = 0;
    uint32_t same_bytes = 0;
    bool is_same = true;
    while (fgets(kept, sizeof(kept), file) != NULL) {
        const uint32_t size = (uint32_t)strlen(kept);
        TEST_CHECK(kept[size - 1U] == '\n');
        const bool is_mine = kept_lines % part.parts == part.first;
        kept_lines += 1;
        if (!is_mine) continue;
        is_same = is_same && size <= states_bytes - same_bytes &&
                  memcmp(kept, &states[same_bytes], size) == 0;
        if (is_same) same_bytes += size;
    }
    TEST_CHECK(fclose(file) == 0);
    if (is_same && same_bytes == states_bytes && kept_lines == lines) return true;
    printf("parity/recorded/cursor-states.tsv is not what was played: write it again with "
           "BLINKY_REPLAY_STATES\n");
    return false;
}

// The test of another part, for `known_unseen`.
static void title_see(void) {
    static const char key[] = "\"title\":\"";
    char *title = strstr(play_record_text, key);
    TEST_CHECK(title != NULL);
    title += sizeof(key) - 1U;
    char *end = strchr(title, '"');
    TEST_CHECK(end != NULL);
    *end = 0;
    (void)known_is(title);
}

static totals file_play(const char *path, replay_part part) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    totals counts = {0};
    while (fgets(play_record_text, sizeof(play_record_text), file) != NULL) {
        const bool is_mine = counts.lines % part.parts == part.first;
        counts.lines += 1;
        if (!is_mine) {
            title_see();
            continue;
        }
        json record = {.text = play_record_text,
            .text_bytes = (uint32_t)strlen(play_record_text),
            .nodes = play_nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        playing.record = record;
        test_play(&record, &counts, strcmp(path, RECORDED) == 0);
    }
    TEST_CHECK(fclose(file) == 0);
    return counts;
}

static void reasons_print(void) {
    for (uint32_t index = 0; index < play_reasons_count; index += 1) {
        printf("  %4u  %s\n", play_reasons[index].tests, play_reasons[index].text);
    }
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : RECORDED;
    for (uint32_t index = 0; index < MODELS_MAX; index += 1)
        playing.models[index] = (model){.name = ""};
    // Another recording comes with its own languages.
    const char *languages = getenv("BLINKY_REPLAY_LANGUAGES");
    play_grammars_load(
        languages != NULL ? languages : TEST_PARITY_FOLDER "/recorded/cursor-languages.jsonl");
    play_waits.is_on = getenv("BLINKY_REPLAY_WAITING") != NULL;
    const replay_part part = part_read();
    const bool is_recorded = strcmp(path, RECORDED) == 0;
    if (is_recorded) known_read(TEST_SOURCE_FOLDER "/tests/known/cursor.txt");
    totals counts = file_play(path, part);
    if (is_recorded) counts.failed += known_unseen();
    play_blocks_free();
    printf("%u tests, %u played, %u failed\n", counts.tests, counts.played, counts.failed);
    if (counts.declared > 0) printf("%u as docs/DIVERGENCES.md says\n", counts.declared);
    TEST_CHECK(counts.declared * 10U <= counts.played);
    if (play_waits.is_on) printf("%u waits for tokens\n", play_waits.asked);
    TEST_CHECK(!play_waits.is_on || play_waits.asked > 0);
    if (argc > 2) reasons_print();
    const bool are_states_kept = states_check(path, part, counts.lines);
    return counts.failed == 0 && are_states_kept ? EXIT_SUCCESS : EXIT_FAILURE;
}
