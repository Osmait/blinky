// Where the buttons of the box go, against a slow model: only to the matches that the box shows,
// also when there are more than it keeps, and only in the parts where it searches.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 64U
#define SESSIONS 500U
#define STEPS 6U

typedef struct box {
    view_world world;
    blk_finding *finding;
    test_random random;
} box;

typedef struct model {
    uint32_t matches_max;
    bool is_looping;
    char text[TEXT_MAX];
    const char *word;
    bool is_whole_word;
    blk_range matches[TEXT_MAX];
    uint32_t count;
    blk_range parts[3]; // As they are given.
    uint32_t parts_count;
} model;

static uint32_t draw(box *self, uint32_t below) {
    TEST_CHECK(below > 0);
    return test_random_next(&self->random) % below;
}

static void box_open(box *self, const char *text, uint32_t matches_max) {
    view_world_open(&self->world, text, NULL);
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .text_bytes_max = 64,
        .matches_max = matches_max,
        .scopes_max = 4,
        .edits_max = 8,
        .written_bytes_max = 64,
        .selections_max = 4};
    TEST_CHECK(blk_finding_create(&options, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->world.editor) == BLK_OK);
}

static void box_close(box *self) {
    blk_finding_destroy(self->finding);
    view_world_close(&self->world);
}

static void box_wait(box *self) {
    uint32_t calls = 0;
    while (blk_finding_step(self->finding, 16) == 0) {
        calls += 1;
        TEST_CHECK(calls < 100000);
    }
}

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void box_ask(box *self, const char *text, uint32_t flags) {
    const blk_finding_asked asked = {
        .size = sizeof(asked), .flags = flags, .text = piece(text), .replacement = piece("X")};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    box_wait(self);
}

static blk_finding_state box_state(const box *self) {
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    return state;
}

static void box_run(box *self, uint32_t command) {
    TEST_CHECK(blk_finding_do(self->finding, command, 0) == BLK_OK);
    box_wait(self);
    TEST_CHECK(box_state(self).result == BLK_OK);
}

static void box_select(box *self, uint64_t start, uint64_t end) {
    const blk_selection selection = {.anchor = start, .cursor = end};
    TEST_CHECK(blk_editor_select(self->world.editor, &selection, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_finding_moved(self->finding) == BLK_OK);
}

static blk_range box_selected(const box *self) {
    blk_selection found;
    TEST_CHECK(blk_editor_selections(self->world.editor, &found, 1) == 1);
    TEST_CHECK(found.anchor <= found.cursor);
    return (blk_range){.start = found.anchor, .end = found.cursor};
}

static void selection_is(box *self, uint64_t start, uint64_t end) {
    const blk_range found = box_selected(self);
    TEST_CHECK(found.start == start);
    TEST_CHECK(found.end == end);
}

static void text_is(box *self, const char *expected) {
    uint8_t text[2U * TEXT_MAX] = {0};
    uint64_t size = 0;
    const blk_text *now = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(now, 0, text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, (size_t)size) == 0);
}

// The end of a longer word is no match, wherever the cursor is (#464).
static void a_word_does_not_start_at_the_cursor(void) {
    for (uint32_t is_selected = 0; is_selected < 2; is_selected += 1) {
        box self;
        box_open(&self, "aaa a", 8);
        box_ask(&self, "a", BLK_FINDING_LOOPING | BLK_FINDING_WHOLE_WORD);
        box_select(&self, 2, 2U + is_selected);
        box_run(&self, BLK_FINDING_REPLACE);
        text_is(&self, "aaa a");
        selection_is(&self, 4, 5);
        box_run(&self, BLK_FINDING_REPLACE);
        text_is(&self, "aaa X");
        box_close(&self);
    }
}

