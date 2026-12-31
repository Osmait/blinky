#include "rules/lexer.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NESTED_DEPTH_MAX 16U

bk_lexer_limits bk_lexer_limits_usual(void) {
    return (bk_lexer_limits){
        .stacks_max = 4096,
        .lines_max = 4096,
        .names_max = 2048,
        .names_bytes_max = 65536,
        .ways_max = 65536,
        .marks_words = 16384,
        .steps_per_line = 2000000,
        .line_units = BK_LINE_UNITS_MAX,
    };
}

static uint64_t words_of_bits(uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count < UINT32_MAX - 64U);
    return (count + 63U) / 64U;
}

static bk_lexer_table table_create(bk_arena *arena, uint32_t count_max) {
    uint32_t places = 8;
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= UINT32_MAX / 8U);
    while (places < count_max * 2U) places *= 2U;
    return (bk_lexer_table){
        .places = bk_arena_take(arena, (uint64_t)sizeof(uint32_t) * places, alignof(uint32_t)),
        .mask = places - 1U,
        .count_max = count_max,
        .free_first = BK_LEXER_NONE,
    };
}

// Nobody uses any stack nor any state.
static void lexer_forbid(const bk_lexer *lexer) {
    const bk_lexer_limits *limits = &lexer->limits;
    BK_ASSERT(limits->stacks_max == lexer->stacks_table.count_max);
    BK_ASSERT(limits->lines_max == lexer->lines_table.count_max);
    bk_memory_forbid(lexer->stacks, (uint64_t)sizeof(bk_stack) * limits->stacks_max);
    bk_memory_forbid(lexer->lines, (uint64_t)sizeof(bk_line_state) * limits->lines_max);
}

bk_lexer bk_lexer_create(
    bk_arena *arena, const bk_languages *languages, const bk_lexer_limits *limits) {
    static const bk_pattern_limits late_limits = {.nodes_max = 2048,
        .ops_max = 2048,
        .sets_max = 128,
        .ranges_max = 1024,
        .drafts_max = 1024};
    BK_ASSERT((languages->count == 0) == (languages->languages == NULL));
    BK_ASSERT(limits->steps_per_line > 0);
    BK_ASSERT(limits->line_units <= BK_LINE_UNITS_MAX);
    const uint64_t word = sizeof(uint64_t);
    bk_lexer lexer = {.languages = languages, .limits = *limits};
    lexer.names = bk_names_create(
        arena, limits->names_max, limits->names_bytes_max, languages->names.count_max);
    lexer.stacks = bk_arena_take(
        arena, (uint64_t)sizeof(bk_stack) * limits->stacks_max, alignof(bk_stack));
    lexer.lines = bk_arena_take(
        arena, (uint64_t)sizeof(bk_line_state) * limits->lines_max, alignof(bk_line_state));
    lexer.stacks_table = table_create(arena, limits->stacks_max);
    lexer.lines_table = table_create(arena, limits->lines_max);
    lexer.stacks_kept = bk_arena_take(
        arena, word * words_of_bits(limits->stacks_max), alignof(uint64_t));
    lexer.lines_kept = bk_arena_take(
        arena, word * words_of_bits(limits->lines_max), alignof(uint64_t));
    lexer.names_kept = bk_arena_take(
        arena, word * words_of_bits(limits->names_max), alignof(uint64_t));
    lexer.late = bk_arena_take(
        arena, (uint64_t)sizeof(bk_late_pattern) * BK_LEXER_LATE_MAX, alignof(bk_late_pattern));
    for (uint32_t index = 0; index < BK_LEXER_LATE_MAX; index += 1) {
        uint8_t *memory = bk_arena_take(arena, BK_LEXER_LATE_BYTES, BK_ARENA_ALIGNMENT_BYTES_MAX);
        if (!bk_arena_is_measuring(arena)) {
            lexer.late[index] = (bk_late_pattern){.memory = memory};
        }
    }
    lexer.shop = bk_pattern_workshop_create(arena, &late_limits);
    lexer.room = bk_pattern_room_create(arena, limits->ways_max, limits->marks_words);
    lexer.room.run_shift = BK_RUN_SHIFT_CLOSE;
    lexer.line = bk_arena_take(arena, BK_LINE_BYTES_MAX + 1U, 1);
    lexer.scratch = bk_arena_take(arena, BK_LINE_BYTES_MAX + 1U, 1);
    lexer.small = bk_arena_take(arena, BK_LINE_BYTES_MAX + 1U, 1);
    if (!bk_arena_is_measuring(arena)) lexer_forbid(&lexer);
    return lexer;
}

