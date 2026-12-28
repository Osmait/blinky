// When the signatures open, stay and close: `parameterHintsModel.test.ts` of Monaco, and what the
// core has of its own. Here the app answers later, as a language server does.
#include "features/signatures.h"

#include "features/trigger_letters.h"

#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bk_signatures signatures_open(const char *letters, const char *again) {
    bk_signatures self = bk_signatures_create();
    TEST_CHECK(bk_signatures_letters_set(&self, name(letters), name(again)));
    return self;
}

// A letter from the keyboard changes the text, moves the cursor and is typed.
static void type(bk_signatures *self, char letter) {
    const bk_signatures_change change = {
        .has_text = true, .has_moved = true, .typed_last = (uint32_t)letter};
    bk_signatures_did(self, &change);
}

static void move(bk_signatures *self, bool is_mouse) {
    const bk_signatures_change change = {.has_moved = true, .is_mouse = is_mouse};
    bk_signatures_did(self, &change);
}

static void is_asked(const bk_signatures *self, uint32_t number, bk_signatures_cause cause,
    char letter, bool is_again) {
    TEST_CHECK(bk_signatures_is_asked(self));
    TEST_CHECK(self->request.number == number);
    TEST_CHECK(self->request.cause == cause);
    TEST_CHECK(self->request.letter == (uint32_t)letter);
    TEST_CHECK(self->request.is_again == is_again);
}

static void is_seen(const bk_signatures *self, uint32_t request, uint32_t active) {
    TEST_CHECK(self->seen.request == request);
    TEST_CHECK(self->seen.active == active);
}

// `Provider should get trigger character on type`.
static void a_letter_asks(void) {
    bk_signatures self = signatures_open("(", "");
    type(&self, '(');
    TEST_CHECK(self.is_waiting);
    TEST_CHECK(!bk_signatures_is_asked(&self));
    bk_signatures_tick(&self);
    is_asked(&self, 1, BK_SIGNATURES_CAUSE_LETTER, '(', false);
    is_seen(&self, 0, 0);
}

// `Provider should be retriggered if already active`, both.
static void it_asks_again(void) {
    bk_signatures self = signatures_open("ab", "");
    type(&self, 'a');
    bk_signatures_tick(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 1, 0));
    is_seen(&self, 1, 0);
    type(&self, 'b');
    bk_signatures_tick(&self);
    is_asked(&self, 2, BK_SIGNATURES_CAUSE_LETTER, 'b', true);
    is_seen(&self, 1, 0);
}

// `Provider should not be retriggered if previous help is canceled first`. In that test the source
// closes them before it returns, so Monaco still says that it asks again. A source that answers
// later finds nothing.
static void after_closing_it_is_the_first_time(void) {
    bk_signatures self = signatures_open("(", "");
    type(&self, '(');
    bk_signatures_tick(&self);
    bk_signatures_cancel(&self);
    TEST_CHECK(!bk_signatures_answer(&self, 1, 1, 0));
    type(&self, '(');
    bk_signatures_tick(&self);
    is_asked(&self, 2, BK_SIGNATURES_CAUSE_LETTER, '(', false);
    is_seen(&self, 0, 0);
}

// `Provider should get last trigger character when triggered multiple times and only be invoked
// once`.
static void the_last_letter_asks_once(void) {
    bk_signatures self = signatures_open("abc", "");
    type(&self, 'a');
    const uint32_t turn = self.turn;
    type(&self, 'b');
    type(&self, 'c');
    TEST_CHECK(self.turn != turn);
    bk_signatures_tick(&self);
    is_asked(&self, 1, BK_SIGNATURES_CAUSE_LETTER, 'c', false);
    TEST_CHECK(bk_signatures_answer(&self, 1, 0, 0));
    bk_signatures_tick(&self);
    TEST_CHECK(!bk_signatures_is_asked(&self));
    TEST_CHECK(self.request.number == 1);
}

