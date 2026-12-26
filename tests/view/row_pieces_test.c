#include "view/row_pieces.h"

#include "base/arena.h"
#include "base/utf8.h"
#include "json.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 16384U
#define NODES_MAX 2048U
#define TEXT_MAX 4096U
#define LIST_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_pieces[65536];
static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

static bk_row_pieces pieces_open(uint32_t items, uint32_t looks, uint32_t marks) {
    bk_arena arena = bk_arena_open(memory_of_pieces, sizeof(memory_of_pieces));
    const bk_row_pieces_limits limits = {
        .items_max = items, .looks_max = looks, .marks_max = marks};
    return bk_row_pieces_create(&arena, &limits);
}

static int64_t number(const json *record, uint32_t list, uint32_t index) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, index), &value));
    return value;
}

static uint32_t text_bytes; // Of the row. One of them has a zero in it.

// From a unit of UTF-16 to a byte.
static uint32_t byte_of(const char *text, int64_t units) {
    const uint32_t bytes = text_bytes;
    uint32_t at = 0;
    int64_t left = units;
    while (left > 0) {
        TEST_CHECK(at < bytes);
        const uint32_t letter = bk_utf8_letter_bytes((const uint8_t *)&text[at], bytes - at);
        left -= letter == 4 ? 2 : 1;
        at += letter;
    }
    TEST_CHECK(left == 0);
    return at;
}

static bool flag_of(const json *record, const char *key) {
    return nodes[json_member(record, 0, key)].kind == JSON_TRUE;
}

// The kinds of `InlineDecorationType`.
static bk_row_mark_kind kind_of(int64_t kind) {
    if (kind == 1) return BK_ROW_MARK_BEFORE;
    if (kind == 2) return BK_ROW_MARK_AFTER;
    return kind == 4 ? BK_ROW_MARK_WIDTH : BK_ROW_MARK_TEXT;
}

static void piece_check(
    const bk_row_pieces *pieces, const bk_row_piece *piece, const json *record, uint32_t expected) {
    const int64_t token = number(record, expected, 1);
    if (token == -2) {
        TEST_CHECK((piece->flags & BK_PIECE_CONTROL) != 0);
    } else if (token == -1) {
        TEST_CHECK(piece->token == BK_PIECE_NO_TOKEN);
    } else {
        TEST_CHECK((piece->flags & (BK_PIECE_CONTROL | BK_PIECE_BLANKS)) == 0);
        TEST_CHECK(piece->token == (uint32_t)token);
    }
    const uint32_t looks = json_item(record, expected, 2);
    uint32_t count = 0;
    for (; json_item(record, looks, count) != JSON_NONE; count += 1) {
        bool is_there = false;
        for (uint32_t index = 0; index < piece->looks_count; index += 1) {
            is_there = is_there || pieces->looks[piece->looks + index] ==
                                       (uint32_t)number(record, looks, count);
        }
        TEST_CHECK(is_there);
    }
    TEST_CHECK(count == piece->looks_count);
}