static void table_clear(bk_lexer_table *table) {
    BK_ASSERT(table->places != NULL);
    BK_ASSERT(((table->mask + 1U) & table->mask) == 0);
    bk_memory_zero(table->places, ((uint64_t)table->mask + 1U) * sizeof(uint32_t));
}

void bk_lexer_clear(bk_lexer *lexer) {
    BK_ASSERT(lexer->late != NULL);
    BK_ASSERT(lexer->languages != NULL);
    bk_names_clear(&lexer->names);
    table_clear(&lexer->stacks_table);
    table_clear(&lexer->lines_table);
    lexer->stacks_table.count_top = 0;
    lexer->stacks_table.free_first = BK_LEXER_NONE;
    lexer->stacks_table.free_count = 0;
    lexer->lines_table.count_top = 0;
    lexer->lines_table.free_first = BK_LEXER_NONE;
    lexer->lines_table.free_count = 0;
    lexer_forbid(lexer);
    for (uint32_t index = 0; index < BK_LEXER_LATE_MAX; index += 1) lexer->late[index].used = 0;
    lexer->late_clock = 0;
    lexer->is_full = false;
    lexer->was_full = false;
    lexer->names_version += 1;
    lexer->states_version += 1;
}

// Names ------------------------------------------------------------------------------------------

bool bk_lexer_name_is_used(const bk_lexer *lexer, uint32_t id) {
    BK_ASSERT(lexer->languages != NULL);
    BK_ASSERT(lexer->languages->names.count_top <= lexer->names.id_first);
    const bool is_late = id >= lexer->names.id_first;
    return bk_names_is_used(is_late ? &lexer->names : &lexer->languages->names, id);
}

bk_name bk_lexer_name(const bk_lexer *lexer, uint32_t id) {
    BK_ASSERT(id != BK_NAME_NONE);
    BK_ASSERT(lexer->names.id_first > 0);
    const bool is_late = id >= lexer->names.id_first;
    return bk_names_at(is_late ? &lexer->names : &lexer->languages->names, id);
}

uint32_t bk_lexer_name_find(const bk_lexer *lexer, bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    const uint32_t id = bk_names_find(&lexer->languages->names, name);
    BK_ASSERT(id == BK_NAME_NONE || id < lexer->names.id_first);
    return id != BK_NAME_NONE ? id : bk_names_find(&lexer->names, name);
}

uint32_t bk_lexer_name_add(bk_lexer *lexer, bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    const uint32_t known = bk_names_find(&lexer->languages->names, name);
    if (known != BK_NAME_NONE) return known;
    const uint32_t id = bk_names_add(&lexer->names, name);
    if (id == BK_NAME_NONE) lexer->is_full = true;
    BK_ASSERT(id >= lexer->names.id_first);
    return id;
}

// States -----------------------------------------------------------------------------------------

static uint32_t hash_mix(uint32_t first, uint32_t second, uint32_t third) {
    uint32_t hash = (first * 2654435761U) ^ (second * 2246822519U) ^ (third * 3266489917U);
    hash ^= hash >> 15U;
    return hash * 2246822519U;
}

