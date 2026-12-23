#include "features/letters_model.h"

#include "base/arena.h"
#include "features/letter_diff.h"
#include "test.h"

#include <stdalign.h>
#include <stdint.h>

#define ROUNDS_MAX 300U
#define MEMORY_BYTES (1U << 21U)

void letters_check(const bk_letter_diff *diff) {
    uint32_t before = 0;
    uint32_t after = 0;
    for (uint32_t index = 0; index <= diff->changes_count; index += 1) {
        const bk_letter_change end = {.start = {diff->counts[0], diff->counts[1]}};
        const bk_letter_change *change = index == diff->changes_count ? &end
                                                                      : &diff->changes[index];
        TEST_CHECK(change->start[0] >= before);
        TEST_CHECK(change->start[0] <= diff->counts[0]);
        TEST_CHECK(change->start[0] - before == change->start[1] - after);
        if (index > 0 && index < diff->changes_count) TEST_CHECK(change->start[0] > before);
        for (; before < change->start[0]; before += 1, after += 1) {
            TEST_CHECK(diff->letters[0][before] == diff->letters[1][after]);
        }
        if (index == diff->changes_count) break;
        TEST_CHECK(change->count[0] > 0 || change->count[1] > 0);
        before += change->count[0];
        after += change->count[1];
        TEST_CHECK(before <= diff->counts[0]);
        TEST_CHECK(after <= diff->counts[1]);
    }
}

uint32_t letters_fewest(const bk_letter_diff *diff) {
    static uint32_t rows[2][LETTERS_MODEL_MAX + 1U];
    TEST_CHECK(diff->counts[1] <= LETTERS_MODEL_MAX);
    for (uint32_t after = 0; after <= diff->counts[1]; after += 1) rows[0][after] = after;
    for (uint32_t before = 1; before <= diff->counts[0]; before += 1) {
        const uint32_t *above = rows[(before - 1U) % 2U];
        uint32_t *row = rows[before % 2U];
        row[0] = before;
        for (uint32_t after = 1; after <= diff->counts[1]; after += 1) {
            if (diff->letters[0][before - 1U] == diff->letters[1][after - 1U]) {
                row[after] = above[after - 1U];
            } else {
                const uint32_t fewest = above[after] < row[after - 1U] ? above[after]
                                                                       : row[after - 1U];
                row[after] = fewest + 1U;
            }
        }
    }
    return rows[diff->counts[0] % 2U][diff->counts[1]];
}

uint32_t letters_changed(const bk_letter_diff *diff) {
    uint32_t changed = 0;
    for (uint32_t index = 0; index < diff->changes_count; index += 1) {
        changed += diff->changes[index].count[0] + diff->changes[index].count[1];
    }
    return changed;
}

void letters_model_play(const uint8_t *data, uint32_t size_bytes) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    static const uint32_t rounds[] = {1, 2, 3, 7, ROUNDS_MAX};
    if (size_bytes < 2) return;
    const uint32_t kinds = 1U + data[0] % 8U;
    const bk_letter_diff_limits limits = {
        .letters_max = LETTERS_MODEL_MAX, .rounds_max = rounds[data[1] % 5U]};
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_letter_diff diff = bk_letter_diff_create(&arena, &limits);
    // The high bit of each byte says of which text the letter is, and the next one if of both.
    for (uint32_t index = 2; index < size_bytes; index += 1) {
        const uint32_t byte = data[index];
        const uint32_t letter = (byte & 0x3FU) % kinds;
        for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
            const uint32_t is_only = (byte >> 6U) & 1U;
            if (is_only == 1U && byte >> 7U != side) continue;
            if (diff.counts[side] == LETTERS_MODEL_MAX) continue;
            diff.letters[side][diff.counts[side]] = letter;
            diff.counts[side] += 1;
        }
    }
    const uint32_t fewest = letters_fewest(&diff);
    for (uint32_t is_pretty = 0; is_pretty < 2U; is_pretty += 1) {
        TEST_CHECK(bk_letter_diff_run(&diff, is_pretty == 1U, UINT64_MAX));
        letters_check(&diff);
        TEST_CHECK(letters_changed(&diff) == fewest);
        // With less work it may say that everything changes, but never something false.
        if (!bk_letter_diff_run(&diff, is_pretty == 1U, data[1])) {
            TEST_CHECK(diff.changes_count == 1);
        }
        letters_check(&diff);
    }
}
