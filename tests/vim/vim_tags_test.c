// `it` and `at`, compared with a slow and simple model, in texts that are in many pieces.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 512U
/// So long that the tags near the cursor are looked for before the ones of all the text.
#define TEXT_LONG 6000U
#define TAGS_MAX 4096U

typedef struct model_tag {
    uint32_t start;
    uint32_t end;
    char name[16];
    bool closes;
    bool is_used;  // It has its pair, or it was inside of one.
    uint32_t pair; // The one that closes it, or zero.
} model_tag;

static char model_small(char letter) {
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

static bool model_is_name(char letter) {
    const char small = model_small(letter);
    return small != 0 && strchr("abcdefghijklmnopqrstuvwxyz0123456789-:_.", small) != NULL;
}

/// Whether a quote comes after a `=`, with blanks between them or not.
static bool model_is_value(const char *text, uint32_t at) {
    while (at > 0 && strchr(" \n", text[at - 1U]) != NULL) at -= 1;
    return at > 0 && text[at - 1U] == '=';
}

/// The quote that closes a value, or zero. A blank, a `/` or a `>` comes after it.
static uint32_t model_value_end(const char *text, uint32_t at) {
    const char *closes = strchr(text + at + 1U, text[at]);
    if (closes == NULL || closes[1] == 0 || strchr(" \n/>", closes[1]) == NULL) return 0;
    return (uint32_t)(closes - text);
}

/// The `>` of a tag, or zero. If its quotes make no sense, it is the first one.
static uint32_t model_end(const char *text, uint32_t start, uint32_t from) {
    bool has_sign = false; // A `<` in a value.
    uint32_t at = from;
    for (; text[at] != 0 && text[at] != '<' && text[at] != '>'; at += 1) {
        if ((text[at] != '"' && text[at] != '\'') || !model_is_value(text, at)) continue;
        const uint32_t end = model_value_end(text, at);
        if (end == 0) break;
        for (; at < end; at += 1) has_sign = has_sign || text[at] == '<';
    }
    if (text[at] == '>' && (!has_sign || at - start < 1024U)) return at;
    at = from + (uint32_t)strcspn(text + from, "<>");
    return text[at] == '>' ? at : 0;
}

static uint32_t model_tags(const char *text, model_tag *tags) {
    uint32_t count = 0;
    for (uint32_t at = 0; text[at] != 0; at += 1) {
        if (text[at] != '<') continue;
        model_tag tag = {.start = at, .closes = text[at + 1U] == '/'};
        uint32_t end = at + (tag.closes ? 2U : 1U);
        uint32_t size = 0;
        while (model_is_name(text[end])) tag.name[size++] = model_small(text[end++]);
        if (size == 0) continue;
        end = model_end(text, at, end);
        if (end == 0 || (!tag.closes && text[end - 1U] == '/')) continue;
        tag.end = end + 1U;
        TEST_CHECK(count < TAGS_MAX);
        tags[count++] = tag;
        at = end;
    }
    return count;
}

/// Each tag that closes goes back to the last one that is open with its name, and all the ones
/// between them are left alone. Only the ones that close before a place, or all of them.
static void model_pairs(model_tag *tags, uint32_t count, uint32_t before) {
    for (uint32_t at = 0; at < count; at += 1) {
        tags[at].is_used = false;
        tags[at].pair = 0;
    }
    for (uint32_t at = 0; at < count && tags[at].start < before; at += 1) {
        if (!tags[at].closes) continue;
        uint32_t open = at;
        while (open > 0) {
            const model_tag *one = &tags[open - 1U];
            if (!one->closes && !one->is_used && strcmp(one->name, tags[at].name) == 0) break;
            open -= 1;
        }
        if (open == 0) continue;
        open -= 1;
        for (uint32_t inside = open; inside < at; inside += 1) tags[inside].is_used = true;
        tags[open].pair = at;
    }
}

/// Where the tags are counted from: over the blanks of the indentation, and before the tag that
/// closes there.
static uint32_t model_from(const char *text, const model_tag *tags, uint32_t count, uint32_t at) {
    uint32_t start = at;
    while (start > 0 && text[start - 1U] == ' ') start -= 1;
    if (start == 0 || text[start - 1U] == '\n') {
        while (text[at] == ' ') at += 1;
    }
    for (uint32_t tag = 0; tag < count; tag += 1) {
        if (tags[tag].start > at || at >= tags[tag].end) continue;
        return tags[tag].closes ? tags[tag].start : tags[tag].end;
    }
    return at;
}

/// As Vim: the last tags that are open at a place, as many as `wanted`. The one that is left, or
/// the first one around it that closes after the area, has the pair.
static bool model_find(
    const char *text, bool is_around, uint32_t wanted, uint32_t *anchor, uint32_t *cursor) {
    static model_tag tags[TAGS_MAX];
    const uint32_t count = model_tags(text, tags);
    const uint32_t low = *anchor < *cursor ? *anchor : *cursor;
    const uint32_t last = *anchor < *cursor ? *cursor : *anchor;
    const uint32_t from = low == last ? model_from(text, tags, count, low) : low;
    uint32_t open[TAGS_MAX] = {0};
    uint32_t left = 0;
    model_pairs(tags, count, from);
    for (uint32_t at = 0; at < count && tags[at].start < from; at += 1) {
        if (!tags[at].closes && !tags[at].is_used) open[left++] = at;
    }
    if (left < wanted) return false;
    left -= wanted - 1U;
    model_pairs(tags, count, UINT32_MAX);
    for (; left > 0; left -= 1) {
        const model_tag *one = &tags[open[left - 1U]];
        if (one->pair == 0 || (low != last && tags[one->pair].start < last)) continue;
        const model_tag *other = &tags[one->pair];
        const bool is_empty = one->end == other->start;
        // What was selected already goes with its tags.
        const bool is_same = one->end == low && (other->start == last + 1U || is_empty);
        const uint32_t start = is_around || is_same ? one->start : one->end;
        const uint32_t end = is_around || is_same ? other->end : other->start;
        *anchor = start;
        *cursor = end > start ? end - 1U : start;
        return true;
    }
    return false;
}

static void random_text(test_random *random, char *text, uint32_t count) {
    static const char *const parts[] = {"<a>", "</a>", "<b>", "</b>", "<a x=1>", "<br/>", "<br>",
        "</ab>", "<ab>", "<", ">", "</", "x", " y ", "\n", "</a >", "<a-b:c>", "</a-b:c>", "<>",
        "<A>", "</B>", "</AB>", "<b y=\">\">", "<a x='<b>'>", "<a x=\"</a>\"/>", "<a x = \"", "\"",
        "\" ", "='", "'"};
    text[0] = 0;
    for (uint32_t part = 0; part < count; part += 1) {
        test_text_add(
            text, TEXT_LONG, parts[test_random_next(random) % (sizeof(parts) / sizeof(parts[0]))]);
    }
    test_text_add(text, TEXT_LONG, ".");
}

/// Writes a text in many edits, so that its pieces are of a few letters.
static void write_in_pieces(const vim_world *world, test_random *random, const char *text) {
    const uint32_t size = (uint32_t)strlen(text);
    bool is_there[TEXT_MAX] = {false};
    for (uint32_t left = size; left > 0;) {
        uint32_t at = test_random_next(random) % size;
        while (is_there[at]) at = (at + 1U) % size;
        uint32_t before = 0;
        for (uint32_t index = 0; index < at; index += 1) before += is_there[index] ? 1U : 0U;
        uint32_t bytes = 0;
        for (; bytes < 3 && at + bytes < size && !is_there[at + bytes]; bytes += 1) {
            is_there[at + bytes] = true;
        }
        const blk_edit edit = {.start = before,
            .end = before,
            .text = (const uint8_t *)text + at,
            .text_bytes = bytes};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(world->document, &command, NULL) == BLK_OK);
        left -= bytes;
    }
}

