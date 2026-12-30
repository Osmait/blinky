// What accepting a proposal writes: `suggestController.test.ts` of Monaco, and what the core has of
// its own. `completion_session_replay` compares many more with Monaco.
#include "features/completion_accept.h"

#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "features/completion.h"
#include "features/completion_list.h"
#include "features/completion_session.h"
#include "features/completion_world.h"
#include "rules/grammar.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static completion_world world;
static bk_completion *const session = &world.completion;
static bk_snippet_values values;

static void session_open(const char *text, uint32_t line, uint32_t column) {
    static const char *const letters[] = {""};
    completion_world_open(&world, text, &completion_world_limits);
    completion_world_sources(&world, 1, letters);
    completion_world_select(&world, line, column);
    values = (bk_snippet_values){.random = {1, 2}};
}

static void session_close(void) {
    completion_world_close(&world);
}

static bk_completion_range at(uint32_t line, uint32_t start, uint32_t end) {
    return (bk_completion_range){.line = line, .start = start, .line_end = line, .end = end};
}

static bk_completion_proposal propose(const char *label, const char *insert) {
    return (bk_completion_proposal){
        .label = completion_world_name(label), .insert = completion_world_name(insert)};
}

static bk_completion_edit edit(uint32_t line, uint32_t start, uint32_t end, const char *text) {
    return (bk_completion_edit){.range = at(line, start, end), .text = completion_world_name(text)};
}

static void answer(const bk_completion_proposal *proposals, uint32_t count) {
    completion_world_start(&world);
    for (uint32_t index = 0; index < count; index += 1) {
        completion_world_propose(&world, &proposals[index]);
    }
    completion_world_show(&world);
}

static void ask(const bk_completion_proposal *proposals, uint32_t count) {
    bk_completion_ask(session);
    answer(proposals, count);
}

static bk_done accept_with(bk_completion_accept accept) {
    accept.values = &values;
    const bk_completion_accepted accepted = bk_completion_accept_one(session, &accept);
    completion_world_tokens(&world);
    return accepted.done;
}

static void accept(void) {
    TEST_CHECK(session->selected != BK_INDEX_NONE);
    const bk_done done = accept_with(
        (bk_completion_accept){.at = session->selected, .has_others = true});
    TEST_CHECK(done.result == BK_OK);
}

static void undo(void) {
    completion_world_do(&world, (bk_do){.kind = BK_DO_UNDO}, BK_COMPLETION_EVENT_OTHER);
}

static void is_cursor(uint32_t line, uint32_t column) {
    const bk_spot spot = world.editor.cursors.cursors[0].place;
    TEST_CHECK(spot.line.at == line);
    TEST_CHECK(spot.column == column);
}