// The first part has no match, and between the two there are others (#461).
static void nothing_goes_out_of_the_parts(void) {
    static const uint32_t limits[] = {1, 8};
    for (uint32_t index = 0; index < 2; index += 1) {
        box self;
        box_open(&self, "Z a a a", limits[index]);
        box_ask(&self, "a", BLK_FINDING_LOOPING);
        const blk_range scopes[] = {{.start = 0, .end = 1}, {.start = 6, .end = 7}};
        TEST_CHECK(blk_finding_scopes_set(self.finding, scopes, 2, 0) == BLK_OK);
        box_wait(&self);
        box_run(&self, BLK_FINDING_NEXT);
        selection_is(&self, 6, 7);
        box_select(&self, 4, 4);
        box_run(&self, BLK_FINDING_PREVIOUS);
        selection_is(&self, 6, 7);
        box_select(&self, 0, 0);
        box_run(&self, BLK_FINDING_REPLACE);
        text_is(&self, "Z a a a");
        selection_is(&self, 6, 7);
        box_run(&self, BLK_FINDING_REPLACE);
        text_is(&self, "Z a a X");
        box_run(&self, BLK_FINDING_REPLACE);
        text_is(&self, "Z a a X");
        box_close(&self);
    }
}

// From a match with no letters, Next and Previous go to the one beside it, and to the first or the
// last one after the ends: `^`, `$` and what looks like one of them are nothing else (#627).
// Without looping it stays, but when there are more than the ones in the list.
static blk_range beside(
    const blk_range *all, uint32_t count, uint32_t index, bool is_back, bool is_around) {
    TEST_CHECK(index < count);
    TEST_CHECK(all[index].start == all[index].end);
    if (!is_around && index == (is_back ? 0 : count - 1U)) return all[index];
    if (is_back) return all[index == 0 ? count - 1U : index - 1U];
    return all[index + 1U == count ? 0 : index + 1U];
}

static uint32_t box_matches(const box *self, blk_range *to) {
    uint32_t count = 0;
    while (blk_finding_match(self->finding, count, &to[count]) == BLK_OK) {
        count += 1;
        TEST_CHECK(count < TEXT_MAX);
    }
    return count;
}

static void nothing_with_an_anchor_is_skipped(void) {
    static const char *const patterns[] = {"(?=[^z])", "(?=\\$)", "(?=a)", "^|$", "^", "$",
        "^(?=a)", "$(?<=a)", "\\b", "\\B", "(?=[$^])", "(?<=[^a])", "(?=a$)", "(?<=^a)", "^$"};
    static const char *const texts[] = {
        "aaa", "$$$", "a$b\n\n^a", "\n\naa\n", "a \xF0\x9F\x98\x80 a\n\xC3\xB1", "ba ab"};
    static const uint32_t limits[] = {TEXT_MAX, 2, 1};
    enum { ALL = 15 * 6 * 3 };
    uint32_t steps = 0;
    for (uint32_t which = 0; which < 2U * ALL; which += 1) {
        static box self;
        static blk_range all[TEXT_MAX];
        const char *const pattern = patterns[which % ALL / 18U];
        const char *const text = texts[which / 3U % 6U];
        box_open(&self, text, TEXT_MAX);
        box_ask(&self, pattern, BLK_FINDING_REGEX);
        const uint32_t count = box_matches(&self, all);
        box_close(&self);
        box_open(&self, text, limits[which % 3U]);
        const bool is_looping = which < ALL;
        box_ask(&self, pattern, BLK_FINDING_REGEX | (is_looping ? BLK_FINDING_LOOPING : 0U));
        const bool is_around = is_looping || count > limits[which % 3U];
        for (uint32_t step = 0; step < 2U * count; step += 1) {
            const bool is_back = step % 2U == 1;
            const blk_range from = all[step / 2U];
            const blk_range to = beside(all, count, step / 2U, is_back, is_around);
            box_select(&self, from.start, from.end);
            box_run(&self, is_back ? BLK_FINDING_PREVIOUS : BLK_FINDING_NEXT);
            const blk_range found = box_selected(&self);
            if (found.start != to.start || found.end != to.end) {
                (void)printf("%s in \"%s\" with %u: %s from %u to %u, not %u\n", pattern, text,
                    limits[which % 3U], is_back ? "back" : "next", (uint32_t)from.start,
                    (uint32_t)found.start, (uint32_t)to.start);
                TEST_CHECK(false);
            }
            steps += 1;
        }
        box_close(&self);
    }
    TEST_CHECK(steps > 500);
}