// A number that is free, or `BK_LEXER_NONE`. The first field of its place says the next one.
static uint32_t table_take(bk_lexer_table *table, void *all, uint64_t size_bytes) {
    const uint32_t free = table->free_first;
    BK_ASSERT(table->count_top <= table->count_max);
    if (free == BK_LEXER_NONE && table->count_top == table->count_max) return BK_LEXER_NONE;
    const uint32_t index = free == BK_LEXER_NONE ? table->count_top : free;
    uint8_t *place = (uint8_t *)all + (size_bytes * index);
    bk_memory_allow(place, size_bytes);
    if (free == BK_LEXER_NONE) {
        table->count_top += 1;
    } else {
        BK_ASSERT(table->free_count > 0);
        bk_memory_copy(&table->free_first, place, sizeof(uint32_t));
        table->free_count -= 1;
    }
    bk_memory_undefined(place, size_bytes);
    BK_ASSERT(table->count_top <= table->mask);
    return index;
}

// `a.b.c` is the state `a.b.c` of the grammar, or `a.b`, or `a`.
static uint32_t state_find(const bk_lexer *lexer, uint32_t language, uint32_t name) {
    const bk_language *about = &lexer->languages->languages[language];
    bk_name text = bk_lexer_name(lexer, name);
    BK_ASSERT(language < lexer->languages->count);
    BK_ASSERT(text.size < BK_NAME_NONE);
    while (text.size > 0) {
        const uint32_t known = bk_names_find(&lexer->languages->names, text);
        for (uint32_t index = 0; known != BK_NAME_NONE && index < about->states_count; index += 1) {
            if (about->states[index].name == known) return index;
        }
        while (text.size > 0 && text.text[text.size - 1U] != '.') text.size -= 1;
        if (text.size > 0) text.size -= 1;
    }
    return BK_LEXER_NONE;
}

static uint32_t stack_place(
    const bk_lexer *lexer, uint32_t language, uint32_t parent, uint32_t name) {
    const bk_lexer_table *table = &lexer->stacks_table;
    uint32_t place = hash_mix(parent, name, language) & table->mask;
    BK_ASSERT(name != BK_NAME_NONE);
    BK_ASSERT(table->count_top <= table->count_max);
    for (uint32_t step = 0; step <= table->mask; step += 1) {
        if (table->places[place] == 0) break;
        const bk_stack *stack = &lexer->stacks[table->places[place] - 1U];
        BK_ASSERT(table->places[place] <= table->count_top);
        if (stack->parent == parent && stack->name == name && stack->language == language) break;
        place = (place + 1U) & table->mask;
    }
    return place;
}

uint32_t bk_lexer_stack(bk_lexer *lexer, uint32_t language, uint32_t parent, uint32_t name) {
    bk_lexer_table *table = &lexer->stacks_table;
    const uint32_t place = stack_place(lexer, language, parent, name);
    if (table->places[place] != 0) return table->places[place] - 1U;
    const uint32_t state = state_find(lexer, language, name);
    if (state == BK_LEXER_NONE) return BK_LEXER_NONE;
    const uint32_t index = table_take(table, lexer->stacks, sizeof(bk_stack));
    if (index == BK_LEXER_NONE) {
        lexer->is_full = true;
        return BK_LEXER_NONE;
    }
    BK_ASSERT(index < table->count_max);
    BK_ASSERT(parent == BK_LEXER_NONE || parent < table->count_top);
    const uint32_t depth = parent == BK_LEXER_NONE ? 1U : lexer->stacks[parent].depth + 1U;
    lexer->stacks[index] = (bk_stack){
        .parent = parent, .name = name, .state = state, .language = language, .depth = depth};
    table->places[place] = index + 1U;
    return index;
}

static uint32_t line_place(const bk_lexer *lexer, const bk_line_state *state) {
    const bk_lexer_table *table = &lexer->lines_table;
    uint32_t place = hash_mix(state->stack, state->embedded, state->nested) & table->mask;
    BK_ASSERT(table->count_top <= table->count_max);
    for (uint32_t step = 0; step <= table->mask; step += 1) {
        if (table->places[place] == 0) break;
        const bk_line_state *other = &lexer->lines[table->places[place] - 1U];
        BK_ASSERT(table->places[place] <= table->count_top);
        if (other->stack == state->stack && other->embedded == state->embedded &&
            other->nested == state->nested) {
            break;
        }
        place = (place + 1U) & table->mask;
    }
    return place;
}

