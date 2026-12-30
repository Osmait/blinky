// Types what `oracle/vim.mjs` has, which says there how the file is, and compares how it all ends
// with what Neovim did.
//
// Usage: vim_corpus_replay FILE KNOWN [PART PARTS] [GROUP] [KEYS]
//
// KNOWN is a list of `tests/known/`, with all the keys of each case that ends in another way on
// purpose. With a GROUP, and also with KEYS that a case has to have, it says everything that is not
// the same.
#define BLK_UNSTABLE
#include "base/utf8.h"
#include "blinky.h"
#include "blinky_vim.h"

#include "known.h"
#include "test.h"
#include "vim/edits.h"
#include "vim/lines.h"
#include "vim/registers.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_BYTES (1U << 23U)
#define LINES_MAX 65536U
#define FIELDS_MAX 64U
#define TEXT_BYTES (1U << 21U)
#define GROUPS_MAX 16U
#define SHOWN_MAX 20U

typedef struct replay_line {
    char *start;
    char *end;
} replay_line;

typedef struct replay_group {
    const char *name;
    uint32_t cases;
    uint32_t passes;
    uint32_t known;
} replay_group;

typedef struct replay_file {
    char *bytes;
    replay_line texts[LINES_MAX];
    replay_line setups[1024];
    replay_line cases[LINES_MAX];
    uint32_t texts_count;
    uint32_t setups_count;
    uint32_t cases_count;
    replay_group groups[GROUPS_MAX];
    uint32_t groups_count;
    uint32_t rooms_given;
} replay_file;

/// A case, in fields that end with a zero.
typedef struct replay_case {
    char *fields[FIELDS_MAX];
    uint32_t count;
    uint32_t want; // The first field after `|`.
} replay_case;

/// What is not the same.
typedef struct replay_report {
    char text[8192];
    bool is_wrong;
} replay_report;

static char *replay_read(const char *name, uint32_t bytes_max) {
    FILE *file = fopen(name, "rb");
    TEST_CHECK(file != NULL);
    char *bytes = malloc(bytes_max);
    TEST_CHECK(bytes != NULL);
    const size_t size = fread(bytes, 1, bytes_max - 1U, file);
    TEST_CHECK(size < bytes_max - 1U);
    TEST_CHECK(fclose(file) == 0);
    bytes[size] = 0;
    return bytes;
}

static void replay_open(replay_file *self, const char *name) {
    self->bytes = replay_read(name, FILE_BYTES);
    char *at = self->bytes;
    while (*at != 0) {
        char *end = strchr(at, '\n');
        TEST_CHECK(end != NULL);
        *end = 0;
        char *body = strchr(at, '\t');
        TEST_CHECK(body != NULL);
        const replay_line line = {.start = body + 1, .end = end};
        if (at[0] == 't') {
            TEST_CHECK(self->texts_count < LINES_MAX);
            self->texts[self->texts_count++] = line;
        } else if (at[0] == 's') {
            TEST_CHECK(self->setups_count < sizeof(self->setups) / sizeof(self->setups[0]));
            self->setups[self->setups_count++] = line;
        } else {
            TEST_CHECK(self->cases_count < LINES_MAX);
            self->cases[self->cases_count++] = line;
        }
        at = end + 1;
    }
}

/// Writes a field as it is, where it is, and says how many bytes it has.
static uint32_t replay_unescape(char *field) {
    char *to = field;
    for (const char *from = field; *from != 0; from += 1) {
        if (*from != '\\') {
            *to++ = *from;
            continue;
        }
        from += 1;
        if (*from == 'x') {
            const char digits[3] = {from[1], from[2], 0};
            *to++ = (char)strtoul(digits, NULL, 16);
            from += 2;
        } else {
            *to++ = (char)(*from == 't' ? '\t' : *from == 'n' ? '\n' : *from == 'r' ? '\r' : *from);
        }
    }
    *to = 0;
    return (uint32_t)(to - field);
}

/// The lines of a text of the file, with their breaks.
static uint32_t replay_text(const replay_line *line, char *bytes) {
    const size_t size = (size_t)(line->end - line->start);
    TEST_CHECK(size < TEXT_BYTES);
    memcpy(bytes, line->start, size + 1U);
    for (char *at = bytes; *at != 0; at += 1) {
        if (*at == '\t') *at = '\n';
    }
    return replay_unescape(bytes);
}

static replay_case replay_fields(replay_line line) {
    replay_case one = {.count = 0};
    char *at = line.start;
    while (at != NULL) {
        TEST_CHECK(one.count < FIELDS_MAX);
        one.fields[one.count++] = at;
        at = strchr(at, '\t');
        if (at != NULL) *at++ = 0;
    }
    for (uint32_t index = 6; index < one.count && one.want == 0; index += 1) {
        if (strcmp(one.fields[index], "|") == 0) one.want = index + 1U;
    }
    TEST_CHECK(one.want > 7 && one.count >= one.want + 8U);
    return one;
}