static void record_check(bk_row_pieces *pieces, const json *record) {
    static char text[TEXT_MAX];
    memset(text, 0, sizeof(text));
    text_bytes = json_text(record, json_member(record, 0, "text"), text, sizeof(text));
    TEST_CHECK(text_bytes < TEXT_MAX);
    uint32_t tokens[LIST_MAX] = {0};
    bk_row_range selected[LIST_MAX] = {{.start = 0}};
    int64_t blanks = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, "blanks"), &blanks));
    bk_row_text row = {.text = (const uint8_t *)text,
        .bytes = text_bytes,
        .tokens = tokens,
        .selected = selected,
        .blanks = (bk_blanks)blanks,
        .is_control_shown = flag_of(record, "control"),
        .has_more = flag_of(record, "more")};
    uint32_t list = json_member(record, 0, "tokens");
    for (; json_item(record, list, row.tokens_count) != JSON_NONE; row.tokens_count += 1) {
        TEST_CHECK(row.tokens_count < LIST_MAX);
        tokens[row.tokens_count] = byte_of(text, number(record, list, row.tokens_count));
    }
    list = json_member(record, 0, "selected");
    for (; json_item(record, list, row.selected_count) != JSON_NONE; row.selected_count += 1) {
        TEST_CHECK(row.selected_count < LIST_MAX);
        const uint32_t item = json_item(record, list, row.selected_count);
        selected[row.selected_count] = (bk_row_range){
            .start = byte_of(text, number(record, item, 0)),
            .end = byte_of(text, number(record, item, 1))};
    }
    list = json_member(record, 0, "marks");
    for (uint32_t index = 0; json_item(record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, list, index);
        const bk_row_mark mark = {.range = {.start = byte_of(text, number(record, item, 0)),
                                      .end = byte_of(text, number(record, item, 1))},
            .look = (uint32_t)number(record, item, 2),
            .kind = kind_of(number(record, item, 3))};
        bk_row_pieces_mark(pieces, &mark);
    }
    const uint32_t first = pieces->items_count;
    const uint32_t count = bk_row_pieces_add(pieces, &row);
    list = json_member(record, 0, "pieces");
    uint32_t start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_row_piece *piece = &pieces->items[first + index];
        const uint32_t item = json_item(record, list, index);
        TEST_CHECK(item != JSON_NONE);
        TEST_CHECK(piece->range.start == start);
        TEST_CHECK(piece->range.end == byte_of(text, number(record, item, 0)));
        piece_check(pieces, piece, record, item);
        start = piece->range.end;
    }
    TEST_CHECK(start == row.bytes);
    TEST_CHECK(json_item(record, list, count) == JSON_NONE);
}

static void the_rows_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/rows.jsonl", "r");
    TEST_CHECK(file != NULL);
    bk_row_pieces pieces = pieces_open(512, 1024, 16);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        // Some rows together, as in a screen.
        if (count % 4U == 0) bk_row_pieces_clear(&pieces);
        record_check(&pieces, &record);
        TEST_CHECK(pieces.left_out == 0);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 4109);
}

static bk_row_mark mark_text(uint32_t start, uint32_t end, uint32_t look, int32_t order) {
    return (bk_row_mark){.range = {.start = start, .end = end},
        .look = look,
        .order = order,
        .kind = BK_ROW_MARK_TEXT};
}

static void looks_go_by_their_order(void) {
    bk_row_pieces pieces = pieces_open(8, 8, 4);
    static const uint32_t tokens[] = {6};
    const bk_row_text row = {
        .text = (const uint8_t *)"abcdef", .bytes = 6, .tokens = tokens, .tokens_count = 1};
    const bk_row_mark marks[] = {mark_text(0, 6, 10, 5), mark_text(1, 4, 11, -5),
        mark_text(2, 3, 12, 0), mark_text(2, 6, 13, 0)};
    for (uint32_t index = 0; index < 4; index += 1) bk_row_pieces_mark(&pieces, &marks[index]);
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 5);
    TEST_CHECK(pieces.items[2].looks_count == 4);
    static const uint32_t expected[] = {11, 12, 13, 10};
    for (uint32_t index = 0; index < 4; index += 1) {
        TEST_CHECK(pieces.looks[pieces.items[2].looks + index] == expected[index]);
    }
    // Seven looks in the first three pieces, so of the five of the others only one has room.
    TEST_CHECK(pieces.items[3].looks_count == 1);
    TEST_CHECK(pieces.left_out == 4);
    TEST_CHECK(pieces.items[4].looks_count == 0);
}