/// Whether there is such a pair.
static bool check_key(vim_world *world, const char *text, const char *key, bool is_around,
    uint32_t count, uint32_t *places) {
    uint32_t anchor = places[0];
    uint32_t cursor = places[1];
    const bool is_found = model_find(text, is_around, count, &anchor, &cursor);
    TEST_CHECK(vim_world_keys(world, key) == BLK_OK);
    const blk_vim_state state = vim_world_state(world);
    if (state.anchor != anchor || state.cursor != cursor) {
        (void)printf("%s from %u to %u in:\n%s\n", key, places[0], places[1], text);
        (void)printf("%u to %u, and the model %u to %u\n", (unsigned)state.anchor,
            (unsigned)state.cursor, anchor, cursor);
    }
    TEST_CHECK(state.anchor == anchor);
    TEST_CHECK(state.cursor == cursor);
    places[0] = anchor;
    places[1] = cursor;
    return is_found;
}

/// Some objects from a place, each one from the area of the one before. How many there were.
static uint32_t check_place(
    vim_world *world, test_random *random, const char *text, uint32_t place) {
    static const char *const keys[] = {"it", "at", "2it", "2at", "3it", "9at"};
    static const uint32_t counts[] = {1, 1, 2, 2, 3, 9};
    uint32_t found = 0;
    char go[32];
    // In a line break there is no letter, so it goes to the one before.
    (void)snprintf(go, sizeof(go), "<Esc>%ugov", place + 1U);
    TEST_CHECK(vim_world_keys(world, go) == BLK_OK);
    const uint32_t cursor = (uint32_t)vim_world_state(world).cursor;
    uint32_t places[2] = {cursor, cursor};
    for (uint32_t step = 0; step < 3; step += 1) {
        const uint32_t key = test_random_next(random) % 6U;
        const bool is_around = key % 2U == 1U;
        if (check_key(world, text, keys[key], is_around, counts[key], places)) found += 1;
    }
    return found;
}