static uint32_t box_ways(const box *self) {
    return box_state(self).flags & (BLK_FINDING_CAN_GO_NEXT | BLK_FINDING_CAN_GO_BACK);
}

// Without looping, where it may go is said by the cursor of now, and not by the match where the box
// was. With as many matches as fit in the list, none is out of it (#628).
static void without_looping_it_goes_from_the_cursor(void) {
    static const uint32_t limits[] = {8, 3};
    for (uint32_t index = 0; index < 2; index += 1) {
        box self;
        box_open(&self, "a a a", limits[index]);
        box_ask(&self, "a", 0);
        TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_GO, 2) == BLK_OK);
        TEST_CHECK(box_ways(&self) == BLK_FINDING_CAN_GO_BACK);
        box_run(&self, BLK_FINDING_NEXT);
        selection_is(&self, 4, 5);
        box_select(&self, 0, 0);
        TEST_CHECK(box_ways(&self) == BLK_FINDING_CAN_GO_NEXT);
        box_run(&self, BLK_FINDING_NEXT);
        selection_is(&self, 0, 1);
        box_run(&self, BLK_FINDING_PREVIOUS);
        selection_is(&self, 0, 1);
        box_select(&self, 5, 5);
        TEST_CHECK(box_ways(&self) == BLK_FINDING_CAN_GO_BACK);
        box_run(&self, BLK_FINDING_PREVIOUS);
        selection_is(&self, 4, 5);
        box_run(&self, BLK_FINDING_PREVIOUS);
        selection_is(&self, 2, 3);
        TEST_CHECK(box_ways(&self) == (BLK_FINDING_CAN_GO_NEXT | BLK_FINDING_CAN_GO_BACK));
        // Selecting all moves the cursor too, to the first one.
        box_run(&self, BLK_FINDING_NEXT);
        TEST_CHECK(box_ways(&self) == BLK_FINDING_CAN_GO_BACK);
        box_select(&self, 5, 5);
        box_run(&self, BLK_FINDING_SELECT_ALL);
        TEST_CHECK(box_ways(&self) == BLK_FINDING_CAN_GO_NEXT);
        box_close(&self);
    }
}

// The model ---------------------------------------------------------------------------------------

static bool ends_word(char letter) {
    return letter == ' ' || letter == '\n' || letter == '-';
}

static bool is_match(const model *self, blk_range part, uint64_t at) {
    const uint64_t end = at + strlen(self->word);
    if (end > part.end || memcmp(&self->text[at], self->word, (size_t)(end - at)) != 0)
        return false;
    if (!self->is_whole_word) return true;
    if (at > part.start && !ends_word(self->text[at - 1U])) return false;
    return end == part.end || ends_word(self->text[end]);
}

static void model_add(model *self, blk_range part) {
    for (uint64_t at = part.start; at < part.end;) {
        if (is_match(self, part, at)) {
            self->matches[self->count] = (blk_range){.start = at, .end = at + strlen(self->word)};
            self->count += 1;
            at += strlen(self->word);
        } else {
            at += 1;
        }
    }
}

// A part of several lines has them whole, without the last one if it only has its start.
static blk_range model_widen(const model *self, blk_range part) {
    const char *const text = self->text;
    if (memchr(&text[part.start], '\n', (size_t)(part.end - part.start)) == NULL) return part;
    while (part.start > 0 && text[part.start - 1U] != '\n') part.start -= 1;
    if (text[part.end - 1U] == '\n') {
        part.end -= 1;
        return part;
    }
    while (text[part.end] != 0 && text[part.end] != '\n') part.end += 1;
    return part;
}

