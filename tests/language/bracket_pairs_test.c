#include "language/bracket_pairs.h"

#include "base/result.h"
#include "base/stretches.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_world.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MARKS_MAX 12000U
#define TEXT_MAX 40000U
#define LINES_MORE 5000U // Of `many_lines`, five times: more than a frame reads.

static bracket_world self;

// 1,000 lines with a pair in each one.
static const char *many_lines(void) {
    static char text[6000];
    static const char line[] = "f();\n";
    for (uint32_t at = 0; at < 5000U; at += 1) text[at] = line[at % 5U];
    return text;
}

static void one_for_each_ten_bytes(void) {
    TEST_CHECK(bk_bracket_pairs_usual(0) == 1000U);
    TEST_CHECK(bk_bracket_pairs_usual(1000000U) == 101000U);
    TEST_CHECK(bk_bracket_pairs_usual(UINT32_MAX) > bk_bracket_pairs_usual(1U << 30U));
}

static void it_reads_so_many_lines_as_it_is_told(void) {
    bracket_world_open(&self, many_lines(), 3000);
    TEST_CHECK(self.pairs.lines_known == 0);
    TEST_CHECK(bracket_world_count(&self) == 0);
    uint32_t lines = 300;
    TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
    TEST_CHECK(lines == 0);
    TEST_CHECK(self.pairs.lines_known == 300U);
    TEST_CHECK(bracket_world_count(&self) == 600U);
    lines = 5000;
    TEST_CHECK(bk_bracket_pairs_run(&self.pairs, &lines));
    TEST_CHECK(lines == 5000U - 701U);
    TEST_CHECK(bracket_world_count(&self) == 2000U);
    bracket_world_close(&self);
}

// The colours tell it the lines that they go over, and it has nothing left to read.
static void the_colours_bring_the_lines(void) {
    bracket_world_open(&self, many_lines(), 3000);
    uint32_t lines = 400;
    TEST_CHECK(!bk_colours_run(&self.colours, &lines));
    TEST_CHECK(self.pairs.lines_known == 400U);
    TEST_CHECK(bracket_world_count(&self) == 800U);
    // Below a comment that opens, the colours are others, and so are the brackets.
    TEST_CHECK(bracket_world_run(&self));
    app_edit(self.document, 500, 500, "/*");
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 200U);
    app_edit(self.document, 1002, 1002, "*/");
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 1800U);
    bracket_world_close(&self);
}

// Without room the last lines are not known, and they come back when there is.
static void without_room_the_last_lines_wait(void) {
    bracket_world_open(&self, many_lines(), 200);
    TEST_CHECK(!bracket_world_run(&self));
    TEST_CHECK(self.pairs.is_full);
    const uint32_t known = self.pairs.lines_known;
    TEST_CHECK(known >= 100U && known < 1000U);
    TEST_CHECK(bracket_world_count(&self) == known * 2U);
    // An open bracket whose pair may be further is not said to be unexpected.
    app_edit(self.document, 0, 0, "{");
    bk_bracket_mark mark;
    bk_bracket_found_marks found = {.marks = &mark, .max = 1};
    bk_bracket_find_marks(&self.pairs, (bk_bracket_range){.start = 0, .end = 1}, true, &found);
    TEST_CHECK(found.count == 1 && !mark.is_unexpected);
    app_edit(self.document, 1, 4901, "");
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(!self.pairs.is_full);
    TEST_CHECK(bracket_world_count(&self) == 41U);
    bk_bracket_find_marks(&self.pairs, (bk_bracket_range){.start = 0, .end = 1}, true, &found);
    TEST_CHECK(found.count == 1 && mark.is_unexpected);
    bracket_world_close(&self);
}

