// When the proposals open, stay and close: `suggestModel.test.ts` of Monaco, and what the core has
// of its own. `completion_session_replay` compares many more with Monaco.
#include "edit/cursor.h"
#include "features/completion_accept.h"
#include "features/completion_session.h"

#include "base/result.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "features/completion.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_near.h"
#include "features/completion_world.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static completion_world world;
static bk_completion *const session = &world.completion;

// A text with the cursor at one place, and two sources: the letters that open each one.
static void session_open(const char *text, uint32_t column, const char *first, const char *second) {
    const char *const letters[] = {first, second};
    completion_world_open(&world, text, &completion_world_limits);
    completion_world_sources(&world, 2, letters);
    completion_world_select(&world, 0, column);
}

static void session_close(void) {
    completion_world_close(&world);
}

static void is_asked(bk_completion_mode mode, bk_completion_cause cause, uint64_t sources) {
    TEST_CHECK(session->mode == mode);
    TEST_CHECK(session->request.is_waiting);
    TEST_CHECK(session->request.cause == cause);
    TEST_CHECK(session->request.sources == sources);
}

static void is_closed(void) {
    TEST_CHECK(session->mode == BK_COMPLETION_IDLE);
    TEST_CHECK(session->seen == BK_COMPLETION_HIDDEN);
    TEST_CHECK(!session->request.is_waiting);
    completion_world_seen(&world, "");
}

static void delete_left(void) {
    completion_world_do(
        &world, (bk_do){.kind = BK_DO_DELETE_LEFT}, BK_COMPLETION_EVENT_DELETED_LEFT);
}

static void move(bk_do_kind kind) {
    completion_world_do(&world, (bk_do){.kind = kind}, BK_COMPLETION_EVENT_MOVED);
}

// The text from the start of the line to the cursor, as many providers do.
static bk_completion_proposal from_start(const char *label) {
    const bk_completion_range range = {.end = session->context.column};
    return (bk_completion_proposal){.label = completion_world_name(label),
        .insert = completion_world_name(label),
        .has_range = true,
        .range_insert = range,
        .range_replace = range};
}

static void answer_from_start(uint32_t source, bool is_incomplete, const char *label) {
    const bk_completion_proposal proposal = from_start(label);
    completion_world_start(&world);
    TEST_CHECK(bk_completion_add_some(session, source, is_incomplete, &proposal, 1) == 0);
    completion_world_show(&world);
}

// `events - cancel/trigger`.
static void asked_and_cancelled(void) {
    session_open("abc def", 0, "", "");
    bk_completion_ask(session);
    is_asked(BK_COMPLETION_MANUAL, BK_COMPLETION_CAUSE_INVOKED, 3);
    const uint32_t number = session->request.number;
    bk_completion_cancel(session);
    is_closed();
    // An answer that nobody waits for.
    TEST_CHECK(!bk_completion_open(session, number));
    bk_completion_ask(session);
    TEST_CHECK(session->request.number == number + 1U);
    TEST_CHECK(!bk_completion_open(session, number));
    TEST_CHECK(bk_completion_open(session, number + 1U));
    completion_world_show(&world);
    session_close();
}

// `events - suggest/empty`.
static void nothing_to_propose(void) {
    session_open("abc def", 0, "", "");
    bk_completion_ask(session);
    completion_world_answer(&world, "");
    TEST_CHECK(session->mode == BK_COMPLETION_MANUAL);
    TEST_CHECK(session->seen == BK_COMPLETION_EMPTY);
    bk_completion_cancel(session);
    completion_world_select(&world, 0, 2);
    completion_world_type(&world, "x");
    completion_world_select(&world, 0, 3);
    completion_world_type(&world, "x");
    TEST_CHECK(completion_world_tick(&world) == false); // In the middle of the word.
    completion_world_select(&world, 0, 5);
    completion_world_type(&world, "x");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_answer(&world, "");
    is_closed();
    session_close();
}

static void with_nobody_to_ask(void) {
    session_open("", 0, "", "");
    completion_world_sources(&world, 0, NULL);
    completion_world_type(&world, "a");
    TEST_CHECK(session->is_quick);
    TEST_CHECK(completion_world_tick(&world) == false);
    is_closed();
    session_close();
}

// `trigger - on type` and `Completion unexpectedly triggers on second keypress of an edit group in
// a snippet #43523`.
static void typing_opens(void) {
    session_open("abc def", 3, "", "");
    completion_world_type(&world, "d");
    TEST_CHECK(session->is_quick);
    TEST_CHECK(session->mode == BK_COMPLETION_IDLE);
    TEST_CHECK(completion_world_tick(&world));
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INVOKED, 3);
    completion_world_answer(&world, "abcd");
    completion_world_seen(&world, "*abcd");
    TEST_CHECK(!completion_world_tick(&world)); // Only once.
    session_close();
    session_open("d", 0, "", "");
    const bk_selection all = {.anchor = {.column = 0}, .place = {.column = 1}};
    (void)bk_editor_select(&world.editor, &all, 1);
    bk_completion_did(session, BK_COMPLETION_EVENT_OTHER);
    completion_world_type(&world, "e");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_answer(&world, "e");
    completion_world_seen(&world, "*e");
    session_close();
}

