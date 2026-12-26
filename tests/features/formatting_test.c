#include "features/formatting.h"

#include "base/units.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static bk_formatting formatting_open(void) {
    bk_formatting self = {.is_on_type = true, .is_on_paste = true};
    const char *letters = ";}";
    TEST_CHECK(bk_formatting_letters_set(
        &self, (bk_name){.text = (const uint8_t *)letters, .size = (uint32_t)strlen(letters)}));
    return self;
}

static bk_formatting_change typed(uint32_t letter) {
    return (bk_formatting_change){
        .typed_last = letter, .has_moved = true, .is_one_cursor = true, .place = {20}, .line = {4}};
}

static bk_formatting_change pasted(void) {
    return (bk_formatting_change){.is_paste = true,
        .has_moved = true,
        .is_one_cursor = true,
        .start = {10},
        .end = {30},
        .place = {30},
        .line = {5}};
}

static bool is_asked(const bk_formatting *self) {
    return self->request.cause != BK_FORMATTING_CAUSE_NONE;
}

static void after_a_letter(void) {
    bk_formatting self = formatting_open();
    bk_formatting_change change = typed('a');
    bk_formatting_did(&self, &change);
    TEST_CHECK(!is_asked(&self));
    change = typed('}');
    bk_formatting_did(&self, &change);
    TEST_CHECK(self.request.cause == BK_FORMATTING_CAUSE_TYPED);
    TEST_CHECK(self.request.letter == '}');
    TEST_CHECK(self.request.start.at == 20 && self.request.end.at == 20);
    const uint32_t first = self.request.number;
    // The cursor may go on, and so may what is after the line.
    change = (bk_formatting_change){.has_moved = true, .is_one_cursor = true};
    bk_formatting_did(&self, &change);
    bk_formatting_edited(&self, (bk_line){5}, (bk_byte){25});
    TEST_CHECK(is_asked(&self));
    bk_formatting_edited(&self, (bk_line){4}, (bk_byte){20});
    TEST_CHECK(!is_asked(&self));
    TEST_CHECK(!bk_formatting_answer(&self, first, 20));
    change = typed(';');
    bk_formatting_did(&self, &change);
    TEST_CHECK(self.request.number != first);
    TEST_CHECK(!bk_formatting_answer(&self, first, 20));
    TEST_CHECK(bk_formatting_answer(&self, self.request.number, 20));
    TEST_CHECK(!bk_formatting_answer(&self, self.request.number, 20));
}

// Only the edits before all that changed below the line are of the text that there is.
static void what_changes_below(void) {
    static const uint32_t places[] = {40, 25, 30};
    for (uint32_t end = 23; end < 28; end += 1) {
        bk_formatting self = formatting_open();
        const bk_formatting_change change = typed(';');
        bk_formatting_did(&self, &change);
        for (uint32_t index = 0; index < 3; index += 1) {
            bk_formatting_edited(&self, (bk_line){5}, (bk_byte){places[index]});
        }
        const uint32_t request = self.request.number;
        TEST_CHECK(bk_formatting_answer(&self, request, end) == (end < 25));
        TEST_CHECK(!is_asked(&self));
        // The next one is of the text as it is now.
        bk_formatting_did(&self, &change);
        TEST_CHECK(bk_formatting_answer(&self, self.request.number, UINT32_MAX));
    }
}

static void when_nobody_is_asked(void) {
    bk_formatting self = formatting_open();
    bk_formatting_change change = typed('}');
    change.is_one_cursor = false;
    bk_formatting_did(&self, &change);
    change = typed('}');
    change.has_selection = true;
    bk_formatting_did(&self, &change);
    change = pasted();
    change.is_one_cursor = false;
    bk_formatting_did(&self, &change);
    self.is_on_type = false;
    self.is_on_paste = false;
    change = typed('}');
    bk_formatting_did(&self, &change);
    change = pasted();
    bk_formatting_did(&self, &change);
    TEST_CHECK(self.request.number == 0);
}

static void after_a_paste_or_by_hand(void) {
    bk_formatting self = formatting_open();
    const bk_formatting_change paste = pasted();
    const bk_formatting_change still = {.is_one_cursor = true};
    const bk_formatting_change moved = {.has_moved = true, .is_one_cursor = true};
    bk_formatting_did(&self, &paste);
    TEST_CHECK(self.request.cause == BK_FORMATTING_CAUSE_PASTED);
    TEST_CHECK(self.request.start.at == 10 && self.request.end.at == 30);
    bk_formatting_did(&self, &still);
    TEST_CHECK(is_asked(&self));
    bk_formatting_did(&self, &moved);
    TEST_CHECK(!is_asked(&self));
    bk_formatting_ask(&self, (bk_byte){0}, (bk_byte){40}, (bk_line){6});
    TEST_CHECK(self.request.cause == BK_FORMATTING_CAUSE_ASKED);
    bk_formatting_edited(&self, (bk_line){9}, (bk_byte){39});
    TEST_CHECK(!is_asked(&self));
    bk_formatting_ask(&self, (bk_byte){0}, (bk_byte){40}, (bk_line){6});
    bk_formatting_did(&self, &paste);
    TEST_CHECK(self.request.cause == BK_FORMATTING_CAUSE_PASTED);
    bk_formatting_cancel(&self);
    TEST_CHECK(!is_asked(&self));
    self.request.number = UINT32_MAX;
    bk_formatting_ask(&self, (bk_byte){0}, (bk_byte){0}, (bk_line){0});
    TEST_CHECK(self.request.number == 1); // Zero says that nobody is asked.
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(after_a_letter),
        TEST_CASE(what_changes_below),
        TEST_CASE(when_nobody_is_asked),
        TEST_CASE(after_a_paste_or_by_hand),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