// Two brackets that are far from each other have items without a bracket between them. The last one
// that is left after an edit without room may be inside of a letter.
static void without_room_far_from_the_brackets(void) {
    static char text[8193];
    for (uint32_t at = 0; at < 8192U; at += 1) text[at] = "\xC3\xA9"[at % 2U];
    // Many brackets, and letters before the last one until there is no room for what goes between.
    for (uint32_t lead = 0; lead < 2U; lead += 1) {
        const uint32_t end = 2250U;
        bracket_world_open(&self, many_lines(), 1);
        app_edit(self.document, end, 5000, lead == 0 ? "(" : ";(");
        TEST_CHECK(bracket_world_run(&self));
        uint32_t turns = 0;
        while (!self.pairs.is_full) {
            TEST_CHECK(turns < 120U);
            app_edit(self.document, end + lead, end + lead, text);
            turns += 1;
        }
        bracket_world_close(&self);
    }
}

// A letter in every tenth line, with the brackets of the others inside of strings. The colours miss
// some changes, so no line has any. Answers how many changes there were.
static uint32_t change_strings(uint32_t brackets_max) {
    static char text[(6U * 5000U) + 1U];
    static const char line[] = "a'()'\n";
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) text[at] = line[at % 6U];
    bracket_world_open(&self, text, brackets_max);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 0);
    uint32_t count = 0;
    for (uint32_t at = 4990; at > 0; at -= 10U) {
        app_edit(self.document, at * 6U, at * 6U, "x");
        count += 1;
    }
    return count;
}

// Many changes far from each other: only their lines are read again, and those are plain until
// their colours come.
static void many_changes_before_a_question(void) {
    const uint32_t changes = change_strings(3000);
    TEST_CHECK(bk_stretches_count(&self.pairs.pending) == changes);
    TEST_CHECK(!self.pairs.pending_is_rough);
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(bk_stretches_count(&self.pairs.pending) == 0);
    TEST_CHECK(bracket_world_count(&self) == changes * 2U);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 0);
    bracket_world_close(&self);
}

// With more changes than room for them, the lines between them keep their brackets too.
static void more_changes_than_room(void) {
    const uint32_t changes = change_strings(100);
    TEST_CHECK(self.pairs.pending.count_max < changes);
    TEST_CHECK(self.pairs.pending_is_rough);
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(bk_stretches_count(&self.pairs.pending) == 0);
    TEST_CHECK(bracket_world_count(&self) == 0);
    // The colours tell the ones that changed.
    app_edit(self.document, 0, 0, "(\n");
    const uint32_t end = (6U * 5000U) + changes + 2U;
    app_edit(self.document, end, end, "(\n");
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 2U);
    bracket_world_close(&self);
}

// Another text for the whole file, or a long paste, is read in steps, as when it is opened.
static void many_new_lines_are_read_in_steps(void) {
    static char text[(3U * 8000U) + 1U];
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) text[at] = "()\n"[at % 3U];
    const char *more = &text[(size_t)3U * 3000U]; // 5,000 lines.
    const char *few = &text[(size_t)3U * 7500U];  // 500.
    bracket_world_open(&self, text, 20000);
    TEST_CHECK(bracket_world_run(&self));
    app_edit(self.document, 0, sizeof(text) - 1U, text);
    uint32_t lines = 1;
    TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
    TEST_CHECK(self.pairs.lines_known < 1100U);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 16000U);
    // The lines before a paste, and the first ones of it, stay known.
    app_edit(self.document, 3U * 5000U, 3U * 5000U, more);
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(self.pairs.lines_known > 5000U && self.pairs.lines_known < 6100U);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 26000U);
    // A shorter one is read at once, and so is one that is not there any more.
    app_edit(self.document, 0, 0, few);
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(bk_bracket_pairs_is_complete(&self.pairs));
    app_edit(self.document, 0, 0, more);
    app_edit(self.document, 0, 3U * 5000U, "");
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(bk_bracket_pairs_is_complete(&self.pairs));
    TEST_CHECK(bracket_world_count(&self) == 27000U);
    bracket_world_close(&self);
}