// `#17400: Keep filtering suggestModel.ts after space`.
static void a_label_with_a_space(void) {
    session_open("", 0, "", "");
    bk_completion_ask(session);
    const bk_completion_proposal table = {
        .label = completion_world_name("My Table"), .insert = completion_world_name("My Table")};
    completion_world_start(&world);
    completion_world_propose(&world, &table);
    completion_world_show(&world);
    completion_world_type(&world, "My");
    completion_world_seen(&world, "*My Table");
    completion_world_type(&world, " ");
    completion_world_seen(&world, "*My Table");
    TEST_CHECK(!session->request.is_waiting);
    session_close();
}

// `#21484: Trigger character always force a new completion session`.
static void a_letter_asks_again(void) {
    session_open("", 0, "", ".");
    completion_world_type(&world, "foo");
    TEST_CHECK(completion_world_tick(&world));
    answer_from_start(0, false, "foo.bar");
    completion_world_seen(&world, "*foo.bar");
    completion_world_type(&world, ".");
    // The ones that still match are seen, while only the source of the letter is asked.
    completion_world_seen(&world, "*foo.bar");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 2);
    TEST_CHECK(session->request.letter == '.');
    completion_world_start(&world);
    completion_world_give(&world, 1, false, "boom");
    completion_world_show(&world);
    completion_world_seen(&world, "*foo.bar boom");
    session_close();
}

// `Intellisense Completion doesn't respect space after equal sign (.html file), #29353`, 1 and 2.
static void nothing_matches(void) {
    static const char *const letters[] = {"+", " "};
    for (uint32_t index = 0; index < 2; index += 1) {
        session_open("fo", 2, "", "");
        bk_completion_ask(session);
        completion_world_answer(&world, "fo");
        completion_world_seen(&world, "*fo");
        completion_world_type(&world, letters[index]);
        is_closed();
        session_close();
    }
}

// `Incomplete suggestion results cause re-triggering when typing w/o further context, #28400`.
static void incomplete_and_no_word(void) {
    session_open("foo", 3, "", "");
    bk_completion_ask(session);
    answer_from_start(0, true, "foo");
    TEST_CHECK(bk_completion_model_incomplete(&session->model) == 1);
    completion_world_type(&world, ";");
    is_closed();
    bk_completion_cancel(session);
    session_close();
    session_open("foo", 3, "", "");
    bk_completion_ask(session);
    answer_from_start(0, true, "foo;");
    completion_world_type(&world, ";");
    completion_world_seen(&world, "*foo;");
    TEST_CHECK(session->mode == BK_COMPLETION_MANUAL);
    TEST_CHECK(!session->request.is_waiting);
    session_close();
}

// `Trigger character is provided in suggest context`. A text of many letters is as its last one.
static void the_letter_of_the_request(void) {
    session_open("", 0, ".", "\xF0\x9F\x98\x80");
    static const uint8_t many[] = "foo.";
    completion_world_do(&world,
        (bk_do){.kind = BK_DO_TYPE, .text = many, .text_bytes = 4, .is_keyboard = true},
        BK_COMPLETION_EVENT_TYPED);
    TEST_CHECK(session->mode == BK_COMPLETION_IDLE); // `will_type` was not called.
    TEST_CHECK(
        !bk_completion_will_type(session, completion_world_name("foo."), (bk_name){.text = NULL}));
    completion_world_do(&world,
        (bk_do){.kind = BK_DO_TYPE, .text = many, .text_bytes = 4, .is_keyboard = true},
        BK_COMPLETION_EVENT_TYPED);
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 1);
    TEST_CHECK(session->request.letter == '.');
    // An emoji is a word of one letter, which opens them as any word does.
    completion_world_answer(&world, "bar");
    static const uint8_t face[] = "\xF0\x9F\x98\x80";
    TEST_CHECK(!bk_completion_will_type(
        session, (bk_name){.text = face, .size = 4}, (bk_name){.text = NULL}));
    completion_world_do(&world,
        (bk_do){.kind = BK_DO_TYPE, .text = face, .text_bytes = 4, .is_keyboard = true},
        BK_COMPLETION_EVENT_TYPED);
    is_closed();
    session_close();
}

static void replace(uint32_t start, uint32_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    completion_world_do(&world, (bk_do){.kind = BK_DO_EDITS, .edits = &edit, .edits_count = 1},
        BK_COMPLETION_EVENT_OTHER);
}

