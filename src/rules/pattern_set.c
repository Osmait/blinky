#include "rules/pattern_set.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/fold.h"
#include "base/memory.h"
#include "rules/pattern.h"
#include "rules/unicode_properties.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_set_draft bk_set_draft_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= UINT16_MAX);
    return (bk_set_draft){
        .ranges = bk_arena_take(
            arena, (uint64_t)sizeof(bk_pattern_range) * count_max, alignof(bk_pattern_range)),
        .count_max = count_max,
    };
}

void bk_set_draft_clear(bk_set_draft *draft) {
    BK_ASSERT(draft->ranges != NULL);
    BK_ASSERT(draft->count <= draft->count_max);
    draft->count = 0;
    draft->is_full = false;
}

void bk_set_draft_add(bk_set_draft *draft, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= BK_PATTERN_POINT_MAX);
    if (draft->count > 0) {
        // Most come in order, and then nothing has to be sorted.
        bk_pattern_range *before = &draft->ranges[draft->count - 1U];
        if (first >= before->first && first <= before->last + 1U) {
            if (last > before->last) before->last = last;
            return;
        }
    }
    if (draft->count == draft->count_max) {
        draft->is_full = true;
        return;
    }
    draft->ranges[draft->count] = (bk_pattern_range){.first = first, .last = last};
    draft->count += 1;
}

// Puts a range in its place among the ones before it, which are sorted.
static void draft_insert(bk_set_draft *draft, uint32_t index) {
    BK_ASSERT(index < draft->count);
    BK_ASSERT(index > 0);
    const bk_pattern_range range = draft->ranges[index];
    uint32_t low = 0;
    uint32_t high = index;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (draft->ranges[middle].first <= range.first) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    const uint64_t moved_bytes = (uint64_t)sizeof(range) * (index - low);
    bk_memory_move(&draft->ranges[low + 1U], &draft->ranges[low], moved_bytes);
    draft->ranges[low] = range;
}

void bk_set_draft_sort(bk_set_draft *draft) {
    BK_ASSERT(draft->count <= draft->count_max);
    if (draft->count == 0) return;
    for (uint32_t index = 1; index < draft->count; index += 1) {
        if (draft->ranges[index].first < draft->ranges[index - 1U].first) {
            draft_insert(draft, index);
        }
    }
    uint32_t last = 0;
    for (uint32_t index = 1; index < draft->count; index += 1) {
        bk_pattern_range *before = &draft->ranges[last];
        const bk_pattern_range range = draft->ranges[index];
        BK_ASSERT(before->first <= range.first);
        if (range.first <= before->last + 1U) {
            if (range.last > before->last) before->last = range.last;
            continue;
        }
        last += 1;
        draft->ranges[last] = range;
    }
    draft->count = last + 1U;
}

void bk_set_draft_join(bk_set_draft *draft, bk_set_draft *other, bool is_negated) {
    BK_ASSERT(draft != other);
    bk_set_draft_sort(other);
    BK_ASSERT(other->count <= other->count_max);
    draft->is_full = draft->is_full || other->is_full;
    uint32_t next = 0; // The first letter that is not known yet.
    for (uint32_t index = 0; index < other->count; index += 1) {
        const bk_pattern_range range = other->ranges[index];
        if (!is_negated) {
            bk_set_draft_add(draft, range.first, range.last);
        } else if (range.first > next) {
            bk_set_draft_add(draft, next, range.first - 1U);
        }
        next = range.last + 1U;
    }
    if (is_negated && next <= BK_PATTERN_POINT_MAX) {
        bk_set_draft_add(draft, next, BK_PATTERN_POINT_MAX);
    }
}

static const bk_pattern_range spaces[] = {{0x09, 0x0D}, {0x20, 0x20}, {0xA0, 0xA0},
    {0x1680, 0x1680}, {0x2000, 0x200A}, {0x2028, 0x2029}, {0x202F, 0x202F}, {0x205F, 0x205F},
    {0x3000, 0x3000}, {0xFEFF, 0xFEFF}};

bool bk_letter_is_space(uint32_t letter) {
    BK_ASSERT(letter <= BK_PATTERN_POINT_MAX);
    for (uint32_t index = 0; index < sizeof(spaces) / sizeof(spaces[0]); index += 1) {
        BK_ASSERT(spaces[index].first <= spaces[index].last);
        if (letter <= spaces[index].last) return letter >= spaces[index].first;
    }
    return false;
}

void bk_set_draft_add_class(bk_set_draft *draft, uint32_t letter) {
    static const bk_pattern_range word[] = {{'0', '9'}, {'A', 'Z'}, {'_', '_'}, {'a', 'z'}};
    BK_ASSERT(letter == 'd' || letter == 'w' || letter == 's');
    BK_ASSERT(draft->count <= draft->count_max);
    const bk_pattern_range *ranges = letter == 's' ? spaces : word;
    uint32_t count = letter == 'd' ? 1U : (uint32_t)(sizeof(word) / sizeof(word[0]));
    if (letter == 's') count = sizeof(spaces) / sizeof(spaces[0]);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_set_draft_add(draft, ranges[index].first, ranges[index].last);
    }
}

