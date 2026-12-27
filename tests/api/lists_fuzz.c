// The functions that only look at the lists that an app gives them: symbols, problems, references,
// actions, the labels of hints, the numbers of a server, and the difference of two texts. Nothing
// is said to be of a list if it is not there, and sorting loses nothing.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COUNT_MAX 12U
#define TEXT_MAX 400U

typedef struct source {
    const uint8_t *data;
    size_t left;
} source;

static uint32_t take(source *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static blk_piece take_word(source *self) {
    static const char *const words[] = {"file:///a/b.c", "file:///a/c.c", "file:///z", "quickfix",
        "refactor", "refactor.extract", "refactor.extract.now", "source", "source.fixAll", "", "a",
        "\xC3\xA9\xC3\xA9", "\xF0\x9F\x98\x80\xF0\x9F\x98\x80", "a long label of some hint", "."};
    const char *word = words[take(self) % (sizeof(words) / sizeof(words[0]))];
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

static bool problem_has(const blk_problem *problem, const blk_problems_question *question) {
    return problem->file == question->file && problem->start <= question->place &&
           question->place <= problem->end;
}

// Without one that is shown, and by place, one under the cursor goes before any other.
static void problem_check(const blk_problem *problems, uint32_t count,
    const blk_problems_question *question, uint32_t found) {
    bool is_there = false;
    for (uint32_t at = 0; at < count; at += 1) {
        is_there = is_there || problem_has(&problems[at], question);
    }
    TEST_CHECK(!is_there || problem_has(&problems[found], question));
}

static void try_problems(source *self) {
    blk_problem problems[COUNT_MAX];
    const uint32_t count = take(self) % (COUNT_MAX + 1U);
    uint32_t ids = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t start = take(self);
        const uint32_t bytes = take(self) % 32U;
        problems[at] = (blk_problem){.start = start,
            .end = start + bytes - (bytes == 31U ? 32U : 0U),
            .file = take(self) % 3U,
            .severity = take(self) % 4U,
            .id = at};
        ids += at;
    }
    const uint32_t order = take(self) % 3U;
    if (blk_problems_sort(problems, count, order) != BLK_OK) return;
    for (uint32_t at = 0; at < count; at += 1) {
        ids -= problems[at].id;
        TEST_CHECK(at == 0 || problems[at - 1U].file <= problems[at].file);
        if (at == 0 || problems[at - 1U].file != problems[at].file) continue;
        if (order == BLK_PROBLEMS_BY_PLACE) {
            TEST_CHECK(problems[at - 1U].start <= problems[at].start);
        } else {
            TEST_CHECK(problems[at - 1U].severity >= problems[at].severity);
        }
    }
    TEST_CHECK(ids == 0);
    uint32_t current = take(self) % 4U == 0 ? take(self) : UINT32_MAX;
    for (uint32_t step = 0; step < 4; step += 1) {
        const blk_problems_question question = {.place = take(self),
            .file = take(self) % 4U,
            .current = current,
            .is_next = take(self) % 2U};
        const blk_result result = blk_problems_next(problems, count, &question, &current);
        if (result != BLK_OK) return;
        TEST_CHECK(current < count);
        const bool is_first = question.current >= count;
        if (is_first && order == BLK_PROBLEMS_BY_PLACE) {
            problem_check(problems, count, &question, current);
        }
    }
}

static void try_symbols(source *self) {
    blk_symbol symbols[COUNT_MAX];
    blk_outline_mark marks[COUNT_MAX];
    const uint32_t count = take(self) % (COUNT_MAX + 1U);
    uint32_t depth = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t start = take(self);
        const uint32_t shape = take(self);
        depth = at == 0 ? 0 : shape % (depth + 2U);
        if (shape == 0xFF) depth += 2U;
        symbols[at] = (blk_symbol){.start = start, .end = start + take(self), .depth = depth};
    }
    const uint32_t marks_count = take(self) % (COUNT_MAX + 1U);
    uint32_t start = 0;
    for (uint32_t at = 0; at < marks_count; at += 1) {
        start += take(self) % 40U;
        marks[at] = (blk_outline_mark){
            .start = start, .end = start + (at * 4U), .severity = 1U + (take(self) % 4U)};
    }
    const uint64_t place = take(self);
    uint32_t found = 0;
    if (blk_symbols_at(symbols, count, place, &found) == BLK_OK && found != UINT32_MAX) {
        TEST_CHECK(found < count);
        TEST_CHECK(symbols[found].start <= place && place <= symbols[found].end);
        // No one inside of it has the place, or it would be that one.
        for (uint32_t at = found + 1U; at < count && symbols[at].depth > symbols[found].depth;
            at += 1) {
            const bool is_in = symbols[at].start <= place && place <= symbols[at].end;
            TEST_CHECK(symbols[at].depth > symbols[found].depth + 1U || !is_in);
        }
    }
    if (blk_symbols_mark(symbols, count, marks, marks_count) != BLK_OK) return;
    uint32_t sum = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(symbols[at].parent == UINT32_MAX || symbols[at].parent < at);
        TEST_CHECK((symbols[at].depth == 0) == (symbols[at].parent == UINT32_MAX));
        sum += symbols[at].marks;
    }
    for (uint32_t at = 0; at < marks_count; at += 1) {
        TEST_CHECK(marks[at].symbol == UINT32_MAX || marks[at].symbol < count);
        if (marks[at].symbol != UINT32_MAX) sum -= 1U;
    }
    TEST_CHECK(sum == 0);
}

