// `inlineCompletions.test.ts` of Monaco: what is seen after each thing that the person does.
#include "features/suggestions.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/spots.h"
#include "features/ghost_text.h"
#include "features/letter_diff.h"
#include "features/suggestion_accept.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "test.h"
#include "text/app.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MEMORY_BYTES (8U << 20U)
#define PARTS_MAX 32U
#define CURSORS_MAX 4U

// A document, its suggestions, and some cursors that go to the end of what they write.
typedef struct scene {
    app_memory app;
    bk_document *document;
    bk_suggestions list;
    bk_letter_diff diff;
    bk_byte cursors[CURSORS_MAX];
    uint32_t cursors_count;
} scene;

static scene own;
static bk_pattern_room patterns;

static void scene_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    (void)context;
    (void)reader;
    (void)change;
    (void)moves_all;
}

static void scene_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_suggestions_follow(context, reader, change);
}

static void scene_open(const char *text, uint32_t cursor) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_suggestions_limits limits = {.count = 3, .text_bytes = 256};
    const bk_letter_diff_limits letters = {.letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = 100};
    own = (scene){.cursors = {{cursor}}, .cursors_count = 1};
    own.document = app_document(&own.app, text, 65536);
    own.list = bk_suggestions_create(&arena, &limits);
    own.diff = bk_letter_diff_create(&arena, &letters);
    const bk_follower follower = {
        .context = &own.list, .leave = scene_leave, .follow = scene_follow};
    TEST_CHECK(bk_followers_add(own.document, &follower) == BK_OK);
}

static void scene_close(void) {
    bk_followers_remove(own.document, &own.list);
    TEST_CHECK(bk_document_destroy(own.document) == BK_OK);
}

static void type(const char *text) {
    const uint32_t at = own.cursors[0].at;
    app_edit(own.document, at, at, text);
    own.cursors[0].at = at + (uint32_t)strlen(text);
}

static void answer(bool is_kept, const char *const *texts, uint32_t count, uint32_t end) {
    static uint32_t last_id;
    const bk_reader reader = bk_document_reader(own.document);
    bk_suggestions_start(&own.list, &reader, own.cursors[0], is_kept);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_name text = {
            .text = (const uint8_t *)texts[index], .size = (uint32_t)strlen(texts[index])};
        const bk_suggestion_edit edit = {.start = {0}, .end = {end}, .text = text};
        last_id += 1;
        TEST_CHECK(bk_suggestions_add(&own.list, &reader, &edit, last_id));
    }
}

static void answer_one(bool is_kept, const char *text, uint32_t end) {
    answer(is_kept, &text, 1, end);
}

// The text, with the letters that are painted between brackets.
static void sees(const char *expected) {
    char text[512];
    char written[1024] = "";
    const bk_reader reader = bk_document_reader(own.document);
    const uint64_t size = bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)text, sizeof(text) - 1U);
    text[size] = 0;
    bk_ghost_part list[PARTS_MAX];
    bk_ghost_parts parts = {.parts = list, .max = PARTS_MAX};
    bk_suggestion_line line = bk_suggestion_line_open(&reader, own.cursors[0]);
    const bk_suggestions_seen seen = bk_suggestions_look(&own.list, &reader, &line);
    uint32_t at = 0;
    if (seen.at != BK_INDEX_NONE) {
        const bk_suggestion_edit edit = bk_suggestions_edit(&own.list, seen.at);
        const bk_ghost_question question = {.start = edit.start,
            .end = edit.end,
            .text = edit.text.text,
            .text_bytes = edit.text.size,
            .cursor = own.cursors[0].at,
            .mode = BK_GHOST_SUBWORD_SMART};
        if (!bk_ghost_text(&reader, &question, &own.diff, &parts)) parts.count = 0;
        for (uint32_t index = 0; index < parts.count; index += 1) {
            char piece[600];
            (void)snprintf(piece, sizeof(piece), "%.*s[%.*s]", (int)(list[index].place.at - at),
                &text[at], (int)(list[index].end - list[index].start),
                (const char *)&edit.text.text[list[index].start]);
            test_text_add(written, sizeof(written), piece);
            at = list[index].place.at;
        }
    }
    test_text_add(written, sizeof(written), &text[at]);
    if (strcmp(written, expected) != 0) (void)fprintf(stderr, "%s, not %s\n", written, expected);
    TEST_CHECK(strcmp(written, expected) == 0);
}

