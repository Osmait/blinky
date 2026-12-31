// A pattern that an app runs by itself, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/grapheme.h"
#include "base/utf8.h"
#include "odd.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct pattern_world {
    app_memory memory;
    blk_document *document;
    blk_pattern *pattern;
    blk_range groups[BLK_PATTERN_GROUPS_MAX];
    uint32_t count;
} pattern_world;

static void world_open(pattern_world *world, const char *text) {
    *world = (pattern_world){0};
    const blk_allocator allocator = app_allocator(&world->memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1024};
    TEST_CHECK(blk_document_create(&options, &world->document) == BLK_OK);
    TEST_CHECK(blk_pattern_create(&allocator, &world->pattern) == BLK_OK);
}

static void world_close(pattern_world *world) {
    blk_pattern_destroy(world->pattern);
    blk_document_destroy(world->document);
    TEST_CHECK(world->memory.alive == 0);
}

static blk_result world_set(pattern_world *world, const char *source, uint32_t flags) {
    return blk_pattern_set(world->pattern, (const uint8_t *)source, strlen(source), flags);
}

static blk_result world_find(pattern_world *world, uint64_t from) {
    return blk_pattern_find(
        world->pattern, blk_document_text(world->document), from, world->groups, &world->count);
}

static void world_is(const pattern_world *world, uint32_t group, uint64_t start, uint64_t end) {
    TEST_CHECK(group < world->count);
    TEST_CHECK(world->groups[group].start == start);
    TEST_CHECK(world->groups[group].end == end);
}