// The ranges of one value of a property, read from the first to the last.
typedef struct property_stream {
    uint32_t at;
    uint32_t end;
    bk_pattern_range range; // After `BK_PATTERN_POINT_MAX` when there are no more.
} property_stream;

static uint32_t stream_number(property_stream *stream) {
    uint32_t number = 0;
    for (uint32_t shift = 0; shift < 21U; shift += 7U) {
        BK_ASSERT(stream->at < stream->end);
        const uint32_t byte = unicode_stream_bytes[stream->at];
        stream->at += 1;
        number |= (byte & 0x7FU) << shift;
        if (byte < 0x80U) break;
    }
    BK_ASSERT(number <= BK_PATTERN_POINT_MAX + 1U);
    return number;
}

static void stream_next(property_stream *stream) {
    BK_ASSERT(stream->at <= stream->end);
    BK_ASSERT(stream->range.last <= BK_PATTERN_POINT_MAX || stream->range.last == UINT32_MAX);
    if (stream->at == stream->end) {
        stream->range.first = BK_PATTERN_POINT_MAX + 1U;
        return;
    }
    // Before the first range, the last letter is the one before zero.
    stream->range.first = stream->range.last + 1U + stream_number(stream);
    stream->range.last = stream->range.first + stream_number(stream) - 1U;
}

// Adds what is in any of some streams that follow each other. It goes over all of them at once,
// so the draft never has more ranges than the answer.
static void draft_add_streams(bk_set_draft *draft, uint32_t first, uint32_t count) {
    property_stream streams[UNICODE_GROUP_MAX];
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= UNICODE_GROUP_MAX);
    BK_ASSERT(first + count <= UNICODE_STREAMS);
    for (uint32_t index = 0; index < count; index += 1) {
        streams[index] = (property_stream){.at = unicode_stream_starts[first + index],
            .end = unicode_stream_starts[first + index + 1U],
            .range = {.last = UINT32_MAX}};
        stream_next(&streams[index]);
    }
    while (true) {
        property_stream *next = &streams[0];
        for (uint32_t index = 1; index < count; index += 1) {
            if (streams[index].range.first < next->range.first) next = &streams[index];
        }
        if (next->range.first > BK_PATTERN_POINT_MAX) return;
        bk_set_draft_add(draft, next->range.first, next->range.last);
        stream_next(next);
    }
}

// Which value has a name, in a list as `L,Letter;M,Mark;`. `UINT32_MAX` if there is none.
static uint32_t name_find(const char *names, const uint8_t *name, uint32_t name_bytes) {
    BK_ASSERT(names != NULL);
    BK_ASSERT(name != NULL);
    uint32_t value = 0;
    uint32_t start = 0;
    for (uint32_t at = 0; names[at] != '\0'; at += 1) {
        if (names[at] != ',' && names[at] != ';') continue;
        const bool is_size = name_bytes > 0 && at - start == name_bytes;
        if (is_size && bk_memory_is_equal(&names[start], name, name_bytes)) return value;
        start = at + 1U;
        value += names[at] == ';' ? 1U : 0U;
    }
    return UINT32_MAX;
}

static bool draft_add_category(bk_set_draft *draft, const uint8_t *name, uint32_t name_bytes) {
    const uint32_t value = name_find(unicode_category_names, name, name_bytes);
    if (value == UINT32_MAX) return false;
    if (value < UNICODE_CATEGORIES) {
        draft_add_streams(draft, value, 1);
        return true;
    }
    const uint32_t group = value - UNICODE_CATEGORIES;
    BK_ASSERT(group < sizeof(unicode_category_groups) / sizeof(unicode_category_groups[0]));
    BK_ASSERT(unicode_category_groups[group][1] > 1);
    draft_add_streams(draft, unicode_category_groups[group][0], unicode_category_groups[group][1]);
    return true;
}

bool bk_set_draft_add_property(bk_set_draft *draft, const uint8_t *name, uint32_t name_bytes) {
    BK_ASSERT(name != NULL);
    BK_ASSERT(draft->count <= draft->count_max);
    uint32_t equals = 0;
    while (equals < name_bytes && name[equals] != '=') equals += 1;
    if (equals == name_bytes) {
        if (draft_add_category(draft, name, name_bytes)) return true;
        const uint32_t value = name_find(unicode_binary_names, name, name_bytes);
        if (value == UINT32_MAX) return false;
        draft_add_streams(draft, UNICODE_BINARIES_FIRST + value, 1);
        return true;
    }
    const uint8_t *value_name = &name[equals + 1U];
    const uint32_t value_bytes = name_bytes - equals - 1U;
    static const char kinds[] = "gc,General_Category;sc,Script;scx,Script_Extensions;";
    const uint32_t kind = name_find(kinds, name, equals);
    if (kind == 0) return draft_add_category(draft, value_name, value_bytes);
    if (kind == UINT32_MAX) return false;
    const uint32_t script = name_find(unicode_script_names, value_name, value_bytes);
    if (script == UINT32_MAX) return false;
    const uint32_t stream = kind == 1 ? UNICODE_SCRIPTS_FIRST + script
                                      : unicode_script_extensions[script];
    draft_add_streams(draft, stream, 1);
    return true;
}