static bool accept(bk_accept_part part) {
    bk_suggestion_edit edits[CURSORS_MAX];
    bk_spot ends[CURSORS_MAX];
    uint32_t order[CURSORS_MAX];
    char text[CURSORS_MAX][300];
    bk_ghost_part list[PARTS_MAX];
    bk_ghost_parts parts = {.parts = list, .max = PARTS_MAX};
    bk_accept_edits accepted = {.edits = edits, .ends = ends, .order = order};
    const bk_reader reader = bk_document_reader(own.document);
    bk_suggestion_line line = bk_suggestion_line_open(&reader, own.cursors[0]);
    const bk_suggestions_seen seen = bk_suggestions_look(&own.list, &reader, &line);
    if (seen.at == BK_INDEX_NONE) return false;
    const bk_suggestion_edit edit = bk_suggestions_edit(&own.list, seen.at);
    const bk_accept_question question = {.edit = &edit,
        .cursors = own.cursors,
        .cursors_count = own.cursors_count,
        .mode = BK_GHOST_SUBWORD_SMART,
        .part = part,
        .patterns = &patterns};
    if (!bk_suggestion_accept(&reader, &question, &own.diff, &parts, &accepted)) return false;
    for (uint32_t index = 0; index < accepted.count; index += 1) {
        (void)snprintf(text[index], sizeof(text[index]), "%.*s", (int)edits[index].text.size,
            (const char *)edits[index].text.text);
    }
    // From the last one to the first one, so no edit moves another one.
    for (uint32_t left = accepted.count; left > 0; left -= 1) {
        const uint32_t last = order[left - 1U];
        app_edit(own.document, edits[last].start.at, edits[last].end.at, text[last]);
    }
    const bk_reader after = bk_document_reader(own.document);
    for (uint32_t index = 0; index < accepted.count; index += 1) {
        own.cursors[index].at = bk_reader_line(&after, ends[index].line).start + ends[index].column;
    }
    own.cursors_count = accepted.count;
    return true;
}

// "Ghost text is updated automatically", "Typing agrees" and "Support forward instability".
static void typing_agrees(void) {
    scene_open("foo", 3);
    answer_one(false, "foobar", 3);
    sees("foo[bar]");
    type("b");
    sees("foob[ar]");
    type("i");
    sees("foobi");
    answer_one(false, "foobizz", 5);
    sees("foobi[zz]");
    scene_close();
}

// "Support backward instability".
static void deleting(void) {
    scene_open("fooba", 5);
    answer_one(false, "foobar", 5);
    sees("fooba[r]");
    app_edit(own.document, 4, 5, "");
    own.cursors[0].at = 4;
    sees("foob[ar]");
    answer_one(false, "foobaz", 4);
    sees("foob[az]");
    scene_close();
}

// "Next/previous".
static void next_and_previous(void) {
    static const char *const texts[] = {"foobar1", "foobizz2", "foobuzz3"};
    static const char *const seen[] = {"foo[bizz2]", "foo[buzz3]", "foo[bar1]"};
    static const char *const back[] = {"foo[buzz3]", "foo[bizz2]", "foo[bar1]"};
    scene_open("foo", 3);
    answer_one(false, "foobar1", 3);
    answer(true, texts, 3, 3);
    TEST_CHECK(own.list.count == 3);
    sees("foo[bar1]");
    const bk_reader reader = bk_document_reader(own.document);
    for (uint32_t index = 0; index < 3; index += 1) {
        bk_suggestions_select(&own.list, &reader, own.cursors[0], true);
        sees(seen[index]);
    }
    for (uint32_t index = 0; index < 3; index += 1) {
        bk_suggestions_select(&own.list, &reader, own.cursors[0], false);
        sees(back[index]);
    }
    scene_close();
}