// `Mac press and hold accent character insertion does not update suggestions, #35269`.
static void another_letter_without_moving(void) {
    session_open("", 0, "", "");
    completion_world_type(&world, "a");
    TEST_CHECK(completion_world_tick(&world));
    const bk_completion_proposal plain = from_start("abc");
    const bk_completion_proposal accent = from_start("\xC3\xA4"
                                                     "bc");
    completion_world_start(&world);
    completion_world_propose(&world, &plain);
    completion_world_propose(&world, &accent);
    completion_world_show(&world);
    completion_world_seen(&world, "*abc");
    replace(0, 1, "\xC3\xA4");
    completion_world_seen(&world, "*\xC3\xA4"
                                  "bc");
    TEST_CHECK(session->mode == BK_COMPLETION_AUTO);
    session_close();
}

// `Backspace should not always cancel code completion, #36491`.
static void backspace_asks_again(void) {
    session_open("abc def", 3, "", "");
    completion_world_type(&world, "d");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_answer(&world, "abcd");
    delete_left();
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INVOKED, 3);
    completion_world_answer(&world, "abc");
    completion_world_seen(&world, "*abc");
    session_close();
}

// `Fails to render completion details #47988`: with one more letter, only who had not finished is
// asked, and the others keep theirs.
static void only_the_incomplete_ones(void) {
    session_open("", 0, "", "");
    completion_world_type(&world, "c");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_start(&world);
    completion_world_give(&world, 0, true, "CompleteNot");
    completion_world_give(&world, 1, false, "Complete");
    completion_world_show(&world);
    completion_world_seen(&world, "*Complete CompleteNot");
    completion_world_type(&world, "o");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INCOMPLETE, 1);
    completion_world_seen(&world, "*Complete CompleteNot");
    completion_world_start(&world);
    completion_world_give(&world, 0, true, "CompleteOther");
    completion_world_show(&world);
    completion_world_seen(&world, "*Complete CompleteOther");
    session_close();
}

// `Trigger (full) completions when (incomplete) completions are already active #99504`.
static void another_word_starts(void) {
    session_open("", 0, "", "");
    completion_world_type(&world, "Z");
    TEST_CHECK(completion_world_tick(&world));
    bk_completion_proposal two = from_start("Z aaa");
    completion_world_start(&world);
    completion_world_propose(&world, &two);
    completion_world_show(&world);
    completion_world_seen(&world, "*Z aaa");
    completion_world_type(&world, " ");
    completion_world_seen(&world, "*Z aaa");
    completion_world_type(&world, "a");
    // The first source had something for the place before.
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INVOKED, 2);
    completion_world_start(&world);
    completion_world_give(&world, 1, false, "aaa");
    completion_world_show(&world);
    completion_world_seen(&world, "*Z aaa aaa");
    session_close();
}

// `registerCompletionItemProvider with letters as trigger characters block other completion items
// to show up #127815`.
static void a_letter_of_a_word(void) {
    session_open("", 0, "", "a.");
    completion_world_type(&world, ".");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 2);
    bk_completion_cancel(session);
    session_close();
    session_open("", 0, "", "a.");
    completion_world_type(&world, "a");
    TEST_CHECK(session->mode == BK_COMPLETION_IDLE);
    TEST_CHECK(completion_world_tick(&world));
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INVOKED, 3);
    session_close();
}

// `Unexpected suggest scoring #167242`.
static void words_and_whole_lines(void) {
    session_open("gi", 2, "", "");
    completion_world_type(&world, "t");
    TEST_CHECK(completion_world_tick(&world));
    const bk_completion_proposal whole = from_start("git.pull");
    completion_world_start(&world);
    completion_world_give(&world, 0, false, "pull");
    TEST_CHECK(bk_completion_add_some(session, 1, false, &whole, 1) == 0);
    completion_world_show(&world);
    completion_world_seen(&world, "*git.pull");
    completion_world_type(&world, ".p");
    // Another word starts, and `pull` did not match before it.
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INVOKED, 1);
    completion_world_seen(&world, "*git.pull");
    session_close();
}

// `Completion list closes unexpectedly when typing a digit after a word separator #169390`.
static void a_digit_after_a_dash(void) {
    session_open("foo", 3, "", "2");
    bk_completion_ask(session);
    const bk_completion_proposal first = from_start("foo-20");
    const bk_completion_proposal second = from_start("foo-hello");
    completion_world_start(&world);
    completion_world_propose(&world, &first);
    completion_world_propose(&world, &second);
    completion_world_show(&world);
    completion_world_seen(&world, "*foo-20 foo-hello");
    completion_world_type(&world, "-2");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 2);
    const bk_completion_proposal more = from_start("foo-210");
    completion_world_start(&world);
    TEST_CHECK(bk_completion_add_some(session, 1, false, &more, 1) == 0);
    completion_world_show(&world);
    completion_world_seen(&world, "*foo-20 foo-210");
    session_close();
}

// `Set refilter-flag, keep triggerKind`.
static void why_it_was_asked(void) {
    session_open("foo", 3, ".", "");
    completion_world_type(&world, "o");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_answer(&world, "fooo");
    TEST_CHECK(session->request.cause == BK_COMPLETION_CAUSE_INVOKED);
    completion_world_type(&world, ".");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 1);
    completion_world_answer(&world, "hello");
    completion_world_seen(&world, "*hello");
    completion_world_type(&world, "h");
    completion_world_seen(&world, "*hello");
    TEST_CHECK(session->request.cause == BK_COMPLETION_CAUSE_LETTER);
    TEST_CHECK(!session->request.is_waiting);
    session_close();
}