// Up to three parts, that may be next to each other, and the matches that they have.
static void model_parts(box *of, model *self) {
    const uint32_t size = (uint32_t)strlen(self->text);
    blk_range parts[3] = {{0, 0}};
    uint32_t count = 0;
    uint32_t at = 0;
    while (count < 3 && at < size && draw(of, 4) != 0) {
        parts[count].start = at + draw(of, size - at);
        const uint32_t rest = size - (uint32_t)parts[count].start;
        parts[count].end = parts[count].start + draw(of, (rest < 12U ? rest : 12U) + 1U);
        at = (uint32_t)parts[count].end + draw(of, 3);
        count += 1;
    }
    (void)memcpy(self->parts, parts, sizeof(parts));
    self->parts_count = count;
    TEST_CHECK(blk_finding_scopes_set(of->finding, parts, count, 0) == BLK_OK);
    box_wait(of);
    // With whole lines, one may start before the ones that were before it.
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_range part = model_widen(self, parts[index]);
        uint32_t to = index;
        for (; to > 0 && parts[to - 1U].start > part.start; to -= 1) parts[to] = parts[to - 1U];
        parts[to] = part;
    }
    if (count == 0) model_add(self, (blk_range){.start = 0, .end = size});
    for (uint32_t index = 0; index < count; index += 1) {
        blk_range part = parts[index];
        while (index + 1U < count && parts[index + 1U].start < part.end &&
               parts[index + 1U].end > part.start) {
            index += 1;
            if (parts[index].end > part.end) part.end = parts[index].end;
        }
        model_add(self, part);
    }
}

// Whether it goes around the text: always, if there are more matches than the ones in the list.
static bool model_goes_around(const model *self) {
    return self->is_looping || self->count > self->matches_max;
}

// The match where a button goes from a selection.
static blk_range model_go(const model *self, uint32_t command, blk_range from) {
    TEST_CHECK(self->count > 0);
    const bool is_around = command == BLK_FINDING_REPLACE || model_goes_around(self);
    if (command == BLK_FINDING_PREVIOUS) {
        for (uint32_t index = self->count; index > 0; index -= 1) {
            if (self->matches[index - 1U].end <= from.start) return self->matches[index - 1U];
        }
        return self->matches[is_around ? self->count - 1U : 0];
    }
    const uint64_t place = command == BLK_FINDING_NEXT ? from.end : from.start;
    for (uint32_t index = 0; index < self->count; index += 1) {
        if (self->matches[index].start >= place) return self->matches[index];
    }
    return self->matches[is_around ? 0 : self->count - 1U];
}

// What the buttons say, from where the cursor is.
static void model_ways(const box *self, const model *wanted) {
    const blk_range now = box_selected(self);
    uint32_t ways = 0;
    if (wanted->count > 0) {
        const blk_range *const all = wanted->matches;
        const bool is_around = model_goes_around(wanted);
        const bool has_next = is_around || all[wanted->count - 1U].start >= now.end;
        const bool has_back = is_around || all[0].end <= now.start;
        ways = (has_next ? BLK_FINDING_CAN_GO_NEXT : 0U) |
               (has_back ? BLK_FINDING_CAN_GO_BACK : 0U);
    }
    TEST_CHECK(box_ways(self) == ways);
}

static void model_text(box *self, model *to) {
    const uint32_t size = 1U + draw(self, TEXT_MAX - 2U);
    for (uint32_t at = 0; at < size; at += 1) to->text[at] = "aaab -\n"[draw(self, 7)];
    to->text[size] = 0;
    static const char *const some[] = {"a", "ab", "aa"};
    to->word = some[draw(self, 3)];
    to->is_whole_word = draw(self, 2) == 0;
    to->count = 0;
}

