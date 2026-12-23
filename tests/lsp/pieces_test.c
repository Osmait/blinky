#include "lsp/pieces.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define LETTERS_MAX 4096U
#define PIECES_MAX 64U

// Each letter of the text of now says where it was, or that it is new.
#define NEW UINT32_MAX

static uint32_t now[LETTERS_MAX];
static uint32_t moved[LETTERS_MAX];

static uint32_t change(uint32_t count, uint32_t start, uint32_t end_old, uint32_t end_new) {
    TEST_CHECK(count - end_old + end_new <= LETTERS_MAX);
    (void)memcpy(moved, &now[end_old], (count - end_old) * sizeof(now[0]));
    for (uint32_t at = start; at < end_new; at += 1) now[at] = NEW;
    (void)memcpy(&now[end_new], moved, (count - end_old) * sizeof(now[0]));
    return count - end_old + end_new;
}

// Outside of the pieces every letter is where they say, and they are in order and apart.
static void check(const bk_lsp_pieces *pieces, uint32_t count_old, uint32_t count) {
    uint32_t at = 0;
    uint32_t old = 0;
    for (uint32_t index = 0; index <= pieces->count; index += 1) {
        const bk_lsp_piece end = {.start_old = count_old, .start_new = count};
        const bk_lsp_piece *piece = index < pieces->count ? &pieces->list[index] : &end;
        TEST_CHECK(index == 0 || index == pieces->count || piece->start_new > at);
        TEST_CHECK(piece->start_new - at == piece->start_old - old);
        for (; at < piece->start_new; at += 1) {
            TEST_CHECK(now[at] == old);
            old += 1;
        }
        if (index == pieces->count) return;
        at = piece->end_new;
        old = piece->end_old;
    }
}

static void any_changes(void) {
    test_random random = {.state = 81};
    uint32_t most = 0;
    for (uint32_t round = 0; round < 20000; round += 1) {
        bk_lsp_piece list[PIECES_MAX];
        bk_lsp_pieces pieces = {.list = list, .list_max = PIECES_MAX};
        const uint32_t count_old = test_random_next(&random) % 200U;
        uint32_t count = count_old;
        for (uint32_t at = 0; at < count; at += 1) now[at] = at;
        const uint32_t changes = 1U + (test_random_next(&random) % 30U);
        for (uint32_t turn = 0; turn < changes; turn += 1) {
            const uint32_t start = test_random_next(&random) % (count + 1U);
            const uint32_t room = count - start < 9U ? count - start : 9U;
            const uint32_t end_old = start + (test_random_next(&random) % (room + 1U));
            const uint32_t end_new = start + (test_random_next(&random) % 9U);
            count = change(count, start, end_old, end_new);
            TEST_CHECK(bk_lsp_pieces_add(&pieces, start, end_old, end_new));
            check(&pieces, count_old, count);
        }
        if (pieces.count > most) most = pieces.count;
    }
    TEST_CHECK(most > 8);
}

static void no_room(void) {
    bk_lsp_piece list[2];
    bk_lsp_pieces pieces = {.list = list, .list_max = 2};
    TEST_CHECK(bk_lsp_pieces_add(&pieces, 10, 11, 12));
    TEST_CHECK(bk_lsp_pieces_add(&pieces, 20, 20, 21));
    // It touches the first one.
    TEST_CHECK(bk_lsp_pieces_add(&pieces, 12, 13, 13));
    TEST_CHECK(pieces.count == 2 && list[0].end_old == 12 && list[1].start_old == 19);
    TEST_CHECK(!bk_lsp_pieces_add(&pieces, 30, 31, 31));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(any_changes),
        TEST_CASE(no_room),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