// `Snippets gone from IntelliSense #173244`: the snippets are of a source as any other.
static void snippets_stay(void) {
    session_open("", 0, ".", "");
    completion_world_type(&world, "l");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_start(&world);
    completion_world_give(&world, 0, true, "locals");
    completion_world_give(&world, 1, false, "log");
    completion_world_show(&world);
    completion_world_seen(&world, "*locals log");
    completion_world_type(&world, "o");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INCOMPLETE, 1);
    completion_world_start(&world);
    completion_world_give(&world, 0, true, "locals");
    completion_world_show(&world);
    completion_world_seen(&world, "*locals log");
    session_close();
}

// `suggest.test.ts`, and `Completion item sorting broken when using label details #153026`: what
// goes after a label is of the app.
static void the_order_of_the_snippets(void) {
    static const char *const wanted[] = {"*aaa zzz fff", "*aaa fff zzz", "*fff aaa zzz", "*fff"};
    static const bk_completion_snippets ways[] = {BK_COMPLETION_SNIPPETS_TOP,
        BK_COMPLETION_SNIPPETS_INLINE, BK_COMPLETION_SNIPPETS_BOTTOM, BK_COMPLETION_SNIPPETS_NONE};
    const bk_completion_proposal three[] = {
        {.label = completion_world_name("zzz"), .kind = BK_COMPLETION_SNIPPET},
        {.label = completion_world_name("aaa"), .kind = BK_COMPLETION_SNIPPET},
        {.label = completion_world_name("fff"), .kind = BK_COMPLETION_PROPERTY}};
    for (uint32_t index = 0; index < 4; index += 1) {
        session_open("", 0, "", "");
        session->settings.snippets = ways[index];
        bk_completion_ask(session);
        completion_world_start(&world);
        TEST_CHECK(bk_completion_add_some(session, 0, false, three, 3) == 0);
        completion_world_show(&world);
        completion_world_seen(&world, wanted[index]);
        session_close();
    }
    session_open("", 0, "", "");
    bk_completion_ask(session);
    completion_world_answer(&world, "ZZZ AAA III");
    completion_world_seen(&world, "*AAA III ZZZ");
    session_close();
}

// The ones of `offWhenInlineCompletions` and `string shorthand`.
static void quick_or_not(void) {
    session_open("abc def", 3, "", "");
    session->settings.quick_plain = BK_COMPLETION_QUICK_WITHOUT_GHOST;
    completion_world_type(&world, "d");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_answer(&world, "abcd");
    completion_world_seen(&world, "*abcd");
    bk_completion_cancel(session);
    session->has_ghost = true;
    completion_world_type(&world, "e");
    TEST_CHECK(session->is_quick);
    TEST_CHECK(!completion_world_tick(&world));
    TEST_CHECK(!session->is_quick);
    is_closed();
    session->has_ghost = false;
    session->settings.quick_plain = BK_COMPLETION_QUICK_INLINE;
    completion_world_type(&world, "f");
    TEST_CHECK(!completion_world_tick(&world));
    session->settings.quick_plain = BK_COMPLETION_QUICK_OFF;
    completion_world_type(&world, "g");
    TEST_CHECK(!session->is_quick);
    session_close();
}

static void quick_by_the_kind_of_code(void) {
    session_open("\"s\" #c", 2, "", "");
    completion_world_type(&world, "t");
    TEST_CHECK(!completion_world_tick(&world));
    completion_world_select(&world, 0, 7);
    completion_world_type(&world, "d");
    TEST_CHECK(!completion_world_tick(&world));
    session->settings.quick_comments = BK_COMPLETION_QUICK_ON;
    completion_world_type(&world, "e");
    TEST_CHECK(completion_world_tick(&world));
    bk_completion_cancel(session);
    completion_world_select(&world, 0, 3);
    completion_world_type(&world, "e");
    TEST_CHECK(!completion_world_tick(&world));
    session->settings.quick_strings = BK_COMPLETION_QUICK_ON;
    completion_world_type(&world, "f");
    TEST_CHECK(completion_world_tick(&world));
    bk_completion_cancel(session);
    // Without tokens nobody knows, and it waits. If all are the same, nobody asks for them.
    session->settings.quick_plain = BK_COMPLETION_QUICK_OFF;
    completion_world_type(&world, "g");
    const bk_tokens tokens = world.editor.tokens;
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN, .version = tokens.version - 1U};
    bk_tokens_need need;
    TEST_CHECK(bk_completion_tick(session, &need) == BK_NEEDS_TOKENS);
    TEST_CHECK(session->is_quick);
    world.editor.tokens = tokens;
    TEST_CHECK(completion_world_tick(&world));
    bk_completion_cancel(session);
    session->settings.quick_plain = BK_COMPLETION_QUICK_ON;
    completion_world_type(&world, "h");
    world.editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN, .version = tokens.version - 1U};
    TEST_CHECK(completion_world_tick(&world));
    completion_world_tokens(&world);
    session_close();
}