// What comes after the edit is much more than what it brings, so it is not read again.
static void the_lines_below_an_edit_stay_known(void) {
    static char text[(3U * 20000U) + 1U];
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) text[at] = "()\n"[at % 3U];
    bracket_world_open(&self, text, 60000);
    TEST_CHECK(bracket_world_run(&self));
    // An Enter with many cursors, each one in a line of its own.
    for (uint32_t line = 1500; line > 0; line -= 1) {
        app_edit(self.document, (line * 6U) + 1U, (line * 6U) + 1U, "\n");
    }
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(bk_bracket_pairs_is_complete(&self.pairs));
    TEST_CHECK(bracket_world_count(&self) == 40000U);
    // And a paste.
    app_edit(self.document, 0, 0, &text[(size_t)3U * 18000U]);
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(bk_bracket_pairs_is_complete(&self.pairs));
    TEST_CHECK(bracket_world_count(&self) == 44000U);
    // Near the end of the text there is little after it.
    const uint32_t end = (3U * 22000U) + 1500U;
    app_edit(self.document, end, end, &text[(size_t)3U * 18000U]);
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(!bk_bracket_pairs_is_complete(&self.pairs));
    TEST_CHECK(self.pairs.lines_known > 23500U);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 48000U);
    bracket_world_close(&self);
}

static void another_language_or_none(void) {
    bracket_world_open(&self, many_lines(), 3000);
    TEST_CHECK(bracket_world_run(&self));
    bk_bracket_pairs_reset(&self.pairs, BK_INDEX_NONE, &self.editor.tokens);
    TEST_CHECK(bk_bracket_pairs_is_complete(&self.pairs));
    TEST_CHECK(bracket_world_count(&self) == 0);
    app_edit(self.document, 0, 0, "(");
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 0);
    bk_bracket_pairs_reset(&self.pairs, 0, &self.editor.tokens);
    TEST_CHECK(!bk_bracket_pairs_is_complete(&self.pairs));
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 2001U);
    bracket_world_close(&self);
}

// The app says which lines have others. Until it does after an edit, no other line is read.
static void given_tokens_wait_for_the_app(void) {
    bracket_world_open(&self, "()\n()\n()", 100);
    static const uint32_t line_first[] = {0, 1, 2, 3};
    bk_token given[3];
    for (uint32_t line = 0; line < 3U; line += 1) given[line] = *bk_tokens_plain();
    bk_tokens tokens = {.source = BK_TOKENS_GIVEN,
        .version = self.document->version,
        .tokens = given,
        .line_first = line_first,
        .lines_count = 3,
        .is_complete = true};
    bk_bracket_pairs_reset(&self.pairs, 0, &tokens);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 6U);
    given[1].kind = BK_CODE_STRING;
    bk_bracket_pairs_given(&self.pairs, (bk_stretch){.start = 1, .end = 2});
    TEST_CHECK(bracket_world_count(&self) == 4U);
    // The line of the edit is plain until there are tokens of the text as it is now.
    given[0].kind = BK_CODE_COMMENT;
    app_edit(self.document, 0, 0, "(");
    TEST_CHECK(!bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 5U);
    tokens.version = self.document->version;
    bk_bracket_pairs_given(&self.pairs, (bk_stretch){.start = 2, .end = 3});
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 2U);
    bracket_world_close(&self);
}

// Many lines wait for the tokens of the app: they are read once for each text, and not in each
// question. `version` goes up with each reading.
static void lines_that_wait_are_read_once(void) {
    enum { LINES = 40 };
    bracket_world_open(&self, "()", 1000);
    static bk_token given[LINES + 1U];
    static uint32_t line_first[LINES + 2U];
    for (uint32_t line = 0; line <= LINES; line += 1) {
        given[line] = *bk_tokens_plain();
        line_first[line + 1U] = line + 1U;
    }
    bk_tokens tokens = {.source = BK_TOKENS_GIVEN,
        .version = self.document->version,
        .tokens = given,
        .line_first = line_first,
        .lines_count = 1,
        .is_complete = true};
    bk_bracket_pairs_reset(&self.pairs, 0, &tokens);
    TEST_CHECK(bracket_world_run(&self));
    static char text[(3U * LINES) + 1U];
    for (uint32_t at = 0; at < 3U * LINES; at += 1) text[at] = "()\n"[at % 3U];
    app_edit(self.document, 0, 0, text);
    TEST_CHECK(bracket_world_count(&self) == 2U * (LINES + 1U));
    const uint64_t version = self.pairs.version;
    for (uint32_t question = 0; question < 5U; question += 1) {
        bk_bracket_pairs_ready(&self.pairs);
        TEST_CHECK(self.pairs.version == version);
    }
    // Another edit is another text, and the tokens of the app are read when they come.
    app_edit(self.document, 0, 1, "");
    TEST_CHECK(bracket_world_count(&self) == (2U * (LINES + 1U)) - 1U);
    given[1].kind = BK_CODE_STRING;
    tokens.version = self.document->version;
    tokens.lines_count = LINES + 1U;
    TEST_CHECK(bracket_world_count(&self) == (2U * LINES) - 1U);
    bracket_world_close(&self);
}

