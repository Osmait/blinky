#include "features/diff_check.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "features/diff.h"
#include "features/diff_moves.h"
#include "features/diff_side.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/graphemes.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

diff_room diff_room_open(const bk_diff_limits *limits) {
    diff_room room = {.memory = NULL};
    bk_arena measured = bk_arena_measure();
    (void)bk_diff_create(&measured, limits);
    room.size_bytes = (measured.used_bytes + 63U) / 64U * 64U;
    room.memory = aligned_alloc(64, (size_t)room.size_bytes);
    TEST_CHECK(room.memory != NULL);
    room.arena = bk_arena_open(room.memory, room.size_bytes);
    room.diff = bk_diff_create(&room.arena, limits);
    bk_arena_seal(&room.arena);
    return room;
}

void diff_room_close(diff_room *room) {
    bk_memory_allow(room->arena.memory, room->arena.size_bytes);
    free(room->memory);
    room->memory = NULL;
}

// Texts ------------------------------------------------------------------------------------------

// The next letter that is no blank, or the end. The line breaks are blanks too.
static uint32_t next_mark(const char *text, uint32_t at, uint32_t end) {
    uint32_t place = at;
    while (place < end) {
        uint8_t letter[4] = {0};
        const uint32_t rest = end - place;
        memcpy(letter, &text[place], rest < 4U ? rest : 4U);
        if (!bk_diff_letter_is_blank(bk_utf8_point(letter))) break;
        place += bk_utf8_letter_bytes(letter, 4);
    }
    return place;
}

// Two texts that should be the same, at least without looking at the blanks.
static void same_check(const diff_pair *pair, const bk_byte *starts, const bk_byte *ends) {
    const char *first = pair->texts[0];
    const char *second = pair->texts[1];
    TEST_CHECK(starts[0].at <= ends[0].at);
    TEST_CHECK(starts[1].at <= ends[1].at);
    if (!pair->options.ignores_blanks) {
        TEST_CHECK(ends[0].at - starts[0].at == ends[1].at - starts[1].at);
        const size_t size = ends[0].at - starts[0].at;
        TEST_CHECK(memcmp(&first[starts[0].at], &second[starts[1].at], size) == 0);
        return;
    }
    uint32_t at = next_mark(first, starts[0].at, ends[0].at);
    uint32_t other = next_mark(second, starts[1].at, ends[1].at);
    while (at < ends[0].at && other < ends[1].at) {
        TEST_CHECK(first[at] == second[other]);
        at += 1;
        other += 1;
        if (bk_utf8_is_tail((uint8_t)first[at])) continue;
        at = next_mark(first, at, ends[0].at);
        other = next_mark(second, other, ends[1].at);
    }
    TEST_CHECK(at == ends[0].at);
    TEST_CHECK(other == ends[1].at);
}

// The changes together with what is the same make both texts.
static void parts_check(const diff_pair *pair, const bk_diff_part *parts, uint32_t count) {
    bk_byte starts[BK_DIFF_SIDES] = {{0}, {0}};
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_diff_part *part = &parts[at];
        same_check(pair, starts, part->start);
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            TEST_CHECK(part->start[side].at <= part->end[side].at);
            const bk_reader *reader = &pair->readers[side];
            TEST_CHECK(bk_grapheme_start(reader, part->start[side]).at == part->start[side].at);
            TEST_CHECK(bk_grapheme_start(reader, part->end[side]).at == part->end[side].at);
            starts[side] = part->end[side];
        }
    }
    const bk_byte ends[BK_DIFF_SIDES] = {
        {(uint32_t)strlen(pair->texts[0])}, {(uint32_t)strlen(pair->texts[1])}};
    same_check(pair, starts, ends);
}

// The parts of the changes come one after another, and are in their lines or at the end of the one
// before. Outside of the changes there is the same number of lines in both texts.
static void changes_check(const diff_pair *pair, const bk_diff_result *result) {
    uint32_t parts = 0;
    bk_diff_range last[BK_DIFF_SIDES] = {{0}, {0}};
    for (uint32_t at = 0; at < result->changes_count; at += 1) {
        const bk_diff_change *change = &result->changes[at];
        TEST_CHECK(change->parts_first == parts);
        TEST_CHECK(change->parts_count > 0);
        parts += change->parts_count;
        const bk_diff_range *lines = change->lines.of;
        TEST_CHECK(lines[0].start - last[0].end == lines[1].start - last[1].end);
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            const bk_reader *reader = &pair->readers[side];
            TEST_CHECK(lines[side].start >= last[side].end);
            TEST_CHECK(lines[side].start <= lines[side].end);
            TEST_CHECK(lines[side].end <= bk_line_count(reader));
            last[side] = lines[side];
            const bk_byte start = result->parts[change->parts_first].start[side];
            const uint32_t before = lines[side].start > 0 ? lines[side].start - 1U : 0;
            TEST_CHECK(start.at >= bk_line_start(reader, (bk_line){before}).of[BK_SUM_BYTES]);
            const uint32_t part = change->parts_first + change->parts_count - 1U;
            const uint32_t end = result->parts[part].end[side].at;
            if (lines[side].end == bk_line_count(reader)) continue;
            // Up to the start of the next line at most.
            TEST_CHECK(end <= bk_line_start(reader, (bk_line){lines[side].end}).of[BK_SUM_BYTES]);
        }
    }
    const uint32_t rest = bk_line_count(&pair->readers[0]) - last[0].end;
    TEST_CHECK(bk_line_count(&pair->readers[1]) - last[1].end == rest);
}