// Monaco goes back to the first one after a key.
static void chosen_stays(void) {
    static const char *const texts[] = {"foobar", "foobiz", "foobuz"};
    scene_open("foo", 3);
    answer(false, texts, 3, 3);
    const bk_reader reader = bk_document_reader(own.document);
    bk_suggestions_select(&own.list, &reader, own.cursors[0], true);
    sees("foo[biz]");
    type("b");
    sees("foob[iz]");
    type("u");
    sees("foobu[z]");
    scene_close();
}

// "when accepting word by word" and "Push item to preserve to front".
static void kept(void) {
    static const char *const texts[] = {"foobar1", "foobar"};
    scene_open("f", 1);
    answer_one(false, "foo bar", 1);
    TEST_CHECK(accept(BK_ACCEPT_WORD));
    sees("foo[ bar]");
    answer_one(true, "foo baz", 3);
    TEST_CHECK(own.list.count == 2);
    sees("foo[ bar]");
    answer_one(false, "foo baz", 3);
    sees("foo[ baz]");
    scene_close();
    scene_open("foo", 3);
    answer_one(false, "foobar", 3);
    answer(true, texts, 2, 3);
    TEST_CHECK(own.list.count == 2);
    sees("foo[bar]");
    scene_close();
}

// "Unindent whitespace", "Unindent tab" and "No unindent after indentation".
static void indentation(void) {
    scene_open("  ", 2);
    const bk_suggestion_edit edit = {
        .start = {1}, .end = {2}, .text = {.text = (const uint8_t *)"foo", .size = 3}};
    bk_reader reader = bk_document_reader(own.document);
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &edit, 1000));
    sees("  [foo]");
    TEST_CHECK(accept(BK_ACCEPT_ALL));
    reader = bk_document_reader(own.document);
    app_text_check(&reader, " foo");
    TEST_CHECK(own.cursors[0].at == 4);
    scene_close();
    scene_open("buzz  ", 6);
    const bk_suggestion_edit after = {
        .start = {5}, .end = {6}, .text = {.text = (const uint8_t *)"foo", .size = 3}};
    reader = bk_document_reader(own.document);
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &after, 1001));
    sees("buzz  ");
    TEST_CHECK(!accept(BK_ACCEPT_ALL));
    scene_close();
}

typedef struct cursors_case {
    const char *text;
    uint32_t cursors[2];
    const char *suggestion;
    uint32_t end;
    uint32_t words; // How many are accepted, or zero for all of it.
    const char *expected;
} cursors_case;

// "Multi Cursor Support".
static void several_cursors(void) {
    static const cursors_case list[] = {
        {"console\nconsole\n", {7, 15}, "console.log(\"hello\");", 7, 0,
            "console.log(\"hello\");\nconsole.log(\"hello\");\n"},
        {"console.log()\nconsole.log\n", {11, 25}, "console.log(\"hello\");", 13, 0,
            "console.log(\"hello\");\nconsole.log\n"},
        {"console.log()\nconsole.warn\n", {11, 26}, "console.log(\"hello\");", 13, 0,
            "console.log(\"hello\");\nconsole.warn\n"},
        {"let\nlet\n", {3, 7}, "let a = 'some word'; ", 3, 2, "let a\nlet a\n"},
        {"for ()\nfor \n", {4, 11}, "for (let i = 0; i < 10; i++) {", 6, 3, "for (let i)\nfor \n"},
        {"console.log()\nconsole.warnnnn\n", {11, 29},
            "console.log(\"hello\" + \" \" + \"world\");", 13, 4,
            "console.log(\"hello\" + )\nconsole.warnnnn\n"},
    };
    for (uint32_t index = 0; index < sizeof(list) / sizeof(list[0]); index += 1) {
        const cursors_case *one = &list[index];
        scene_open(one->text, one->cursors[0]);
        own.cursors[1].at = one->cursors[1];
        own.cursors_count = 2;
        answer_one(false, one->suggestion, one->end);
        if (one->words == 0) TEST_CHECK(accept(BK_ACCEPT_ALL));
        for (uint32_t word = 0; word < one->words; word += 1) TEST_CHECK(accept(BK_ACCEPT_WORD));
        const bk_reader reader = bk_document_reader(own.document);
        app_text_check(&reader, one->expected);
        scene_close();
    }
}

