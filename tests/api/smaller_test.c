// The edits of a formatter, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void as_a_formatter(void) {
    static const char before[] = "if(a){\nb( )\n}\n";
    static const char after[] = "if (a) {\n  b()\n}\n";
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = (const uint8_t *)before,
        .text_bytes = strlen(before),
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_smaller_options small = {.size = sizeof(small),
        .letters_max = 1000,
        .allocator = app_allocator(&memory),
        .rounds_max = 100};
    blk_smaller *smaller = NULL;
    TEST_CHECK(blk_smaller_create(&small, &smaller) == BLK_OK);
    const blk_edit whole = {.end = strlen(before),
        .text = (const uint8_t *)after,
        .text_bytes = strlen(after),
        .flags = BLK_EDIT_MOVES_ANCHORS};
    const blk_smaller_question question = {.size = sizeof(question), .edits = &whole, .count = 1};
    blk_smaller_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_OK);
    TEST_CHECK(answer.is_coarse == 0);
    TEST_CHECK(answer.count == 4);
    TEST_CHECK(answer.edits[0].start == 2 && answer.edits[0].end == 2);
    TEST_CHECK(answer.edits[3].start == 9 && answer.edits[3].end == 10);
    TEST_CHECK(answer.edits[3].text_bytes == 0);
    const blk_command command = {
        .size = sizeof(command), .edits = answer.edits, .count = answer.count};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    // Now it is as the formatter wants.
    const blk_edit again = {
        .end = strlen(after), .text = (const uint8_t *)after, .text_bytes = strlen(after)};
    const blk_smaller_question same = {.size = sizeof(same), .edits = &again, .count = 1};
    TEST_CHECK(blk_smaller_run(smaller, document, &same, &answer) == BLK_OK);
    TEST_CHECK(answer.count == 0);
    blk_smaller_destroy(smaller);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// An edit that needs more steps than the ones of the app stays as it came, and with zero there is
// no limit.
static void with_so_many_steps(void) {
    static const struct {
        uint64_t steps_max;
        uint32_t count;
    } cases[] = {{1, 1}, {1000000, 40}, {0, 40}};
    static const char piece_before[] = "a,b;";
    static const char piece_after[] = "a, b;";
    char before[40U * sizeof(piece_before)] = "";
    char after[40U * sizeof(piece_after)] = "";
    for (uint32_t index = 0; index < 40; index += 1) {
        test_text_add(before, sizeof(before), piece_before);
        test_text_add(after, sizeof(after), piece_after);
    }
    app_memory memory = {.allocations = 0};
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&memory),
        .text = (const uint8_t *)before,
        .text_bytes = strlen(before),
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_smaller_options small = {.size = sizeof(small),
        .letters_max = 1000,
        .allocator = app_allocator(&memory),
        .rounds_max = 100};
    blk_smaller *smaller = NULL;
    TEST_CHECK(blk_smaller_create(&small, &smaller) == BLK_OK);
    const blk_edit whole = {
        .end = strlen(before), .text = (const uint8_t *)after, .text_bytes = strlen(after)};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const blk_smaller_question question = {.size = sizeof(question),
            .edits = &whole,
            .count = 1,
            .steps_max = cases[index].steps_max};
        blk_smaller_answer answer = {.size = sizeof(answer)};
        TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_OK);
        TEST_CHECK(answer.count == cases[index].count);
        TEST_CHECK((answer.is_coarse != 0) == (answer.count == 1));
    }
    blk_smaller_destroy(smaller);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// The letters of the document itself are refused as the document does, whatever the limits are. A