// A mark over two pieces is written once, also in the next frame (#35).
static void what_is_copied_takes_as_much(void) {
    static bk_row_pieces frames[2];
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_other[4096];
    frames[0] = pieces_open(8, 2, 2);
    bk_arena arena = bk_arena_open(memory_of_other, sizeof(memory_of_other));
    const bk_row_pieces_limits limits = {.items_max = 8, .looks_max = 2, .marks_max = 2};
    frames[1] = bk_row_pieces_create(&arena, &limits);
    static const uint32_t tokens[] = {2, 4, 6};
    const bk_row_text row = {
        .text = (const uint8_t *)"abcdef", .bytes = 6, .tokens = tokens, .tokens_count = 3};
    const bk_row_mark marks[] = {mark_text(1, 5, 10, 0), mark_text(5, 6, 11, 0)};
    for (uint32_t index = 0; index < 2; index += 1) bk_row_pieces_mark(&frames[0], &marks[index]);
    const uint32_t count = bk_row_pieces_add(&frames[0], &row);
    TEST_CHECK(count == 5);
    const uint32_t looks = frames[0].looks_count;
    TEST_CHECK(looks == 2 && frames[0].left_out == 0);
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        const bk_row_pieces *from = &frames[turn % 2U];
        bk_row_pieces *to = &frames[1U - (turn % 2U)];
        bk_row_pieces_clear(to);
        TEST_CHECK(bk_row_pieces_has_room(to, from, 0, count));
        bk_row_pieces_copy(to, from, 0, count);
        TEST_CHECK(to->looks_count == looks);
        TEST_CHECK(bk_row_pieces_are_same(to, from, 0, count));
        TEST_CHECK(to->looks[to->items[1].looks] == 10);
        TEST_CHECK(to->looks[to->items[4].looks] == 11);
    }
}

static void what_does_not_fit_loses_no_letters(void) {
    bk_row_pieces pieces = pieces_open(3, 8, 2);
    static const uint32_t tokens[] = {1, 2, 3, 4, 5, 6};
    const bk_row_text row = {
        .text = (const uint8_t *)"abcdef", .bytes = 6, .tokens = tokens, .tokens_count = 6};
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 3);
    TEST_CHECK(pieces.items[2].range.end == 6);
    TEST_CHECK(pieces.left_out == 3);
    // Not even one for this row, and the row before it does not take its letters.
    static const uint32_t longer_tokens[] = {8};
    const bk_row_text longer = {.text = (const uint8_t *)"abcdefgh",
        .bytes = 8,
        .tokens = longer_tokens,
        .tokens_count = 1};
    TEST_CHECK(bk_row_pieces_add(&pieces, &longer) == 0);
    TEST_CHECK(pieces.items[2].range.end == 6);
    bk_row_pieces_clear(&pieces);
    TEST_CHECK(pieces.left_out == 0);
    const bk_row_mark mark = mark_text(0, 6, 1, 0);
    for (uint32_t index = 0; index < 3; index += 1) bk_row_pieces_mark(&pieces, &mark);
    TEST_CHECK(pieces.left_out == 1);
    const bk_row_mark empty = mark_text(3, 3, 1, 0);
    bk_row_pieces_mark(&pieces, &empty);
    TEST_CHECK(pieces.left_out == 1);
}

// Whatever the room is, what has no letters does not get the ones that are left.
static void what_has_no_letters_gets_none(void) {
    static const uint32_t tokens[] = {2, 4, 6, 8};
    static const bk_row_mark_kind kinds[] = {
        BK_ROW_MARK_BEFORE, BK_ROW_MARK_AFTER, BK_ROW_MARK_WIDTH};
    const uint32_t without = BK_PIECE_BEFORE | BK_PIECE_AFTER | BK_PIECE_WIDTH;
    test_random random = {.state = 451};
    uint32_t cut = 0;
    for (uint32_t turn = 0; turn < 2000; turn += 1) {
        bk_row_pieces pieces = pieces_open(1U + (turn % 24U), 32, 16);
        const bk_row_text row = {.text = (const uint8_t *)"ab\x01 efgh",
            .bytes = 8,
            .tokens = tokens,
            .tokens_count = 4,
            .is_control_shown = true,
            .join_before = test_random_next(&random) % 9U};
        for (uint32_t index = 0; index < 10; index += 1) {
            const uint32_t at = test_random_next(&random) % 9U;
            const uint32_t kind = test_random_next(&random) % 4U;
            const uint32_t end = at + 1U + (test_random_next(&random) % 3U);
            const bk_row_mark mark = kind == 3 ? mark_text(at, end < 8U ? end : 8U, index, 0)
                                               : (bk_row_mark){.range = {.start = at, .end = at},
                                                     .look = index,
                                                     .kind = kinds[kind]};
            if (mark.range.start < mark.range.end || kind < 3) bk_row_pieces_mark(&pieces, &mark);
        }
        const uint32_t count = bk_row_pieces_add(&pieces, &row);
        uint32_t at = 0;
        for (uint32_t index = 0; index < count; index += 1) {
            const bk_row_piece *piece = &pieces.items[index];
            const bool has_letters = piece->range.start < piece->range.end;
            TEST_CHECK(piece->range.start == at);
            TEST_CHECK(has_letters == ((piece->flags & without) == 0));
            at = piece->range.end;
        }
        TEST_CHECK(at == row.bytes);
        cut += pieces.items_left_out > 0 ? 1U : 0U;
    }
    TEST_CHECK(cut > 500 && cut < 1900);
}