static void by_lines(void) {
    scene_open("a", 1);
    answer_one(false, "a {\n\tb\n}", 1);
    TEST_CHECK(accept(BK_ACCEPT_LINE));
    sees("a {\n[\tb\n}]");
    TEST_CHECK(accept(BK_ACCEPT_LINE));
    sees("a {\n\tb\n[}]");
    TEST_CHECK(accept(BK_ACCEPT_LINE));
    sees("a {\n\tb\n}");
    scene_close();
}

// `reshapeMultiLineInsertion`: the lines before a line are painted after the one above.
static void whole_lines(void) {
    scene_open("a\nb", 1);
    const bk_reader reader = bk_document_reader(own.document);
    const bk_suggestion_edit edit = {
        .start = {2}, .end = {2}, .text = {.text = (const uint8_t *)"x\ny\n", .size = 4}};
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &edit, 1002));
    sees("a[\nx\ny]\nb");
    scene_close();
}

// `removeCommonPrefixAndSuffix`: "preserves surrogate pairs around the changed text".
static void whole_letters(void) {
    scene_open("\xF0\x9F\x98\x80"
               "abc\xF0\x9D\x84\x9E",
        0);
    const bk_reader reader = bk_document_reader(own.document);
    const char *text = "\xF0\x9F\x98\x80"
                       "axc\xF0\x9D\x84\x9E";
    const bk_suggestion_edit edit = {
        .start = {0}, .end = {11}, .text = {.text = (const uint8_t *)text, .size = 11}};
    const bk_suggestion_edit small = bk_suggestion_trim(&reader, &edit);
    TEST_CHECK(small.start.at == 5 && small.end.at == 6);
    TEST_CHECK(small.text.size == 1 && small.text.text[0] == 'x');
    scene_close();
}

// `matchesSubString` of `filters.test.ts`, which only `inlineCompletionIsVisible` uses in the
// editor: the letters after the cursor are in what is suggested, in order.
static void letters_after_the_cursor(void) {
    static const struct {
        const char *there;
        const char *wanted;
        bool agrees;
    } list[] = {{"cmm", "cancelAnimationFrame()", true}, {"abc", "abcabc", true},
        {"abc", "aaabbbccc", true}, {"abc", "acb", false},
        {"aaaaaaaaaaaaaaaaaaaax", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", false}};
    for (uint32_t index = 0; index < sizeof(list) / sizeof(list[0]); index += 1) {
        scene_open(list[index].there, 0);
        const bk_reader reader = bk_document_reader(own.document);
        const bk_suggestion_edit edit = {.start = {0},
            .end = {(uint32_t)strlen(list[index].there)},
            .text = {.text = (const uint8_t *)list[index].wanted,
                .size = (uint32_t)strlen(list[index].wanted)}};
        bk_suggestion_line line = bk_suggestion_line_open(&reader, (bk_byte){0});
        TEST_CHECK(bk_suggestion_agrees(&reader, &edit, &line) == list[index].agrees);
        scene_close();
    }
}

static uint32_t behind(uint32_t start, uint32_t end, const char *proposal, const char *expected) {
    const bk_reader reader = bk_document_reader(own.document);
    const bk_suggestion_edit whole = {.start = {start},
        .end = {end},
        .text = {.text = (const uint8_t *)proposal, .size = (uint32_t)strlen(proposal)}};
    const bk_suggestion_edit edit = bk_suggestion_unprefix(&reader, &whole, whole.end);
    bk_suggestion_edit found = edit;
    const uint32_t at = bk_suggestions_behind(&own.list, &reader, &edit, &found);
    if (at == BK_INDEX_NONE) return at;
    TEST_CHECK(found.text.size == strlen(expected));
    TEST_CHECK(memcmp(found.text.text, expected, found.text.size) == 0);
    return at;
}

// `_computeAugmentation`.
static void behind_a_list(void) {
    static const char *const texts[] = {"foobar", "foobiz(1)", "foobiz(2)"};
    scene_open("foo;", 3);
    answer(false, texts, 3, 3);
    TEST_CHECK(behind(0, 3, "foobiz", "biz(1)") == 1);
    TEST_CHECK(behind(0, 3, "foobuz", "") == BK_INDEX_NONE);
    // It writes over more than the suggestions do.
    TEST_CHECK(behind(0, 4, "foobiz", "") == BK_INDEX_NONE);
    // The text has all of the proposal already.
    TEST_CHECK(behind(0, 3, "foo", "bar") == 0);
    // The one that the person chose is before the others.
    own.list.selected = own.list.items[2].id;
    TEST_CHECK(behind(0, 3, "foobiz", "biz(2)") == 2);
    TEST_CHECK(behind(0, 3, "foobar", "bar") == 0);
    scene_close();
}

// It has room for three, and for 256 bytes.
static void too_many(void) {
    static const char *const texts[] = {"foo1", "foo2", "foo3"};
    char large[258];
    scene_open("foo", 3);
    answer(false, texts, 3, 3);
    const bk_reader reader = bk_document_reader(own.document);
    bk_suggestion_edit edit = {
        .start = {0}, .end = {3}, .text = {.text = (const uint8_t *)"foo4", .size = 4}};
    TEST_CHECK(!bk_suggestions_add(&own.list, &reader, &edit, 1003));
    TEST_CHECK(own.list.count == 3);
    for (uint32_t index = 0; index < sizeof(large); index += 1) large[index] = 'a';
    bk_suggestions_clear(&own.list);
    edit.text = (bk_name){.text = (const uint8_t *)large, .size = 257};
    TEST_CHECK(!bk_suggestions_add(&own.list, &reader, &edit, 1004));
    edit.text.size = 256;
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &edit, 1005));
    scene_close();
}

