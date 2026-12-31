// Two people edit at once, each one with an editor. Nothing breaks, what a number of the text says
// is so, and all end with the same text.
#include "together/editors.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "together/desk.h"
#include "together/steps.h"

#include <stdint.h>

static void run_random(uint32_t seed, uint32_t size, uint32_t times) {
    static uint8_t data[4096];
    TEST_CHECK(size <= sizeof(data));
    test_random random = {.state = seed};
    for (uint32_t time = 0; time < times; time += 1) {
        for (uint32_t at = 0; at < size; at += 1) data[at] = (uint8_t)test_random_next(&random);
        editors_run(data, size);
    }
}

static void test_short_sessions(void) {
    run_random(1, 100, 300);
}

static void test_long_sessions(void) {
    run_random(2, 1000, 120);
}

// Only the ones where the other person writes in what a proposal replaces, for most of what may go
// wrong needs several things at once.
static void test_proposals_with_company(void) {
    static uint8_t data[400];
    test_random random = {.state = 5};
    for (uint32_t time = 0; time < 300; time += 1) {
        // The first byte says that it is one of those.
        for (uint32_t at = 1; at < sizeof(data); at += 1) {
            data[at] = (uint8_t)test_random_next(&random);
        }
        steps_run(data, sizeof(data));
    }
}

// The person of the first desk: `u` is undo, `r` is redo, and any other letter is typed. With `o`
// the other one writes at the end of the text.
static void keys_go(const steps *self, const char *keys) {
    for (const char *key = keys; *key != 0; key += 1) {
        if (*key == 'u' || *key == 'r') {
            (void)desk_does(&self->mine, *key == 'u' ? BLK_DO_UNDO : BLK_DO_REDO);
            blk_completion_follow(self->completion);
        } else if (*key == 'o') {
            TEST_CHECK(desk_gets(&self->other, &self->mine));
            const uint64_t end = blk_text_end(blk_document_text(self->other.document)).byte;
            steps_other(self, end, end, "x");
        } else {
            desk_types(&self->mine, (const char[]){*key, 0});
        }
    }
}

static blk_proposal word(const char *text) {
    const blk_piece piece = {.text = (const uint8_t *)text, .text_bytes = 3};
    return (blk_proposal){.label = piece, .insert = piece, .kind = BLK_PROPOSAL_FUNCTION, .id = 1};
}

// The other edits of a proposal that a person took back go nowhere, whoever wrote since then
// (#706).
static void test_late_edits_after_undo(void) {
    static const struct {
        const char *keys;
        const char *text;
        blk_result result;
    } rows[] = {
        {"", "!far", BLK_OK},
        {"o", "!farx", BLK_OK},
        {"oa", "!farax", BLK_OK},
        {"ua", "fa", BLK_NOTHING_TO_DO},
        {"uo", "fx", BLK_NOTHING_TO_DO},
        {"ou", "fx", BLK_NOTHING_TO_DO},
        {"uob", "fbx", BLK_NOTHING_TO_DO},
        {"oub", "fbx", BLK_NOTHING_TO_DO},
        {"oubu", "fx", BLK_NOTHING_TO_DO},
        {"our", "!farx", BLK_OK},
        {"uor", "!xfar", BLK_OK},
        {"ouro", "!farxx", BLK_OK},
        {"ouor", "!farxx", BLK_OK},
        {"oauu", "fx", BLK_NOTHING_TO_DO},
    };
    const blk_proposal far_one = word("far");
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        steps self;
        steps_open(&self, "f");
        const blk_selection end = {.anchor = 1, .cursor = 1};
        TEST_CHECK(blk_editor_select(self.mine.editor, &end, 1, NULL) == BLK_OK);
        TEST_CHECK(steps_accept(&self, &far_one, 1, BLK_ACCEPT_LATE) == BLK_OK);
        keys_go(&self, rows[row].keys);
        TEST_CHECK(steps_edits_come(&self) == rows[row].result);
        desk_text_is(&self.mine, rows[row].text);
        steps_close(&self);
    }
}

// A snippet that a person took back is not open any more, and the next one starts as any (#707).
static void test_a_snippet_after_undo(void) {
    static const struct {
        const char *keys;
        uint32_t is_open;
        const char *text; // With another snippet.
    } rows[] = {
        {"", 1, "<<aa, bb>, bb>"},
        {"u", 0, "<aa, bb>"},
        {"o", 1, "<<aa, bb>, bb>x"},
        {"ou", 0, "<aa, bb>x"},
        {"uo", 0, "<aa, bb>x"},
        {"oau", 1, "<<aa, bb>, bb>x"},
        {"oauu", 0, "<aa, bb>x"},
        {"oub", 0, "b<aa, bb>x"},
        {"our", 0, "<aa, bb><aa, bb>x"},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        steps self;
        steps_open(&self, "");
        TEST_CHECK(steps_snippet(&self));
        keys_go(&self, rows[row].keys);
        TEST_CHECK(steps_snippet_is_open(&self) == (rows[row].is_open != 0));
        TEST_CHECK(steps_snippet(&self));
        desk_text_is(&self.mine, rows[row].text);
        steps_close(&self);
    }
}

// Another proposal instead of the last one takes only the word that the first one took. The other
// person deletes what this one had deleted, which changes nothing here, but undo does not give the
// number of the text back.
static void test_another_one_instead(void) {
    const blk_proposal words[2] = {word("far"), word("foe")};
    for (uint32_t has_other = 0; has_other < 2; has_other += 1) {
        steps self;
        steps_open(&self, "foo tail z");
        const blk_edit edit = {.start = 9, .end = 10};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self.mine.document, &command, NULL) == BLK_OK);
        const blk_selection cursor = {.anchor = 1, .cursor = 1};
        TEST_CHECK(blk_editor_select(self.mine.editor, &cursor, 1, NULL) == BLK_OK);
        TEST_CHECK(steps_accept(&self, words, 2, BLK_ACCEPT_WITH_OTHERS | BLK_ACCEPT_OTHER_MODE) ==
                   BLK_OK);
        if (has_other != 0) steps_other(&self, 9, 10, "");
        blk_completion_accept accept = {.size = sizeof(accept), .flags = BLK_ACCEPT_INSTEAD};
        TEST_CHECK(blk_completion_other(self.completion, 1, &accept.at) == BLK_OK);
        TEST_CHECK(blk_completion_accept_one(self.completion, &accept, NULL) == BLK_OK);
        desk_text_is(&self.mine, "foe tail ");
        steps_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_short_sessions),
        TEST_CASE(test_long_sessions),
        TEST_CASE(test_proposals_with_company),
        TEST_CASE(test_late_edits_after_undo),
        TEST_CASE(test_a_snippet_after_undo),
        TEST_CASE(test_another_one_instead),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