// What the mention of a person answers, in the tests of `reopenOnDelete`.
static void mention(void) {
    if (!session->request.is_waiting) return;
    completion_world_start(&world);
    completion_world_give(&world, 0, true, "abc index");
    completion_world_show(&world);
}

static void after(const char *letter, const char *wanted) {
    if (letter[0] == '<') {
        delete_left();
    } else {
        completion_world_type(&world, letter);
    }
    if (session->is_quick) (void)completion_world_tick(&world);
    mention();
    completion_world_seen(&world, wanted);
    TEST_CHECK((wanted[0] == '\0') == (session->mode == BK_COMPLETION_IDLE));
}

// `reopenOnDelete brings back suggestions on Backspace`.
static void backspace_opens_them_again(void) {
    static const char *const letters[] = {"@"};
    for (uint32_t index = 0; index < 4; index += 1) {
        const bool is_reopening = index % 2U == 1;
        const bool is_quick = index >= 2;
        completion_world_open(&world, "", &completion_world_limits);
        completion_world_sources(&world, 1, letters);
        session->settings.is_reopening = is_reopening;
        session->settings.quick_plain = is_quick ? BK_COMPLETION_QUICK_ON : BK_COMPLETION_QUICK_OFF;
        if (!is_quick) after("@", "*abc index");
        after("i", "*index");
        after("q", "");
        after("<", is_reopening ? "*index" : "");
        if (!is_quick) after("<", is_reopening ? "*abc index" : "");
        session_close();
    }
}

static void open_mentions(void) {
    static const char *const letters[] = {"@"};
    completion_world_open(&world, "", &completion_world_limits);
    completion_world_sources(&world, 1, letters);
    session->settings.is_reopening = true;
    session->settings.quick_plain = BK_COMPLETION_QUICK_OFF;
    after("@", "*abc index");
}

// `reopenOnDelete does not bring back suggestions after Escape, cursor keys, typing past the text,
// or turning it off`.
static void when_they_do_not_open_again(void) {
    open_mentions();
    after("i", "*index");
    bk_completion_cancel(session);
    after("<", "");
    session_close();
    open_mentions();
    after("i", "*index");
    after("q", "");
    move(BK_DO_LEFT);
    move(BK_DO_RIGHT);
    after("<", "");
    session_close();
    open_mentions();
    after("q", "");
    after(" ", "");
    after("a", "");
    after("b", "");
    after("<", "");
    session_close();
    open_mentions();
    after("i", "*index");
    move(BK_DO_LEFT);
    is_closed();
    session_close();
    open_mentions();
    after("i", "*index");
    after("q", "");
    session->settings.is_reopening = false;
    after("<", "");
    session_close();
}

// `reopenOnDelete brings back only suggestions that showed, from the providers that they came
// from`.
static void only_what_was_seen(void) {
    static const char *const starts[] = {"text ", "text."};
    static const char *const letters[] = {" .", "", "@"};
    for (uint32_t index = 0; index < 2; index += 1) {
        completion_world_open(&world, "", &completion_world_limits);
        completion_world_sources(&world, 3, letters);
        session->settings.is_reopening = true;
        session->settings.quick_plain = BK_COMPLETION_QUICK_OFF;
        completion_world_type(&world, starts[index]);
        is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 1);
        completion_world_answer(&world, "");
        is_closed();
        for (uint32_t round = 0; round < 3; round += 1) {
            delete_left();
            is_closed();
        }
        session_close();
    }
    open_mentions();
    after("i", "*index");
    after("q", "");
    after("x", "");
    delete_left();
    TEST_CHECK(session->request.sources == 1);
    mention();
    is_closed();
    after("<", "*index");
    session_close();
}

// `reopenOnDelete brings back suggestions that another trigger character added to`.
static void the_sources_of_both_letters(void) {
    static const char *const letters[] = {"@", ".", ""};
    session_open("", 0, "", "");
    completion_world_sources(&world, 3, letters);
    session->settings.is_reopening = true;
    session->settings.quick_plain = BK_COMPLETION_QUICK_OFF;
    completion_world_type(&world, "@");
    completion_world_answer(&world, "foo.bar");
    completion_world_type(&world, "f");
    completion_world_seen(&world, "*foo.bar");
    completion_world_type(&world, ".");
    completion_world_seen(&world, "*foo.bar");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 2);
    completion_world_start(&world);
    completion_world_give(&world, 1, false, "bar");
    completion_world_show(&world);
    completion_world_seen(&world, "*foo.bar bar");
    completion_world_type(&world, "b");
    completion_world_seen(&world, "*foo.bar bar");
    completion_world_type(&world, "q");
    is_closed();
    delete_left();
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_INVOKED, 3);
    completion_world_start(&world);
    completion_world_give(&world, 0, false, "foo.bar");
    completion_world_give(&world, 1, false, "bar");
    completion_world_show(&world);
    completion_world_seen(&world, "*bar foo.bar");
    session_close();
}