// What is kept gives its room to the same one of the new list, and one that is there already needs
// none (#341).
static void the_room_of_what_is_kept(void) {
    char large[201];
    (void)memset(large, 'a', sizeof(large) - 1U);
    large[200] = '\0';
    (void)memcpy(large, "foo", 3);
    const char *const texts[] = {large, "foo1"};
    scene_open("foo", 3);
    answer(false, texts, 2, 3);
    TEST_CHECK(own.list.text_bytes == 204);
    for (uint32_t round = 0; round < 3; round += 1) {
        answer(true, texts, 2, 3);
        TEST_CHECK(own.list.count == 2);
        TEST_CHECK(own.list.text_bytes == 204);
        const bk_suggestion_edit first = bk_suggestions_edit(&own.list, 0);
        const bk_suggestion_edit second = bk_suggestions_edit(&own.list, 1);
        TEST_CHECK(first.text.size == 200 && memcmp(first.text.text, large, 200) == 0);
        TEST_CHECK(second.text.size == 4 && memcmp(second.text.text, "foo1", 4) == 0);
    }
    // The one that was kept comes last, and the others before it stay as they are.
    const char *const turned[] = {"foo1", large};
    answer(true, turned, 2, 3);
    TEST_CHECK(own.list.count == 2 && own.list.text_bytes == 204);
    const bk_suggestion_edit other = bk_suggestions_edit(&own.list, 1);
    TEST_CHECK(other.text.size == 4 && memcmp(other.text.text, "foo1", 4) == 0);
    // Twice the same, without room for a copy.
    answer_one(false, large, 3);
    answer_one(true, large, 3);
    const char *const twice[] = {large, large};
    answer(false, twice, 2, 3);
    TEST_CHECK(own.list.count == 1 && own.list.text_bytes == 200);
    scene_close();
}