static void model_step(box *self, const model *wanted) {
    static const uint32_t commands[] = {
        BLK_FINDING_NEXT, BLK_FINDING_PREVIOUS, BLK_FINDING_REPLACE};
    const uint32_t command = commands[draw(self, 3)];
    if (draw(self, 2) == 0) {
        const uint64_t start = draw(self, (uint32_t)strlen(wanted->text) + 1U);
        const uint64_t rest = strlen(wanted->text) - start;
        const uint64_t size = strlen(wanted->word) * draw(self, 2);
        box_select(self, start, start + (size < rest ? size : rest));
    }
    model_ways(self, wanted);
    const blk_range before = box_selected(self);
    box_run(self, command);
    if (wanted->count == 0) {
        selection_is(self, before.start, before.end);
        text_is(self, wanted->text);
        return;
    }
    const blk_range match = model_go(wanted, command, before);
    const bool is_there = match.start == before.start && match.end == before.end;
    if (command != BLK_FINDING_REPLACE || !is_there) {
        model_ways(self, wanted);
        selection_is(self, match.start, match.end);
        text_is(self, wanted->text);
        return;
    }
    char text[TEXT_MAX + 1U] = {0};
    (void)memcpy(text, wanted->text, (size_t)match.start);
    test_text_add(text, sizeof(text), "X");
    test_text_add(text, sizeof(text), &wanted->text[match.end]);
    text_is(self, text);
    TEST_CHECK(view_world_run(&self->world, BLK_DO_UNDO, NULL) == BLK_OK);
    TEST_CHECK(blk_finding_moved(self->finding) == BLK_OK);
    // Two parts that touch may have a piece in common now, as the marks of Monaco.
    const blk_result result = blk_finding_scopes_set(
        self->finding, wanted->parts, wanted->parts_count, 0);
    TEST_CHECK(result == BLK_OK);
    box_wait(self);
    box_run(self, BLK_FINDING_SEARCH);
}

// With room for all the matches the box has them in its list, and with less it looks for them.
static void it_goes_where_the_model_goes(void) {
    static box self = {.random = {.state = 464}};
    for (uint32_t session = 0; session < SESSIONS; session += 1) {
        model wanted = {.is_looping = draw(&self, 2) == 0,
            .matches_max = draw(&self, 2) == 0 ? TEXT_MAX : 1U + draw(&self, 3)};
        model_text(&self, &wanted);
        box_open(&self, wanted.text, wanted.matches_max);
        const blk_editor_settings settings = {.size = sizeof(settings),
            .word_separators = (const uint8_t *)"-",
            .word_separators_bytes = 1};
        TEST_CHECK(blk_editor_settings_set(self.world.editor, &settings) == BLK_OK);
        const bool is_regex = draw(&self, 2) == 0;
        const char *const pattern = wanted.word[1] == 0     ? "[a]"
                                    : wanted.word[1] == 'b' ? "[a]b"
                                                            : "[a]a";
        const uint32_t flags = (wanted.is_whole_word ? BLK_FINDING_WHOLE_WORD : 0U) |
                               (is_regex ? BLK_FINDING_REGEX : 0U) |
                               (wanted.is_looping ? BLK_FINDING_LOOPING : 0U);
        box_ask(&self, is_regex ? pattern : wanted.word, flags);
        model_parts(&self, &wanted);
        for (uint32_t step = 0; step < STEPS; step += 1) model_step(&self, &wanted);
        box_close(&self);
    }
}

// What the list does not have is no match, also if a search from there would find it (#669).
static void nothing_goes_over_the_end_of_another(void) {
    static const struct {
        const char *pattern;
        uint32_t flags;
        const char *text;
        blk_range from;
        blk_range to;
    } cases[] = {{"aa", 0, "aaa aa", {1, 3}, {4, 6}}, {"aa", 0, "aaa aa", {1, 1}, {4, 6}},
        {"a+", BLK_FINDING_REGEX, "aaa aa", {1, 3}, {4, 6}},
        {"a+", BLK_FINDING_REGEX, "aaa aa", {2, 2}, {4, 6}},
        {"a\\na", BLK_FINDING_REGEX, "a\na\na b\na\na", {2, 5}, {8, 11}},
        {"a\\na", BLK_FINDING_REGEX, "b a\na\na b\na\na", {4, 7}, {10, 13}},
        {"aa", 0, "b\naaa aa", {3, 5}, {6, 8}}};
    static const uint32_t limits[] = {8, 1};
    for (uint32_t which = 0; which < 2U * sizeof(cases) / sizeof(cases[0]); which += 1) {
        static box self;
        const uint32_t index = which / 2U;
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            box_open(&self, cases[index].text, limits[which % 2U]);
            box_ask(&self, cases[index].pattern, cases[index].flags | BLK_FINDING_LOOPING);
            box_select(&self, cases[index].from.start, cases[index].from.end);
            const bool is_next = turn == 1 && cases[index].from.start == cases[index].from.end;
            box_run(&self, is_next ? BLK_FINDING_NEXT : BLK_FINDING_REPLACE);
            text_is(&self, cases[index].text);
            selection_is(&self, cases[index].to.start, cases[index].to.end);
            box_close(&self);
        }
    }
}