uint32_t bk_lexer_line(bk_lexer *lexer, const bk_line_state *state) {
    bk_lexer_table *table = &lexer->lines_table;
    BK_ASSERT(state->stack < lexer->stacks_table.count_top);
    BK_ASSERT(state->nested == BK_LEXER_NONE || state->embedded != BK_LEXER_NONE);
    const uint32_t place = line_place(lexer, state);
    if (table->places[place] != 0) return table->places[place] - 1U;
    const uint32_t index = table_take(table, lexer->lines, sizeof(bk_line_state));
    if (index == BK_LEXER_NONE) {
        lexer->is_full = true;
        return BK_LEXER_NONE;
    }
    BK_ASSERT(index < table->count_max);
    lexer->lines[index] = *state;
    table->places[place] = index + 1U;
    return index;
}

uint32_t bk_lexer_start(bk_lexer *lexer, uint32_t language) {
    BK_ASSERT(language < lexer->languages->count);
    const uint32_t name = lexer->languages->languages[language].start;
    const uint32_t stack = bk_lexer_stack(lexer, language, BK_LEXER_NONE, name);
    if (stack == BK_LEXER_NONE) return BK_LEXER_NONE;
    BK_ASSERT(lexer->stacks[stack].depth == 1);
    const bk_line_state state = {
        .stack = stack, .embedded = BK_LEXER_NONE, .nested = BK_LEXER_NONE};
    return bk_lexer_line(lexer, &state);
}

// Forgetting -------------------------------------------------------------------------------------

static bool bit_has(const uint64_t *bits, uint32_t index) {
    BK_ASSERT(bits != NULL);
    BK_ASSERT(index != BK_LEXER_NONE);
    return ((bits[index >> 6U] >> (index & 63U)) & 1U) != 0;
}

static void bit_set(uint64_t *bits, uint32_t index) {
    BK_ASSERT(bits != NULL);
    BK_ASSERT(index != BK_LEXER_NONE);
    bits[index >> 6U] |= UINT64_C(1) << (index & 63U);
}

void bk_lexer_keep_open(bk_lexer *lexer) {
    const uint64_t word = sizeof(uint64_t);
    BK_ASSERT(lexer->lines_kept != NULL);
    BK_ASSERT(lexer->stacks_kept != NULL);
    bk_memory_zero(lexer->stacks_kept, word * words_of_bits(lexer->limits.stacks_max));
    bk_memory_zero(lexer->lines_kept, word * words_of_bits(lexer->limits.lines_max));
    bk_memory_zero(lexer->names_kept, word * words_of_bits(lexer->limits.names_max));
}

void bk_lexer_keep_name(bk_lexer *lexer, uint32_t name) {
    const uint32_t first = lexer->names.id_first;
    if (name < first) return; // The ones of the grammars are always there.
    BK_ASSERT(name - first < lexer->names.count_top);
    BK_ASSERT(lexer->names_kept != NULL);
    bit_set(lexer->names_kept, name - first);
}

void bk_lexer_keep_state(bk_lexer *lexer, uint32_t state) {
    uint32_t line = state;
    for (uint32_t depth = 0; line != BK_LEXER_NONE && depth < NESTED_DEPTH_MAX; depth += 1) {
        BK_ASSERT(line < lexer->lines_table.count_top);
        if (bit_has(lexer->lines_kept, line)) return;
        bit_set(lexer->lines_kept, line);
        const bk_line_state *each = &lexer->lines[line];
        uint32_t stack = each->stack;
        // If one is there, so are the ones that it came from.
        while (stack != BK_LEXER_NONE && !bit_has(lexer->stacks_kept, stack)) {
            BK_ASSERT(stack < lexer->stacks_table.count_top);
            bit_set(lexer->stacks_kept, stack);
            bk_lexer_keep_name(lexer, lexer->stacks[stack].name);
            stack = lexer->stacks[stack].parent;
        }
        const bool is_unknown = each->embedded != BK_LEXER_NONE &&
                                (each->embedded & BK_LANGUAGE_UNKNOWN) != 0;
        if (is_unknown) bk_lexer_keep_name(lexer, each->embedded & ~BK_LANGUAGE_UNKNOWN);
        line = each->nested;
    }
    BK_ASSERT(line == BK_LEXER_NONE);
}

