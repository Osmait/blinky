// Compares the difference of two texts with what Monaco answered. `oracle/diff.mjs` wrote it, and
// says there how the file is.
//
// Usage: diff_replay [FILE]
#include "base/grapheme.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "features/diff.h"
#include "features/diff_check.h"
#include "features/diff_moves.h"
#include "features/diff_side.h"
#include "json.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/diff.jsonl"
#define TEXT_BYTES_MAX (1U << 18U)
#define PARTS_MAX (1U << 14U)
#define NODES_MAX (1U << 19U)

static const char *file_name = FILE_NAME;

// Texts
// ---------------------------------------------------------------------------------------------

// A text as Monaco sees it, in units of UTF-16, to know where its places are in bytes.
typedef struct units_text {
    char bytes[TEXT_BYTES_MAX];
    uint32_t units;
    uint32_t lines;
    uint32_t *byte_of; // For each unit. The second one of a pair is in the middle of its letter.
    bool *is_cut;      // Whether a letter, as a person sees it, starts there.
    uint16_t *letters;
    uint32_t *line_of; // The unit where each line starts.
} units_text;

static units_text texts[BK_DIFF_SIDES];

static void units_create(units_text *text) {
    text->byte_of = calloc(TEXT_BYTES_MAX, sizeof(*text->byte_of));
    text->is_cut = calloc(TEXT_BYTES_MAX, sizeof(*text->is_cut));
    text->letters = calloc(TEXT_BYTES_MAX, sizeof(*text->letters));
    text->line_of = calloc(TEXT_BYTES_MAX, sizeof(*text->line_of));
    TEST_CHECK(text->byte_of != NULL);
    TEST_CHECK(text->is_cut != NULL);
    TEST_CHECK(text->letters != NULL);
    TEST_CHECK(text->line_of != NULL);
}

static void unit_add(units_text *text, uint32_t byte, uint32_t letter, bool is_cut) {
    text->byte_of[text->units] = byte;
    text->letters[text->units] = (uint16_t)letter;
    text->is_cut[text->units] = is_cut;
    text->units += 1;
}

static void units_read(units_text *text, const json *record, const char *key) {
    const uint32_t size = json_text(
        record, json_member(record, 0, key), text->bytes, TEXT_BYTES_MAX);
    TEST_CHECK(size < TEXT_BYTES_MAX - 8U);
    memset(&text->bytes[size], 0, 8);
    text->units = 0;
    text->lines = 1;
    text->line_of[0] = 0;
    bk_grapheme state = {.has_last = false};
    uint32_t bytes = 0;
    for (uint32_t byte = 0; byte < size; byte += bytes) {
        const uint8_t *letter = (const uint8_t *)&text->bytes[byte];
        bytes = bk_utf8_letter_bytes(letter, size - byte);
        TEST_CHECK(bytes > 0);
        const uint32_t point = bk_utf8_point(letter);
        const bool is_cut = bk_grapheme_next(&state, point) || byte == 0;
        if (point > UINT16_MAX) {
            unit_add(text, byte, 0xD800U + ((point - 0x10000U) >> 10U), is_cut);
            unit_add(text, byte + 1U, 0xDC00U + ((point - 0x10000U) & 0x3FFU), false);
        } else {
            unit_add(text, byte, point, is_cut);
        }
        if (point != '\n') continue;
        text->line_of[text->lines] = text->units;
        text->lines += 1;
    }
    text->byte_of[text->units] = size;
    text->is_cut[text->units] = true;
    text->letters[text->units] = '\n';
}

// What is expected
// -----------------------------------------------------------------------------------

// A part as Monaco has it: where it starts and ends in each text, in units.
typedef struct units_part {
    uint32_t start[BK_DIFF_SIDES];
    uint32_t end[BK_DIFF_SIDES];
} units_part;

static units_part expected_parts[PARTS_MAX];

static uint32_t number_at(const json *record, uint32_t array, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, array, at), &value));
    TEST_CHECK(value >= 0);
    TEST_CHECK(value <= UINT32_MAX);
    return (uint32_t)value;
}

static uint32_t unit_at(const json *record, uint32_t part, uint32_t at, uint32_t side) {
    const uint32_t line = number_at(record, part, at);
    TEST_CHECK(line < texts[side].lines);
    const uint32_t unit = texts[side].line_of[line] + number_at(record, part, at + 1U);
    TEST_CHECK(unit <= texts[side].units);
    return unit;
}