// `Should cancel existing request when new request comes in`.
static void another_one_takes_its_place(void) {
    bk_signatures self = signatures_open("", "");
    bk_signatures_ask(&self);
    is_asked(&self, 1, BK_SIGNATURES_CAUSE_INVOKED, 0, false);
    bk_signatures_ask(&self);
    is_asked(&self, 2, BK_SIGNATURES_CAUSE_INVOKED, 0, true);
    TEST_CHECK(!bk_signatures_answer(&self, 1, 1, 0));
    is_seen(&self, 0, 0);
    TEST_CHECK(bk_signatures_answer(&self, 2, 1, 0));
    is_seen(&self, 2, 0);
}

// `Provider should be retriggered by retrigger character`.
static void some_letters_only_ask_again(void) {
    bk_signatures self = signatures_open("a", "b");
    type(&self, 'b');
    TEST_CHECK(!self.is_waiting);
    type(&self, 'a');
    bk_signatures_tick(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 1, 0));
    type(&self, 'b');
    bk_signatures_tick(&self);
    is_asked(&self, 2, BK_SIGNATURES_CAUSE_LETTER, 'b', true);
}

// `should use first result from multiple providers`: the source is told which one was seen, and
// says which one is next.
static void the_answer_says_which_one(void) {
    bk_signatures self = signatures_open("a", "");
    type(&self, 'a');
    bk_signatures_tick(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 1, 0));
    type(&self, 'a');
    bk_signatures_tick(&self);
    TEST_CHECK(self.request.is_again);
    TEST_CHECK(bk_signatures_answer(&self, 2, 1, self.seen.active + 1U));
    is_seen(&self, 2, 1);
}

// `Quick typing should use the first trigger character`.
static void quick_typing(void) {
    bk_signatures self = signatures_open("a", "");
    type(&self, 'a');
    type(&self, 'x');
    bk_signatures_tick(&self);
    is_asked(&self, 1, BK_SIGNATURES_CAUSE_LETTER, 'a', false);
    TEST_CHECK(bk_signatures_answer(&self, 1, 1, 0));
    TEST_CHECK(!self.is_waiting);
}

// `Retrigger while a pending resolve is still going on should preserve last active signature
// #96702`.
static void the_ones_that_are_seen_stay(void) {
    bk_signatures self = signatures_open("a", "b");
    type(&self, 'a');
    bk_signatures_tick(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 2, 1));
    type(&self, 'b');
    bk_signatures_tick(&self);
    is_seen(&self, 1, 1);
    type(&self, 'b');
    // It comes late: something else was typed, and the next request is for that.
    TEST_CHECK(!bk_signatures_is_asked(&self));
    TEST_CHECK(!bk_signatures_answer(&self, 2, 1, 0));
    bk_signatures_tick(&self);
    is_asked(&self, 3, BK_SIGNATURES_CAUSE_LETTER, 'b', true);
    is_seen(&self, 1, 1);
    TEST_CHECK(bk_signatures_answer(&self, 3, 0, 0));
    is_seen(&self, 0, 0);
    TEST_CHECK(self.mode == BK_SIGNATURES_IDLE);
}

static void what_moves_the_cursor(void) {
    bk_signatures self = signatures_open("(", "");
    move(&self, false);
    TEST_CHECK(!self.is_waiting);
    bk_signatures_ask(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 1, 0));
    move(&self, false);
    bk_signatures_tick(&self);
    is_asked(&self, 2, BK_SIGNATURES_CAUSE_CHANGE, 0, true);
    TEST_CHECK(bk_signatures_answer(&self, 2, 1, 0));
    // What changes nothing asks nothing.
    bk_signatures_did(&self, &(bk_signatures_change){.is_mouse = true});
    is_seen(&self, 2, 0);
    TEST_CHECK(!self.is_waiting);
    move(&self, true);
    is_seen(&self, 0, 0);
    TEST_CHECK(self.mode == BK_SIGNATURES_IDLE);
    // By hand says more than a change that comes after it.
    type(&self, '(');
    bk_signatures_ask(&self);
    is_asked(&self, 3, BK_SIGNATURES_CAUSE_INVOKED, 0, false);
}