// Without the flag `u`, JavaScript compares capitals and not folds. These letters are their own
// capital, or have one that is more than one letter, so they are alone. So are the ones of two
// units: it looks at each half, and none has another case.
static bool letter_is_alone(uint32_t letter) {
    BK_ASSERT(letter <= BK_PATTERN_POINT_MAX);
    if (letter < 0x17F) return false;
    if (letter > UINT16_MAX) return true;
    if (letter == 0x17F || letter == 0x3F4 || letter == 0x1E9E) return true;
    if (letter == 0x2126 || letter == 0x212A || letter == 0x212B) return true;
    if (letter >= 0x1F80 && letter <= 0x1FAF) return true;
    static const uint16_t others[] = {0x390, 0x3B0, 0x1FB3, 0x1FBC, 0x1FC3, 0x1FCC, 0x1FD3, 0x1FE3,
        0x1FF3, 0x1FFC, 0xFB05, 0xFB06};
    for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        // Only what was not answered before.
        BK_ASSERT(others[index] > 0x17F);
        BK_ASSERT(others[index] < 0x1F80 || others[index] > 0x1FAF);
        if (letter == others[index]) return true;
    }
    return false;
}

bool bk_set_letters_are_same(uint32_t left, uint32_t right, bool is_unicode) {
    BK_ASSERT(left <= BK_PATTERN_POINT_MAX);
    BK_ASSERT(right <= BK_PATTERN_POINT_MAX);
    if (left == right) return true;
    if (!is_unicode && (letter_is_alone(left) || letter_is_alone(right))) return false;
    return bk_fold(left) == bk_fold(right);
}

// Whether one of the first `count` ranges, which are sorted, has a letter.
static bool draft_has_any(
    const bk_set_draft *draft, uint32_t count, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    uint32_t low = 0;
    uint32_t high = count;
    BK_ASSERT(count <= draft->count);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (draft->ranges[middle].last < first) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= count);
    return low < count && draft->ranges[low].first <= last;
}

static bool draft_has(const bk_set_draft *draft, uint32_t count, uint32_t letter) {
    return draft_has_any(draft, count, letter, letter);
}

// A letter is a fold, or it has one. So first come the folds of what is there, and then everything
// that has those folds.
static void draft_add_pairs(bk_set_draft *draft, bool to_folds, bool is_unicode) {
    bk_set_draft_sort(draft);
    const uint32_t count = draft->count;
    const uint32_t runs = bk_fold_runs_count();
    BK_ASSERT(runs > 0);
    BK_ASSERT(count > 0);
    const uint32_t letter_last = draft->ranges[count - 1U].last;
    for (uint32_t index = 0; index < runs; index += 1) {
        const bk_fold_run run = bk_fold_run_at(index);
        BK_ASSERT(run.step > 0);
        // Most sets have a few letters, and nothing of most runs. These are in order.
        if (to_folds && run.first > letter_last) break;
        const uint32_t distance = to_folds ? 0 : run.distance;
        if (!draft_has_any(draft, count, run.first + distance, run.last + distance)) continue;
        for (uint32_t letter = run.first; letter <= run.last; letter += run.step) {
            const uint32_t fold = letter + run.distance;
            const uint32_t from = to_folds ? letter : fold;
            const uint32_t to = to_folds ? fold : letter;
            if (!draft_has(draft, count, from) || draft_has(draft, count, to)) continue;
            if (!is_unicode && (letter_is_alone(letter) || letter_is_alone(fold))) continue;
            bk_set_draft_add(draft, to, to);
        }
    }
}

void bk_set_draft_add_cases(bk_set_draft *draft, bool is_unicode) {
    BK_ASSERT(draft->count <= draft->count_max);
    if (draft->count == 0) return;
    if (draft->count == 1 && draft->ranges[0].first == draft->ranges[0].last) {
        // One letter is what there is most of the time.
        const uint32_t letter = draft->ranges[0].first;
        uint32_t letters[BK_FOLD_LETTERS_MAX];
        const uint32_t count = bk_fold_letters(letter, letters);
        if (!is_unicode && letter_is_alone(letter)) return;
        for (uint32_t index = 0; index < count; index += 1) {
            if (!is_unicode && letter_is_alone(letters[index])) continue;
            bk_set_draft_add(draft, letters[index], letters[index]);
        }
        return;
    }
    draft_add_pairs(draft, true, is_unicode);
    draft_add_pairs(draft, false, is_unicode);
    BK_ASSERT(draft->count > 0);
}