static void try_references(source *self) {
    blk_reference references[COUNT_MAX];
    const uint32_t count = take(self) % (COUNT_MAX + 1U);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t line = take(self) % 4U;
        references[at] = (blk_reference){.file = take_word(self),
            .line = line,
            .unit = take(self) % 4U,
            .line_end = line + (take(self) % 2U),
            .unit_end = take(self) % 8U,
            .id = at};
    }
    uint32_t left = 0;
    if (blk_references_sort(references, count, &left) != BLK_OK) return;
    TEST_CHECK(left <= count && (left > 0) == (count > 0));
    const blk_reference place = {
        .file = take_word(self), .line = take(self) % 4U, .unit = take(self) % 4U};
    uint32_t nearest = UINT32_MAX;
    const blk_result result = blk_references_nearest(references, left, &place, &nearest);
    TEST_CHECK(result == (left == 0 ? BLK_NOTHING_TO_DO : BLK_OK));
    if (result != BLK_OK) return;
    TEST_CHECK(nearest < left);
    // Going around comes back to the same one.
    uint32_t at = nearest;
    const uint32_t is_next = take(self) % 2U;
    for (uint32_t step = 0; step < left; step += 1) {
        TEST_CHECK(blk_references_next(references, left, at, is_next, &at) == BLK_OK);
        TEST_CHECK(at < left && ((at == nearest) == (step + 1U == left)));
    }
}

static void try_actions(source *self) {
    blk_action actions[COUNT_MAX];
    const uint32_t count = take(self) % (COUNT_MAX + 1U);
    for (uint32_t at = 0; at < count; at += 1) {
        actions[at] = (blk_action){.kind = take_word(self), .id = at, .flags = take(self) % 17U};
    }
    const blk_piece excludes[2] = {take_word(self), take_word(self)};
    blk_actions_filter filter = {.size = sizeof(filter),
        .flags = take(self) % 5U,
        .excludes = excludes,
        .excludes_count = take(self) % 3U};
    if (take(self) % 2U == 0) filter.include = take_word(self);
    const blk_piece kind = take_word(self);
    uint32_t may = 0;
    if (blk_actions_may_give(&filter, &kind, &may) == BLK_OK) TEST_CHECK(may <= 1);
    blk_actions_info info = {0};
    if (blk_actions_choose(actions, count, &filter, &info) != BLK_OK) return;
    TEST_CHECK(info.count <= count && info.good <= info.count);
    uint32_t seen = 0;
    for (uint32_t at = 0; at < info.count; at += 1) {
        TEST_CHECK(actions[at].id < count && (seen & (1U << actions[at].id)) == 0);
        seen |= 1U << actions[at].id;
    }
}

static void try_labels(source *self) {
    blk_hint_label labels[COUNT_MAX];
    const uint32_t count = take(self) % (COUNT_MAX + 1U);
    uint32_t line = 0;
    uint32_t hint = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        line += take(self) % 4U == 0 ? 1U : 0U;
        hint += take(self) % 2U;
        const uint32_t room = take(self) % 40U;
        labels[at] = (blk_hint_label){.text = take_word(self),
            .line = line,
            .hint = hint,
            .room = room > 30U ? BLK_HINT_ROOM_ANY : room};
    }
    uint32_t had[3];
    for (uint32_t at = 0; at < 3U; at += 1) {
        const uint32_t units = take(self) % 31U;
        had[at] = units == 30U ? BLK_HINT_ROOM_ANY : units;
    }
    if (take(self) % 2U == 0) (void)blk_hint_labels_keep(labels, count, had, take(self) % 4U);
    if (blk_hint_labels_fit(labels, count, take(self) % 60U) != BLK_OK) return;
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(labels[at].shown <= BLK_HINT_LABEL_CUT);
        TEST_CHECK(labels[at].shown_bytes <= labels[at].text.text_bytes);
        const bool is_whole = labels[at].shown == BLK_HINT_LABEL_WHOLE;
        if (is_whole) TEST_CHECK(labels[at].shown_bytes == labels[at].text.text_bytes);
    }
}