static uint32_t letter_write(uint32_t point, uint8_t letter[4]) {
    TEST_CHECK(point < 0x10000U);
    if (point < 0x80U) {
        letter[0] = (uint8_t)point;
        return 1;
    }
    const uint8_t last = (uint8_t)(0x80U | (point & 0x3FU));
    if (point < 0x800U) {
        letter[0] = (uint8_t)(0xC0U | (point >> 6U));
        letter[1] = last;
        return 2;
    }
    letter[0] = (uint8_t)(0xE0U | (point >> 12U));
    letter[1] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
    letter[2] = last;
    return 3;
}

// The ones that turn the text around can make a code look like another.
static void letters_that_hide_code_are_shown(void) {
    static const uint32_t points[] = {0x061C, 0x200E, 0x200F, 0x202A, 0x202E, 0x2066, 0x2069, 0x01,
        0x1F, 0x7F, // Shown.
        0x061B, 0x200D, 0x2010, 0x2029, 0x202F, 0x2065, 0x206A, '\t', '~'};
    bk_row_pieces pieces = pieces_open(4, 4, 4);
    for (uint32_t index = 0; index < sizeof(points) / sizeof(points[0]); index += 1) {
        uint8_t letter[4] = {0};
        const uint32_t tokens[] = {letter_write(points[index], letter)};
        const bk_row_text row = {.text = letter,
            .bytes = tokens[0],
            .tokens = tokens,
            .tokens_count = 1,
            .is_control_shown = true};
        bk_row_pieces_clear(&pieces);
        TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 1);
        TEST_CHECK(pieces.items[0].flags == (index < 10U ? BK_PIECE_CONTROL : 0U));
    }
}

// With nothing to show, the letters of a colour go together. A blank that is not selected neither.
static void letters_that_look_as_the_others(void) {
    bk_row_pieces pieces = pieces_open(8, 8, 4);
    static const uint8_t text[] = "a \x01\tb \xE5\xAD\x97 cdefghijklmnopqr\x7Fst";
    const uint32_t bytes = sizeof(text) - 1U;
    const uint32_t tokens[] = {3, bytes};
    bk_row_text row = {.text = text, .bytes = bytes, .tokens = tokens, .tokens_count = 2};
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 2);
    TEST_CHECK(pieces.items[0].range.end == 3);
    TEST_CHECK(pieces.items[1].range.end == bytes);
    bk_row_pieces_clear(&pieces);
    row.blanks = BK_BLANKS_SELECTED;
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 2);
    // Only the last space of the three.
    static const bk_row_range selected[] = {{.start = 6, .end = 11}};
    row.selected = selected;
    row.selected_count = 1;
    bk_row_pieces_clear(&pieces);
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 4);
    TEST_CHECK(pieces.items[2].range.start == 9);
    TEST_CHECK(pieces.items[2].flags == BK_PIECE_BLANKS);
    // A colour that ends inside a letter does not cut it, and the next one starts after it.
    const uint32_t inside[] = {8, bytes};
    row = (bk_row_text){.text = text, .bytes = bytes, .tokens = inside, .tokens_count = 2};
    bk_row_pieces_clear(&pieces);
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 2);
    TEST_CHECK(pieces.items[0].range.end == 9);
    TEST_CHECK(pieces.items[1].token == 1);
}