static void any_tags_are_as_in_the_model(void) {
    test_random random = {.state = 245};
    uint32_t found = 0;
    for (uint32_t run = 0; run < 1000; run += 1) {
        char text[TEXT_LONG];
        random_text(&random, text, test_random_next(&random) % 40U);
        const uint32_t size = (uint32_t)strlen(text);
        TEST_CHECK(size > 0);
        vim_world world;
        vim_world_open(&world, vim_piece(""), 0, (vim_world_size){0});
        write_in_pieces(&world, &random, text);
        for (uint32_t again = 0; again < 8; again += 1) {
            found += check_place(&world, &random, text, test_random_next(&random) % size);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(found > 2000);
}

/// The answer is the one of the whole text, also where the pair or what closes it is far away.
static void any_tags_of_a_long_text_are_as_in_the_model(void) {
    test_random random = {.state = 528};
    uint32_t found = 0;
    for (uint32_t run = 0; run < 100; run += 1) {
        static char text[TEXT_LONG];
        random_text(&random, text, 900);
        const uint32_t size = (uint32_t)strlen(text);
        TEST_CHECK(size > 3000 && size < TEXT_LONG);
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.work_bytes = 262144});
        for (uint32_t again = 0; again < 8; again += 1) {
            const uint32_t place = size - 1U - (test_random_next(&random) % 1500U);
            found += check_place(&world, &random, text, place);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(found > 400);
}

/// The first `<` near the cursor may be the one of a value, which opens nothing.
static void it_may_start_to_read_in_a_value(void) {
    enum { BEFORE = 2000, NEAR = 128 };
    static char text[TEXT_LONG];
    (void)memset(text, '.', BEFORE);
    test_text_add(text, sizeof(text), "<p x=\"<b><b><b>\">");
    while (strlen(text) < BEFORE + NEAR + 64U) test_text_add(text, sizeof(text), "<i>.</i>");
    const uint32_t dots = (uint32_t)strlen(text);
    (void)memset(text + dots, '.', 64);
    test_text_add(text, sizeof(text), "</b></p>");
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.work_bytes = 262144});
    test_random random = {.state = 1};
    uint32_t found = 0;
    // The text before is of so many bytes that it starts at each one of the value.
    for (uint32_t at = dots; at < dots + 64U; at += 1) {
        uint32_t places[2] = {at, at};
        char go[32];
        (void)snprintf(go, sizeof(go), "<Esc>%ugov", at + 1U);
        TEST_CHECK(vim_world_keys(&world, go) == BLK_OK);
        if (check_key(&world, text, "it", false, 1, places)) found += 1;
        found += check_place(&world, &random, text, BEFORE + NEAR + (at - dots));
    }
    TEST_CHECK(found > 100);
    vim_world_close(&world);
}