static uint64_t version_after(uint32_t start, uint32_t end, const char *text) {
    app_edit(self.document, start, end, text);
    TEST_CHECK(bracket_world_run(&self));
    return self.pairs.version;
}

// Whoever paints the brackets looks at them again only if one of them may be another one.
static void the_version_is_of_the_brackets(void) {
    bracket_world_open(&self, "f(a);\n{ b }\n", 100);
    TEST_CHECK(bracket_world_run(&self));
    const uint64_t first = self.pairs.version;
    TEST_CHECK(version_after(2, 2, "xyz") == first);
    TEST_CHECK(version_after(2, 5, "") == first);
    TEST_CHECK(version_after(0, 0, "\n\n  ") == first);
    TEST_CHECK(version_after(0, 4, "") == first);
    const uint64_t added = version_after(2, 2, "(");
    TEST_CHECK(added > first);
    const uint64_t gone = version_after(2, 3, "");
    TEST_CHECK(gone > added);
    // The colours take one out of the brackets, and give it back.
    const uint64_t comment = version_after(0, 0, "//");
    TEST_CHECK(comment > gone);
    TEST_CHECK(version_after(0, 2, "") > comment);
    TEST_CHECK(bracket_world_count(&self) == 4U);
    bracket_world_close(&self);
}

// Also when some lines come or go, before anybody reads others.
static void the_version_is_of_the_known_lines(void) {
    bracket_world_open(&self, many_lines(), 3000);
    uint32_t lines = 300;
    TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
    uint64_t version = self.pairs.version;
    // A letter in a line that is known, with the state of the colours known only up to there.
    app_edit(self.document, 500, 500, "x");
    bk_bracket_pairs_ready(&self.pairs);
    TEST_CHECK(self.pairs.version == version);
    lines = 100;
    TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
    TEST_CHECK(self.pairs.version > version);
    version = self.pairs.version;
    // From a known line to one that is not.
    app_edit(self.document, 1001, 4001, "");
    TEST_CHECK(self.pairs.lines_known == 200U);
    TEST_CHECK(self.pairs.version > version);
    version = self.pairs.version;
    bk_bracket_pairs_reset(&self.pairs, BK_INDEX_NONE, &self.editor.tokens);
    TEST_CHECK(self.pairs.version > version);
    bracket_world_close(&self);
}

// An edit whose old states the colours keep, as the ones of one command.
static void edit_followed(uint32_t at, const char *text) {
    app_edit(self.document, at, at, text);
    bk_colours_follow(&self.colours);
}

// A blank before each one of the first lines, which are all as long as the first one.
static void indent_first(uint32_t count) {
    const bk_reader reader = bk_document_reader(self.document);
    const uint32_t bytes = bk_line_start(&reader, (bk_line){1}).of[BK_SUM_BYTES];
    for (uint32_t line = count; line > 0; line -= 1) edit_followed((line - 1U) * bytes, " ");
}

// The same with all the lines of `many_lines`.
static void indent_all(void) {
    indent_first(1000);
}