static void replay_say(replay_report *report, const char *what, const char *want, const char *got) {
    char line[2048];
    (void)snprintf(
        line, sizeof(line), "    %s: wanted [%.900s] and it is [%.900s]\n", what, want, got);
    test_text_add(report->text, sizeof(report->text), line);
    report->is_wrong = true;
}

static const char *replay_mode(const blk_vim_state *state) {
    if (state->mode == BLK_VIM_COMMAND_LINE) return state->line_kind == 0 ? "r?" : "c";
    static const char *const names[] = {"n", "i", "R", "v", "V", "\x16"};
    if (state->mode != BLK_VIM_NORMAL) return names[state->mode];
    if ((state->flags & BLK_VIM_STATE_OPERATOR) != 0) return "no";
    return (state->flags & BLK_VIM_STATE_ONE_COMMAND) != 0 ? "niI" : "n";
}

/// `row column` of a byte.
static void replay_place(const char *text, uint64_t byte, char *place, size_t place_max) {
    uint32_t row = 0;
    uint64_t start = 0;
    for (uint64_t at = 0; at < byte; at += 1) {
        if (text[at] != '\n') continue;
        row += 1;
        start = at + 1U;
    }
    (void)snprintf(place, place_max, "%u %u", row, (uint32_t)(byte - start));
}

/// The bytes that are no letter, as the file has them: `<80>`. In a register the letter U+0080 is
/// what that byte is in Vim (`docs/DIVERGENCES.md`).
static void replay_spell(blk_piece text, char *spelled, size_t spelled_max) {
    size_t size = 0;
    uint64_t at = 0;
    while (at < text.text_bytes) {
        TEST_CHECK(size + 8U < spelled_max);
        const uint32_t bytes = bk_utf8_letter_bytes(text.text + at, text.text_bytes - at);
        if (bytes == 2U && memcmp(text.text + at, "\xC2\x80", 2) == 0) {
            size += (size_t)snprintf(spelled + size, 8, "<80>");
            at += bytes;
            continue;
        }
        if (bytes == 0 || text.text[at] == 0) {
            size += (size_t)snprintf(spelled + size, 8, "<%02x>", text.text[at]);
            at += 1;
            continue;
        }
        memcpy(spelled + size, text.text + at, bytes);
        size += bytes;
        at += bytes;
    }
    spelled[size] = 0;
}

static void replay_registers(vim_world *world, const replay_case *one, replay_report *report) {
    static const char names[] = "\"0123-abq./:";
    const bool is_surround = strcmp(one->fields[0], "surround") == 0;
    static char got[TEXT_BYTES];
    for (const char *name = names; *name != 0; name += 1) {
        if (is_surround && strchr("abq/:", *name) == NULL) continue;
        const char *want = NULL;
        for (uint32_t index = one->want + 8U; index < one->count; index += 1) {
            if (one->fields[index][0] == *name) want = one->fields[index] + 1;
        }
        if (want == NULL && *name == ':') continue;
        blk_piece text = {0};
        uint32_t kind = 0;
        (void)blk_vim_register_get(world->vim, (uint32_t)*name, &text, &kind);
        const char *wanted_text = want == NULL ? "" : strchr(want, ':') + 1;
        const char kind_wanted = want == NULL || want[0] == ':' ? 'v' : want[0];
        const char kind_got = "vV\x16"[kind];
        replay_spell(text, got, sizeof(got));
        char what[] = "register ?";
        what[sizeof(what) - 2U] = *name;
        if (strcmp(got, wanted_text) != 0) replay_say(report, what, wanted_text, got);
        if (kind == BLK_VIM_BLOCK && want != NULL && want[0] == '\x16') {
            char width[16];
            char width_wanted[16];
            bk_vim_register_text own = {0};
            TEST_CHECK(bk_vim_register_read(&world->vim->registers, (uint32_t)*name, &own));
            (void)snprintf(width, sizeof(width), "%u", own.width);
            (void)snprintf(
                width_wanted, sizeof(width_wanted), "%.*s", (int)strcspn(want + 1, ":"), want + 1);
            if (strcmp(width, width_wanted) != 0) replay_say(report, what, width_wanted, width);
        }
        const bool is_empty = wanted_text[0] == 0 && got[0] == 0;
        if (is_empty || kind_got == kind_wanted) continue;
        const char is_now[] = {kind_got, 0};
        const char is_wanted[] = {kind_wanted, 0};
        replay_say(report, what, is_wanted, is_now);
    }
}

