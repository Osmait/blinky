// What accepting a proposal leaves of what another person wrote while the list was open. The random
// sessions of it are in `steps.c`.
#include "together/steps.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "together/desk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// When the other person writes, while there are proposals.
#define BEFORE_THE_ANSWER 1U
#define BEFORE_TYPING 2U
#define BEFORE_ACCEPTING 4U
#define AT_ANY_MOMENT 7U

typedef struct beside {
    const char *text; // `|` is the cursor.
    const char *typed;
    const char *written; // By the other person.
    const char *expected;
    uint32_t moments;
    int32_t skipped; // From the cursor of then to where the other person writes.
    uint32_t deleted;
    uint32_t flags;
} beside;

static void beside_other(const steps *self, const beside *row) {
    TEST_CHECK(desk_gets(&self->other, &self->mine));
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self->mine.editor, &now, 1) == 1);
    const uint64_t start = (uint64_t)((int64_t)now.cursor + row->skipped);
    steps_other(self, start, start + row->deleted, row->written);
}

// Whether the list was still there to accept its proposal. With `is_full` there is no room for one
// more place.
static bool beside_run(const beside *row, uint32_t moment, bool is_full) {
    static char text[64];
    const size_t at = strcspn(row->text, "|");
    TEST_CHECK(strlen(row->text) < sizeof(text));
    // The second one brings the end. NOLINTBEGIN(bugprone-not-null-terminated-result)
    memcpy(text, row->text, at);
    memcpy(&text[at], &row->text[at + 1U], strlen(row->text) - at);
    // NOLINTEND(bugprone-not-null-terminated-result)
    steps self;
    steps_open(&self, text);
    const blk_selection cursor = {.anchor = at, .cursor = at};
    TEST_CHECK(blk_editor_select(self.mine.editor, &cursor, 1, NULL) == BLK_OK);
    blk_anchor place = {.index = 0};
    while (is_full && blk_anchor_add(self.mine.document, 0, 0, &place) == BLK_OK) {
    }
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    if (moment == BEFORE_THE_ANSWER) beside_other(&self, row);
    const bool is_call = row->typed[0] == '(';
    const blk_piece insert = {
        .text = (const uint8_t *)(is_call ? "f(o)" : "foo"), .text_bytes = is_call ? 4 : 3};
    const blk_proposal one = {.label = insert, .insert = insert, .id = 1};
    TEST_CHECK(steps_answer(&self, &one, 1) == BLK_OK);
    if (moment == BEFORE_TYPING) beside_other(&self, row);
    desk_types(&self.mine, row->typed);
    blk_completion_follow(self.completion);
    if (moment == BEFORE_ACCEPTING) beside_other(&self, row);
    const blk_completion_accept accept = {.size = sizeof(accept), .flags = row->flags};
    const blk_result done = blk_completion_accept_one(self.completion, &accept, NULL);
    TEST_CHECK(done == BLK_OK || done == BLK_INVALID);
    desk_text_is(&self.mine, row->expected);
    steps_close(&self);
    return done == BLK_OK;
}