// Who runs the colours after a command over many lines leaves nothing to read (#308).
static void the_colours_take_out_the_lines_that_wait(void) {
    bracket_world_open(&self, many_lines(), 3000);
    TEST_CHECK(bracket_world_run(&self));
    indent_all();
    const bk_stretches *pending = &self.pairs.pending;
    TEST_CHECK(bk_stretches_count(pending) == 1 && bk_stretches_at(pending, 0).start == 0);
    for (uint32_t told = 100; told < 1000U; told += 100U) {
        uint32_t lines = 100;
        TEST_CHECK(!bk_colours_run(&self.colours, &lines));
        TEST_CHECK(bk_stretches_at(pending, 0).start == told);
    }
    uint32_t lines = 1000;
    TEST_CHECK(bk_colours_run(&self.colours, &lines));
    TEST_CHECK(bk_stretches_count(pending) == 0 && self.pairs.brought == 0);
    TEST_CHECK(bracket_world_count(&self) == 2000U);
    bracket_world_close(&self);
}

// What is painted does not wait for the colours of all of them.
static void what_is_painted_reads_some_lines(void) {
    bracket_world_open(&self, many_lines(), 3000);
    TEST_CHECK(bracket_world_run(&self));
    indent_all();
    edit_followed(500U * 6U, "/*");
    uint32_t lines = 300;
    TEST_CHECK(bk_bracket_pairs_show(&self.pairs, &lines));
    TEST_CHECK(lines == 0 && self.colours.known == 301U);
    TEST_CHECK(bracket_world_count(&self) == 2000U); // As they were.
    TEST_CHECK(self.colours.known == 301U);
    bk_bracket_pairs_shown(&self.pairs);
    // Without a limit of its own it goes on too.
    uint32_t turns = 1;
    while (bk_bracket_pairs_show(&self.pairs, &lines)) {
        bk_bracket_pairs_shown(&self.pairs);
        turns += 1;
        TEST_CHECK(turns < 5U);
    }
    TEST_CHECK(turns > 1U);
    TEST_CHECK(bk_stretches_count(&self.pairs.pending) > 0);
    (void)bracket_world_count(&self);
    TEST_CHECK(bk_stretches_count(&self.pairs.pending) == 0);
    // The colours tell the ones that are in the comment now.
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 1000U);
    bracket_world_close(&self);
}

static uint32_t marks_of(bracket_world *world, bk_bracket_mark *marks) {
    bk_bracket_found_marks found = {.marks = marks, .max = MARKS_MAX};
    const bk_reader reader = bk_document_reader(world->document);
    const bk_bracket_range all = {.start = 0, .end = bk_reader_end(&reader).of[BK_SUM_BYTES]};
    bk_bracket_find_marks(&world->pairs, all, false, &found);
    TEST_CHECK(!found.has_more);
    return found.count;
}

// The same brackets as in a new world with the same text.
static void compare_with_new(void) {
    static bracket_world other;
    static char text[TEXT_MAX + 1U];
    static bk_bracket_mark marks[2][MARKS_MAX];
    const bk_reader reader = bk_document_reader(self.document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(size <= TEXT_MAX);
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)text, size) == size);
    text[size] = 0;
    bracket_world_open(&other, text, MARKS_MAX);
    TEST_CHECK(bracket_world_run(&other));
    const uint32_t count = marks_of(&self, marks[0]);
    TEST_CHECK(count == marks_of(&other, marks[1]));
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_bracket_mark *one = &marks[0][index];
        const bk_bracket_mark *same = &marks[1][index];
        TEST_CHECK(one->at.start == same->at.start && one->at.kind == same->at.kind);
        TEST_CHECK(one->level == same->level);
    }
    bracket_world_close(&other);
}

// Edits of any kind in the middle of it, and in the end each bracket is right.
static void frames_between_edits(void) {
    static const char *const texts[] = {" ", " ", " ", "(", "]", "{", "'", "\n", "/*", "*/"};
    test_random random = {.state = 308};
    uint32_t waited = 0;
    for (uint32_t round = 0; round < 6U; round += 1) {
        bracket_world_open(&self, many_lines(), MARKS_MAX);
        TEST_CHECK(bracket_world_run(&self));
        for (uint32_t turn = 0; turn < 4U; turn += 1) {
            const uint32_t edits = 400U + (test_random_next(&random) % 300U);
            for (uint32_t edit = 0; edit < edits; edit += 1) {
                const bk_reader reader = bk_document_reader(self.document);
                const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
                const uint32_t at = test_random_next(&random) % (size + 1U);
                edit_followed(at, texts[test_random_next(&random) % 10U]);
            }
            uint32_t lines = test_random_next(&random) % 400U;
            if (bk_bracket_pairs_show(&self.pairs, &lines)) waited += 1;
            (void)bracket_world_count(&self);
            bk_bracket_pairs_shown(&self.pairs);
        }
        if (round % 2U == 0) {
            uint32_t lines = 0;
            while (bk_bracket_pairs_show(&self.pairs, &lines)) bk_bracket_pairs_shown(&self.pairs);
        }
        TEST_CHECK(bracket_world_run(&self));
        compare_with_new();
        bracket_world_close(&self);
    }
    TEST_CHECK(waited > 6U); // Of 24, at least.
}

