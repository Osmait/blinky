// What accepting writes. `suggestions_test.c` has whole sessions, with several cursors.
#include "features/suggestion_accept.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "features/ghost_text.h"
#include "features/letter_diff.h"
#include "features/suggestions.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (4U << 20U)
#define PARTS_MAX 16U
#define CURSORS 2U

typedef struct accept_case {
    const char *text;
    const char *suggestion;
    uint32_t end; // What is replaced starts at 0.
    uint32_t cursors[CURSORS];
    bk_accept_part part;
    uint32_t count; // Of the edits.
    uint32_t start; // Of the last one.
    const char *written;
    bk_spot cursor_after;
} accept_case;

static bk_pattern_room patterns;

static bool accept_run(const accept_case *one, const bk_reader *reader, bk_accept_edits *accepted) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_letter_diff_limits limits = {.letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = 100};
    bk_letter_diff diff = bk_letter_diff_create(&arena, &limits);
    bk_ghost_part list[PARTS_MAX];
    bk_ghost_parts parts = {.parts = list, .max = PARTS_MAX};
    const bk_byte cursors[CURSORS] = {{one->cursors[0]}, {one->cursors[1]}};
    const bk_suggestion_edit edit = {.start = {0},
        .end = {one->end},
        .text = {
            .text = (const uint8_t *)one->suggestion, .size = (uint32_t)strlen(one->suggestion)}};
    const bk_accept_question question = {.edit = &edit,
        .cursors = cursors,
        .cursors_count = one->cursors[1] == 0 ? 1U : CURSORS,
        .mode = BK_GHOST_SUBWORD_SMART,
        .part = one->part,
        .patterns = &patterns};
    return bk_suggestion_accept(reader, &question, &diff, &parts, accepted);
}

static void what_is_written(void) {
    static const accept_case list[] = {
        {"foo", "foobar", 3, {3, 0}, BK_ACCEPT_ALL, 1, 0, "foobar", {{0}, 6}},
        // The end that was there already does not move the cursor.
        {"f()", "f(x)", 3, {2, 0}, BK_ACCEPT_ALL, 1, 0, "f(x)", {{0}, 3}},
        // Only the blanks, only the word, and what is before the first word.
        {"a", "a bc d", 1, {1, 0}, BK_ACCEPT_WORD, 1, 1, " ", {{0}, 2}},
        {"a ", "a bc d", 2, {2, 0}, BK_ACCEPT_WORD, 1, 2, "bc", {{0}, 4}},
        {"a", "a();b", 1, {1, 0}, BK_ACCEPT_WORD, 1, 1, "();", {{0}, 4}},
        // All that is left is the same as all of it.
        {"a", "ab", 1, {1, 0}, BK_ACCEPT_WORD, 1, 0, "ab", {{0}, 2}},
        {"a", "a\n", 1, {1, 0}, BK_ACCEPT_LINE, 1, 0, "a\n", {{1}, 0}},
        {"a", "ab\ncd", 1, {1, 0}, BK_ACCEPT_LINE, 1, 1, "b\n", {{1}, 0}},
        // The other cursor only needs the text that is between them and what is written.
        {"foo\nfoo", "foobar", 3, {3, 7}, BK_ACCEPT_ALL, 2, 7, "bar", {{1}, 6}},
        {"foo\nfox", "foobar", 3, {3, 7}, BK_ACCEPT_ALL, 2, 7, "bar", {{1}, 6}},
        // In the same line, and after lines that the first one writes.
        {"a a", "a\nb", 1, {1, 3}, BK_ACCEPT_ALL, 2, 3, "\nb", {{2}, 1}},
    };
    for (uint32_t index = 0; index < sizeof(list) / sizeof(list[0]); index += 1) {
        const accept_case *one = &list[index];
        app_memory app = {.allocations = 0};
        bk_document *document = app_document(&app, one->text, 65536);
        const bk_reader reader = bk_document_reader(document);
        bk_suggestion_edit edits[CURSORS];
        bk_spot ends[CURSORS];
        uint32_t order[CURSORS];
        bk_accept_edits accepted = {.edits = edits, .ends = ends, .order = order};
        TEST_CHECK(accept_run(one, &reader, &accepted));
        TEST_CHECK(accepted.count == one->count);
        const bk_suggestion_edit *last = &edits[accepted.count - 1U];
        TEST_CHECK(last->start.at == one->start);
        TEST_CHECK(last->text.size == strlen(one->written));
        TEST_CHECK(memcmp(last->text.text, one->written, last->text.size) == 0);
        TEST_CHECK(bk_spot_is_same(ends[accepted.count - 1U], one->cursor_after));
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// What is not painted is not accepted: a letter would go out, or there is nothing to add.
static void nothing_painted(void) {
    static const accept_case list[] = {
        {"fox", "foobar", 3, {3, 0}, BK_ACCEPT_ALL, 0, 0, "", {{0}, 0}},
        {"foo", "foo", 3, {3, 0}, BK_ACCEPT_WORD, 0, 0, "", {{0}, 0}},
    };
    for (uint32_t index = 0; index < sizeof(list) / sizeof(list[0]); index += 1) {
        app_memory app = {.allocations = 0};
        bk_document *document = app_document(&app, list[index].text, 65536);
        const bk_reader reader = bk_document_reader(document);
        bk_suggestion_edit edits[CURSORS];
        bk_spot ends[CURSORS];
        uint32_t order[CURSORS];
        bk_accept_edits accepted = {.edits = edits, .ends = ends, .order = order};
        TEST_CHECK(!accept_run(&list[index], &reader, &accepted));
        TEST_CHECK(accepted.count == 0);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_written),
        TEST_CASE(nothing_painted),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