// Whole lines before a line go after the one before it. Said in any of the two ways, it is the
// same.
static void lines_are_the_same_in_both_ways(void) {
    scene_open("ab\ncd", 3);
    const bk_reader reader = bk_document_reader(own.document);
    bk_suggestions_start(&own.list, &reader, own.cursors[0], false);
    const bk_suggestion_edit before = {
        .start = {3}, .end = {3}, .text = {.text = (const uint8_t *)"xy\n", .size = 3}};
    const bk_suggestion_edit after = {
        .start = {2}, .end = {2}, .text = {.text = (const uint8_t *)"\nxy", .size = 3}};
    const bk_suggestion_edit another = {
        .start = {3}, .end = {3}, .text = {.text = (const uint8_t *)"xz\n", .size = 3}};
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &before, 2001));
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &after, 2002));
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &before, 2003));
    TEST_CHECK(own.list.count == 1);
    TEST_CHECK(bk_suggestions_add(&own.list, &reader, &another, 2004));
    TEST_CHECK(own.list.count == 2);
    const bk_suggestion_edit put = bk_suggestions_edit(&own.list, 1);
    TEST_CHECK(put.start.at == 2 && put.end.at == 2);
    TEST_CHECK(put.text.size == 3 && memcmp(put.text.text, "\nxz", 3) == 0);
    scene_close();
}

// The slow way: each one with all the ones before.
#define SAME_COUNT 24U
#define SAME_BYTES 8U

typedef struct same_model {
    uint32_t start[SAME_COUNT];
    uint32_t end[SAME_COUNT];
    char text[SAME_COUNT][SAME_BYTES];
    uint32_t ids[SAME_COUNT];
    uint32_t count;
    bool has_kept;
} same_model;

static void same_add(
    same_model *self, const bk_reader *reader, bk_suggestion_edit edit, uint32_t id) {
    char text[SAME_BYTES] = "";
    (void)snprintf(text, sizeof(text), "%.*s", (int)edit.text.size, (const char *)edit.text.text);
    const bool is_line_start = bk_spot_at(reader, edit.start.at).column == 0;
    if (edit.start.at == edit.end.at && edit.start.at > 0 && is_line_start && edit.text.size > 1U &&
        text[0] != '\n' && text[edit.text.size - 1U] == '\n') {
        (void)snprintf(
            text, sizeof(text), "\n%.*s", (int)edit.text.size - 1, (const char *)edit.text.text);
        edit.start.at -= 1U;
        edit.end.at -= 1U;
    }
    edit.text.text = (const uint8_t *)text;
    const bk_suggestion_edit small = bk_suggestion_trim(reader, &edit);
    char left[SAME_BYTES];
    (void)snprintf(left, sizeof(left), "%.*s", (int)small.text.size, (const char *)small.text.text);
    uint32_t at = 0;
    while (
        at < self->count && (self->start[at] != small.start.at || self->end[at] != small.end.at ||
                                strcmp(self->text[at], left) != 0)) {
        at += 1;
    }
    const bool takes_place = at == 0 && self->has_kept;
    if (at < self->count && !takes_place) return;
    if (takes_place) self->has_kept = false;
    self->start[at] = small.start.at;
    self->end[at] = small.end.at;
    memcpy(self->text[at], left, sizeof(left));
    self->ids[at] = id;
    if (at == self->count) self->count += 1;
}

static bk_suggestion_edit same_choose(test_random *random, char *text) {
    static const uint32_t places[] = {0, 1, 2, 3, 4, 5, 7, 8};
    static const char *const letters[] = {"a", "a", "b", "\n", "\xC3\xA9"};
    const uint32_t first = places[(test_random_next(random) >> 8U) % 8U];
    const uint32_t second = places[(test_random_next(random) >> 8U) % 8U];
    text[0] = 0;
    for (uint32_t left = (test_random_next(random) >> 8U) % 4U; left > 0; left -= 1) {
        test_text_add(text, SAME_BYTES, letters[(test_random_next(random) >> 8U) % 5U]);
    }
    return (bk_suggestion_edit){.start = {first < second ? first : second},
        .end = {first < second ? second : first},
        .text = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)}};
}