static uint32_t lines_waiting_before(uint32_t end) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < bk_stretches_count(&self.pairs.pending); index += 1) {
        const bk_stretch one = bk_stretches_at(&self.pairs.pending, index);
        if (one.start < end) count += (one.end < end ? one.end : end) - one.start;
    }
    return count;
}

static uint32_t lines_waiting(void) {
    return lines_waiting_before(self.pairs.lines);
}

// Without the tokens of this text the lines go on waiting, but they are read once.
static uint32_t lines_unread(void) {
    const bool has_begun = self.pairs.version_read == self.document->version;
    return lines_waiting_before(has_begun ? self.pairs.lines_unread : self.pairs.lines);
}

// The call of the app reads the lines that it is told, and answers false until none is left.
static void it_reads_in_steps(uint32_t (*left)(void)) {
    uint32_t before = left();
    while (before > 0) {
        uint32_t lines = 100;
        const bool is_complete = bk_bracket_pairs_run(&self.pairs, &lines);
        const uint32_t after = left();
        TEST_CHECK(after < before && before - after <= 100U);
        TEST_CHECK(!is_complete || after == 0);
        before = after;
    }
}

// 5,000 lines that are known, whose tokens are not the ones of the colours.
static void open_more_lines(bk_tokens *tokens) {
    bracket_world_open(&self, many_lines(), MARKS_MAX);
    for (uint32_t line = 1000; line < LINES_MORE; line += 1000U) {
        app_edit(self.document, 0, 0, many_lines());
    }
    tokens->version = self.document->version;
    bk_bracket_pairs_reset(&self.pairs, 0, tokens);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(self.pairs.lines_known == LINES_MORE + 1U);
}

// The colours go forward, and they take out what they pass (#770).
static void many_lines_wait_for_their_colours(void) {
    bracket_world_open(&self, many_lines(), 3000);
    TEST_CHECK(bracket_world_run(&self));
    indent_all();
    TEST_CHECK(lines_waiting() == 1000U);
    uint32_t known = self.colours.known;
    while (lines_waiting() > 256U) {
        uint32_t lines = 100;
        TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
        TEST_CHECK(lines == 0 && self.colours.known == known + 100U);
        known = self.colours.known;
    }
    it_reads_in_steps(lines_waiting);
    TEST_CHECK(bracket_world_run(&self));
    compare_with_new();
    bracket_world_close(&self);
}

static void many_lines_wait_without_colours(void) {
    bk_tokens none = {.source = BK_TOKENS_NONE, .is_complete = true};
    open_more_lines(&none);
    indent_first(LINES_MORE);
    TEST_CHECK(lines_waiting() == LINES_MORE);
    it_reads_in_steps(lines_waiting);
    compare_with_new();
    // What is painted reads thousands of them, whatever its limit is, and not all.
    indent_first(LINES_MORE);
    const uint32_t waiting = lines_waiting();
    uint32_t lines = 0;
    TEST_CHECK(bk_bracket_pairs_show(&self.pairs, &lines));
    TEST_CHECK(bracket_world_count(&self) == 2U * LINES_MORE);
    TEST_CHECK(lines_waiting() == waiting - 4096U);
    bk_bracket_pairs_shown(&self.pairs);
    TEST_CHECK(!bk_bracket_pairs_show(&self.pairs, &lines));
    compare_with_new();
    bracket_world_close(&self);
}