// `postfix completion reports incorrect position #86984`.
static void other_edits_before_it(void) {
    session_open("    foo.le", 0, 10);
    bk_completion_proposal let = propose("let", "let ${1:name} = foo$0");
    let.is_snippet = true;
    let.has_edits = true;
    let.has_range = true;
    let.range_insert = at(0, 8, 10);
    let.range_replace = at(0, 8, 10);
    ask(&let, 1);
    const bk_completion_edit edits[] = {edit(0, 4, 8, "")};
    const bk_done done = accept_with(
        (bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
    TEST_CHECK(done.result == BK_OK);
    completion_world_text(&world, "    let name = foo");
    undo();
    completion_world_text(&world, "    foo.le");
    session_close();
}

// `use additionalTextEdits sync when possible`.
static void other_edits_that_are_there(void) {
    session_open("hello\nhallo", 1, 5);
    bk_completion_proposal let = propose("let", "hello");
    let.has_range = true;
    let.range_insert = at(1, 5, 5);
    let.range_replace = at(1, 5, 5);
    ask(&let, 1);
    const bk_completion_edit edits[] = {edit(0, 0, 0, "I came sync")};
    (void)accept_with((bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
    completion_world_text(&world, "I came synchello\nhallohello");
    session_close();
}

static bk_completion_proposal at_the_cursor(const char *label, const char *insert) {
    bk_completion_proposal proposal = propose(label, insert);
    const uint32_t column = world.editor.cursors.cursors[0].place.column;
    const uint32_t line = world.editor.cursors.cursors[0].place.line.at;
    proposal.has_range = true;
    proposal.range_insert = at(line, column, column);
    proposal.range_replace = proposal.range_insert;
    return proposal;
}

static void accept_late(void) {
    const bk_done done = accept_with((bk_completion_accept){.at = 0, .is_late = true});
    TEST_CHECK(done.result == BK_OK);
}

static bk_result late(uint32_t line, uint32_t column, const char *text) {
    const bk_completion_edit one = edit(line, column, column, text);
    const bk_done done = bk_completion_late_edits(session, &one, 1);
    completion_world_tokens(&world);
    return done.result;
}

// `resolve additionalTextEdits async when needed`.
static void other_edits_that_come_late(void) {
    session_open("hello\nhallo", 1, 5);
    const bk_completion_proposal let = at_the_cursor("let", "hello");
    ask(&let, 1);
    accept_late();
    completion_world_text(&world, "hello\nhallohello");
    TEST_CHECK(late(0, 0, "I came late") == BK_OK);
    completion_world_text(&world, "I came latehello\nhallohello");
    // Only one undo.
    undo();
    completion_world_text(&world, "hello\nhallo");
    // Once.
    TEST_CHECK(late(0, 0, "again") == BK_NOTHING_TO_DO);
    session_close();
}

// `resolve additionalTextEdits async when needed (typing)`.
static void typing_before_they_come(void) {
    session_open("hello\nhallo", 1, 5);
    const bk_completion_proposal let = at_the_cursor("let", "hello");
    ask(&let, 1);
    accept_late();
    is_cursor(1, 10);
    completion_world_type(&world, "TYPING");
    completion_world_text(&world, "hello\nhallohelloTYPING");
    TEST_CHECK(late(0, 0, "I came late") == BK_OK);
    completion_world_text(&world, "I came latehello\nhallohelloTYPING");
    is_cursor(1, 16);
    // What was typed and the edits are not one with what was accepted.
    undo();
    completion_world_text(&world, "hello\nhallohelloTYPING");
    undo();
    completion_world_text(&world, "hello\nhallohello");
    undo();
    completion_world_text(&world, "hello\nhallo");
    session_close();
}

// The first letter starts another undo, also after a composition.
static void a_letter_after_a_composition(void) {
    session_open("", 0, 0);
    const bk_completion_proposal let = at_the_cursor("let", "hello");
    ask(&let, 1);
    accept_late();
    static const uint8_t accent[] = "\u00E9";
    completion_world_do(
        &world, (bk_do){.kind = BK_DO_COMPOSE_START}, BK_COMPLETION_EVENT_COMPOSE_START);
    completion_world_do(&world, (bk_do){.kind = BK_DO_COMPOSE, .text = accent, .text_bytes = 2},
        BK_COMPLETION_EVENT_TYPED);
    completion_world_do(
        &world, (bk_do){.kind = BK_DO_COMPOSE_END}, BK_COMPLETION_EVENT_COMPOSE_END);
    completion_world_type(&world, "ab");
    completion_world_text(&world, "hello\u00E9ab");
    undo();
    completion_world_text(&world, "hello\u00E9");
    session_close();
}

// `resolve additionalTextEdits async when needed (simple conflict)` and `(conflict)`.
static void too_late(void) {
    session_open("", 0, 0);
    const bk_completion_proposal let = at_the_cursor("let", "hello");
    ask(&let, 1);
    accept_late();
    TEST_CHECK(late(0, 5, "I came late") == BK_NOTHING_TO_DO);
    completion_world_text(&world, "hello");
    session_close();
    session_open("hello\nhallo", 1, 5);
    const bk_completion_proposal other = at_the_cursor("let", "hello");
    ask(&other, 1);
    accept_late();
    completion_world_select(&world, 0, 0);
    completion_world_type(&world, "TYPING");
    TEST_CHECK(late(0, 1, "I came late") == BK_NOTHING_TO_DO);
    completion_world_text(&world, "TYPINGhello\nhallohello");
    is_cursor(0, 6);
    session_close();
}

static uint32_t other(bool is_next) {
    const uint32_t which = bk_completion_other(session, is_next);
    if (which == BK_INDEX_NONE) return which;
    (void)accept_with((bk_completion_accept){.at = which, .is_instead = true});
    return which;
}

// `resolve additionalTextEdits async when needed (cancel)`.
static void another_one_instead(void) {
    session_open("abc", 0, 0);
    const bk_completion_proposal both[] = {
        at_the_cursor("let", "hello"), at_the_cursor("let", "hallo")};
    ask(both, 2);
    (void)accept_with((bk_completion_accept){.at = 0, .has_others = true, .is_late = true});
    completion_world_text(&world, "helloabc");
    TEST_CHECK(other(true) == 1);
    completion_world_text(&world, "halloabc");
    TEST_CHECK(late(0, 1, "additionalTextEdits") == BK_NOTHING_TO_DO);
    completion_world_text(&world, "halloabc");
    TEST_CHECK(other(true) == 0);
    completion_world_text(&world, "helloabc");
    TEST_CHECK(other(false) == 1);
    completion_world_text(&world, "halloabc");
    undo();
    completion_world_text(&world, "abc");
    session_close();
}

// `Completion edits are applied inconsistently when additionalTextEdits and textEdit start at the
// same offset #143888`.
static void other_edits_at_the_same_place(void) {
    session_open("", 0, 0);
    const bk_completion_proposal name = at_the_cursor("MyClassName", "MyClassName");
    ask(&name, 1);
    const bk_completion_edit edits[] = {edit(0, 0, 0, "import \"my_class.txt\";\n")};
    (void)accept_with((bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
    completion_world_text(&world, "import \"my_class.txt\";\nMyClassName");
    session_close();
}

// `Pressing enter on autocomplete should always apply the selected dropdown completion, not a
// different, hidden one #161883`.
static void the_one_that_is_seen(void) {
    session_open("filte", 0, 5);
    bk_completion_proposal both[] = {
        propose("filterBankSize", "filterBankSize"), propose("filter", "filter")};
    both[0].sort = completion_world_name("a");
    both[1].sort = completion_world_name("b");
    ask(both, 2);
    completion_world_seen(&world, "*filterBankSize filter");
    completion_world_type(&world, "r");
    completion_world_seen(&world, "*filter filterBankSize");
    accept();
    completion_world_text(&world, "filter");
    session_close();
}

// `Fast autocomple typing selects the previous autocomplete suggestion, #71795`.
static void fast_typing(void) {
    session_open("f", 0, 1);
    bk_completion_ask(session);
    completion_world_answer(&world, "false float for foreach");
    completion_world_seen(&world, "*false float for foreach");
    completion_world_type(&world, "o");
    completion_world_seen(&world, "*for foreach float");
    accept();
    completion_world_text(&world, "for");
    session_close();
}

// `Ranges where additionalTextEdits are applied are not appropriate when characters are typed
// #177591`.
static void other_edits_after_typing(void) {
    static const char *const typed[] = {"", "aa"};
    for (uint32_t index = 0; index < 2; index += 1) {
        session_open("123456789123456789", 0, 0);
        const bk_completion_proposal letters = at_the_cursor("aaa", "aaa");
        ask(&letters, 1);
        completion_world_type(&world, typed[index]);
        const bk_completion_edit edits[] = {edit(0, 10, 10, "aaa")};
        (void)accept_with((bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
        completion_world_text(&world, "aaa1234567891aaa23456789");
        session_close();
    }
}

// Only what is after the place where they were asked moves with the cursor.
static void other_edits_where_they_were_asked(void) {
    session_open("()", 0, 1);
    const bk_completion_proposal letters = at_the_cursor("abc", "abc");
    ask(&letters, 1);
    completion_world_type(&world, "a");
    const bk_completion_edit edits[] = {edit(0, 1, 1, "<"), edit(0, 2, 2, ">")};
    (void)accept_with((bk_completion_accept){.at = 0, .edits = edits, .edits_count = 2});
    completion_world_text(&world, "(<abc)>");
    session_close();
}

// `Text changes for completion CodeAction are affected by the completion #39893`, of
// `suggestModel.test.ts`.
static void an_import_further_in_the_line(void) {
    session_open("ba; import { foo } from \"./b\"", 0, 2);
    bk_completion_proposal bar = propose("bar", "bar");
    bar.has_range = true;
    bar.range_insert = at(0, 0, 2);
    bar.range_replace = at(0, 0, 2);
    ask(&bar, 1);
    const bk_completion_edit edits[] = {edit(0, 16, 16, ", bar")};
    (void)accept_with((bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
    completion_world_text(&world, "bar; import { foo, bar } from \"./b\"");
    session_close();
}

// What Monaco has no test for --------------------------------------------------------------------

// What is shown of the one that is selected, and that nothing changes.
static void previews(bool is_other_mode, uint32_t start, uint32_t end, const char *expected) {
    uint8_t text[256];
    uint32_t bytes = 0;
    bk_selection range = {.anchor = {.column = 0}};
    const uint64_t version = world.document->version;
    const bk_completion_accept accept = {.is_other_mode = is_other_mode};
    const bk_result result = bk_completion_preview(
        session, &accept, &range, text, sizeof(text), &bytes);
    TEST_CHECK(result == BK_OK);
    TEST_CHECK(range.anchor.column == start && range.place.column == end);
    TEST_CHECK(bytes == strlen(expected));
    TEST_CHECK(memcmp(text, expected, bytes) == 0);
    TEST_CHECK(world.document->version == version);
    if (bytes == 0) return;
    // Without room it says how much it needs.
    uint32_t needed = 0;
    TEST_CHECK(bk_completion_preview(session, &accept, &range, text, bytes - 1U, &needed) ==
               BK_LIMIT_REACHED);
    TEST_CHECK(needed == bytes);
}

static void a_snippet_before_it_is_accepted(void) {
    session_open("  fo", 0, 4);
    bk_completion_proposal text = propose("foo", "if (${1:x}) {\n\t$0\n}$TM_FILENAME${NO:y}");
    text.is_snippet = true;
    ask(&text, 1);
    previews(false, 2, 4, "if (x) {\n    \n  }y");
    accept();
    completion_world_text(&world, "  if (x) {\n    \n  }y");
    session_close();
}

static void insert_or_replace(void) {
    // Typing after the proposals were asked moves what there is after the cursor.
    static const char *const wanted[] = {"foobaroo", "foobar"};
    for (uint32_t index = 0; index < 4; index += 1) {
        session_open("foo", 0, 1);
        session->settings.is_replacing = index >= 2;
        bk_completion_ask(session);
        completion_world_answer(&world, "foobar");
        completion_world_type(&world, "o");
        completion_world_text(&world, "fooo");
        const bool is_other = index % 2U == 1;
        previews(is_other, 0, (index >= 2) != is_other ? 4 : 2, "foobar");
        (void)accept_with((bk_completion_accept){.at = 0, .is_other_mode = is_other});
        const bool is_replacing = (index >= 2) != is_other;
        completion_world_text(&world, wanted[is_replacing ? 1 : 0]);
        session_close();
    }
}

static void what_is_not_a_snippet_is_written_as_it_is(void) {
    session_open("", 0, 0);
    const bk_completion_proposal text = propose("x", "a$1}\\b${2:c}");
    ask(&text, 1);
    previews(false, 0, 0, "a$1}\\b${2:c}");
    accept();
    completion_world_text(&world, "a$1}\\b${2:c}");
    session_close();
}

static void lines_with_the_indentation_of_the_cursor(void) {
    static const char *const wanted[] = {"  a\n  b", "  a\nb"};
    for (uint32_t index = 0; index < 2; index += 1) {
        session_open("  ", 0, 2);
        bk_completion_proposal text = propose("x", "a\nb");
        text.is_keeping_blanks = index == 1;
        ask(&text, 1);
        previews(false, 2, 2, &wanted[index][2]);
        accept();
        completion_world_text(&world, wanted[index]);
        session_close();
    }
}

static void at_several_cursors(void) {
    session_open("fo fo\nfx", 0, 2);
    const bk_selection all[] = {{.anchor = {.column = 2}, .place = {.column = 2}},
        {.anchor = {.column = 5}, .place = {.column = 5}},
        {.anchor = {.line = {1}, .column = 2}, .place = {.line = {1}, .column = 2}}};
    (void)bk_editor_select(&world.editor, all, 3);
    bk_completion_did(session, BK_COMPLETION_EVENT_OTHER);
    bk_completion_ask(session);
    completion_world_answer(&world, "foo");
    accept();
    // The last one has another text before it, which stays.
    completion_world_text(&world, "foo foo\nfxfoo");
    undo();
    completion_world_text(&world, "fo fo\nfx");
    session_close();
}

static bool would_accept(const char *text, const char *commits) {
    return bk_completion_will_type(
        session, completion_world_name(text), completion_world_name(commits));
}

static void letters_that_accept(void) {
    session_open("", 0, 0);
    TEST_CHECK(!would_accept(".", ".("));
    bk_completion_ask(session);
    TEST_CHECK(!would_accept(".", ".("));
    completion_world_answer(&world, "foo");
    TEST_CHECK(would_accept(".", ".("));
    TEST_CHECK(would_accept("(", ".("));
    TEST_CHECK(would_accept("\xC3\xA9", ".\xC3\xA9"));
    TEST_CHECK(!would_accept("x", ".("));
    TEST_CHECK(!would_accept("", ".("));
    TEST_CHECK(!would_accept(".", ""));
    // Half of an emoji is not the first half of another.
    TEST_CHECK(!would_accept("\xF0\x9F\x98\x80", "\xF0\x9F\x98\x80"));
    session->settings.has_commits = false;
    TEST_CHECK(!would_accept(".", ".("));
    session->settings.has_commits = true;
    TEST_CHECK(would_accept("foo.", "."));
    (void)accept_with((bk_completion_accept){.at = 0, .is_commit = true});
    static const uint8_t point[] = ".";
    completion_world_do(&world,
        (bk_do){.kind = BK_DO_TYPE, .text = point, .text_bytes = 1, .is_keyboard = true},
        BK_COMPLETION_EVENT_TYPED);
    completion_world_text(&world, "foo.");
    // The letter is another undo, as after any other command.
    undo();
    completion_world_text(&world, "foo");
    undo();
    completion_world_text(&world, "");
    session_close();
}

static void not_when_they_are_frozen(void) {
    session_open("", 0, 0);
    bk_completion_ask(session);
    completion_world_answer(&world, "foo");
    completion_world_type(&world, "x");
    TEST_CHECK(session->seen == BK_COMPLETION_FROZEN);
    TEST_CHECK(!would_accept(".", "."));
    session_close();
}

static void options_of_a_snippet(void) {
    session_open("", 0, 0);
    bk_completion_proposal snippet = propose("s", "[${1|one,two,three|}] ${2:x}");
    snippet.is_snippet = true;
    ask(&snippet, 1);
    accept();
    completion_world_text(&world, "[one] x");
    // The core has them, and nobody is asked.
    TEST_CHECK(!session->request.is_waiting);
    completion_world_seen(&world, "*one two three");
    TEST_CHECK(session->list.items[0].source == BK_COMPLETION_SOURCE_CHOICES);
    TEST_CHECK(session->list.items[0].kind == BK_COMPLETION_VALUE);
    bk_completion_select(session, BK_COMPLETION_GO_NEXT);
    accept();
    // And the cursor goes to the next place.
    completion_world_text(&world, "[two] x");
    const bk_selection now = bk_cursor_selection(&world.editor.cursors.cursors[0]);
    TEST_CHECK(now.anchor.column == 6 && now.place.column == 7);
    TEST_CHECK(session->mode == BK_COMPLETION_IDLE);
    completion_world_do(&world, (bk_do){.kind = BK_DO_SNIPPET_PREVIOUS}, BK_COMPLETION_EVENT_OTHER);
    completion_world_seen(&world, "*one two three");
    // Without the snippet, the sources of the app are asked.
    completion_world_do(&world, (bk_do){.kind = BK_DO_SNIPPET_LEAVE}, BK_COMPLETION_EVENT_OTHER);
    TEST_CHECK(session->request.is_waiting && session->request.sources == 1);
    session_close();
}

static void what_was_typed_over(void) {
    session_open("one two", 0, 0);
    const bk_selection one = {.anchor = {.column = 0}, .place = {.column = 3}};
    (void)bk_editor_select(&world.editor, &one, 1);
    bk_completion_did(session, BK_COMPLETION_EVENT_OTHER);
    completion_world_type(&world, "i");
    TEST_CHECK(completion_world_tick(&world));
    bk_completion_proposal snippet = propose("if", "if ($TM_SELECTED_TEXT)");
    snippet.is_snippet = true;
    answer(&snippet, 1);
    accept();
    completion_world_text(&world, "if (one) two");
    session_close();
}

static void the_command_asks_again(void) {
    session_open("fo", 0, 2);
    bk_completion_ask(session);
    completion_world_answer(&world, "foo");
    (void)accept_with((bk_completion_accept){.at = 0, .is_asking = true});
    TEST_CHECK(session->mode == BK_COMPLETION_AUTO);
    TEST_CHECK(session->request.is_waiting);
    TEST_CHECK(session->request.spot.column == 3);
    completion_world_answer(&world, "foobar");
    completion_world_seen(&world, "*foobar");
    session_close();
}

static void the_one_of_tab(void) {
    session_open("fo", 0, 2);
    bk_completion_best_ask(session);
    completion_world_answer(&world, "foo fob");
    TEST_CHECK(session->task == BK_COMPLETION_TASK_ACCEPT);
    (void)accept_with((bk_completion_accept){.at = session->best_at, .is_best = true});
    completion_world_text(&world, "fob");
    TEST_CHECK(session->task == BK_COMPLETION_TASK_NONE);
    // Tab again gives the next one.
    TEST_CHECK(other(true) == 1);
    completion_world_text(&world, "foo");
    session_close();
}

static void when_there_is_no_other(void) {
    session_open("", 0, 0);
    TEST_CHECK(bk_completion_other(session, true) == BK_INDEX_NONE);
    bk_completion_ask(session);
    completion_world_answer(&world, "one");
    accept();
    TEST_CHECK(bk_completion_other(session, true) == BK_INDEX_NONE); // Only one.
    completion_world_select(&world, 0, 0);
    bk_completion_ask(session);
    completion_world_answer(&world, "one two");
    accept();
    TEST_CHECK(session->others.is_on);
    completion_world_select(&world, 0, 0); // The cursor moved.
    TEST_CHECK(bk_completion_other(session, true) == BK_INDEX_NONE);
    session_close();
}

// As `validateRange` of Monaco: an edit that ends in the middle of a letter takes all of it.
static void an_edit_with_half_a_letter(void) {
    static const struct {
        uint32_t start;
        uint32_t end;
        const char *text;
    } cases[] = {{0, 2, "za foo"}, {1, 2, "za foo"}, {2, 3, "\U0001F600z foo"},
        {0, 0, "z\U0001F600a foo"}, {1, 1, "z\U0001F600a foo"}, {3, 9, "\U0001F600azfoo"},
        {0, 1, "za foo"}};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        session_open("\U0001F600a ", 0, 6);
        ask(&(bk_completion_proposal){.label = completion_world_name("foo"),
                .insert = completion_world_name("foo"),
                .has_edits = true},
            1);
        const bk_completion_edit edits[] = {edit(0, cases[index].start, cases[index].end, "z")};
        (void)accept_with((bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
        completion_world_text(&world, cases[index].text);
        session_close();
    }
}

// As much is written over as the first time, also if more were asked since then.
static void instead_with_a_text_after_it(void) {
    for (uint32_t index = 0; index < 2; index += 1) {
        session_open("fooxx foo", 0, 1);
        session->settings.is_replacing = true;
        bk_completion_ask(session);
        completion_world_answer(&world, "foobar foobaz");
        completion_world_do(&world, (bk_do){.kind = BK_DO_RIGHT}, BK_COMPLETION_EVENT_MOVED);
        (void)accept_with(
            (bk_completion_accept){.at = 0, .has_others = true, .is_asking = index == 1});
        completion_world_text(&world, "foobar foo");
        TEST_CHECK(session->request.is_waiting == (index == 1));
        TEST_CHECK(other(true) == 1);
        completion_world_text(&world, "foobaz foo");
        session_close();
    }
}

// The person takes back one that left the cursor in its place, and the one to put instead does not
// fit. What was after the cursor is still known, and it has only one place.
static void instead_that_does_not_fit_after_an_undo(void) {
    static char many[1000];
    for (uint32_t index = 0; index + 1U < sizeof(many); index += 1U) {
        many[index] = "$1"[index % 2U];
    }
    session_open("foo bar", 0, 3);
    bk_completion_proposal both[] = {
        at_the_cursor("foobar", "$0()"), at_the_cursor("foobaz", many)};
    both[0].is_snippet = true;
    both[1].is_snippet = true;
    ask(both, 2);
    (void)accept_with((bk_completion_accept){.at = 0, .has_others = true});
    completion_world_text(&world, "foo() bar");
    undo();
    completion_world_text(&world, "foo bar");
    const uint32_t places = world.document->anchors.count_used;
    TEST_CHECK(session->suffix.has_anchors);
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        TEST_CHECK(bk_completion_has_others(session));
        const bk_done done = accept_with((bk_completion_accept){.at = 1, .is_instead = true});
        TEST_CHECK(done.result == BK_LIMIT_REACHED);
        completion_world_text(&world, "foo bar");
        TEST_CHECK(world.document->anchors.count_used == places);
    }
    session_close();
}

static void after_one_that_writes_nothing(void) {
    session_open("", 0, 0);
    const bk_completion_proposal both[] = {propose("a", ""), propose("b", "b")};
    ask(both, 2);
    accept();
    undo();
    completion_world_text(&world, "");
    TEST_CHECK(other(true) == 1);
    completion_world_text(&world, "b");
    TEST_CHECK(other(true) == 0);
    completion_world_text(&world, "");
    session_close();
}

// The ones with other edits do not take the place of another.
static void only_the_simple_ones(void) {
    session_open("", 0, 0);
    bk_completion_proposal three[] = {propose("a", "a"), propose("b", "b"), propose("c", "c")};
    three[1].has_edits = true;
    ask(three, 3);
    accept();
    TEST_CHECK(other(true) == 2);
    completion_world_text(&world, "c");
    TEST_CHECK(other(true) == 0);
    completion_world_text(&world, "a");
    session_close();
}

// If something does not fit, the text is as it was.
static void what_does_not_fit(void) {
    bk_completion_limits limits = completion_world_limits;
    limits.insert_bytes_max = 8;
    limits.edits_max = 1;
    completion_world_open(&world, "fo", &limits);
    static const char *const letters[] = {""};
    completion_world_sources(&world, 1, letters);
    completion_world_select(&world, 0, 2);
    const bk_completion_proposal long_one = propose("foo", "123456789");
    ask(&long_one, 1);
    TEST_CHECK(accept_with((bk_completion_accept){.at = 0}).result == BK_LIMIT_REACHED);
    completion_world_text(&world, "fo");
    TEST_CHECK(session->mode == BK_COMPLETION_MANUAL);
    bk_completion_cancel(session);
    const bk_completion_proposal short_one = propose("foo", "12345678");
    ask(&short_one, 1);
    const bk_completion_edit edits[] = {edit(0, 0, 0, "x"), edit(0, 0, 0, "y")};
    const bk_completion_accept two = {.at = 0, .edits = edits, .edits_count = 2};
    TEST_CHECK(accept_with(two).result == BK_LIMIT_REACHED);
    completion_world_text(&world, "fo");
    accept_late();
    completion_world_text(&world, "12345678");
    TEST_CHECK(bk_completion_late_edits(session, edits, 2).result == BK_LIMIT_REACHED);
    completion_world_text(&world, "12345678");
    session_close();
}

// The other edits go in and the text of the snippet does not fit: they go back.
static void the_edits_go_back(void) {
    session_open("fo", 0, 2);
    static char many[1000];
    // Each place of a snippet needs a marker, and there are 512.
    for (uint32_t index = 0; index + 1U < sizeof(many); index += 1U) {
        many[index] = "$1"[index % 2U];
    }
    bk_completion_proposal snippet = propose("foo", many);
    snippet.is_snippet = true;
    ask(&snippet, 1);
    const bk_completion_edit edits[] = {edit(0, 0, 0, "import\n")};
    const bk_done done = accept_with(
        (bk_completion_accept){.at = 0, .edits = edits, .edits_count = 1});
    if (done.result == BK_OK) test_fail("it fits", __FILE__, __LINE__);
    TEST_CHECK(done.result == BK_LIMIT_REACHED);
    completion_world_text(&world, "fo");
    session_close();
}

// A word, a proposal that is refused in the middle of it, and one undo for all of the word.
static void a_refused_one_ends_no_word(void) {
    static char many[1000];
    for (uint32_t index = 0; index + 1U < sizeof(many); index += 1U) {
        many[index] = "$1"[index % 2U];
    }
    for (uint32_t run = 0; run < 3; run += 1) {
        session_open("a ", 0, 2);
        completion_world_type(&world, "f");
        bk_completion_proposal snippet = propose("foo", many);
        snippet.is_snippet = true;
        ask(&snippet, 1);
        const bk_completion_edit edits[] = {edit(0, 0, 0, "import\n")};
        // Refused at once, and after its other edits went in.
        const bk_completion_accept accept = {
            .at = 0, .edits = run == 2 ? edits : NULL, .edits_count = run == 2 ? 1U : 0U};
        if (run > 0) TEST_CHECK(accept_with(accept).result == BK_LIMIT_REACHED);
        completion_world_type(&world, "o");
        completion_world_text(&world, "a fo");
        undo();
        completion_world_text(&world, "a ");
        session_close();
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(other_edits_before_it),
        TEST_CASE(a_snippet_before_it_is_accepted),
        TEST_CASE(other_edits_that_are_there),
        TEST_CASE(other_edits_that_come_late),
        TEST_CASE(typing_before_they_come),
        TEST_CASE(a_letter_after_a_composition),
        TEST_CASE(too_late),
        TEST_CASE(another_one_instead),
        TEST_CASE(other_edits_at_the_same_place),
        TEST_CASE(the_one_that_is_seen),
        TEST_CASE(fast_typing),
        TEST_CASE(other_edits_after_typing),
        TEST_CASE(other_edits_where_they_were_asked),
        TEST_CASE(an_import_further_in_the_line),
        TEST_CASE(insert_or_replace),
        TEST_CASE(what_is_not_a_snippet_is_written_as_it_is),
        TEST_CASE(lines_with_the_indentation_of_the_cursor),
        TEST_CASE(at_several_cursors),
        TEST_CASE(letters_that_accept),
        TEST_CASE(not_when_they_are_frozen),
        TEST_CASE(options_of_a_snippet),
        TEST_CASE(what_was_typed_over),
        TEST_CASE(the_command_asks_again),
        TEST_CASE(the_one_of_tab),
        TEST_CASE(when_there_is_no_other),
        TEST_CASE(an_edit_with_half_a_letter),
        TEST_CASE(instead_with_a_text_after_it),
        TEST_CASE(instead_that_does_not_fit_after_an_undo),
        TEST_CASE(after_one_that_writes_nothing),
        TEST_CASE(only_the_simple_ones),
        TEST_CASE(what_does_not_fit),
        TEST_CASE(a_refused_one_ends_no_word),
        TEST_CASE(the_edits_go_back),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
