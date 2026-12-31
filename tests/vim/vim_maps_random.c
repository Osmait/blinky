// Mappings that call each other, made at random and typed in an insert. The model is the rule of
// `:help recursive_mapping`, on a list of letters: which ones are written at the end.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RUNS 4000U
#define MAPS_MAX 4U
#define FROM_MAX 3U
#define TO_MAX 4U
#define KEYS_MAX 6U
#define LETTERS 3U // Few, so that most of the mappings start as another one.
#define DEPTH_MAX 40U
#define WAITING_MAX (KEYS_MAX + (DEPTH_MAX * TO_MAX) + 1U)

typedef struct maps_one {
    char from[FROM_MAX + 1U];
    char to[TO_MAX + 1U];
    bool can_map; // `:imap`, and not `:inoremap`.
} maps_one;

typedef struct maps_key {
    char letter;
    bool can_map;
} maps_key;

static void letters_make(test_random *random, char *letters, uint32_t most) {
    const uint32_t count = 1U + (test_random_next(random) % most);
    for (uint32_t at = 0; at < count; at += 1) {
        letters[at] = (char)('a' + (char)(test_random_next(random) % LETTERS));
    }
    letters[count] = 0;
}

static bool map_starts(const maps_one *map, const maps_key *keys, uint32_t count) {
    const uint32_t size = (uint32_t)strlen(map->from);
    if (size > count) return false;
    for (uint32_t at = 0; at < size; at += 1) {
        if (keys[at].letter != map->from[at]) return false;
    }
    return true;
}

/// What the keys write. False if a mapping never ends, or nearly so.
static bool model_type(const maps_one *maps, uint32_t count, const char *typed, char *written) {
    maps_key keys[WAITING_MAX];
    uint32_t waiting = (uint32_t)strlen(typed);
    uint32_t size = 0;
    for (uint32_t at = 0; at < waiting; at += 1) keys[at] = (maps_key){typed[at], true};
    for (uint32_t depth = 0; waiting > 0;) {
        const maps_one *found = NULL;
        for (uint32_t index = 0; index < count && keys[0].can_map; index += 1) {
            const bool is_longer = found == NULL || strlen(maps[index].from) > strlen(found->from);
            if (is_longer && map_starts(&maps[index], keys, waiting)) found = &maps[index];
        }
        const uint32_t gone = found == NULL ? 1U : (uint32_t)strlen(found->from);
        const uint32_t more = found == NULL ? 0U : (uint32_t)strlen(found->to);
        if (found == NULL) written[size++] = keys[0].letter;
        if (found != NULL) depth += 1;
        if (depth > DEPTH_MAX) return false;
        memmove(&keys[more], &keys[gone], (waiting - gone) * sizeof(keys[0]));
        waiting = waiting - gone + more;
        for (uint32_t at = 0; at < more; at += 1) {
            // If it starts with all of the left side, the first letter is not mapped again.
            const bool is_same = at == 0 && strncmp(found->to, found->from, gone) == 0;
            keys[at] = (maps_key){found->to[at], found->can_map && !is_same};
        }
    }
    written[size] = 0;
    return true;
}

static void a_mapping_calls_the_others(void) {
    test_random random = {.state = 825};
    uint32_t played = 0;
    for (uint32_t run = 0; run < RUNS; run += 1) {
        maps_one maps[MAPS_MAX];
        const uint32_t count = 1U + (test_random_next(&random) % MAPS_MAX);
        bool is_new = true;
        for (uint32_t index = 0; index < count; index += 1) {
            letters_make(&random, maps[index].from, FROM_MAX);
            letters_make(&random, maps[index].to, TO_MAX);
            maps[index].can_map = test_random_next(&random) % 4U != 0;
            for (uint32_t other = 0; other < index; other += 1) {
                is_new = is_new && strcmp(maps[index].from, maps[other].from) != 0;
            }
        }
        char typed[KEYS_MAX + 1U];
        char expected[WAITING_MAX + (DEPTH_MAX * TO_MAX)];
        letters_make(&random, typed, KEYS_MAX);
        if (!is_new || !model_type(maps, count, typed, expected)) continue;
        played += 1;
        vim_world world;
        vim_world_open(&world, vim_piece(""), 0, (vim_world_size){0});
        for (uint32_t index = 0; index < count; index += 1) {
            char line[64];
            (void)snprintf(line, sizeof(line), "%s %s %s",
                maps[index].can_map ? "imap" : "inoremap", maps[index].from, maps[index].to);
            TEST_CHECK(vim_world_command(&world, line) == BLK_OK);
        }
        char keys[KEYS_MAX + 8U];
        (void)snprintf(keys, sizeof(keys), "i%s<Esc>", typed);
        TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
        static char text[WORLD_DOCUMENT_BYTES + 1U];
        (void)vim_world_text(&world, text, sizeof(text));
        const bool is_same = strcmp(text, expected) == 0;
        for (uint32_t index = 0; index < count && !is_same; index += 1) {
            (void)printf("    %s %s %s\n", maps[index].can_map ? "imap" : "inoremap",
                maps[index].from, maps[index].to);
        }
        if (!is_same) (void)printf("    %s writes %s, and not %s\n", typed, text, expected);
        TEST_CHECK(is_same);
        vim_world_close(&world);
    }
    TEST_CHECK(played > RUNS / 2U);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_mapping_calls_the_others)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