// Where the line of a unit starts and ends.
static uint32_t line_edge(const units_text *text, uint32_t unit, bool is_end) {
    uint32_t edge = unit;
    while (!is_end && edge > 0 && text->letters[edge - 1U] != '\n') edge -= 1;
    while (is_end && edge < text->units && text->letters[edge] != '\n') edge += 1;
    return edge;
}

// The same without the blanks.
static uint32_t text_edge(const units_text *text, uint32_t unit, bool is_end) {
    uint32_t start = line_edge(text, unit, false);
    uint32_t end = line_edge(text, unit, true);
    while (start < end && bk_diff_letter_is_blank(text->letters[start])) start += 1;
    while (end > start && bk_diff_letter_is_blank(text->letters[end - 1U])) end -= 1;
    return is_end ? end : start;
}

static bool place_is_cut(const uint32_t *places) {
    return texts[0].is_cut[places[0]] && texts[1].is_cut[places[1]];
}

// What is the same between two changes, or before the first one, or after the last one.
typedef struct units_gap {
    uint32_t start[BK_DIFF_SIDES];
    uint32_t end[BK_DIFF_SIDES];
} units_gap;

static bool gap_is_empty(const units_gap *gap) {
    return gap->start[0] >= gap->end[0] || gap->start[1] >= gap->end[1];
}

// Without the blanks, what is around a change is the same in both texts only up to them.
static bool gap_is_at_blanks(const uint32_t *places, bool is_end) {
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t edge = text_edge(&texts[side], places[side], is_end);
        if (is_end ? places[side] >= edge : places[side] <= edge) return true;
    }
    return false;
}

// Monaco may cut a letter of several units, and we do not: the changes take what they need of what
// is the same around them. Answers whether nothing is left.
static bool gap_shrink(units_gap *gap, bool has_before, bool has_after, bool is_trimmed) {
    if (gap_is_empty(gap)) return false;
    while (has_before && !gap_is_empty(gap) && !place_is_cut(gap->start)) {
        if (is_trimmed && gap_is_at_blanks(gap->start, true)) break;
        // Monaco ends a change before the blanks of a line, and what is the same is after them.
        for (uint32_t side = 0; is_trimmed && side < BK_DIFF_SIDES; side += 1) {
            const uint32_t edge = text_edge(&texts[side], gap->start[side], false);
            if (gap->start[side] < edge) gap->start[side] = edge;
        }
        gap->start[0] += 1;
        gap->start[1] += 1;
    }
    while (has_after && !gap_is_empty(gap) && !place_is_cut(gap->end)) {
        if (is_trimmed && gap_is_at_blanks(gap->end, false)) break;
        gap->end[0] -= 1;
        gap->end[1] -= 1;
    }
    return gap_is_empty(gap);
}

// Whether a gap has the same in both texts. In some answers of Monaco with parts of words it does
// not, so its changes do not make the second text.
static bool gap_is_true(const units_gap *gap, bool is_trimmed) {
    uint32_t at = gap->start[0];
    uint32_t other = gap->start[1];
    while (true) {
        while (is_trimmed && at < gap->end[0] && bk_diff_letter_is_blank(texts[0].letters[at])) {
            at += 1;
        }
        while (
            is_trimmed && other < gap->end[1] && bk_diff_letter_is_blank(texts[1].letters[other])) {
            other += 1;
        }
        if (at >= gap->end[0] || other >= gap->end[1]) break;
        if (texts[0].letters[at] != texts[1].letters[other]) return false;
        at += 1;
        other += 1;
    }
    return at == gap->end[0] && other == gap->end[1];
}

static uint32_t wrong_gaps; // How many there were.

// Where a change starts in a line and nothing of it changes in one text, Monaco says that it is
// before the blanks. When it takes something that is after them, it starts there.
static void part_skip_blanks(units_part *part) {
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t edge = text_edge(&texts[side], part->start[side], false);
        if (part->start[side] < edge) part->start[side] = edge;
    }
}