// What Monaco has no test for --------------------------------------------------------------------

static void asked_by_hand_they_stay_frozen(void) {
    session_open("fo", 2, "", "");
    bk_completion_ask(session);
    completion_world_answer(&world, "foo fob");
    completion_world_type(&world, "b");
    completion_world_seen(&world, "*fob");
    completion_world_type(&world, "x");
    TEST_CHECK(session->seen == BK_COMPLETION_FROZEN);
    completion_world_seen(&world, "*fob");
    // And they come back to life.
    delete_left();
    TEST_CHECK(session->seen == BK_COMPLETION_OPEN);
    completion_world_seen(&world, "*fob");
    session_close();
}

static void which_one_is_selected(void) {
    static const bk_completion_focus focus[] = {BK_COMPLETION_FOCUS_ALWAYS,
        BK_COMPLETION_FOCUS_NEVER, BK_COMPLETION_FOCUS_LETTER, BK_COMPLETION_FOCUS_QUICK};
    // By typing a word, by a letter, and by hand.
    static const bool wanted[][3] = {
        {true, true, true}, {false, false, true}, {false, true, true}, {true, false, true}};
    for (uint32_t index = 0; index < 4; index += 1) {
        for (uint32_t way = 0; way < 3; way += 1) {
            session_open("", 0, ".", "");
            session->settings.focus = focus[index];
            if (way == 2) bk_completion_ask(session);
            if (way == 1) completion_world_type(&world, ".");
            if (way == 0) completion_world_type(&world, "f");
            if (way == 0) TEST_CHECK(completion_world_tick(&world));
            completion_world_answer(&world, "foo fob");
            completion_world_seen(&world, wanted[index][way] ? "*fob foo" : "fob foo");
            bk_completion_select(session, BK_COMPLETION_GO_NEXT);
            completion_world_seen(&world, wanted[index][way] ? "fob *foo" : "*fob foo");
            session_close();
        }
    }
}

static void going_around(void) {
    session_open("", 0, "", "");
    bk_completion_select(session, BK_COMPLETION_GO_NEXT); // Nothing is seen.
    TEST_CHECK(session->selected == BK_INDEX_NONE);
    bk_completion_ask(session);
    completion_world_answer(&world, "a b c");
    bk_completion_select(session, BK_COMPLETION_GO_PREVIOUS);
    completion_world_seen(&world, "a b *c");
    bk_completion_select(session, BK_COMPLETION_GO_NEXT);
    completion_world_seen(&world, "*a b c");
    bk_completion_select(session, BK_COMPLETION_GO_LAST);
    completion_world_seen(&world, "a b *c");
    bk_completion_select(session, BK_COMPLETION_GO_FIRST);
    completion_world_seen(&world, "*a b c");
    bk_completion_select_at(session, 1);
    completion_world_seen(&world, "a *b c");
    session_close();
}

static void enter_accepts_or_not(void) {
    session_open("fo", 2, "", "");
    TEST_CHECK(!bk_completion_is_enter(session));
    completion_world_type(&world, "o");
    TEST_CHECK(completion_world_tick(&world));
    completion_world_answer(&world, "foo foobar");
    completion_world_seen(&world, "*foo foobar");
    TEST_CHECK(bk_completion_is_enter(session));
    session->settings.enter = BK_COMPLETION_ENTER_SMART;
    // It would write what there is.
    bk_completion_select_at(session, 0);
    TEST_CHECK(!bk_completion_is_enter(session));
    bk_completion_select_at(session, 1);
    TEST_CHECK(bk_completion_is_enter(session));
    session->settings.enter = BK_COMPLETION_ENTER_OFF;
    TEST_CHECK(!bk_completion_is_enter(session));
    bk_completion_cancel(session);
    // By hand it always does.
    session->settings.enter = BK_COMPLETION_ENTER_SMART;
    bk_completion_ask(session);
    completion_world_answer(&world, "foo");
    TEST_CHECK(bk_completion_is_enter(session));
    session_close();
}

static void what_tab_completes(void) {
    session_open("fo", 2, "", "");
    bk_completion_best_ask(session);
    TEST_CHECK(session->task == BK_COMPLETION_TASK_NONE);
    completion_world_answer(&world, "bar foo");
    TEST_CHECK(session->task == BK_COMPLETION_TASK_ACCEPT);
    completion_world_seen(&world, ""); // Nobody sees them.
    const uint32_t item = bk_completion_model_item(&session->model, session->best_at);
    TEST_CHECK(session->list.items[item].id == 1);
    bk_completion_cancel(session);
    // Nothing matches, or it is what there is: the key does what it always does.
    bk_completion_best_ask(session);
    completion_world_answer(&world, "bar");
    TEST_CHECK(session->task == BK_COMPLETION_TASK_FALL_BACK);
    bk_completion_cancel(session);
    bk_completion_best_ask(session);
    completion_world_answer(&world, "fo");
    TEST_CHECK(session->task == BK_COMPLETION_TASK_FALL_BACK);
    bk_completion_cancel(session);
    // If the cursor went to another place, nothing.
    bk_completion_best_ask(session);
    move(BK_DO_LEFT);
    completion_world_select(&world, 0, 0);
    is_closed();
    TEST_CHECK(session->task == BK_COMPLETION_TASK_NONE);
    session_close();
}