// Two parts that touch share a place, and what goes there goes once (#670).
static void a_place_between_two_parts_is_one(void) {
    static const struct {
        const char *text;
        blk_range parts[3];
        const char *after;
        uint32_t count;
    } cases[] = {{"ab", {{0, 1}, {1, 2}, {2, 2}}, "XaXbX", 3},
        {"abc", {{1, 1}, {1, 1}, {1, 1}}, "aXbc", 1},
        {"abc", {{0, 1}, {1, 1}, {1, 3}}, "XaXbXcX", 4}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        static box self;
        box_open(&self, cases[index].text, 8);
        box_ask(&self, "(?:)", BLK_FINDING_REGEX | BLK_FINDING_LOOPING);
        TEST_CHECK(blk_finding_scopes_set(self.finding, cases[index].parts, 3, 0) == BLK_OK);
        box_wait(&self);
        TEST_CHECK(box_state(&self).count == cases[index].count);
        box_run(&self, BLK_FINDING_REPLACE_ALL);
        text_is(&self, cases[index].after);
        TEST_CHECK(view_world_run(&self.world, BLK_DO_UNDO, NULL) == BLK_OK);
        text_is(&self, cases[index].text);
        box_close(&self);
    }
}

// From out of the parts, the first match is the closest one, also if it has no letters and is where
// the part starts or ends (#671).
static void the_edge_of_a_part_is_not_skipped(void) {
    static const struct {
        const char *text;
        const char *pattern;
        uint32_t from;
        uint32_t command;
        uint32_t to;
    } cases[] = {{"xaxax", "(?=a)", 0, BLK_FINDING_NEXT, 1},
        {"xaxaX", "(?<=a)", 5, BLK_FINDING_PREVIOUS, 4}, {"xaxax", "(?=a)", 1, BLK_FINDING_NEXT, 3},
        {"xaxaX", "(?<=a)", 4, BLK_FINDING_PREVIOUS, 2}, {"xaxax", "(?=a)", 5, BLK_FINDING_NEXT, 1},
        {"xaxaX", "(?<=a)", 0, BLK_FINDING_PREVIOUS, 4}};
    static const blk_range part = {1, 4};
    static const uint32_t limits[] = {8, 1};
    for (uint32_t which = 0; which < 2U * sizeof(cases) / sizeof(cases[0]); which += 1) {
        static box self;
        const uint32_t index = which / 2U;
        box_open(&self, cases[index].text, limits[which % 2U]);
        box_ask(&self, cases[index].pattern, BLK_FINDING_REGEX | BLK_FINDING_LOOPING);
        TEST_CHECK(blk_finding_scopes_set(self.finding, &part, 1, 0) == BLK_OK);
        box_wait(&self);
        box_select(&self, cases[index].from, cases[index].from);
        box_run(&self, cases[index].command);
        selection_is(&self, cases[index].to, cases[index].to);
        box_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_word_does_not_start_at_the_cursor),
        TEST_CASE(nothing_goes_out_of_the_parts),
        TEST_CASE(nothing_with_an_anchor_is_skipped),
        TEST_CASE(without_looping_it_goes_from_the_cursor),
        TEST_CASE(it_goes_where_the_model_goes),
        TEST_CASE(nothing_goes_over_the_end_of_another),
        TEST_CASE(a_place_between_two_parts_is_one),
        TEST_CASE(the_edge_of_a_part_is_not_skipped),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