// copy of them is a text as any other (#608).
static void the_text_of_the_same_document(void) {
    static const uint8_t copy[] = {'a', 'b', 'c'};
    static const uint32_t letters_max[] = {0, 1};
    for (uint32_t index = 0; index < 8U; index += 1) {
        const bool is_own = index % 2U == 0;
        const bool is_second = index / 4U != 0;
        app_memory memory = {.allocations = 0};
        const blk_document_options options = {.size = sizeof(options),
            .allocator = app_allocator(&memory),
            .text = copy,
            .text_bytes = 3,
            .text_bytes_max = 4096};
        blk_document *document = NULL;
        TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
        const blk_smaller_options small = {.size = sizeof(small),
            .letters_max = letters_max[index / 2U % 2U],
            .allocator = app_allocator(&memory),
            .rounds_max = 10};
        blk_smaller *smaller = NULL;
        TEST_CHECK(blk_smaller_create(&small, &smaller) == BLK_OK);
        const uint8_t *own = NULL;
        uint64_t own_bytes = 0;
        TEST_CHECK(blk_text_chunk(blk_document_text(document), 0, &own, &own_bytes) == BLK_OK);
        TEST_CHECK(own_bytes == 3);
        // They come in any order, and one of them is right.
        const blk_edit last = {
            .start = 3, .end = 3, .text = is_own ? own : copy, .text_bytes = own_bytes};
        const blk_edit first = {.start = 0, .end = 1, .text = copy, .text_bytes = 2};
        const blk_edit edits[] = {is_second ? first : last, is_second ? last : first};
        const blk_smaller_question question = {
            .size = sizeof(question), .edits = edits, .count = 2};
        blk_smaller_answer answer = {.size = sizeof(answer)};
        TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) ==
                   (is_own ? BLK_INVALID : BLK_OK));
        const blk_command direct = {.size = sizeof(direct), .edits = &last, .count = 1};
        const blk_command command = {
            .size = sizeof(command), .edits = answer.edits, .count = answer.count};
        TEST_CHECK(blk_document_edit(document, is_own ? &direct : &command, NULL) ==
                   (is_own ? BLK_INVALID : BLK_OK));
        blk_smaller_destroy(smaller);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
        TEST_CHECK(memory.alive == 0);
    }
}

static void bad_questions(void) {
    app_memory memory = {.allocations = 0};
    blk_smaller *smaller = NULL;
    blk_smaller_options options = {.size = sizeof(options), .letters_max = 10, .rounds_max = 10};
    TEST_CHECK(blk_smaller_create(&options, &smaller) == BLK_INVALID);
    options.allocator = app_allocator(&memory);
    options.reserved = 1;
    TEST_CHECK(blk_smaller_create(&options, &smaller) == BLK_UNSUPPORTED);
    options.reserved = 0;
    options.rounds_max = UINT32_MAX;
    TEST_CHECK(blk_smaller_create(&options, &smaller) == BLK_LIMIT_REACHED);
    options.rounds_max = 10;
    TEST_CHECK(blk_smaller_create(&options, &smaller) == BLK_OK);
    const blk_document_options empty = {
        .size = sizeof(empty), .allocator = app_allocator(&memory), .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&empty, &document) == BLK_OK);
    blk_smaller_question question = {.size = sizeof(question), .flags = 8};
    blk_smaller_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_UNSUPPORTED);
    question.flags = BLK_SMALLER_PRETTY;
    question.count = 1;
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_INVALID);
    const blk_edit odd = {.flags = 64};
    question.edits = &odd;
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_UNSUPPORTED);
    const blk_edit odder = {.reserved = 1};
    question.edits = &odder;
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_UNSUPPORTED);
    const blk_edit endless = {.text = (const uint8_t *)"a", .text_bytes = UINT64_C(1) << 32U};
    question.edits = &endless;
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_INVALID);
    question.count = 0;
    question.reserved = 1;
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_UNSUPPORTED);
    question.reserved = 0;
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_OK);
    TEST_CHECK(answer.count == 0);
    blk_smaller_destroy(smaller);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// Whoever writes some edits, the document gets the same text and the cursor is in the same place: a
// `\r` at the end of one, where a line of a document with `\r\n` ends, is taken once.
#define WAYS 4U
#define WAY_TEXT_MAX 64U

typedef struct way_end {
    char text[WAY_TEXT_MAX];
    uint64_t bytes;
    uint64_t cursor;
} way_end;