// The same before the first change and after the last one, in their lines. If one starts at the end
// of its lines, or ends at the start of them, they are not lines of the change, and in a move they
// may be different.
static void parts_mend_ends(uint32_t count, bool is_trimmed) {
    if (count == 0) return;
    units_part *first = &expected_parts[0];
    units_part *last = &expected_parts[count - 1U];
    units_gap before = {.end = {first->start[0], first->start[1]}};
    units_gap after = {.start = {last->end[0], last->end[1]}};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        before.start[side] = line_edge(&texts[side], before.end[side], false);
        after.end[side] = line_edge(&texts[side], after.start[side], true);
    }
    const bool starts_outside = first->start[0] == line_edge(&texts[0], first->start[0], true) &&
                                first->start[1] == line_edge(&texts[1], first->start[1], true);
    const bool ends_outside = after.start[0] == line_edge(&texts[0], after.start[0], false) &&
                              after.start[1] == line_edge(&texts[1], after.start[1], false);
    if (!starts_outside && !gap_is_true(&before, is_trimmed)) {
        wrong_gaps += 1;
        memcpy(first->start, before.start, sizeof(before.start));
        if (is_trimmed) part_skip_blanks(first);
    }
    if (ends_outside || gap_is_true(&after, is_trimmed)) return;
    wrong_gaps += 1;
    memcpy(last->end, after.end, sizeof(after.end));
}

// Reads the parts of a list, and joins the ones that have nothing between them any more.
static uint32_t parts_read(const json *record, uint32_t list, bool is_trimmed) {
    const uint32_t read = record->nodes[list].count;
    uint32_t node = list + 1U;
    TEST_CHECK(read < PARTS_MAX);
    for (uint32_t at = 0; at < read; at += 1) {
        expected_parts[at] = (units_part){
            .start = {unit_at(record, node, 0, 0), unit_at(record, node, 4, 1)},
            .end = {unit_at(record, node, 2, 0), unit_at(record, node, 6, 1)}};
        node = record->nodes[node].next;
    }
    parts_mend_ends(read, is_trimmed);
    uint32_t count = 0;
    units_part part = {{0}, {0}};
    for (uint32_t at = 0; at <= read; at += 1) {
        units_part next = at < read ? expected_parts[at] : (units_part){{0}, {0}};
        units_gap gap = {
            .start = {part.end[0], part.end[1]}, .end = {texts[0].units, texts[1].units}};
        if (at < read) memcpy(gap.end, next.start, sizeof(gap.end));
        const bool is_between = at > 0 && at < read;
        const bool is_wrong = is_between && !gap_is_true(&gap, is_trimmed);
        if (is_wrong) wrong_gaps += 1;
        const bool is_gone = !is_wrong && gap_shrink(&gap, at > 0, at < read, is_trimmed);
        const bool is_longer = memcmp(part.end, gap.start, sizeof(part.end)) != 0;
        if (is_trimmed && at > 0 && (is_wrong || is_gone || is_longer)) part_skip_blanks(&part);
        if (is_wrong || (is_gone && is_between)) {
            memcpy(part.end, next.end, sizeof(part.end));
            continue;
        }
        memcpy(part.end, gap.start, sizeof(part.end));
        memcpy(next.start, gap.end, sizeof(next.start));
        if (at > 0) {
            for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
                while (!texts[side].is_cut[part.start[side]]) part.start[side] -= 1;
                while (!texts[side].is_cut[part.end[side]]) part.end[side] += 1;
            }
            expected_parts[count] = part;
            count += 1;
        }
        part = next;
    }
    return count;
}

// Runs
// ----------------------------------------------------------------------------------------------

typedef struct played {
    const json *record;
    char name[128];
    diff_room *room;
    uint32_t runs;
    uint32_t wrong;
} played;

static bool flag_of(const json *record, uint32_t object, const char *key) {
    const uint32_t node = json_member(record, object, key);
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(record->nodes[node].kind == JSON_TRUE || record->nodes[node].kind == JSON_FALSE);
    return record->nodes[node].kind == JSON_TRUE;
}

static bool parts_are_expected(const bk_diff_part *parts, uint32_t count, uint32_t expected) {
    if (count != expected) return false;
    for (uint32_t at = 0; at < count; at += 1) {
        for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
            const uint32_t *byte_of = texts[side].byte_of;
            if (parts[at].start[side].at != byte_of[expected_parts[at].start[side]]) return false;
            if (parts[at].end[side].at != byte_of[expected_parts[at].end[side]]) return false;
        }
    }
    return true;
}

static bk_diff_pair lines_at(const json *record, uint32_t node) {
    bk_diff_pair lines = {0};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        lines.of[side].start = number_at(record, node, 2U * side);
        lines.of[side].end = number_at(record, node, (2U * side) + 1U);
    }
    return lines;
}

static bool lines_are_expected(const json *record, uint32_t node, const bk_diff_pair *lines) {
    const bk_diff_pair expected = lines_at(record, node);
    return memcmp(&expected, lines, sizeof(expected)) == 0;
}