static void try_numbers(source *self) {
    uint32_t before[COUNT_MAX];
    uint32_t after[COUNT_MAX];
    for (uint32_t at = 0; at < COUNT_MAX; at += 1) {
        before[at] = at;
        after[at] = 100U + at;
    }
    blk_server_edit edits[3];
    for (uint32_t at = 0; at < 3; at += 1) {
        edits[at] = (blk_server_edit){.start = take(self) % 14U,
            .removed = take(self) % 6U,
            .numbers = after,
            .count = take(self) % 6U};
    }
    const blk_server_change change = {.size = sizeof(change),
        .count = take(self) % (COUNT_MAX + 1U),
        .numbers = before,
        .edits = edits,
        .edits_count = take(self) % 4U};
    uint32_t numbers[COUNT_MAX * 2U];
    const uint32_t max = take(self) % ((COUNT_MAX * 2U) + 1U);
    uint32_t count = 0;
    if (blk_server_tokens_change(&change, numbers, max, &count) != BLK_OK) return;
    TEST_CHECK(count <= max);
    uint32_t expected = change.count;
    for (uint32_t at = 0; at < change.edits_count; at += 1) {
        expected += edits[at].count - edits[at].removed;
    }
    TEST_CHECK(count == expected);
}

// The difference of two texts
// ----------------------------------------------------------------------

static blk_document *document_open(source *self, const blk_allocator *allocator) {
    static const char *const lines[] = {
        "a\n", "b c\n", "  b c\n", "fooBar(1);\n", "}\n", "\n", "x"};
    uint8_t text[TEXT_MAX];
    uint64_t size = 0;
    const uint32_t count = take(self) % 24U;
    for (uint32_t at = 0; at < count; at += 1) {
        for (const char *letter = lines[take(self) % 7U]; *letter != '\0'; letter += 1) {
            text[size] = (uint8_t)*letter;
            size += 1;
        }
    }
    const blk_document_options options = {.size = sizeof(options),
        .allocator = *allocator,
        .text = text,
        .text_bytes = size,
        .text_bytes_max = TEXT_MAX};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

// Between the changes, both texts have as many lines, and the parts of a change are in its texts.
static void answer_check(const blk_diff *diff, const blk_text *original, const blk_text *modified) {
    blk_diff_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_diff_info_get(diff, &info) == BLK_OK);
    const uint64_t lines = blk_text_end(original).line + 1U;
    const uint64_t lines_new = blk_text_end(modified).line + 1U;
    uint64_t at = 0;
    uint64_t at_new = 0;
    for (uint32_t index = 0; index < info.changes_count; index += 1) {
        blk_diff_change change;
        TEST_CHECK(blk_diff_changes(diff, index, &change, 1) >= 1);
        const blk_diff_lines *both = &change.lines;
        TEST_CHECK(both->original.start >= at && both->modified.start >= at_new);
        TEST_CHECK(both->original.start - at == both->modified.start - at_new);
        TEST_CHECK(both->original.end <= lines && both->modified.end <= lines_new);
        at = both->original.end;
        at_new = both->modified.end;
        TEST_CHECK(at >= both->original.start && at_new >= both->modified.start);
        for (uint32_t part = 0; part < change.parts_count; part += 1) {
            blk_diff_part found;
            TEST_CHECK(blk_diff_parts(diff, change.parts_first + part, &found, 1) >= 1);
            TEST_CHECK(found.original.start <= found.original.end);
            TEST_CHECK(found.modified.start <= found.modified.end);
            TEST_CHECK(found.original.end <= blk_text_end(original).byte);
            TEST_CHECK(found.modified.end <= blk_text_end(modified).byte);
        }
    }
    TEST_CHECK(lines - at == lines_new - at_new);
    for (uint32_t index = 0; index < info.moves_count; index += 1) {
        blk_diff_move move;
        TEST_CHECK(blk_diff_moves(diff, index, &move, 1) >= 1);
        TEST_CHECK(move.lines.original.end <= lines && move.lines.modified.end <= lines_new);
    }
}

static void try_diff(source *self) {
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    blk_document *original = document_open(self, &allocator);
    blk_document *modified = document_open(self, &allocator);
    const blk_diff_options options = {.size = sizeof(options),
        .lines_max = 1U + (take(self) % 32U),
        .text_bytes_max = 1U + (take(self) * 2U),
        .allocator = allocator};
    blk_diff *diff = NULL;
    TEST_CHECK(blk_diff_create(&options, &diff) == BLK_OK);
    const blk_diff_question question = {.size = sizeof(question),
        .flags = take(self) % 8U,
        .original = blk_document_text(original),
        .modified = blk_document_text(modified),
        .steps_max = take(self)};
    if (blk_diff_open(diff, &question) == BLK_OK) {
        const uint32_t work = 1U + take(self);
        while (blk_diff_run(diff, work) == 0) continue;
        answer_check(diff, question.original, question.modified);
    }
    blk_diff_destroy(diff);
    TEST_CHECK(blk_document_destroy(original) == BLK_OK);
    TEST_CHECK(blk_document_destroy(modified) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    source self = {.data = data, .left = size};
    const uint32_t kind = take(&self) % 7U;
    if (kind == 0) try_problems(&self);
    if (kind == 1) try_symbols(&self);
    if (kind == 2) try_references(&self);
    if (kind == 3) try_actions(&self);
    if (kind == 4) try_labels(&self);
    if (kind == 5) try_numbers(&self);
    if (kind == 6) try_diff(&self);
    return 0;
}