static void it_finds_from_a_place(void) {
    static pattern_world world;
    world_open(&world, "one two\nOne three");
    TEST_CHECK(world_set(&world, "(o)(x)?ne", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    TEST_CHECK(world.count == 3);
    world_is(&world, 0, 0, 3);
    world_is(&world, 1, 0, 1);
    world_is(&world, 2, UINT64_MAX, UINT64_MAX);
    TEST_CHECK(world_find(&world, 1) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world.count == 0);
    TEST_CHECK(world_set(&world, "^one$|^one", BLK_PATTERN_IGNORES_CASE) == BLK_OK);
    TEST_CHECK(world_find(&world, 1) == BLK_NOTHING_TO_DO);
    const uint32_t lines = BLK_PATTERN_IGNORES_CASE | BLK_PATTERN_LINES;
    TEST_CHECK(world_set(&world, "^one", lines) == BLK_OK);
    TEST_CHECK(world_find(&world, 1) == BLK_OK);
    world_is(&world, 0, 8, 11);
    // What is before the place can be seen, and the end of the text is a place.
    TEST_CHECK(world_set(&world, "(?<=ee)", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 17) == BLK_OK);
    world_is(&world, 0, 17, 17);
    TEST_CHECK(world_set(&world, "o.O", BLK_PATTERN_DOT_ALL) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 6, 9);
    world_close(&world);
}

// `e` and U+0301 are one letter, and so are two emoji that are joined.
static void it_may_take_whole_letters(void) {
    static pattern_world world;
    world_open(&world, "ae\xCC\x81o \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7");
    const uint32_t flags = BLK_PATTERN_UNICODE | BLK_PATTERN_WHOLE_LETTERS;
    TEST_CHECK(world_set(&world, "[e]", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 1, 4);
    TEST_CHECK(world_find(&world, 4) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_set(&world, "e", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_set(&world, "e", BLK_PATTERN_UNICODE) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    // Giving letters back, and looking at the ones before.
    TEST_CHECK(world_set(&world, "([^]+)[^]o", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 1, 0, 1);
    TEST_CHECK(world_set(&world, "(?<=[e])o", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 4, 5);
    TEST_CHECK(world_set(&world, ".$", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 6, 17);
    world_close(&world);
}

// Digits are of one kind, letters of another, and what `context` says is of none.
static uint32_t kind_of(void *context, uint32_t letter) {
    const uint32_t *none = context;
    if (letter == *none) return 0;
    if (letter >= '0' && letter <= '9') return 1;
    return letter >= 'a' && letter <= 'z' ? 2U : 0U;
}

// Whether a letter starts at a place, going over all of them.
static bool place_is_whole(const uint8_t *text, uint32_t size, uint32_t place) {
    bk_grapheme state = {0};
    for (uint32_t at = 0; at < size;) {
        const bool is_start = bk_grapheme_next(&state, bk_utf8_point(&text[at])) || at == 0;
        if (at == place) return is_start;
        at += bk_utf8_letter_bytes(&text[at], size - at);
    }
    return place == size;
}

// What a pattern finds with whole letters does not start in the middle of one if it is empty.
static void nothing_is_found_inside_of_a_letter(void) {
    static const char *const sources[] = {"(?![^\\n])", "(?![^])", "(?:\\n|(?![^]))", "x*",
        "(?=[^])", "(?<=[^])", "(?<![^])", "(?!a)", "()", "$", "\\b", "\\B", "\\<", "\\>"};
    static const char *const words[] = {
        "a", " ", "\n", "\xF0\x9F\x87\xAA", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"};
    const uint32_t flags = BLK_PATTERN_LINES | BLK_PATTERN_UNICODE | BLK_PATTERN_WHOLE_LETTERS |
                           BLK_PATTERN_WORDS;
    test_random random = {.state = 2};
    uint32_t none = 'x';
    uint32_t empty = 0;
    for (uint32_t run = 0; run < 2000; run += 1) {
        char text[256];
        uint32_t size = 0;
        for (uint32_t piece = 0; piece < 8; piece += 1) {
            const char *word = odd_word(words, 5, test_random_next(&random));
            const uint32_t bytes = (uint32_t)strlen(word);
            // How a line ends is of the document, and not of the letters.
            if (strchr(word, '\r') != NULL || size + bytes >= sizeof(text)) continue;
            memcpy(text + size, word, bytes);
            size += bytes;
        }
        text[size] = 0;
        static pattern_world world;
        world_open(&world, text);
        blk_pattern_words_set(world.pattern, kind_of, &none);
        TEST_CHECK(world_set(&world, sources[run % (sizeof(sources) / sizeof(sources[0]))],
                       flags) == BLK_OK);
        uint64_t from = 0;
        while (from <= size && world_find(&world, from) == BLK_OK) {
            const blk_range found = world.groups[0];
            if (found.start == found.end) {
                TEST_CHECK(place_is_whole((const uint8_t *)text, size, (uint32_t)found.start));
                empty += 1;
            }
            from = found.end > found.start ? found.end : found.start + 1U;
            while (from < size && bk_utf8_is_tail((uint8_t)text[from])) from += 1;
        }
        world_close(&world);
    }
    TEST_CHECK(empty > 2000);
}

// Where a pattern of one place is, with a sign in each one.
static void words_are(pattern_world *world, const char *text, const char *places) {
    uint32_t at = 0;
    for (uint32_t index = 0; index < strlen(places); index += 1) {
        const bool is_there = places[index] == '^';
        if (!is_there) continue;
        TEST_CHECK(world_find(world, at) == BLK_OK);
        world_is(world, 0, index, index);
        at = index + 1U;
        while (at < strlen(text) && ((uint8_t)text[at] & 0xC0U) == 0x80U) at += 1;
    }
    TEST_CHECK(at > strlen(text) || world_find(world, at) == BLK_NOTHING_TO_DO);
}

static void the_app_says_what_a_word_is(void) {
    static pattern_world world;
    static const char text[] = "ab12 e\xCC\x81z,x";
    uint32_t none = 'x';
    world_open(&world, text);
    TEST_CHECK(world_set(&world, "\\<", BLK_PATTERN_WORDS) == BLK_INVALID); // There are no kinds.
    blk_pattern_words_set(world.pattern, kind_of, &none);
    TEST_CHECK(world_set(&world, "\\<", BLK_PATTERN_WORDS) == BLK_OK);
    words_are(&world, text, "^ ^  ^  ^");
    TEST_CHECK(world_set(&world, "\\>", BLK_PATTERN_WORDS) == BLK_OK);
    words_are(&world, text, "  ^ ^ ^  ^");
    // The mark goes with its letter.
    const uint32_t whole = BLK_PATTERN_WORDS | BLK_PATTERN_WHOLE_LETTERS | BLK_PATTERN_UNICODE;
    TEST_CHECK(world_set(&world, "\\<", whole) == BLK_OK);
    words_are(&world, text, "^ ^  ^");
    TEST_CHECK(world_set(&world, "\\>", whole) == BLK_OK);
    words_are(&world, text, "  ^ ^    ^");
    none = 'a'; // It asks each time.
    TEST_CHECK(world_set(&world, "\\<.", whole) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 1, 2);
    // Without the flag it is only a letter, and with `u` an error.
    TEST_CHECK(world_set(&world, "\\<", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_set(&world, "\\<", BLK_PATTERN_UNICODE) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "\\<", whole) == BLK_OK);
    blk_pattern_words_set(world.pattern, NULL, NULL);
    TEST_CHECK(world_find(&world, 0) == BLK_INVALID);
    world_close(&world);
}

// The number of `(?<3=` is how far back the start may be.
static void a_look_behind_may_have_a_limit(void) {
    static pattern_world world;
    static const struct {
        const char *source;
        uint64_t start; // Or UINT64_MAX.
    } cases[] = {{"(?<3=foo)b", 3}, {"(?<2=foo)b", UINT64_MAX}, {"(?<0=foo)b", 3},
        {"(?<65535=foo)b", 3}, {"(?<2!foo)b", 3}, {"(?<3!foo)b", UINT64_MAX},
        {"(?<1=\xC3\xA9)c", 6}, {"(?<4=f.*)c", UINT64_MAX}, {"(?<6=f.*)c", 6},
        // Another way that is near enough.
        {"(?<2=foo|oo)b", 3}, {"(?<1=f?o*)b", 3}};
    world_open(&world, "foob\xC3\xA9"
                       "c");
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        TEST_CHECK(world_set(&world, cases[index].source, BLK_PATTERN_LOOK_LIMITS) == BLK_OK);
        const bool is_found = world_find(&world, 0) == BLK_OK;
        TEST_CHECK(is_found == (cases[index].start != UINT64_MAX));
        if (is_found) TEST_CHECK(world.groups[0].start == cases[index].start);
    }
    TEST_CHECK(world_set(&world, "(?<3>foo)b", BLK_PATTERN_LOOK_LIMITS) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "(?<a>foo)b", BLK_PATTERN_LOOK_LIMITS) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_close(&world);
    // Not farther than the line before.
    world_open(&world, "a\nb\nc");
    TEST_CHECK(world_set(&world, "(?<=b\\n)c", BLK_PATTERN_LOOK_LIMITS) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    TEST_CHECK(world_set(&world, "(?<=a\\nb\\n)c", BLK_PATTERN_LOOK_LIMITS) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_set(&world, "(?<=a\\nb\\n)c", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    TEST_CHECK(world_set(&world, "(?<3=foo)b", 0) == BLK_INVALID); // As in JavaScript.
    world_close(&world);
}

// What goes before is a part of the text as any other: it finds the same as in a document that has
// it all.
static void what_goes_before_is_of_the_text(void) {
    static const char *const sources[] = {"^b", "\\<b", "\\>", "(?<=(b.*))a", "(?<=^(.*))b",
        "(?<!a)b", "(a)(?=\\n)|(?<=(\\n))b", "(?<![^])", "(?<=(b)a*)\\1", "(?<=(.)(.*))\\2", "[a]",
        "$", "(?<=\\1(a+))b", "."};
    static const char *const words[] = {
        "a", "b", "\n", "ab", "aaa", "e\xCC\x81", "\xCC\x81", "\xC3\xB1"};
    const uint32_t flags = BLK_PATTERN_LINES | BLK_PATTERN_UNICODE | BLK_PATTERN_WHOLE_LETTERS |
                           BLK_PATTERN_WORDS;
    test_random random = {.state = 809};
    uint32_t none = 'x';
    uint32_t found = 0;
    for (uint32_t run = 0; run < 3000; run += 1) {
        char parts[3][128] = {{0}}; // What goes away, what is before, and the rest.
        for (uint32_t part = 0; part < 3; part += 1) {
            for (uint32_t count = test_random_next(&random) % 9U; count > 0; count -= 1) {
                test_text_add(parts[part], 128, words[test_random_next(&random) % 8U]);
            }
        }
        char split[256] = {0};
        char whole[256] = {0};
        test_text_add(split, 256, parts[0]);
        test_text_add(split, 256, parts[2]);
        test_text_add(whole, 256, parts[1]);
        test_text_add(whole, 256, parts[2]);
        static pattern_world one;
        static pattern_world other;
        world_open(&one, split);
        world_open(&other, whole);
        blk_pattern_words_set(one.pattern, kind_of, &none);
        blk_pattern_words_set(other.pattern, kind_of, &none);
        const char *source = sources[run % (sizeof(sources) / sizeof(sources[0]))];
        TEST_CHECK(world_set(&one, source, flags) == BLK_OK);
        TEST_CHECK(world_set(&other, source, flags) == BLK_OK);
        const blk_pattern_before before = {
            .text = {.text = (const uint8_t *)parts[1], .text_bytes = strlen(parts[1])},
            .start = strlen(parts[0])};
        for (uint64_t from = 0; from <= strlen(whole) + 1U; from += 1) {
            const blk_result result = blk_pattern_find_after(one.pattern,
                blk_document_text(one.document), &before, from, one.groups, &one.count);
            TEST_CHECK(result == world_find(&other, from));
            TEST_CHECK(one.count == other.count);
            TEST_CHECK(memcmp(one.groups, other.groups, one.count * sizeof(blk_range)) == 0);
            if (result == BLK_OK) found += 1;
        }
        world_close(&one);
        world_close(&other);
    }
    TEST_CHECK(found > 3000);
}

static void what_is_asked_is_checked(void) {
    static pattern_world world;
    world_open(&world, "a\xC3\xB1o");
    TEST_CHECK(world_find(&world, 0) == BLK_INVALID); // There is no pattern yet.
    TEST_CHECK(world_set(&world, "", 0) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "a", 16) == BLK_UNSUPPORTED);
    TEST_CHECK(world_set(&world, "\xC3", 0) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "a", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 2) == BLK_INVALID); // Inside of a letter.
    TEST_CHECK(world_find(&world, 5) == BLK_INVALID);
    const blk_text *text = blk_document_text(world.document);
    const blk_piece good = {.text = (const uint8_t *)"\xC3\xB1", .text_bytes = 2};
    const blk_pattern_before bad = {.text = {.text = (const uint8_t *)"\xB1", .text_bytes = 1}};
    static const struct {
        uint64_t start;
        uint64_t from;
        blk_result result;
    } places[] = {{0, 0, BLK_OK}, {0, 1, BLK_INVALID}, {0, 2, BLK_OK}, {1, 2, BLK_NOTHING_TO_DO},
        {2, 2, BLK_INVALID}, {0, 4, BLK_INVALID}, {4, 2, BLK_NOTHING_TO_DO}, {4, 3, BLK_INVALID},
        {5, 2, BLK_INVALID}, {UINT64_MAX, 2, BLK_INVALID}, {0, UINT64_MAX, BLK_INVALID}};
    for (uint32_t index = 0; index < sizeof(places) / sizeof(places[0]); index += 1) {
        const blk_pattern_before before = {.text = good, .start = places[index].start};
        TEST_CHECK(blk_pattern_find_after(world.pattern, text, &before, places[index].from,
                       world.groups, &world.count) == places[index].result);
    }
    TEST_CHECK(blk_pattern_find_after(world.pattern, text, &bad, 1, world.groups, &world.count) ==
               BLK_INVALID);
    TEST_CHECK(world_set(&world, "(", 0) == BLK_INVALID);
    TEST_CHECK(world_find(&world, 0) == BLK_INVALID); // Nor after one that is wrong.
    static char large[(1U << 16U) + 2U];
    memset(large, 'a', sizeof(large) - 1U);
    TEST_CHECK(world_set(&world, large, 0) == BLK_LIMIT_REACHED);
    blk_allocator allocator = app_allocator(&world.memory);
    blk_pattern *other = NULL;
    world.memory.fails_at = world.memory.allocations + 1U;
    TEST_CHECK(blk_pattern_create(&allocator, &other) == BLK_OUT_OF_MEMORY);
    world.memory.fails_at = 0;
    allocator.release = NULL;
    TEST_CHECK(blk_pattern_create(&allocator, &other) == BLK_INVALID);
    blk_pattern_destroy(NULL);
    world_close(&world);
}

static void a_letter_has_columns(void) {
    TEST_CHECK(blk_letter_columns('a') == 1);
    TEST_CHECK(blk_letter_columns(0xF1U) == 1);
    TEST_CHECK(blk_letter_columns(0x4E2DU) == 2);
    TEST_CHECK(blk_letter_columns(0xFF21U) == 2);
    TEST_CHECK(blk_letter_columns(0x1F600U) == 2);
    TEST_CHECK(blk_letter_columns(UINT32_MAX) == 1);
}

int main(void) {
    it_finds_from_a_place();
    it_may_take_whole_letters();
    nothing_is_found_inside_of_a_letter();
    the_app_says_what_a_word_is();
    a_look_behind_may_have_a_limit();
    what_goes_before_is_of_the_text();
    what_is_asked_is_checked();
    a_letter_has_columns();
    return 0;
}