// What a language server says may end inside of a letter. The letter has the token of its start,
// and the next one goes on after it.
static void a_token_that_ends_inside_of_a_letter(void) {
    bk_row_pieces pieces = pieces_open(8, 8, 8);
    static const uint32_t ends[] = {2, 4, 5};
    const bk_row_text row = {.text = (const uint8_t *)"\xe4\xbd\xa0"
                                                      "ab",
        .bytes = 5,
        .tokens = ends,
        .tokens_count = 3};
    TEST_CHECK(bk_row_pieces_add(&pieces, &row) == 3);
    static const uint32_t piece_ends[] = {3, 4, 5};
    for (uint32_t index = 0; index < 3; index += 1) {
        TEST_CHECK(pieces.items[index].range.end == piece_ends[index]);
        TEST_CHECK(pieces.items[index].token == index);
    }
}

// Without room for all, the ones before the screen are joined first. What has a width of its own
// stays, or the letters on the screen would be at another place.
static void what_is_before_the_screen_is_joined(void) {
    static const uint8_t text[] = "abcdefgh\x01jklmnop";
    enum { BYTES = sizeof(text) - 1U };
    uint32_t tokens[BYTES];
    for (uint32_t index = 0; index < BYTES; index += 1) tokens[index] = index + 1U;
    const bk_row_text row = {.text = text,
        .bytes = BYTES,
        .tokens = tokens,
        .tokens_count = BYTES,
        .is_control_shown = true,
        .join_before = 12};
    static const bk_row_mark marks[] = {
        {.range = {.start = 1, .end = 3}, .look = 7, .kind = BK_ROW_MARK_TEXT},
        {.range = {.start = 4, .end = 4}, .look = 8, .kind = BK_ROW_MARK_WIDTH},
        {.range = {.start = 11, .end = 14}, .look = 9, .kind = BK_ROW_MARK_TEXT}};
    for (uint32_t items = 16; items <= 17; items += 1) {
        bk_row_pieces pieces = pieces_open(items, 8, 8);
        for (uint32_t index = 0; index < 3; index += 1) bk_row_pieces_mark(&pieces, &marks[index]);
        const uint32_t count = bk_row_pieces_add(&pieces, &row);
        if (items == 17) {
            // There is room for all of them: 16 letters and what has only a width.
            TEST_CHECK(count == 17);
            TEST_CHECK(pieces.left_out == 0);
            TEST_CHECK(pieces.items[0].token == 0);
            continue;
        }
        // To `d`, the width, to `h`, the control one, to `l`, and the four after them.
        static const uint32_t ends[] = {4, 4, 8, 9, 12, 13, 14, 15, 16};
        TEST_CHECK(count == sizeof(ends) / sizeof(ends[0]));
        TEST_CHECK(pieces.items_left_out == 17U - count);
        TEST_CHECK(pieces.left_out == pieces.items_left_out);
        for (uint32_t index = 0; index < count; index += 1) {
            const bk_row_piece *piece = &pieces.items[index];
            TEST_CHECK(piece->range.end == ends[index]);
            TEST_CHECK(index == 0 || piece->range.start == ends[index - 1U]);
            const bool is_plain = index == 0 || index == 2 || index == 4;
            if (index != 1) {
                TEST_CHECK(piece->token == (is_plain ? BK_PIECE_NO_TOKEN : ends[index] - 1U));
            }
            const bool has_look = index == 1 || index == 5 || index == 6;
            TEST_CHECK(piece->looks_count == (has_look ? 1U : 0U));
        }
        TEST_CHECK(pieces.items[1].flags == BK_PIECE_WIDTH);
        TEST_CHECK(pieces.looks[pieces.items[1].looks] == 8);
        TEST_CHECK(pieces.items[3].flags == BK_PIECE_CONTROL);
        TEST_CHECK(pieces.looks[pieces.items[5].looks] == 9);
        TEST_CHECK(pieces.looks_count == 2);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_rows_of_monaco),
        TEST_CASE(looks_go_by_their_order),
        TEST_CASE(what_does_not_fit_loses_no_letters),
        TEST_CASE(what_has_no_letters_gets_none),
        TEST_CASE(letters_that_hide_code_are_shown),
        TEST_CASE(letters_that_look_as_the_others),
        TEST_CASE(what_is_copied_takes_as_much),
        TEST_CASE(a_token_that_ends_inside_of_a_letter),
        TEST_CASE(what_is_before_the_screen_is_joined),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