/// The pair at the cursor closes before the end of the area, and the one around it opens far away.
static void an_area_may_need_a_pair_that_is_far(void) {
    static char text[TEXT_LONG];
    enum { FAR = 3000 };
    test_text_add(text, sizeof(text), "<p>");
    (void)memset(text + 3, '.', FAR - 3U);
    test_text_add(text, sizeof(text), "<b>ab</b>cd</p>");
    uint32_t places[2] = {FAR + 3U, FAR + 10U};
    char go[32];
    (void)snprintf(go, sizeof(go), "%ugov7l", places[0] + 1U);
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.work_bytes = 65536});
    TEST_CHECK(vim_world_keys(&world, go) == BLK_OK);
    TEST_CHECK(check_key(&world, text, "it", false, 1, places));
    TEST_CHECK(places[0] == 3 && places[1] == FAR + 10U);
    vim_world_close(&world);
}

/// The room is for the tags that are open, and not for the text.
static void a_long_text_needs_little_room(void) {
    static const char *const lines[] = {"<b>x</b>\n", "plain text\n"};
    enum { TEXT_BYTES = 2000000, WORK_BYTES = 65536 };
    char *text = malloc(TEXT_BYTES + 64U);
    TEST_CHECK(text != NULL);
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        const size_t line = strlen(lines[kind]);
        size_t at = 0;
        while (at + line < TEXT_BYTES / 2U) {
            (void)memcpy(text + at, lines[kind], line);
            at += line;
        }
        const size_t middle = at;
        (void)memcpy(text + at, "<i>a</i>\n", 9);
        at += 9;
        while (at + line < TEXT_BYTES) {
            (void)memcpy(text + at, lines[kind], line);
            at += line;
        }
        text[at] = 0;
        vim_world world;
        vim_world_open(&world, vim_piece(text), middle + 3U,
            (vim_world_size){.document_bytes = 2U * TEXT_BYTES, .work_bytes = WORK_BYTES});
        TEST_CHECK(vim_world_keys(&world, "citb<Esc>") == BLK_OK);
        TEST_CHECK(vim_world_state(&world).cursor == middle + 3U);
        uint8_t now[9];
        uint64_t bytes = 0;
        TEST_CHECK(blk_text_read(blk_document_text(world.document), middle, now, sizeof(now),
                       &bytes) == BLK_OK);
        TEST_CHECK(bytes == sizeof(now) && memcmp(now, "<i>b</i>\n", sizeof(now)) == 0);
        vim_world_close(&world);
    }
    free(text);
}

/// A tag ends before 1,024 bytes after the first `<` of a value, and without one a value has no
/// end.
static void a_value_may_be_long(void) {
    static const struct {
        const char *before;
        uint32_t letters;
        bool is_value;
    } cases[] = {{"<p x=\"< ", 1014, true}, {"<p x=\"< ", 1015, false}, {"<p x=\"", 5000, true}};
    char text[6000];
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        char fill[5001];
        (void)memset(fill, 'v', sizeof(fill));
        fill[cases[index].letters] = 0;
        // The first `>` is of the value, if it has one.
        (void)snprintf(text, sizeof(text), "%s%s\">a</p>", cases[index].before, fill);
        model_tag tags[TAGS_MAX];
        TEST_CHECK(model_tags(text, tags) == (cases[index].is_value ? 2U : 1U));
        const size_t inside = strlen(text) - strlen("a</p>");
        vim_world world;
        vim_world_open(&world, vim_piece(text), inside, (vim_world_size){.work_bytes = 65536});
        TEST_CHECK(vim_world_keys(&world, "dit") == BLK_OK);
        const uint64_t bytes = blk_text_end(blk_document_text(world.document)).byte;
        TEST_CHECK(bytes == strlen(text) - (cases[index].is_value ? 1U : 0U));
        vim_world_close(&world);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_value_may_be_long),
        TEST_CASE(any_tags_are_as_in_the_model),
        TEST_CASE(any_tags_of_a_long_text_are_as_in_the_model),
        TEST_CASE(it_may_start_to_read_in_a_value), TEST_CASE(an_area_may_need_a_pair_that_is_far),
        TEST_CASE(a_long_text_needs_little_room)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