static void many_lines_wait_for_the_app(void) {
    static bk_token given[LINES_MORE + 1U];
    static uint32_t line_first[LINES_MORE + 2U];
    for (uint32_t line = 0; line <= LINES_MORE; line += 1) {
        given[line] = *bk_tokens_plain();
        line_first[line + 1U] = line + 1U;
    }
    bk_tokens tokens = {.source = BK_TOKENS_GIVEN,
        .tokens = given,
        .line_first = line_first,
        .lines_count = LINES_MORE + 1U,
        .is_complete = true};
    open_more_lines(&tokens);
    indent_first(LINES_MORE);
    it_reads_in_steps(lines_unread);
    TEST_CHECK(lines_waiting() == LINES_MORE);
    tokens.version = self.document->version;
    bk_bracket_pairs_given(&self.pairs, (bk_stretch){.start = 0, .end = 0});
    it_reads_in_steps(lines_waiting);
    compare_with_new();
    bracket_world_close(&self);
}

// The ones that have no room are not known, and the known ones still wait to be read again.
static void lines_wait_when_the_tree_is_full(void) {
    bracket_world_open(&self, many_lines(), 100);
    TEST_CHECK(!bracket_world_run(&self));
    TEST_CHECK(self.pairs.is_full && !bk_bracket_pairs_is_waiting(&self.pairs));
    const uint32_t known = self.pairs.lines_known;
    TEST_CHECK(known > 40U && known < 1000U);
    indent_first(40);
    TEST_CHECK(bk_bracket_pairs_is_waiting(&self.pairs));
    uint32_t lines = 10;
    TEST_CHECK(!bk_bracket_pairs_run(&self.pairs, &lines));
    TEST_CHECK(self.pairs.is_full && lines_waiting() == 30U);
    TEST_CHECK(!bracket_world_run(&self));
    TEST_CHECK(!bk_bracket_pairs_is_waiting(&self.pairs));
    bracket_world_close(&self);
}

static void a_document_has_so_many_followers(void) {
    bracket_world_open(&self, "()", 100);
    static bk_bracket_pairs more[BK_FOLLOWERS_MAX];
    const bk_bracket_text_of of = {
        .document = self.document, .language = 0, .tokens = &self.editor.tokens, .tab_size = 4};
    uint32_t count = 0;
    bk_result result = BK_OK;
    for (; result == BK_OK; count += 1) {
        TEST_CHECK(count < BK_FOLLOWERS_MAX);
        more[count] = self.pairs;
        more[count].document = NULL;
        result = bk_bracket_pairs_open(&more[count], &of);
    }
    TEST_CHECK(result == BK_LIMIT_REACHED);
    for (uint32_t index = 0; index + 1U < count; index += 1) {
        bk_bracket_pairs_close(&more[index]);
    }
    bracket_world_close(&self);
}

int main(void) {
    const test_case cases[] = {
        TEST_CASE(one_for_each_ten_bytes),
        TEST_CASE(it_reads_so_many_lines_as_it_is_told),
        TEST_CASE(the_colours_bring_the_lines),
        TEST_CASE(without_room_the_last_lines_wait),
        TEST_CASE(without_room_far_from_the_brackets),
        TEST_CASE(many_changes_before_a_question),
        TEST_CASE(more_changes_than_room),
        TEST_CASE(many_new_lines_are_read_in_steps),
        TEST_CASE(the_lines_below_an_edit_stay_known),
        TEST_CASE(another_language_or_none),
        TEST_CASE(given_tokens_wait_for_the_app),
        TEST_CASE(lines_that_wait_are_read_once),
        TEST_CASE(the_version_is_of_the_brackets),
        TEST_CASE(the_version_is_of_the_known_lines),
        TEST_CASE(the_colours_take_out_the_lines_that_wait),
        TEST_CASE(what_is_painted_reads_some_lines),
        TEST_CASE(frames_between_edits),
        TEST_CASE(many_lines_wait_for_their_colours),
        TEST_CASE(many_lines_wait_without_colours),
        TEST_CASE(many_lines_wait_for_the_app),
        TEST_CASE(lines_wait_when_the_tree_is_full),
        TEST_CASE(a_document_has_so_many_followers),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