// What moved together with its changes is the same in both texts. A change may start at the end of
// the line before the move, and that line is not a part of it.
static void move_check(
    const diff_pair *pair, const bk_diff_result *result, const bk_diff_move *move) {
    bk_byte starts[BK_DIFF_SIDES];
    bk_byte ends[BK_DIFF_SIDES];
    const bool has_next = move->lines.of[0].end < bk_line_count(&pair->readers[0]) &&
                          move->lines.of[1].end < bk_line_count(&pair->readers[1]);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_reader *reader = &pair->readers[side];
        const bk_diff_range lines = move->lines.of[side];
        starts[side].at = bk_line_start(reader, (bk_line){lines.start}).of[BK_SUM_BYTES];
        ends[side].at = lines.end == bk_line_count(reader)
                            ? (uint32_t)strlen(pair->texts[side])
                            : bk_line_start(reader, (bk_line){lines.end}).of[BK_SUM_BYTES];
        // Up to the start of the next line, if there is one in both.
        if (!has_next && lines.end < bk_line_count(reader)) ends[side].at -= 1U;
    }
    for (uint32_t at = 0; at < move->changes_count; at += 1) {
        const bk_diff_change *change = &result->changes[move->changes_first + at];
        for (uint32_t index = 0; index < change->parts_count; index += 1) {
            const bk_diff_part *part = &result->parts[change->parts_first + index];
            const bool is_first = at == 0 && index == 0;
            const bool is_outside = part->start[0].at < starts[0].at &&
                                    part->start[1].at < starts[1].at;
            if (!is_first || !is_outside) same_check(pair, starts, part->start);
            starts[0] = part->end[0];
            starts[1] = part->end[1];
        }
    }
    same_check(pair, starts, ends);
}

static void moves_check(const diff_pair *pair, const bk_diff_result *result) {
    uint32_t changes = result->changes_count;
    for (uint32_t at = 0; at < result->moves_count; at += 1) {
        const bk_diff_move *move = &result->moves[at];
        TEST_CHECK(move->changes_first == changes);
        changes += move->changes_count;
        move_check(pair, result, move);
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            const bk_diff_range lines = move->lines.of[side];
            TEST_CHECK(lines.end - lines.start >= 3U);
            TEST_CHECK(lines.end <= bk_line_count(&pair->readers[side]));
        }
        if (at == 0) continue;
        const bk_diff_range before = result->moves[at - 1U].lines.of[0];
        TEST_CHECK(before.start <= move->lines.of[0].start);
    }
}

void diff_check(const diff_pair *pair, const bk_diff_result *result) {
    uint32_t parts = 0;
    for (uint32_t at = 0; at < result->changes_count; at += 1) {
        parts += result->changes[at].parts_count;
    }
    parts_check(pair, result->parts, parts);
    if (pair->options.has_raw) parts_check(pair, result->raw, result->raw_count);
    changes_check(pair, result);
    moves_check(pair, result);
}

bk_diff_result diff_run(diff_room *room, const diff_pair *pair, uint32_t work) {
    const bk_result opened = bk_diff_open(
        &room->diff, &pair->readers[0], &pair->readers[1], &pair->options);
    TEST_CHECK(opened == BK_OK);
    // It always goes on: with one of work for each call, it ends too.
    uint64_t calls = 0;
    while (!bk_diff_run(&room->diff, work)) {
        calls += 1;
        TEST_CHECK(calls < (uint64_t)1 << 32U);
    }
    const bk_diff_result result = bk_diff_get(&room->diff);
    diff_check(pair, &result);
    return result;
}

// Texts of a test --------------------------------------------------------------------------------

diff_texts diff_texts_open(const char *original, const char *modified) {
    diff_texts texts = {
        .memory = calloc(1, sizeof(app_memory)), .pair = {.texts = {original, modified}}};
    TEST_CHECK(texts.memory != NULL);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        texts.documents[side] = app_document(texts.memory, texts.pair.texts[side], 1U << 20U);
        texts.pair.readers[side] = bk_document_reader(texts.documents[side]);
    }
    return texts;
}

void diff_texts_close(diff_texts *texts) {
    TEST_CHECK(bk_document_destroy(texts->documents[0]) == BK_OK);
    TEST_CHECK(bk_document_destroy(texts->documents[1]) == BK_OK);
    TEST_CHECK(texts->memory->alive == 0);
    free(texts->memory);
}

typedef struct spelling {
    char text[1U << 14U];
    uint32_t size;
} spelling;

