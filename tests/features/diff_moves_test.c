#include "features/diff_moves.h"

#include "base/arena.h"
#include "features/diff.h"
#include "features/diff_align.h"
#include "features/diff_check.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ALPHA "const alpha = first(one);\nconst beta = second(two);\nreturn alpha + beta;\n"
#define OTHER "while (it.goes()) {\n    it.does(something);\n}\n"
#define REST "x1\nx2\nx3\nx4\nx5\n"
#define MORE "y1\ny2\ny3\ny4\ny5\n"

static void moves_of(
    const char *original, const char *modified, const bk_diff_limits *limits, const char *written) {
    const bk_diff_limits usual = bk_diff_usual_limits(1000, 10000);
    diff_room room = diff_room_open(limits != NULL ? limits : &usual);
    diff_texts texts = diff_texts_open(original, modified);
    texts.pair.options.has_moves = true;
    for (uint32_t work = 1; work < 2000U; work = (work * 7U) + 1U) {
        const bk_diff_result result = diff_run(&room, &texts.pair, work);
        DIFF_CHECK(&result, written);
        TEST_CHECK(result.lacks_moves == (limits != NULL));
    }
    diff_texts_close(&texts);
    diff_room_close(&room);
}

static void a_function_goes_down(void) {
    moves_of(ALPHA REST, REST ALPHA, NULL, "0-3:0-0{0-73:0-0} 8-8:5-8{88-88:15-88} =0-3:5-8{}");
}

static void one_that_changed_on_the_way(void) {
    moves_of("const alpha = first(one);\nconst beta = second(two);\nreturn alpha + beta;\n" REST,
        REST "const alpha = first(one);\nconst beta = second(six);\nreturn alpha + beta;\n", NULL,
        "0-3:0-0{0-73:0-0} 8-8:5-8{88-88:15-88} =0-3:5-8{1-2:6-7{46-49:61-64}}");
}

static void less_than_three_lines_do_not_move(void) {
    moves_of("const alpha = first(one);\nconst beta = second(two);\n" REST,
        REST "const alpha = first(one);\nconst beta = second(two);\n", NULL,
        "0-2:0-0{0-52:0-0} 7-7:5-7{67-67:15-67}");
}

static void few_letters_do_not_move(void) {
    moves_of(
        "a\nb\nc\nd\n" REST, REST "a\nb\nc\nd\n", NULL, "0-4:0-0{0-8:0-0} 9-9:5-9{23-23:15-23}");
    // The line breaks count too, but for the last one: 14 letters are few, and 15 are not.
    moves_of("abcd\nefgh\nijkl\n" REST, REST "abcd\nefgh\nijkl\n", NULL,
        "0-3:0-0{0-15:0-0} 8-8:5-8{30-30:15-30}");
    moves_of("abcd\nefgh\nijklm\n" REST, REST "abcd\nefgh\nijklm\n", NULL,
        "0-3:0-0{0-16:0-0} 8-8:5-8{31-31:15-31} =0-3:5-8{}");
}

// It grows over a line that has more than three fifths of its letters in both texts. Monaco does
// not look at the last letter of a line, and counts it as if it were equal: eight and that one are
// few.
static void a_line_that_is_similar_goes_with_the_move(void) {
    moves_of("abcdefghIJKLMNO\n" ALPHA REST, REST OTHER "abcdefgh1234567\n" ALPHA, NULL,
        "0-4:0-0{0-89:0-0} 9-9:5-12{104-104:15-150} =1-4:9-12{}");
    moves_of("abcdefghiJKLMNO\n" ALPHA REST, REST OTHER "abcdefghi123456\n" ALPHA, NULL,
        "0-4:0-0{0-89:0-0} 9-9:5-12{104-104:15-150} =0-4:8-12{0-1:8-9{0-15:61-76}}");
}

// "move detection does not throw when a move starts in the first line of only one side", of the
// tests of Monaco.
static void a_move_from_the_first_line_of_one_side(void) {
    const bk_diff_limits limits = bk_diff_usual_limits(100, 1000);
    diff_room room = diff_room_open(&limits);
    diff_texts texts = diff_texts_open(
        "\t\t\t\t// ignore\n\t\t\t}\n\t}\n\t\tthis._recommendations = [];\n"
        "\t\tthis._ignoredRecommendations = [];\n\t\t\t\t\t}",
        "\t\tthis._recommendations = [];\n\t\tthis._ignoredRecommendations = [];\n\n"
        "\t\t\t\t// ignore\n\t\t\t}\n\t\t}");
    texts.pair.options.has_moves = true;
    const bk_diff_result result = diff_run(&room, &texts.pair, UINT32_MAX);
    TEST_CHECK(result.changes_count > 0);
    TEST_CHECK(result.moves_count == 0);
    diff_texts_close(&texts);
    diff_room_close(&room);
}

static void two_moves_where_only_one_fits(void) {
    moves_of(ALPHA REST OTHER MORE, REST ALPHA MORE OTHER, NULL,
        "0-3:0-0{0-73:0-0} 8-11:5-8{88-129:15-64 132-133:67-87} 16-16:13-16{149-149:103-149} "
        "=0-3:5-8{} =8-11:13-16{}");
    bk_diff_limits limits = bk_diff_usual_limits(1000, 10000);
    limits.moves_max = 1;
    moves_of(ALPHA REST OTHER MORE, REST ALPHA MORE OTHER, &limits,
        "0-3:0-0{0-73:0-0} 8-11:5-8{88-129:15-64 132-133:67-87} 16-16:13-16{149-149:103-149} "
        "=0-3:5-8{}");
}

// A text of as many bytes as there may be, without a line break at its end, counts one letter more
// than what 32 bits have. Its letters are only read later.
static void the_largest_text_has_all_its_letters(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 20U];
    static bk_diff_line lines[3] = {{.units = UINT32_MAX - 2U}};
    const bk_diff_text texts[BK_DIFF_SIDES] = {
        {.lines = lines, .count = 3}, {.lines = lines, .count = 3}};
    const bk_diff_change change = {.lines = {{{.start = 0, .end = 3}, {.start = 3, .end = 3}}}};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_diff_moves moves = bk_diff_moves_create(&arena, 4, 4, 4, 4);
    const uint64_t size = bk_diff_moves_bytes(4, 4, 4);
    const bk_diff_desk desk = {
        .memory = bk_arena_take(&arena, size, BK_ARENA_ALIGNMENT_BYTES_MAX), .size_bytes = size};
    bk_diff_moves_open(&moves, desk, texts, &change, 1);
    TEST_CHECK(moves.totals[0] == (uint64_t)UINT32_MAX + 1U);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_function_goes_down),
        TEST_CASE(one_that_changed_on_the_way),
        TEST_CASE(less_than_three_lines_do_not_move),
        TEST_CASE(few_letters_do_not_move),
        TEST_CASE(a_line_that_is_similar_goes_with_the_move),
        TEST_CASE(a_move_from_the_first_line_of_one_side),
        TEST_CASE(two_moves_where_only_one_fits),
        TEST_CASE(the_largest_text_has_all_its_letters),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