// What another person writes or deletes at the cursor while there are proposals is still so after
// one of them is accepted (#767).
static void test_accepting_beside_others(void) {
    static const beside rows[] = {
        // Without anybody else, what the editor closed goes out, and the word too if it says so.
        {"x f| y", "o", "", "x foo y", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|", "(", "", "x f(o)", AT_ANY_MOMENT, 0, 0, 0},
        {"x f| y", "(", "", "x f(o) y", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|ar y", "", "", "x foo y", AT_ANY_MOMENT, 0, 0, BLK_ACCEPT_OTHER_MODE},
        {"x f|ar y", "o", "", "x foo y", AT_ANY_MOMENT, 0, 0, BLK_ACCEPT_OTHER_MODE},
        {"x | y", "", "other text ", "x fooother text  y", AT_ANY_MOMENT, 0, 0, 0},
        {"x f| y", "", " zz", "x foo zz y", AT_ANY_MOMENT, 0, 0, 0},
        {"x f| y", "o", " zz", "x foo zz y", AT_ANY_MOMENT, 0, 0, 0},
        {"|", "", "int a;\n", "fooint a;\n", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|", "", "zz", "x foozz", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|", "o", "zz", "x foozz", AT_ANY_MOMENT, 0, 0, BLK_ACCEPT_OTHER_MODE},
        // The word, if the other person changed it, and not if it was after it.
        {"x f|ar y", "", "zz", "x foozzar y", AT_ANY_MOMENT, 0, 0, BLK_ACCEPT_OTHER_MODE},
        {"x f|ar y", "", "zz", "x fooazzr y", AT_ANY_MOMENT, 1, 0, BLK_ACCEPT_OTHER_MODE},
        {"x f|ar y", "", "", "x foo y", AT_ANY_MOMENT, 0, 2, BLK_ACCEPT_OTHER_MODE},
        {"x f|ar y", "", "ar", "x fooar y", AT_ANY_MOMENT, 0, 2, BLK_ACCEPT_OTHER_MODE},
        {"x f|ar y", "", "zz", "x foozz", AT_ANY_MOMENT, 2, 2, BLK_ACCEPT_OTHER_MODE},
        // An end of a pair that the other person writes is not the one that the editor wrote.
        {"x f| y", "", ")", "x foo) y", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|", "", "}\n", "x foo}\n", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|", "(", ")", "x f(o))", BEFORE_TYPING, 0, 0, 0},
        {"x f|", "(", "zz", "x f(o)zz)", BEFORE_ACCEPTING, 0, 0, 0},
        {"x f|", "(", ")", "x f(o)))", BEFORE_ACCEPTING, 0, 0, 0},
        {"x f|", "(", " ", "x f(o) )", BEFORE_ACCEPTING, 0, 0, 0},
        {"x f|", "(", ")", "x f(o))", BEFORE_ACCEPTING, 1, 0, 0},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        for (uint32_t moment = 1; moment < AT_ANY_MOMENT; moment *= 2U) {
            if ((rows[row].moments & moment) == 0) continue;
            TEST_CHECK(beside_run(&rows[row], moment, false));
        }
    }
}

// What another person changes in the word or before it, and no call in between: the ranges of the
// proposals are of other letters, and the list closes.
static void test_another_one_moves_the_word(void) {
    static const struct {
        beside row;
        bool is_open;
    } rows[] = {
        {{"ab cd f|", "o", "", "b cd fo", BEFORE_TYPING, -7, 1, 0}, false},
        {{"ab cd f|", "o", "zz ", "zz ab cd fo", BEFORE_TYPING, -7, 0, 0}, false},
        {{"ab .f|", "o", " ", "ab . fo", BEFORE_TYPING, -1, 0, 0}, false},
        {{"ab cd f|", "o", "\n", "ab\ncd fo", BEFORE_TYPING, -5, 1, 0}, false},
        {{"a\nb f|", "o", "", "ab fo", BEFORE_TYPING, -4, 1, 0}, false},
        {{"ab cd f|", "o", "z", "zb cd foo", BEFORE_TYPING, -7, 1, 0}, true},
        {{"a\nb f|", "o", "zz", "zza\nb foo", BEFORE_TYPING, -5, 0, 0}, true},
        // The word is as long as before, and its letters are of the other person now (#784).
        {{"ab f|", "", "F", "ab F", BEFORE_ACCEPTING, -1, 1, 0}, false},
        {{"ab fo|", "o", "F", "ab Foo", BEFORE_TYPING, -2, 1, 0}, false},
        {{"ab fo|", "", "bF", "abbFo", BEFORE_ACCEPTING, -3, 2, 0}, false},
        {{"ab f|", "o", "c", "abcfoo", BEFORE_TYPING, -2, 1, 0}, true},
        // Among the letters that this one typed since the proposals were asked.
        {{"ab f|", "oo", "O", "ab fOo", BEFORE_ACCEPTING, -2, 1, 0}, false},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        TEST_CHECK(beside_run(&rows[row].row, rows[row].row.moments, false) == rows[row].is_open);
    }
}

// Among the letters that this one types since the proposals were asked, with the next one and no
// call in between: what the other person wrote would go out with them, and what they deleted would
// not
// (#784).
static void test_another_one_writes_among_the_letters(void) {
    static const struct {
        const char *written;
        uint32_t deleted;
        const char *expected;
        bool is_open;
    } rows[] = {{"o", 0, "fooo", false}, {"", 1, "fooo", true}, {"o", 1, "foooo", true}};
    const blk_piece text = {.text = (const uint8_t *)"fooo", .text_bytes = 4};
    const blk_proposal one = {.label = text, .insert = text, .id = 1};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        steps self;
        steps_open(&self, "f");
        const blk_selection cursor = {.anchor = 1, .cursor = 1};
        TEST_CHECK(blk_editor_select(self.mine.editor, &cursor, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        TEST_CHECK(steps_answer(&self, &one, 1) == BLK_OK);
        desk_types(&self.mine, "o");
        TEST_CHECK(desk_gets(&self.other, &self.mine));
        steps_other(&self, 1, 1U + rows[row].deleted, rows[row].written);
        desk_types(&self.mine, "o");
        const blk_completion_accept accept = {.size = sizeof(accept)};
        const blk_result done = blk_completion_accept_one(self.completion, &accept, NULL);
        TEST_CHECK(done == (rows[row].is_open ? BLK_OK : BLK_INVALID));
        desk_text_is(&self.mine, rows[row].expected);
        steps_close(&self);
    }
}

// What a proposal takes out is known when it comes: from the start of the word, or from where its
// range says. If another person changed a letter of that, the list closes, and not if it was one
// before it (#784).
static void test_another_one_changes_the_word_first(void) {
    static const struct {
        uint32_t start; // Of the range, in `ab.cd`.
        uint32_t changed;
        bool is_open;
    } rows[] = {{3, 0, true}, {3, 3, false}, {0, 0, false}, {1, 0, true}, {1, 1, false},
        {4, 3, true}, {5, 3, true}};
    const blk_piece text = {.text = (const uint8_t *)"ab.cd", .text_bytes = 5};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        steps self;
        steps_open(&self, "ab.cd");
        const blk_selection cursor = {.anchor = 5, .cursor = 5};
        TEST_CHECK(blk_editor_select(self.mine.editor, &cursor, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        const uint32_t start = rows[row].start;
        const uint32_t changed = rows[row].changed;
        const char letter[2] = {"ab.cd"[changed], '\0'};
        const blk_unit_range range = {.start = start, .end = 5};
        const blk_proposal one = {.label = text,
            .filter = {.text = &text.text[start], .text_bytes = 5U - start},
            .insert = text,
            .range_insert = range,
            .range_replace = range,
            .flags = BLK_PROPOSAL_RANGE,
            .id = 1};
        const blk_completion_accept accept = {.size = sizeof(accept)};
        steps_other(&self, changed, changed + 1U, letter);
        TEST_CHECK(steps_answer(&self, &one, 1) == BLK_OK);
        const blk_result done = blk_completion_accept_one(self.completion, &accept, NULL);
        TEST_CHECK(done == (rows[row].is_open ? BLK_OK : BLK_INVALID));
        steps_close(&self);
    }
}

// The first proposal took out a letter that the other person deletes too, before they know it. That
// is not seen in this text, and undo does not bring the letter back, so the ranges of the next
// proposal are of other letters: it does not take the place of the first one (#785).
static void test_another_one_deletes_what_went_out(void) {
    static const struct {
        const char *text; // The cursor is at `at`.
        const char *first;
        const char *second;
        uint32_t at;
        uint32_t written; // Where the other person writes `OTHER` before the first one goes in.
        uint32_t deleted; // The letter that they delete after it, in the text of before. Or none.
        blk_result done;
    } rows[] = {
        {"x", "oneOTHER", "twoOTHER", 0, 1, UINT32_MAX, BLK_OK},
        {"x", "oneOTHER", "oneOTHER", 0, 1, 0, BLK_NOTHING_TO_DO},
        {"a xy b", "a oneOTHER b", "a twoOTHER b", 2, 4, UINT32_MAX, BLK_OK},
        {"a xy b", "a oneOTHER b", "a oneOTHER b", 2, 4, 2, BLK_NOTHING_TO_DO},
        {"a xy b", "a oneOTHER b", "a oneOTHER b", 2, 4, 3, BLK_NOTHING_TO_DO},
    };
    static const char *const texts[] = {"one", "two"};
    blk_proposal words[2];
    for (uint32_t at = 0; at < 2; at += 1) {
        const blk_piece text = {.text = (const uint8_t *)texts[at], .text_bytes = 3};
        words[at] = (blk_proposal){.label = text, .insert = text, .id = at + 1U};
    }
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        steps self;
        steps_open(&self, rows[row].text);
        const blk_selection cursor = {.anchor = rows[row].at, .cursor = rows[row].at};
        TEST_CHECK(blk_editor_select(self.mine.editor, &cursor, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        steps_other(&self, rows[row].written, rows[row].written, "OTHER");
        TEST_CHECK(steps_answer(&self, words, 2) == BLK_OK);
        blk_completion_accept accept = {
            .size = sizeof(accept), .flags = BLK_ACCEPT_OTHER_MODE | BLK_ACCEPT_WITH_OTHERS};
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        desk_text_is(&self.mine, rows[row].first);
        const uint32_t deleted = rows[row].deleted;
        if (deleted != UINT32_MAX) steps_other(&self, deleted, deleted + 1U, "");
        desk_text_is(&self.mine, rows[row].first);
        accept.flags = BLK_ACCEPT_INSTEAD;
        TEST_CHECK(blk_completion_other(self.completion, 1, &accept.at) == BLK_OK);
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == rows[row].done);
        desk_text_is(&self.mine, rows[row].second);
        TEST_CHECK(blk_completion_other(self.completion, 1, &accept.at) == rows[row].done);
        // Undo still takes back the one that is there, and nothing of the other person.
        TEST_CHECK(desk_does(&self.mine, BLK_DO_UNDO) == BLK_OK);
        TEST_CHECK(desk_gets(&self.other, &self.mine));
        TEST_CHECK(desk_gets(&self.mine, &self.other));
        static uint8_t text[DESK_TEXT_MAX];
        const uint32_t size = desk_text(&self.mine, text);
        const size_t before = strlen(rows[row].text) + 5U;
        TEST_CHECK(size == before - (deleted == UINT32_MAX ? 0U : 1U));
        steps_close(&self);
    }
}

// One that has no room, after another person did something that is not seen in this text: the text
// of before has another number then, and it is the same text (#786).
static void test_a_refused_one_after_others(void) {
    static const char *const accepted[] = {"\nx\nfoo", "foo\nx\nfoo"};
    static const char *const others[] = {"\nx\nfour", "four\nx\nfour"};
    static const blk_selection cursors[] = {{.anchor = 3, .cursor = 3}, {.anchor = 0, .cursor = 0}};
    const blk_piece foo = {.text = (const uint8_t *)"foo", .text_bytes = 3};
    const blk_piece four = {.text = (const uint8_t *)"four", .text_bytes = 4};
    for (uint32_t moments = 0; moments < 8U; moments += 1) {
        const uint32_t moment = moments % 4U;
        const uint32_t more = moments / 4U;
        steps self;
        steps_open(&self, "\nx\n");
        TEST_CHECK(blk_editor_select(self.mine.editor, cursors, 1U + more, NULL) == BLK_OK);
        desk_types(&self.mine, "f");
        steps_theirs_out(&self);
        if (moment == 1U) steps_theirs_out_too(&self);
        const blk_proposal words[] = {{.label = foo, .insert = foo, .id = 1},
            {.label = four, .insert = four, .id = 2}, steps_too_long("fox")};
        TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
        TEST_CHECK(steps_answer(&self, words, 3) == BLK_OK);
        const uint32_t too_long = steps_proposal_at(&self, STEPS_TOO_LONG);
        const uint32_t second = steps_proposal_at(&self, 2);
        TEST_CHECK(too_long != BLK_COMPLETION_NONE && second != BLK_COMPLETION_NONE);
        steps_refused(&self, too_long, false);
        // It can be done again, and one that fits goes in.
        if (moment == 2U) steps_theirs_out_too(&self);
        steps_refused(&self, too_long, false);
        blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_WITH_OTHERS};
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        desk_text_is(&self.mine, accepted[more]);
        if (moment == 3U) steps_theirs_out_too(&self);
        accept.flags = BLK_ACCEPT_INSTEAD;
        steps_refused(&self, too_long, true);
        steps_refused(&self, too_long, true);
        while (accept.at != second) {
            TEST_CHECK(blk_completion_other(self.completion, 1, &accept.at) == BLK_OK);
        }
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        desk_text_is(&self.mine, others[more]);
        steps_close(&self);
    }
}

// The same mistake was where a replacement of all goes back in the middle.
static void test_a_stopped_replacement_after_others(void) {
    uint32_t stopped = 0;
    for (uint32_t short_steps = 0; short_steps < 64U; short_steps += 1) {
        steps self;
        steps_open(&self, "e e e e");
        const blk_selection second = {.anchor = 2, .cursor = 3};
        TEST_CHECK(blk_editor_select(self.mine.editor, &second, 1, NULL) == BLK_OK);
        steps_theirs_out(&self);
        steps_theirs_out_too(&self);
        stopped += steps_replace_stops(&self, short_steps) ? 1U : 0U;
        steps_close(&self);
    }
    TEST_CHECK(stopped > 1U && stopped < 64U);
}

// What another person wrote before the proposals were asked goes out with the word, as any other
// text, also when they are asked again by the one that was accepted.
static void test_others_wrote_before_asking(void) {
    const blk_piece text = {.text = (const uint8_t *)"foo", .text_bytes = 3};
    const blk_proposal foo = {.label = text, .insert = text, .id = 1};
    steps self;
    steps_open(&self, "x f");
    const blk_selection cursor = {.anchor = 3, .cursor = 3};
    TEST_CHECK(blk_editor_select(self.mine.editor, &cursor, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_completion_ask(self.completion, 0) == BLK_OK);
    steps_other(&self, 3, 3, "zz");
    TEST_CHECK(steps_answer(&self, &foo, 1) == BLK_OK);
    blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_ASKS};
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    desk_text_is(&self.mine, "x foozz");
    TEST_CHECK(steps_answer(&self, &foo, 1) == BLK_OK);
    accept.flags = BLK_ACCEPT_OTHER_MODE;
    TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
    desk_text_is(&self.mine, "x foo");
    steps_close(&self);
}

// Without room to know where the cursor was, the list closes when somebody else writes.
static void test_accepting_beside_others_without_places(void) {
    static const beside alone[] = {
        {"x f|", "(", "", "x f(o)", AT_ANY_MOMENT, 0, 0, 0},
        {"x f|ar y", "", "", "x foo y", AT_ANY_MOMENT, 0, 0, BLK_ACCEPT_OTHER_MODE},
    };
    static const beside both[] = {
        {"x | y", "", "zz ", "x zz  y", BEFORE_ACCEPTING, 0, 0, 0},
        {"x f|", "", "zz", "x fzz", BEFORE_ACCEPTING, 0, 0, 0},
        {"x f|ar y", "", "zz", "x fzzar y", BEFORE_ACCEPTING, 0, 0, BLK_ACCEPT_OTHER_MODE},
    };
    for (uint32_t row = 0; row < sizeof(alone) / sizeof(alone[0]); row += 1) {
        TEST_CHECK(beside_run(&alone[row], BEFORE_ACCEPTING, true));
    }
    for (uint32_t row = 0; row < sizeof(both) / sizeof(both[0]); row += 1) {
        TEST_CHECK(!beside_run(&both[row], BEFORE_ACCEPTING, true));
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_accepting_beside_others),
        TEST_CASE(test_another_one_moves_the_word),
        TEST_CASE(test_another_one_writes_among_the_letters),
        TEST_CASE(test_another_one_changes_the_word_first),
        TEST_CASE(test_another_one_deletes_what_went_out),
        TEST_CASE(test_a_refused_one_after_others),
        TEST_CASE(test_a_stopped_replacement_after_others),
        TEST_CASE(test_others_wrote_before_asking),
        TEST_CASE(test_accepting_beside_others_without_places),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