// The list has each edit once, in the order in which they came, whatever was in it before.
static void each_one_once(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_suggestions_limits limits = {.count = SAME_COUNT, .text_bytes = 256};
    bk_suggestions list = bk_suggestions_create(&arena, &limits);
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, "aab\na\xC3\xA9\na", 65536);
    const bk_reader reader = bk_document_reader(document);
    test_random random = {.state = 490};
    uint32_t id = 0;
    uint32_t kept = 0;
    uint32_t repeated = 0;
    for (uint32_t turn = 0; turn < 3000; turn += 1) {
        same_model model = {.count = 0};
        bk_suggestions_start(&list, &reader, (bk_byte){turn % 4U}, turn % 3U != 0);
        if (list.count == 1) {
            const uint32_t kept_id = list.items[0].id;
            same_add(&model, &reader, bk_suggestions_edit(&list, 0), kept_id);
            model.has_kept = true;
            kept += 1;
        }
        const uint32_t count = (test_random_next(&random) >> 8U) % SAME_COUNT;
        for (uint32_t index = 0; index < count; index += 1) {
            char text[SAME_BYTES];
            const bk_suggestion_edit edit = same_choose(&random, text);
            const uint32_t before = model.count;
            id += 1;
            same_add(&model, &reader, edit, id);
            repeated += model.count == before ? 1U : 0U;
            TEST_CHECK(bk_suggestions_add(&list, &reader, &edit, id));
        }
        TEST_CHECK(list.count == model.count);
        for (uint32_t at = 0; at < list.count; at += 1) {
            TEST_CHECK(list.items[at].id == model.ids[at]);
        }
        if (turn % 5U == 0) bk_suggestions_clear(&list);
    }
    TEST_CHECK(kept > 100 && repeated > 1000);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// What one of them read of the line of the cursor is the same for the others.
static void one_look_at_the_line(void) {
    static const char *const letters[] = {" ", " ", "\t", "a", "\n", "\xC2\xA0"};
    test_random random = {.state = 491};
    uint32_t agree = 0;
    for (uint32_t turn = 0; turn < 300; turn += 1) {
        char text[32] = "";
        for (uint32_t left = (test_random_next(&random) >> 8U) % 10U; left > 0; left -= 1) {
            test_text_add(text, sizeof(text), letters[(test_random_next(&random) >> 8U) % 6U]);
        }
        app_memory app = {.allocations = 0};
        bk_document *document = app_document(&app, text, 65536);
        const bk_reader reader = bk_document_reader(document);
        uint32_t places[3];
        bk_suggestion_line shared = {.line = 0};
        for (uint32_t index = 0; index < 30; index += 1) {
            for (uint32_t at = 0; at < 3; at += 1) {
                places[at] = (test_random_next(&random) >> 8U) % ((uint32_t)strlen(text) + 1U);
                if (((uint8_t)text[places[at]] & 0xC0U) == 0x80U) places[at] -= 1;
            }
            const bool is_ordered = places[0] < places[1];
            char written[16] = "";
            for (uint32_t left = (test_random_next(&random) >> 8U) % 5U; left > 0; left -= 1) {
                test_text_add(
                    written, sizeof(written), letters[(test_random_next(&random) >> 8U) % 6U]);
            }
            const bk_suggestion_edit edit = {.start = {places[is_ordered ? 0 : 1]},
                .end = {places[is_ordered ? 1 : 0]},
                .text = {.text = (const uint8_t *)written, .size = (uint32_t)strlen(written)}};
            if (index == 0) shared = bk_suggestion_line_open(&reader, (bk_byte){places[2]});
            bk_suggestion_line alone = bk_suggestion_line_open(&reader, shared.cursor);
            const bool expected = bk_suggestion_agrees(&reader, &edit, &alone);
            TEST_CHECK(bk_suggestion_agrees(&reader, &edit, &shared) == expected);
            agree += expected ? 1U : 0U;
        }
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
    TEST_CHECK(agree > 300);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(typing_agrees),
        TEST_CASE(the_room_of_what_is_kept),
        TEST_CASE(lines_are_the_same_in_both_ways),
        TEST_CASE(whole_letters),
        TEST_CASE(letters_after_the_cursor),
        TEST_CASE(behind_a_list),
        TEST_CASE(deleting),
        TEST_CASE(next_and_previous),
        TEST_CASE(chosen_stays),
        TEST_CASE(kept),
        TEST_CASE(indentation),
        TEST_CASE(several_cursors),
        TEST_CASE(by_lines),
        TEST_CASE(whole_lines),
        TEST_CASE(too_many),
        TEST_CASE(each_one_once),
        TEST_CASE(one_look_at_the_line),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