// Tab twice: the first one falls back, and an app that does nothing about it goes on well.
static void what_tab_completes_twice(void) {
    session_open("fo", 2, "", "");
    bk_completion_best_ask(session);
    bk_completion_best_ask(session);
    TEST_CHECK(session->task == BK_COMPLETION_TASK_FALL_BACK);
    completion_world_answer(&world, "foo");
    TEST_CHECK(session->task == BK_COMPLETION_TASK_ACCEPT);
    move(BK_DO_LEFT);
    TEST_CHECK(session->task == BK_COMPLETION_TASK_NONE);
    session_close();
}

static void at_the_end_of_a_word(void) {
    session_open("one two", 3, "", "");
    TEST_CHECK(bk_completion_is_word_end(session));
    completion_world_select(&world, 0, 2);
    TEST_CHECK(!bk_completion_is_word_end(session));
    completion_world_select(&world, 0, 4);
    TEST_CHECK(!bk_completion_is_word_end(session));
    completion_world_select(&world, 0, 7);
    TEST_CHECK(bk_completion_is_word_end(session));
    session_close();
}

// Zero is none, also after the last number.
static void the_requests_start_again(void) {
    session_open("  one\n  two", 5, "", "");
    session->request.number = UINT32_MAX;
    bk_completion_ask(session);
    TEST_CHECK(session->request.number == 1);
    completion_world_answer(&world, "one onetwo");
    TEST_CHECK(session->mode != BK_COMPLETION_IDLE);
    session_close();
}

static void when_the_cursor_leaves(void) {
    session_open("  one\n  two", 5, "", "");
    bk_completion_ask(session);
    completion_world_answer(&world, "one onetwo");
    move(BK_DO_LEFT);
    is_asked(BK_COMPLETION_MANUAL, BK_COMPLETION_CAUSE_INVOKED, 3);
    completion_world_answer(&world, "one onetwo");
    move(BK_DO_DOWN);
    is_closed();
    // To the start of the word, where there is none.
    completion_world_select(&world, 0, 3);
    bk_completion_ask(session);
    completion_world_answer(&world, "one onetwo");
    move(BK_DO_LEFT);
    is_closed();
    // A selection.
    completion_world_select(&world, 0, 5);
    bk_completion_ask(session);
    completion_world_answer(&world, "one onetwo");
    completion_world_do(
        &world, (bk_do){.kind = BK_DO_LEFT, .is_selecting = true}, BK_COMPLETION_EVENT_MOVED);
    is_closed();
    session_close();
}

static void in_a_composition_nothing_moves(void) {
    session_open("", 0, "", "");
    completion_world_do(
        &world, (bk_do){.kind = BK_DO_COMPOSE_START}, BK_COMPLETION_EVENT_COMPOSE_START);
    static const uint8_t accent[] = "\xC2\xB4";
    completion_world_do(&world, (bk_do){.kind = BK_DO_COMPOSE, .text = accent, .text_bytes = 2},
        BK_COMPLETION_EVENT_TYPED);
    TEST_CHECK(!session->is_quick);
    static const uint8_t letter[] = "\xC3\xA9";
    completion_world_do(&world,
        (bk_do){.kind = BK_DO_COMPOSE, .text = letter, .text_bytes = 2, .units_before = 1},
        BK_COMPLETION_EVENT_TYPED);
    TEST_CHECK(!session->is_quick);
    completion_world_do(
        &world, (bk_do){.kind = BK_DO_COMPOSE_END}, BK_COMPLETION_EVENT_COMPOSE_END);
    completion_world_text(&world, "\xC3\xA9");
    TEST_CHECK(session->is_quick);
    TEST_CHECK(completion_world_tick(&world));
    session_close();
}

static void other_sources_in_the_middle(void) {
    session_open("fo", 2, "", "");
    bk_completion_ask(session);
    completion_world_answer(&world, "foo");
    static const char *const one[] = {"."};
    completion_world_sources(&world, 1, one);
    is_asked(BK_COMPLETION_MANUAL, BK_COMPLETION_CAUSE_INVOKED, 1);
    completion_world_seen(&world, "*foo"); // Until the new ones come.
    completion_world_sources(&world, 0, NULL);
    is_closed();
    // Too many letters, or something that is not a text: nothing changes.
    completion_world_sources(&world, 1, one);
    const bk_name many = completion_world_name("0123456789abcdefg");
    TEST_CHECK(bk_completion_sources_set(session, &many, 1) == BK_LIMIT_REACHED);
    const bk_name broken = completion_world_name("\xC3");
    TEST_CHECK(bk_completion_sources_set(session, &broken, 1) == BK_INVALID);
    TEST_CHECK(session->sources == 1 && session->letters_count == 1);
    completion_world_type(&world, ".");
    is_asked(BK_COMPLETION_AUTO, BK_COMPLETION_CAUSE_LETTER, 1);
    session_close();
}