static bool monaco_complains; // One of its own checks failed.

// Monaco knows that some of its answers are not right: after a change there are more lines in one
// text than in the other one, up to the next change or the end. Ours takes those lines too.
static bk_diff_pair lines_mended(const json *record, uint32_t node, const bk_diff_pair *after) {
    bk_diff_pair lines = lines_at(record, node);
    if (!monaco_complains) return lines;
    const uint32_t first = after->of[0].start - lines.of[0].end;
    const uint32_t second = after->of[1].start - lines.of[1].end;
    const uint32_t gap = first < second ? first : second;
    lines.of[0].end = after->of[0].start - gap;
    lines.of[1].end = after->of[1].start - gap;
    return lines;
}

static bool changes_are_expected(const json *record, uint32_t list, const bk_diff_result *result,
    uint32_t first, uint32_t count, bool is_trimmed) {
    if (record->nodes[list].count != count) return false;
    uint32_t node = list + 1U;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_diff_change *change = &result->changes[first + at];
        const uint32_t next = record->nodes[node].next;
        bk_diff_pair lines = lines_at(record, node);
        if (at + 1U < count || first == 0) {
            bk_diff_pair after = {{{texts[0].lines, 0}, {texts[1].lines, 0}}};
            if (at + 1U < count) after = lines_at(record, next);
            lines = lines_mended(record, node, &after);
        }
        if (memcmp(&lines, &change->lines, sizeof(lines)) != 0) {
            return false;
        }
        const uint32_t expected = parts_read(record, json_item(record, node, 4), is_trimmed);
        const bk_diff_part *parts = &result->parts[change->parts_first];
        if (!parts_are_expected(parts, change->parts_count, expected)) return false;
        node = next;
    }
    return true;
}

static const char *run_compare(const json *record, uint32_t run, const bk_diff_result *result) {
    const bool is_trimmed = flag_of(record, run, "trim");
    if (result->is_coarse) return "limits";
    // Monaco looks for moves until its time ends, and does not say it.
    int64_t steps = 0;
    TEST_CHECK(json_integer(record, json_member(record, run, "steps"), &steps));
    const bool may_lack = steps > 0 && flag_of(record, run, "moves");
    if (result->lacks_moves && !may_lack) return "limits of the moves";
    if (result->is_late && may_lack && !result->lacks_moves) return "moves without steps";
    if (result->is_late != flag_of(record, run, "late")) return "late";
    if (flag_of(record, run, "raw")) {
        const uint32_t raw = parts_read(record, json_member(record, run, "rawParts"), is_trimmed);
        if (!parts_are_expected(result->raw, result->raw_count, raw)) return "raw";
    }
    const uint32_t changes = json_member(record, run, "changes");
    if (!changes_are_expected(record, changes, result, 0, result->changes_count, is_trimmed)) {
        return "changes";
    }
    const uint32_t moved = json_member(record, run, "moved");
    if (record->nodes[moved].count != result->moves_count) return "how many moves";
    uint32_t node = moved + 1U;
    for (uint32_t at = 0; at < result->moves_count; at += 1) {
        const bk_diff_move *move = &result->moves[at];
        if (!lines_are_expected(record, node, &move->lines)) return "the lines of a move";
        const uint32_t list = json_item(record, node, 4);
        const bool is_expected = changes_are_expected(
            record, list, result, move->changes_first, move->changes_count, is_trimmed);
        if (!is_expected) return "the changes of a move";
        node = record->nodes[node].next;
    }
    return NULL;
}

static void run_print(const bk_diff_result *result) {
    for (uint32_t at = 0; at < result->changes_count; at += 1) {
        const bk_diff_change *change = &result->changes[at];
        (void)printf("  [%u,%u,%u,%u]", change->lines.of[0].start, change->lines.of[0].end,
            change->lines.of[1].start, change->lines.of[1].end);
        for (uint32_t part = 0; part < change->parts_count; part += 1) {
            const bk_diff_part *of = &result->parts[change->parts_first + part];
            (void)printf(
                " %u-%u:%u-%u", of->start[0].at, of->end[0].at, of->start[1].at, of->end[1].at);
        }
        (void)printf("\n");
    }
    for (uint32_t at = 0; at < result->moves_count; at += 1) {
        const bk_diff_pair *lines = &result->moves[at].lines;
        (void)printf("  moved [%u,%u,%u,%u]\n", lines->of[0].start, lines->of[0].end,
            lines->of[1].start, lines->of[1].end);
    }
}