static void replay_top(vim_world *world, const replay_case *one, replay_report *report) {
    const char *want = one->fields[one->want + 1U];
    if (world->view == NULL || strcmp(want, "-") == 0) return;
    blk_view_hit hit = {.size = sizeof(hit)};
    TEST_CHECK(blk_view_hit_get(world->view, 0, 0, &hit) == BLK_OK);
    char got[16];
    (void)snprintf(got, sizeof(got), "%u", hit.line);
    if (strcmp(want, got) != 0) replay_say(report, "first line", want, got);
}

/// Compares how it is with the fields after `|`.
static void replay_compare(
    const replay_file *file, vim_world *world, const replay_case *one, replay_report *report) {
    static char got[TEXT_BYTES];
    static char wanted[TEXT_BYTES];
    char *const *want = &one->fields[one->want];
    const uint32_t got_bytes = vim_world_text(world, got, sizeof(got));
    const char *after = strcmp(want[7], "=") == 0 ? one->fields[1] : want[7];
    const uint32_t wanted_bytes = replay_text(&file->texts[strtoul(after, NULL, 10)], wanted);
    const bool is_same = got_bytes == wanted_bytes && memcmp(got, wanted, got_bytes) == 0;
    if (!is_same) replay_say(report, "text", wanted, got);
    const blk_vim_state state = vim_world_state(world);
    const char *mode = replay_mode(&state);
    if (strncmp(mode, want[0], 2) != 0) replay_say(report, "mode", want[0], mode);
    char place[32];
    char place_wanted[32];
    if (want[0][0] != 'c') {
        replay_place(got, state.cursor, place, sizeof(place));
        (void)snprintf(place_wanted, sizeof(place_wanted), "%s %s", want[2], want[3]);
        if (strcmp(place, place_wanted) != 0) replay_say(report, "cursor", place_wanted, place);
    } else {
        char line[2048];
        TEST_CHECK(state.line.text_bytes < sizeof(line));
        (void)snprintf(line, sizeof(line), "%.*s", (int)state.line.text_bytes,
            state.line.text == NULL ? "" : (const char *)state.line.text);
        if (strcmp(line, want[6]) != 0) replay_say(report, "line", want[6], line);
    }
    if (want[0][0] == 'v' || want[0][0] == 'V' || want[0][0] == '\x16') {
        replay_place(got, state.anchor, place, sizeof(place));
        (void)snprintf(place_wanted, sizeof(place_wanted), "%s %s", want[4], want[5]);
        if (want[0][0] == 'V') { // Its column is of no use.
            *strchr(place, ' ') = 0;
            *strchr(place_wanted, ' ') = 0;
        }
        if (strcmp(place, place_wanted) != 0) replay_say(report, "area", place_wanted, place);
    }
    replay_registers(world, one, report);
    replay_top(world, one, report);
}

/// Who recorded the cases put the cursor in its place with the last column of its letter as the one
/// that `j` wants, as `virtcol('.')` says it. For a letter of two columns that is not what a cursor
/// that goes there by itself has, in Vim or in Neovim, so here it starts in the same way. The ones
/// of `oracle/vim-night.mjs` have theirs put there by Neovim itself.
static void replay_want(vim_world *world) {
    bk_vim_window *window = NULL;
    for (uint32_t index = 0; index < world->vim->windows_max; index += 1) {
        if (world->vim->windows[index].id == world->window) window = &world->vim->windows[index];
    }
    TEST_CHECK(window != NULL);
    uint32_t first = 0;
    const bk_vim_place place = bk_vim_place_of(window, window->cursor);
    bk_vim_letter_edges(window, place, &first, &window->want);
    window->wants_again = false;
}