static void spell(spelling *to, const char *before, const uint32_t *numbers) {
    const uint32_t room = (uint32_t)sizeof(to->text) - to->size;
    TEST_CHECK(room > 64U);
    to->size += (uint32_t)snprintf(&to->text[to->size], room, "%s%u-%u:%u-%u", before, numbers[0],
        numbers[1], numbers[2], numbers[3]);
}

static void spell_changes(
    spelling *to, const bk_diff_result *result, uint32_t first, uint32_t count) {
    for (uint32_t at = first; at < first + count; at += 1) {
        const bk_diff_change *change = &result->changes[at];
        const bk_diff_range *of = change->lines.of;
        const uint32_t lines[4] = {of[0].start, of[0].end, of[1].start, of[1].end};
        spell(to, at > first ? " " : "", lines);
        for (uint32_t index = 0; index < change->parts_count; index += 1) {
            const bk_diff_part *part = &result->parts[change->parts_first + index];
            const uint32_t bytes[4] = {
                part->start[0].at, part->end[0].at, part->start[1].at, part->end[1].at};
            spell(to, index > 0 ? " " : "{", bytes);
        }
        to->size += (uint32_t)snprintf(&to->text[to->size], 2, "}");
    }
}

void diff_written_check(
    const bk_diff_result *result, const char *written, const char *file, uint32_t line) {
    static spelling to;
    to.size = 0;
    to.text[0] = 0;
    spell_changes(&to, result, 0, result->changes_count);
    for (uint32_t at = 0; at < result->moves_count; at += 1) {
        const bk_diff_move *move = &result->moves[at];
        const bk_diff_range *of = move->lines.of;
        const uint32_t lines[4] = {of[0].start, of[0].end, of[1].start, of[1].end};
        spell(&to, to.size > 0 ? " =" : "=", lines);
        to.size += (uint32_t)snprintf(&to.text[to.size], 2, "{");
        spell_changes(&to, result, move->changes_first, move->changes_count);
        to.size += (uint32_t)snprintf(&to.text[to.size], 2, "}");
    }
    if (strcmp(to.text, written) != 0) test_fail(to.text, file, line);
}

// Copies -----------------------------------------------------------------------------------------

static uint32_t result_changes(const bk_diff_result *result) {
    uint32_t count = result->changes_count;
    for (uint32_t at = 0; at < result->moves_count; at += 1) {
        count += result->moves[at].changes_count;
    }
    return count;
}

static uint32_t result_parts(const bk_diff_result *result) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < result_changes(result); at += 1) {
        count += result->changes[at].parts_count;
    }
    return count;
}

static void bytes_check(const void *first, const void *second, uint64_t size_bytes) {
    if (size_bytes == 0) return;
    TEST_CHECK(memcmp(first, second, (size_t)size_bytes) == 0);
}

void diff_same_check(const bk_diff_result *first, const bk_diff_result *second) {
    TEST_CHECK(first->changes_count == second->changes_count);
    TEST_CHECK(first->moves_count == second->moves_count);
    TEST_CHECK(first->raw_count == second->raw_count);
    TEST_CHECK(first->is_late == second->is_late);
    TEST_CHECK(first->is_coarse == second->is_coarse);
    TEST_CHECK(first->lacks_moves == second->lacks_moves);
    bytes_check(first->moves, second->moves, first->moves_count * sizeof(bk_diff_move));
    const uint32_t changes = result_changes(first);
    bytes_check(first->changes, second->changes, changes * sizeof(bk_diff_change));
    bytes_check(first->parts, second->parts, result_parts(first) * sizeof(bk_diff_part));
    bytes_check(first->raw, second->raw, first->raw_count * sizeof(bk_diff_part));
}

static const void *bytes_copy(char **to, const void *from, uint64_t size_bytes) {
    char *copied = *to;
    if (size_bytes > 0) memcpy(copied, from, (size_t)size_bytes);
    *to += size_bytes;
    return copied;
}

diff_copied diff_copy(const bk_diff_result *result) {
    // All of them have the same alignment, or a smaller one than the first.
    const uint64_t changes = result_changes(result) * sizeof(bk_diff_change);
    const uint64_t parts = result_parts(result) * sizeof(bk_diff_part);
    const uint64_t moves = result->moves_count * sizeof(bk_diff_move);
    const uint64_t raw = result->raw_count * sizeof(bk_diff_part);
    diff_copied copy = {
        .memory = malloc((size_t)(changes + parts + moves + raw + 1U)), .result = *result};
    TEST_CHECK(copy.memory != NULL);
    char *to = copy.memory;
    copy.result.changes = bytes_copy(&to, result->changes, changes);
    copy.result.parts = bytes_copy(&to, result->parts, parts);
    copy.result.moves = bytes_copy(&to, result->moves, moves);
    copy.result.raw = bytes_copy(&to, result->raw, raw);
    return copy;
}

void diff_copy_close(diff_copied *copy) {
    free(copy->memory);
    *copy = (diff_copied){0};
}