// The places of the table again, only with the ones that stay. `depth` zero marks the free ones.
static void stacks_rebuild(bk_lexer *lexer) {
    bk_lexer_table *table = &lexer->stacks_table;
    table_clear(table);
    table->free_first = BK_LEXER_NONE;
    table->free_count = 0;
    BK_ASSERT(table->count_top <= table->count_max);
    for (uint32_t index = table->count_top; index > 0; index -= 1) {
        bk_stack *stack = &lexer->stacks[index - 1U];
        if (bit_has(lexer->stacks_kept, index - 1U)) {
            BK_ASSERT(stack->depth > 0);
            const uint32_t place = stack_place(lexer, stack->language, stack->parent, stack->name);
            table->places[place] = index;
        } else {
            bk_memory_allow(stack, sizeof(*stack));
            *stack = (bk_stack){.parent = table->free_first};
            bk_memory_forbid(stack, sizeof(*stack));
            table->free_first = index - 1U;
            table->free_count += 1;
        }
    }
}

static void lines_rebuild(bk_lexer *lexer) {
    bk_lexer_table *table = &lexer->lines_table;
    table_clear(table);
    table->free_first = BK_LEXER_NONE;
    table->free_count = 0;
    BK_ASSERT(table->count_top <= table->count_max);
    for (uint32_t index = table->count_top; index > 0; index -= 1) {
        bk_line_state *line = &lexer->lines[index - 1U];
        if (bit_has(lexer->lines_kept, index - 1U)) {
            BK_ASSERT(line->stack < lexer->stacks_table.count_top);
            table->places[line_place(lexer, line)] = index;
        } else {
            bk_memory_allow(line, sizeof(*line));
            *line = (bk_line_state){.stack = table->free_first};
            bk_memory_forbid(line, sizeof(*line));
            table->free_first = index - 1U;
            table->free_count += 1;
        }
    }
}

void bk_lexer_keep_close(bk_lexer *lexer) {
    BK_ASSERT(lexer->names_kept != NULL);
    BK_ASSERT(lexer->late != NULL);
    stacks_rebuild(lexer);
    lines_rebuild(lexer);
    lexer->states_version += 1;
    const uint32_t names = lexer->names.count;
    bk_names_keep(&lexer->names, lexer->names_kept);
    BK_ASSERT(lexer->names.count <= names);
    if (lexer->names.count < names) lexer->names_version += 1;
    // A name that went away may come back as another one.
    for (uint32_t index = 0; index < BK_LEXER_LATE_MAX; index += 1) lexer->late[index].used = 0;
    lexer->is_full = false;
}

static uint32_t table_room(const bk_lexer_table *table) {
    BK_ASSERT(table->count_top <= table->count_max);
    BK_ASSERT(table->free_count <= table->count_top);
    return table->count_max - table->count_top + table->free_count;
}

uint32_t bk_lexer_room(const bk_lexer *lexer) {
    const bk_names *names = &lexer->names;
    BK_ASSERT(names->count <= names->count_max);
    BK_ASSERT(names->bytes_used <= names->bytes_max);
    // As if each name that comes had as many bytes as there are for one.
    const uint32_t bytes_each = (names->bytes_max / names->count_max) + 1U;
    const uint32_t rooms[] = {table_room(&lexer->stacks_table), table_room(&lexer->lines_table),
        names->count_max - names->count, (names->bytes_max - names->bytes_used) / bytes_each};
    uint32_t least = rooms[0];
    for (uint32_t index = 1; index < sizeof(rooms) / sizeof(rooms[0]); index += 1) {
        if (rooms[index] < least) least = rooms[index];
    }
    return least;
}