static void way_smaller(const blk_allocator *allocator, const blk_document *document,
    blk_editor *editor, const blk_edit *edits, bool is_coarse) {
    const blk_smaller_options small = {
        .size = sizeof(small), .text_bytes_max = is_coarse ? 1 : 0, .allocator = *allocator};
    blk_smaller *smaller = NULL;
    TEST_CHECK(blk_smaller_create(&small, &smaller) == BLK_OK);
    const blk_smaller_question question = {.size = sizeof(question), .edits = edits, .count = 2};
    blk_smaller_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_smaller_run(smaller, document, &question, &answer) == BLK_OK);
    TEST_CHECK(!is_coarse || answer.is_coarse == 1);
    TEST_CHECK(blk_editor_edit(editor, answer.edits, answer.count, NULL) == BLK_OK);
    blk_smaller_destroy(smaller);
}

static void way_suggestion(
    const blk_allocator *allocator, blk_editor *editor, const blk_edit *edits) {
    const blk_suggestions_options options = {
        .size = sizeof(options), .allocator = *allocator, .editor = editor};
    blk_suggestions *suggestions = NULL;
    TEST_CHECK(blk_suggestions_create(&options, &suggestions) == BLK_OK);
    const blk_suggestion one = {.start = edits[1].start,
        .end = edits[1].end,
        .text = {.text = edits[1].text, .text_bytes = edits[1].text_bytes}};
    TEST_CHECK(blk_suggestions_set(suggestions, &one, 1, 0) == BLK_OK);
    TEST_CHECK(blk_suggestions_accept(suggestions, BLK_SUGGESTIONS_ALL, edits, 1, NULL) == BLK_OK);
    blk_suggestions_destroy(suggestions);
}

static way_end way_run(uint32_t way, const char *first) {
    app_memory memory = {.allocations = 0};
    const blk_allocator allocator = app_allocator(&memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)"\nfoo",
        .text_bytes = 4,
        .text_bytes_max = 4096};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    TEST_CHECK(blk_document_newline_set(document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
    const blk_editor_options one = {
        .size = sizeof(one), .allocator = allocator, .document = document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&one, &editor) == BLK_OK);
    const blk_selection caret = {.anchor = 4, .cursor = 4};
    TEST_CHECK(blk_editor_select(editor, &caret, 1, NULL) == BLK_OK);
    const blk_edit edits[] = {{.text = (const uint8_t *)first, .text_bytes = strlen(first)},
        {.start = 1, .end = 4, .text = (const uint8_t *)"foobar", .text_bytes = 6}};
    if (way == 0) TEST_CHECK(blk_editor_edit(editor, edits, 2, NULL) == BLK_OK);
    if (way == 1 || way == 2) way_smaller(&allocator, document, editor, edits, way == 2);
    if (way == 3) way_suggestion(&allocator, editor, edits);
    way_end end = {.bytes = 0};
    TEST_CHECK(blk_text_read(blk_document_text(document), 0, (uint8_t *)end.text, WAY_TEXT_MAX,
                   &end.bytes) == BLK_OK);
    blk_selection last = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(editor, &last, 1) == 1);
    end.cursor = last.cursor;
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
    return end;
}

static void a_return_is_taken_once(void) {
    static const struct {
        const char *first;
        const char *after;
    } cases[] = {{"use x\r", "use x\nfoobar"}, {"use x\r\r", "use x\n\nfoobar"},
        {"use x\r\r\r", "use x\n\n\nfoobar"}, {"\r\r", "\n\nfoobar"},
        {"use x\r\n", "use x\n\nfoobar"}, {"\ruse x", "\nuse x\nfoobar"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const uint64_t bytes = strlen(cases[index].after);
        for (uint32_t way = 0; way < WAYS; way += 1) {
            const way_end end = way_run(way, cases[index].first);
            TEST_CHECK(end.bytes == bytes);
            TEST_CHECK(memcmp(end.text, cases[index].after, bytes) == 0);
            TEST_CHECK(end.cursor == bytes);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(as_a_formatter),
        TEST_CASE(with_so_many_steps),
        TEST_CASE(the_text_of_the_same_document),
        TEST_CASE(bad_questions),
        TEST_CASE(a_return_is_taken_once),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