static void run_play(played *self, uint32_t run, const bk_reader *readers) {
    const json *record = self->record;
    int64_t steps = 0;
    TEST_CHECK(json_integer(record, json_member(record, run, "steps"), &steps));
    const diff_pair pair = {.texts = {texts[0].bytes, texts[1].bytes},
        .readers = {readers[0], readers[1]},
        .options = {.ignores_blanks = flag_of(record, run, "trim"),
            .has_parts = flag_of(record, run, "subwords"),
            .has_moves = flag_of(record, run, "moves"),
            .has_raw = flag_of(record, run, "raw"),
            .steps_max = (uint64_t)steps}};
    // Each one in parts of another size.
    static const uint32_t works[] = {UINT32_MAX, 1, 1000, 17, 65536, 200};
    const uint32_t work = works[self->runs % (sizeof(works) / sizeof(works[0]))];
    const bk_diff_result result = diff_run(self->room, &pair, work);
    self->runs += 1;
    monaco_complains = json_member(record, run, "complains") != JSON_NONE;
    const char *wrong = run_compare(record, run, &result);
    if (wrong == NULL) return;
    self->wrong += 1;
    if (self->wrong > 20U) return;
    (void)printf("%s, run %u: %s\n", self->name, self->runs, wrong);
    if (texts[0].units < 200U) run_print(&result);
}

static void record_play(played *self) {
    const json *record = self->record;
    const uint32_t size = json_text(
        record, json_member(record, 0, "name"), self->name, sizeof(self->name) - 1U);
    TEST_CHECK(size < sizeof(self->name));
    self->name[size] = 0;
    app_memory memory = {0};
    bk_document *documents[BK_DIFF_SIDES];
    bk_reader readers[BK_DIFF_SIDES];
    static const char *const keys[BK_DIFF_SIDES] = {"a", "b"};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        units_read(&texts[side], record, keys[side]);
        documents[side] = app_document(&memory, texts[side].bytes, TEXT_BYTES_MAX);
        readers[side] = bk_document_reader(documents[side]);
    }
    const uint32_t runs = json_member(record, 0, "runs");
    uint32_t run = runs + 1U;
    for (uint32_t at = 0; at < record->nodes[runs].count; at += 1) {
        run_play(self, run, readers);
        run = record->nodes[run].next;
    }
    TEST_CHECK(bk_document_destroy(documents[0]) == BK_OK);
    TEST_CHECK(bk_document_destroy(documents[1]) == BK_OK);
    TEST_CHECK(memory.alive == 0);
}

// Several programs may play the file, each one a part of it: with BLINKY_REPLAY_PART as `1/4`, the
// pairs 1, 5, 9...
static void part_of_file(uint32_t *first, uint32_t *parts) {
    const char *written = getenv("BLINKY_REPLAY_PART");
    *first = 0;
    *parts = 1;
    if (written == NULL) return;
    TEST_CHECK(strlen(written) == 3);
    TEST_CHECK(written[1] == '/');
    *first = (uint32_t)(written[0] - '0');
    *parts = (uint32_t)(written[2] - '0');
    TEST_CHECK(*parts > 0);
    TEST_CHECK(*first < *parts);
}

static void as_in_monaco(void) {
    static char line[1U << 20U];
    static json_node nodes[NODES_MAX];
    // Enough for any text of the file, so that no limit changes an answer.
    bk_diff_limits limits = bk_diff_usual_limits(16384, TEXT_BYTES_MAX);
    limits.raw_max = PARTS_MAX;
    limits.units_max = TEXT_BYTES_MAX;
    limits.mappings_max = 1U << 18U;
    diff_room room = diff_room_open(&limits);
    played self = {.room = &room};
    units_create(&texts[0]);
    units_create(&texts[1]);
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t first = 0;
    uint32_t parts = 1;
    part_of_file(&first, &parts);
    uint32_t pairs = 0;
    for (uint32_t at = 0; fgets(line, sizeof(line), file) != NULL; at += 1) {
        if (at % parts != first) continue;
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        self.record = &record;
        record_play(&self);
        pairs += 1;
    }
    (void)printf("%u pairs, %u runs, %u wrong, and %u places where Monaco is not right\n", pairs,
        self.runs, self.wrong, wrong_gaps);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(self.runs > 0);
    TEST_CHECK(self.wrong == 0);
    diff_room_close(&room);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