/// Types a case. The fields that are not keys are as they are in the file.
static void replay_run(replay_file *file, replay_case *one, replay_report *report) {
    static char text[TEXT_BYTES];
    vim_world world;
    for (uint32_t index = 6; index < one->count; index += 1) {
        (void)replay_unescape(one->fields[index]);
    }
    const uint32_t size = replay_text(&file->texts[strtoul(one->fields[1], NULL, 10)], text);
    uint64_t cursor = 0;
    for (uint64_t row = strtoul(one->fields[2], NULL, 10); row > 0; row -= 1) {
        const char *end = strchr(text + cursor, '\n');
        if (end == NULL) break;
        cursor = (uint64_t)(end - text) + 1U;
    }
    const uint64_t line_end = cursor + strcspn(text + cursor, "\n");
    cursor += strtoul(one->fields[3], NULL, 10);
    if (cursor > line_end) cursor = line_end;
    vim_world_size window = {0};
    if (one->fields[5][0] != '-') {
        char *rows = NULL;
        window.columns = (uint32_t)strtoul(one->fields[5], &rows, 10);
        window.rows = (uint32_t)strtoul(rows + 1, NULL, 10);
    }
    vim_world_open(
        &world, (blk_piece){.text = (const uint8_t *)text, .text_bytes = size}, cursor, window);
    world.gives_room = true;
    // What Neovim had before each case, and is not usual here.
    // Its `'comments'` had none of C, except where they were written again each night, and here the
    // ones that `%` leaves out are of this option. The cases that comment need it.
    const char *group = one->fields[0];
    if (strcmp(group, "comment") == 0 || strcmp(group, "night") == 0) {
        (void)vim_world_command(&world, "set commentstring=//\\ %s");
    }
    (void)vim_world_command(&world, "set nrformats=bin,octal,hex");
    static char setup[TEXT_BYTES];
    (void)replay_text(&file->setups[strtoul(one->fields[4], NULL, 10)], setup);
    char *rest = setup;
    while (rest != NULL && *rest != 0) {
        char *line = rest;
        rest = strchr(rest, '\n');
        if (rest != NULL) *rest++ = 0;
        (void)vim_world_command(&world, line);
    }
    if (strcmp(one->fields[0], "night") != 0) {
        replay_want(&world);
        // Its text was written over another one, so the line of `''` was gone.
        bk_vim_window *own = &world.vim->windows[world.window - 1U];
        bk_vim_mark_clear(own, &own->jump_mark);
    }
    for (uint32_t index = 6; index + 1U < one->want; index += 1) {
        const blk_result done = vim_world_keys(&world, one->fields[index]);
        if (done != BLK_OK) replay_say(report, "answer", "BLK_OK", "another one");
    }
    const uint64_t until = blk_vim_wait_until(world.vim);
    if (until != UINT64_MAX) {
        const blk_result done = blk_vim_wait_end(world.vim, until);
        TEST_CHECK(vim_world_give_room(&world, done) == BLK_OK);
    }
    file->rooms_given += world.rooms_given;
    replay_compare(file, &world, one, report);
    vim_world_close(&world);
}

static replay_group *replay_group_of(replay_file *file, const char *name) {
    for (uint32_t index = 0; index < file->groups_count; index += 1) {
        if (strcmp(file->groups[index].name, name) == 0) return &file->groups[index];
    }
    TEST_CHECK(file->groups_count < GROUPS_MAX);
    file->groups[file->groups_count] = (replay_group){.name = name};
    return &file->groups[file->groups_count++];
}

/// The list has the keys as they are typed, and the file has them with `\\`.
static bool replay_is_known(const char *field) {
    char keys[4096];
    const size_t size = strlen(field);
    TEST_CHECK(size < sizeof(keys));
    memcpy(keys, field, size + 1U);
    (void)replay_unescape(keys);
    return known_is(keys);
}

int main(int count, char **arguments) {
    static replay_file file;
    TEST_CHECK(count > 2);
    replay_open(&file, arguments[1]);
    known_read(arguments[2]);
    const uint32_t part = count > 4 ? (uint32_t)strtoul(arguments[3], NULL, 10) : 0;
    const uint32_t parts = count > 4 ? (uint32_t)strtoul(arguments[4], NULL, 10) : 1;
    const char *group_only = count > 5 ? arguments[5] : NULL;
    const char *keys_only = count > 6 ? arguments[6] : NULL;
    TEST_CHECK(parts > 0 && part < parts);
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < file.cases_count; index += 1) {
        TEST_CHECK(index < LINES_MAX);
        replay_case one = replay_fields(file.cases[index]);
        const bool is_known = replay_is_known(one.fields[6]);
        if (index % parts != part) continue;
        if (group_only != NULL && strcmp(group_only, one.fields[0]) != 0) continue;
        if (keys_only != NULL && strstr(one.fields[6], keys_only) == NULL) continue;
        replay_report report = {.is_wrong = false};
        if (keys_only != NULL) (void)fprintf(stderr, "case %u\n", index);
        replay_run(&file, &one, &report);
        replay_group *group = replay_group_of(&file, one.fields[0]);
        group->cases += 1;
        if (!report.is_wrong && !is_known) {
            group->passes += 1;
        } else if (report.is_wrong && is_known) {
            group->known += 1;
        } else {
            wrong += 1;
            if (wrong > SHOWN_MAX && group_only == NULL) continue;
            if (is_known) (void)fprintf(stderr, "known, and it passes: ");
            (void)fprintf(stderr, "%u %s in text %s, %s %s, setup %s, %s\n%s", index, one.fields[6],
                one.fields[1], one.fields[2], one.fields[3], one.fields[4], one.fields[5],
                report.text);
        }
    }
    for (uint32_t index = 0; index < file.groups_count; index += 1) {
        const replay_group *group = &file.groups[index];
        (void)printf("%-10s %5u of %5u, and %u known\n", group->name, group->passes, group->cases,
            group->known);
    }
    if (group_only == NULL) wrong += known_unseen();
    (void)printf("%u wrong, and %u waited for room\n", wrong, file.rooms_given);
    free(file.bytes);
    return wrong == 0 ? 0 : 1;
}