static void from_one_to_another(void) {
    bk_signatures self = signatures_open("(", "");
    bk_signatures_next(&self);
    bk_signatures_ask(&self);
    bk_signatures_previous(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 3, 1));
    bk_signatures_next(&self);
    is_seen(&self, 1, 2);
    bk_signatures_next(&self);
    is_seen(&self, 1, 0);
    bk_signatures_previous(&self);
    is_seen(&self, 1, 2);
    bk_signatures_previous(&self);
    is_seen(&self, 1, 1);
    // While others are on their way it does not move.
    bk_signatures_ask(&self);
    bk_signatures_next(&self);
    is_seen(&self, 1, 1);
    TEST_CHECK(bk_signatures_answer(&self, 2, 1, 0));
    bk_signatures_next(&self);
    bk_signatures_previous(&self);
    is_seen(&self, 2, 0);
}

static void without_going_around(void) {
    bk_signatures self = signatures_open("(", "");
    bk_signatures_options_set(&self, true, false);
    bk_signatures_ask(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 2, 0));
    bk_signatures_next(&self);
    is_seen(&self, 1, 1);
    bk_signatures_next(&self);
    is_seen(&self, 0, 0);
    bk_signatures_ask(&self);
    TEST_CHECK(bk_signatures_answer(&self, 2, 2, 0));
    bk_signatures_previous(&self);
    is_seen(&self, 0, 0);
    TEST_CHECK(self.mode == BK_SIGNATURES_IDLE);
}

static void only_by_hand(void) {
    bk_signatures self = signatures_open("(", "");
    type(&self, '(');
    bk_signatures_options_set(&self, false, true);
    TEST_CHECK(!self.is_waiting);
    type(&self, '(');
    TEST_CHECK(!self.is_waiting);
    bk_signatures_ask(&self);
    TEST_CHECK(bk_signatures_answer(&self, 1, 1, 0));
    // They still follow what is written.
    type(&self, 'x');
    bk_signatures_tick(&self);
    is_asked(&self, 2, BK_SIGNATURES_CAUSE_CHANGE, 0, true);
}

static void too_many_letters(void) {
    char many[BK_TRIGGER_LETTERS_MAX + 2U];
    for (uint32_t index = 0; index < BK_TRIGGER_LETTERS_MAX; index += 1) {
        many[index] = (char)('!' + (char)index);
    }
    many[BK_TRIGGER_LETTERS_MAX] = '\0';
    bk_signatures self = signatures_open("(", "");
    TEST_CHECK(bk_signatures_letters_set(&self, name(many), name("!\"#")));
    TEST_CHECK(self.again.count == BK_TRIGGER_LETTERS_MAX);
    TEST_CHECK(!bk_signatures_letters_set(&self, name(many), name("z")));
    TEST_CHECK(self.letters.count == BK_TRIGGER_LETTERS_MAX);
    TEST_CHECK(bk_signatures_letters_set(&self, name("é(é"), name("€")));
    TEST_CHECK(self.letters.count == 2);
    TEST_CHECK(self.again.count == 3);
    TEST_CHECK(self.again.points[2] == 0x20ACU);
}

// Zero says that nobody is asked, also after the last number.
static void the_requests_start_again(void) {
    bk_signatures self = signatures_open("(", "");
    self.request.number = UINT32_MAX - 1U;
    bk_signatures_ask(&self);
    is_asked(&self, UINT32_MAX, BK_SIGNATURES_CAUSE_INVOKED, '\0', false);
    bk_signatures_ask(&self);
    is_asked(&self, 1, BK_SIGNATURES_CAUSE_INVOKED, '\0', true);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_letter_asks),
        TEST_CASE(it_asks_again),
        TEST_CASE(after_closing_it_is_the_first_time),
        TEST_CASE(the_last_letter_asks_once),
        TEST_CASE(another_one_takes_its_place),
        TEST_CASE(some_letters_only_ask_again),
        TEST_CASE(the_answer_says_which_one),
        TEST_CASE(quick_typing),
        TEST_CASE(the_ones_that_are_seen_stay),
        TEST_CASE(what_moves_the_cursor),
        TEST_CASE(from_one_to_another),
        TEST_CASE(without_going_around),
        TEST_CASE(only_by_hand),
        TEST_CASE(too_many_letters),
        TEST_CASE(the_requests_start_again),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