static void letters_do_not_open(void) {
    session_open("", 0, ".", "");
    session->settings.has_letters = false;
    completion_world_type(&world, ".");
    is_closed();
    session->settings.has_letters = true;
    session->has_ghost = true;
    completion_world_type(&world, ".");
    is_closed();
    session_close();
}

// `suggest.localityBonus`: only while the cursor is where they were asked.
static void the_closest_ones_go_first(void) {
    session_open("{ far {\n near \n } }", 0, "", "");
    completion_world_select(&world, 1, 6);
    session->settings.has_locality = true;
    bk_completion_ask(session);
    static const bk_completion_block blocks[] = {{.start = 6, .end = 17}, {.start = 0, .end = 19}};
    completion_world_start(&world);
    completion_world_give(&world, 0, false, "far near");
    bk_completion_show(session, blocks, 2);
    completion_world_seen(&world, "*near far");
    bk_completion_cancel(session);
    // Only where they were asked. One letter less looks at all of them again.
    completion_world_select(&world, 1, 1);
    bk_completion_ask(session);
    completion_world_start(&world);
    completion_world_give(&world, 0, false, "nab near");
    bk_completion_show(session, blocks, 2);
    completion_world_seen(&world, "*near nab");
    completion_world_type(&world, "na");
    delete_left();
    completion_world_seen(&world, "*nab near");
    delete_left();
    bk_completion_cancel(session);
    completion_world_select(&world, 1, 6);
    session->settings.has_locality = false;
    bk_completion_ask(session);
    completion_world_start(&world);
    completion_world_give(&world, 0, false, "far near");
    bk_completion_show(session, blocks, 2);
    completion_world_seen(&world, "*far near");
    session_close();
}

static void what_does_not_fit(void) {
    bk_completion_limits limits = completion_world_limits;
    limits.items_max = 2;
    completion_world_open(&world, "", &limits);
    static const char *const letters[] = {""};
    completion_world_sources(&world, 1, letters);
    bk_completion_ask(session);
    const bk_completion_proposal some[] = {
        {.label = completion_world_name("a"), .insert = completion_world_name("a")},
        {.label = completion_world_name("b"), .insert = completion_world_name("b")},
        {.label = completion_world_name("c"), .insert = completion_world_name("c")}};
    completion_world_start(&world);
    TEST_CHECK(bk_completion_add_some(session, 0, false, some, 3) == 1);
    completion_world_show(&world);
    completion_world_seen(&world, "*a b");
    TEST_CHECK(session->list.missing_count == 1);
    session_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(asked_and_cancelled),
        TEST_CASE(nothing_to_propose),
        TEST_CASE(with_nobody_to_ask),
        TEST_CASE(typing_opens),
        TEST_CASE(a_label_with_a_space),
        TEST_CASE(a_letter_asks_again),
        TEST_CASE(nothing_matches),
        TEST_CASE(incomplete_and_no_word),
        TEST_CASE(the_letter_of_the_request),
        TEST_CASE(another_letter_without_moving),
        TEST_CASE(backspace_asks_again),
        TEST_CASE(only_the_incomplete_ones),
        TEST_CASE(another_word_starts),
        TEST_CASE(a_letter_of_a_word),
        TEST_CASE(words_and_whole_lines),
        TEST_CASE(a_digit_after_a_dash),
        TEST_CASE(why_it_was_asked),
        TEST_CASE(snippets_stay),
        TEST_CASE(the_order_of_the_snippets),
        TEST_CASE(quick_or_not),
        TEST_CASE(quick_by_the_kind_of_code),
        TEST_CASE(backspace_opens_them_again),
        TEST_CASE(when_they_do_not_open_again),
        TEST_CASE(only_what_was_seen),
        TEST_CASE(the_sources_of_both_letters),
        TEST_CASE(asked_by_hand_they_stay_frozen),
        TEST_CASE(which_one_is_selected),
        TEST_CASE(going_around),
        TEST_CASE(enter_accepts_or_not),
        TEST_CASE(what_tab_completes),
        TEST_CASE(what_tab_completes_twice),
        TEST_CASE(at_the_end_of_a_word),
        TEST_CASE(when_the_cursor_leaves),
        TEST_CASE(the_requests_start_again),
        TEST_CASE(in_a_composition_nothing_moves),
        TEST_CASE(other_sources_in_the_middle),
        TEST_CASE(letters_do_not_open),
        TEST_CASE(the_closest_ones_go_first),
        TEST_CASE(what_does_not_fit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
