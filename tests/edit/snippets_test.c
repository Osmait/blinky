// The snippet of an editor from the outside: what it writes, where the cursors go and when it ends.
// The tests of Monaco play in `tests/parity/cursor_replay.c`.
#include "edit/snippets.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_variables.h"
#include "edit/snippet_world.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static snippet_world world;
static bk_snippet_values values;

static bk_name name_of(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static bk_selection range_of(uint32_t line, uint32_t from, uint32_t to) {
    return (bk_selection){
        .anchor = {.line = {line}, .column = from}, .place = {.line = {line}, .column = to}};
}

static bk_result insert(const char *text) {
    const bk_snippet_insert one = {.text = name_of(text), .values = &values};
    const bk_do command = {.kind = BK_DO_SNIPPET, .snippet = &one};
    return bk_editor_do(&world.editor, &command).result;
}

static bk_result run(bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    return bk_editor_do(&world.editor, &command).result;
}

static void type(const char *text) {
    const bk_name name = name_of(text);
    const bk_do command = {.kind = BK_DO_TYPE, .text = name.text, .text_bytes = name.size};
    TEST_CHECK(bk_editor_do(&world.editor, &command).result == BK_OK);
}

static void type_key(const char *text) {
    const bk_name name = name_of(text);
    const bk_do command = {
        .kind = BK_DO_TYPE, .text = name.text, .text_bytes = name.size, .is_keyboard = true};
    TEST_CHECK(bk_editor_do(&world.editor, &command).result == BK_OK);
}

static void check_text(const char *text) {
    uint8_t found[1024];
    const bk_reader reader = bk_document_reader(world.document);
    const uint64_t bytes = bk_reader_copy(&reader, (bk_byte){0}, found, sizeof(found));
    TEST_CHECK(bytes == strlen(text));
    TEST_CHECK(memcmp(found, text, (size_t)bytes) == 0);
}

static void check_cursor(uint32_t index, bk_selection expected) {
    bk_selection found[16];
    const uint32_t count = bk_editor_selections(&world.editor, found, 16);
    TEST_CHECK(index < count);
    TEST_CHECK(bk_spot_is_same(found[index].anchor, expected.anchor));
    TEST_CHECK(bk_spot_is_same(found[index].place, expected.place));
}

static bool is_open(void) {
    return bk_snippets_state(&world.editor).is_open;
}

static void places_of_one_number_change_together(void) {
    snippet_world_open(&world, "");
    TEST_CHECK(insert("for (${1:i}; $1 < ${2:n}; $1++) { $0 }") == BK_OK);
    check_text("for (i; i < n; i++) {  }");
    TEST_CHECK(is_open());
    type("at");
    check_text("for (at; at < n; at++) {  }");
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_cursor(0, range_of(0, 14, 15));
    type("9");
    TEST_CHECK(run(BK_DO_SNIPPET_PREVIOUS) == BK_OK);
    check_cursor(0, range_of(0, 5, 7));
    check_cursor(2, range_of(0, 17, 19));
    TEST_CHECK(run(BK_DO_SNIPPET_FINISH) == BK_OK);
    TEST_CHECK(!is_open());
    check_cursor(0, range_of(0, 25, 25));
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_NOTHING_TO_DO);
    snippet_world_close(&world);
}

static void it_ends_when_the_cursor_leaves(void) {
    snippet_world_open(&world, "ab");
    TEST_CHECK(insert("[${1:x}]${2:y}$0") == BK_OK);
    TEST_CHECK(is_open());
    const bk_selection away = range_of(0, 5, 5);
    (void)bk_editor_select(&world.editor, &away, 1);
    TEST_CHECK(!is_open());
    // Its anchors went back: only the two of the cursor are left.
    TEST_CHECK(world.document->anchors.count_used == 2);
    snippet_world_close(&world);
}

static void undo_ends_it(void) {
    snippet_world_open(&world, "ab");
    const bk_selection at = range_of(0, 1, 1);
    (void)bk_editor_select(&world.editor, &at, 1);
    bk_editor_focus(&world.editor, true);
    TEST_CHECK(insert("[$1]$0") == BK_OK);
    check_text("a[]b");
    TEST_CHECK(run(BK_DO_UNDO) == BK_OK);
    check_text("ab");
    check_cursor(0, at);
    TEST_CHECK(!is_open());
    TEST_CHECK(run(BK_DO_REDO) == BK_OK);
    check_cursor(0, range_of(0, 2, 2));
    TEST_CHECK(!is_open());
    snippet_world_close(&world);
}

// What went inside of a snippet goes with its undo, and Tab is of the outer one again.
static void undo_of_one_inside_gives_the_outer_one_back(void) {
    static const char *const inside[] = {"f(${1:p}, ${2:q})", "${1:p} ${1/(.*)/<$1>/}",
        "get${1:name} ${1/(^.*$)/${1:/capitalize}!/}", "f()", "f($0)"};
    for (uint32_t index = 0; index < sizeof(inside) / sizeof(inside[0]); index += 1U) {
        snippet_world_open(&world, "");
        bk_editor_focus(&world.editor, true);
        TEST_CHECK(insert("a(${1:x}, ${2:y}, ${3:z})") == BK_OK);
        type("b");
        TEST_CHECK(insert(inside[index]) == BK_OK);
        TEST_CHECK(run(BK_DO_UNDO) == BK_OK);
        check_text("a(b, y, z)");
        check_cursor(0, range_of(0, 3, 3));
        TEST_CHECK(is_open());
        TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
        check_text("a(b, y, z)");
        check_cursor(0, range_of(0, 5, 6));
        TEST_CHECK(run(BK_DO_SNIPPET_PREVIOUS) == BK_OK);
        check_cursor(0, range_of(0, 2, 3));
        TEST_CHECK(run(BK_DO_SNIPPET_FINISH) == BK_OK);
        TEST_CHECK(!is_open());
        TEST_CHECK(world.document->anchors.count_used == 2);
        snippet_world_close(&world);
    }
}

// Undo takes back so many one by one, and the one before them ends it: its places are not known.
static void many_go_one_inside_of_another(void) {
    const uint32_t more = 3;
    snippet_world_open(&world, "");
    bk_editor_focus(&world.editor, true);
    TEST_CHECK(insert("<$1>$2") == BK_OK);
    for (uint32_t index = 0; index < BK_SNIPPETS_INSIDE_MAX + more; index += 1U) {
        TEST_CHECK(insert("<$1>") == BK_OK);
    }
    for (uint32_t left = BK_SNIPPETS_INSIDE_MAX; left > 0; left -= 1U) {
        TEST_CHECK(world.editor.snippets.inside_count == left);
        TEST_CHECK(run(BK_DO_UNDO) == BK_OK);
        TEST_CHECK(is_open());
        check_cursor(0, range_of(0, left + more, left + more));
    }
    TEST_CHECK(run(BK_DO_UNDO) == BK_OK);
    check_text("<<<>>>");
    TEST_CHECK(!is_open());
    TEST_CHECK(world.document->anchors.count_used == 2);
    snippet_world_close(&world);
}

// One that writes no text has no undo, so its places stay. The next session has none inside.
static void one_inside_without_text_stays(void) {
    snippet_world_open(&world, "");
    bk_editor_focus(&world.editor, true);
    TEST_CHECK(insert("a(${1:x}, ${2:y})") == BK_OK);
    type("b");
    const uint64_t content = world.document->content;
    TEST_CHECK(insert("$1$2") == BK_OK);
    TEST_CHECK(world.document->content == content);
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_cursor(0, range_of(0, 3, 3));
    TEST_CHECK(world.editor.snippets.inside_count == 1);
    TEST_CHECK(run(BK_DO_SNIPPET_FINISH) == BK_OK);
    TEST_CHECK(!is_open());
    TEST_CHECK(insert("[$1]") == BK_OK);
    TEST_CHECK(world.editor.snippets.inside_count == 0);
    snippet_world_close(&world);
}

// The document goes back over two of them before this editor looks, as with another window.
static void undo_of_two_at_once(void) {
    snippet_world_open(&world, "");
    bk_editor_focus(&world.editor, true);
    TEST_CHECK(insert("a(${1:x}, ${2:y})") == BK_OK);
    type("b");
    TEST_CHECK(insert("f(${1:p}, ${2:q})") == BK_OK);
    TEST_CHECK(insert("g(${1:r}, ${2:s})") == BK_OK);
    check_text("a(bf(g(r, s), q), y)");
    bk_answer answer;
    TEST_CHECK(bk_document_undo(world.document, &answer) == BK_OK);
    TEST_CHECK(bk_document_undo(world.document, &answer) == BK_OK);
    bk_editor_follow(&world.editor);
    TEST_CHECK(is_open());
    TEST_CHECK(world.editor.snippets.inside_count == 0);
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_text("a(b, y)");
    check_cursor(0, range_of(0, 5, 6));
    snippet_world_close(&world);
}

// The places inside of one that was replaced keep their order, however many go inside.
static void hidden_places_keep_their_order(void) {
    const uint32_t count = BK_SNIPPETS_INSIDE_MAX - 1U;
    snippet_world_open(&world, "");
    bk_editor_focus(&world.editor, true);
    TEST_CHECK(insert("${1:x$0$4$3}") == BK_OK);
    for (uint32_t index = 0; index < count; index += 1U) TEST_CHECK(insert("<$1>") == BK_OK);
    for (uint32_t index = 0; index < count; index += 1U) TEST_CHECK(run(BK_DO_UNDO) == BK_OK);
    check_text("x");
    TEST_CHECK(is_open());
    const bk_snippets *self = &world.editor.snippets;
    TEST_CHECK(self->stops_count == 4);
    uint64_t numbers[4];
    for (uint32_t at = 0; at < 4U; at += 1U) {
        numbers[at] = self->room.markers[self->stops[at].marker].index;
    }
    TEST_CHECK(0 < numbers[0] && numbers[0] < numbers[1] && numbers[1] < numbers[2]);
    TEST_CHECK(numbers[3] == 0);
    // `$4` is before `$3` in the text.
    TEST_CHECK(self->stops[1].marker > self->stops[2].marker);
    snippet_world_close(&world);
}

static void leaving_keeps_the_primary_cursor(void) {
    snippet_world_open(&world, "");
    TEST_CHECK(insert("$1-$1-$1.$0") == BK_OK);
    TEST_CHECK(world.editor.cursors.count == 3);
    TEST_CHECK(run(BK_DO_SNIPPET_LEAVE) == BK_OK);
    TEST_CHECK(world.editor.cursors.count == 1);
    check_cursor(0, range_of(0, 0, 0));
    TEST_CHECK(!is_open());
    snippet_world_close(&world);
}

static void a_snippet_goes_inside_of_another(void) {
    snippet_world_open(&world, "");
    TEST_CHECK(insert("f(${1:a}, ${2:b})$0") == BK_OK);
    TEST_CHECK(insert("g(${1:x}, ${2:y})$0") == BK_OK);
    check_text("f(g(x, y), b)");
    check_cursor(0, range_of(0, 4, 5));
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_cursor(0, range_of(0, 7, 8));
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_cursor(0, range_of(0, 9, 9));
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_cursor(0, range_of(0, 11, 12));
    TEST_CHECK(is_open());
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    TEST_CHECK(!is_open());
    snippet_world_close(&world);
}

static void leaving_a_place_transforms_it(void) {
    snippet_world_open(&world, "");
    TEST_CHECK(insert("${1:name} ${1/(.*)/${1:/upcase}/}.$2$0") == BK_OK);
    type("ab");
    check_text("ab ab.");
    TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    check_text("ab AB.");
    check_cursor(0, range_of(0, 6, 6));
    snippet_world_close(&world);
}

static void the_choice_of_a_place(void) {
    snippet_world_open(&world, "");
    TEST_CHECK(insert("x${1|one,two|} $0") == BK_OK);
    check_text("xone ");
    const bk_snippet_state state = bk_snippets_state(&world.editor);
    TEST_CHECK(state.is_open && state.has_next && !state.has_previous);
    TEST_CHECK(state.choice != BK_MARKER_NONE);
    TEST_CHECK(world.editor.snippets.room.markers[state.choice].count == 2);
    TEST_CHECK(state.choice_range.start == 1);
    TEST_CHECK(state.choice_range.end == 4);
    snippet_world_close(&world);
}

// Two edits that share a number, and only the second one has a text: each one writes its own.
static void edits_are_one_snippet(void) {
    snippet_world_open(&world, "aa\nbb\ncc");
    const bk_snippet_edit edits[] = {
        {.range = range_of(2, 0, 2), .text = name_of("<${1:foo}>$0")},
        {.range = range_of(0, 1, 2), .text = name_of("($1)")},
    };
    const bk_snippet_insert both = {.edits = edits, .edits_count = 2, .values = &values};
    const bk_do command = {.kind = BK_DO_SNIPPET, .snippet = &both};
    TEST_CHECK(bk_editor_do(&world.editor, &command).result == BK_OK);
    check_text("a(foo)\nbb\n<foo>");
    TEST_CHECK(world.editor.cursors.count == 2);
    check_cursor(0, range_of(0, 2, 5));
    check_cursor(1, range_of(2, 1, 4));
    type("z");
    check_text("a(z)\nbb\n<z>");
    snippet_world_close(&world);
}

static void edits_that_overlap_change_nothing(void) {
    snippet_world_open(&world, "abcd");
    const bk_snippet_edit edits[] = {
        {.range = range_of(0, 0, 3), .text = name_of("$1x")},
        {.range = range_of(0, 2, 4), .text = name_of("$1y")},
    };
    const bk_snippet_insert both = {.edits = edits, .edits_count = 2, .values = &values};
    const bk_do command = {.kind = BK_DO_SNIPPET, .snippet = &both};
    TEST_CHECK(bk_editor_do(&world.editor, &command).result == BK_INVALID);
    check_text("abcd");
    TEST_CHECK(!is_open());
    snippet_world_close(&world);
}

// A template that is too large changes nothing, not even the snippet that was open.
static void what_does_not_fit_changes_nothing(void) {
    static char large[4096];
    for (uint32_t at = 0; at + 1U < sizeof(large); at += 1) large[at] = at % 2U == 0 ? '$' : '1';
    large[sizeof(large) - 1U] = '\0';
    snippet_world_open(&world, "");
    TEST_CHECK(insert("a${1:b}c$0") == BK_OK);
    const uint32_t anchors = world.document->anchors.count_used;
    TEST_CHECK(insert(large) == BK_LIMIT_REACHED);
    check_text("abc");
    TEST_CHECK(is_open());
    TEST_CHECK(world.document->anchors.count_used == anchors);
    TEST_CHECK(insert("${1:d}!$0") == BK_OK);
    check_text("ad!c");
    snippet_world_close(&world);
}

// All the transforms of a command have the steps of one, and not each of them (#29).
static void slow_transforms_share_their_steps(void) {
    static char slow[4096];
    static const char one[] = "${TM_SELECTED_TEXT/(a|a)*\\1b/x/}";
    for (uint32_t count = 1; count <= 100; count += 99) {
        uint32_t size = 0;
        for (uint32_t index = 0; index < count; index += 1) {
            (void)memcpy(&slow[size], one, sizeof(one));
            size += sizeof(one) - 1U;
        }
        snippet_world_open(&world, "aaaaaaaaaaaaaaaa");
        const bk_selection all = range_of(0, 0, 16);
        (void)bk_editor_select(&world.editor, &all, 1);
        TEST_CHECK(insert(slow) == (count == 1 ? BK_OK : BK_LIMIT_REACHED));
        check_text("aaaaaaaaaaaaaaaa");
        snippet_world_close(&world);
    }
}

// Not even the whitespace of its line fits.
typedef struct ended {
    uint8_t text[64];
    uint64_t bytes;
    bk_selection places[2];
} ended;

// Inserts, types over the first place, and goes to the end.
static ended ended_of(const char *source, uint32_t cursors, bool is_by_steps) {
    ended made = {.bytes = 0};
    snippet_world_open(&world, "\n");
    const bk_selection at[2] = {range_of(0, 0, 0), range_of(1, 0, 0)};
    (void)bk_editor_select(&world.editor, at, cursors);
    TEST_CHECK(insert(source) == BK_OK);
    TEST_CHECK(is_open());
    type("w");
    if (!is_by_steps) TEST_CHECK(run(BK_DO_SNIPPET_FINISH) == BK_OK);
    while (is_by_steps && is_open()) TEST_CHECK(run(BK_DO_SNIPPET_NEXT) == BK_OK);
    TEST_CHECK(!is_open());
    TEST_CHECK(bk_editor_selections(&world.editor, made.places, 2) == cursors);
    const bk_reader reader = bk_document_reader(world.document);
    made.bytes = bk_reader_copy(&reader, (bk_byte){0}, made.text, sizeof(made.text));
    TEST_CHECK(made.bytes < sizeof(made.text));
    snippet_world_close(&world);
    return made;
}

// Finishing goes at once to the next place with a transform, and ends where step by step does.
static void finishing_does_what_each_step_does(void) {
    static const char *const sources[] = {"$1 $2 $3 $4 $0;", "$1 ${2:two} ${3/(.*)/<$1>/} $4 $5",
        "${1/(.*)/<$1>/} $2 $3 $0", "$1 $2 ${1:a} $2 $0", "${1:a${2:b${3:c}}} $4 $5",
        "$1 ${2/(.*)/<$1>/} $3 $4 ${5/(.*)/[$1]/} $6"};
    for (uint32_t index = 0; index < sizeof(sources) / sizeof(sources[0]); index += 1) {
        for (uint32_t cursors = 1; cursors <= 2; cursors += 1) {
            const ended finished = ended_of(sources[index], cursors, false);
            const ended stepped = ended_of(sources[index], cursors, true);
            TEST_CHECK(finished.bytes == stepped.bytes);
            TEST_CHECK(memcmp(finished.text, stepped.text, (size_t)finished.bytes) == 0);
            for (uint32_t one = 0; one < cursors; one += 1) {
                const bk_selection *place = &finished.places[one];
                TEST_CHECK(bk_spot_is_same(place->anchor, stepped.places[one].anchor));
                TEST_CHECK(bk_spot_is_same(place->place, stepped.places[one].place));
            }
        }
    }
}

// Each cursor has its line of the clipboard, whatever the order in which they were added.
static void each_cursor_has_its_line(void) {
    for (uint32_t way = 0; way < 2; way += 1) {
        snippet_world_open(&world, "\n\n");
        bk_selection at[3];
        for (uint32_t one = 0; one < 3; one += 1) {
            at[one] = range_of(way == 0 ? one : 2U - one, 0, 0);
        }
        (void)bk_editor_select(&world.editor, at, 3);
        values.clipboard = name_of("\n first\n  \r\nsecond\r\n\nthird\n");
        TEST_CHECK(insert("<$CLIPBOARD$CLIPBOARD>") == BK_OK);
        check_text(way == 0 ? "< first first>\n<secondsecond>\n<thirdthird>"
                            : "<thirdthird>\n<secondsecond>\n< first first>");
        values.clipboard = (bk_name){.text = NULL};
        snippet_world_close(&world);
    }
}

static void a_tiny_room_changes_nothing(void) {
    snippet_world_open(&world, "    <p>");
    const bk_selection place = range_of(0, 4, 4);
    (void)bk_editor_select(&world.editor, &place, 1);
    const uint32_t text_max = world.editor.snippets.room.text_max;
    world.editor.snippets.room.text_max = 1;
    TEST_CHECK(insert("") == BK_LIMIT_REACHED);
    world.editor.snippets.room.text_max = text_max;
    check_text("    <p>");
    TEST_CHECK(insert("$0") == BK_OK);
    snippet_world_close(&world);
}

// A regular expression that the engine does not run is told now, and not when leaving the place.
static void an_unknown_transform_changes_nothing(void) {
    snippet_world_open(&world, "ab");
    TEST_CHECK(insert("${1/[a--b]/x/v}$0") == BK_UNSUPPORTED);
    TEST_CHECK(insert("${1/(?:ab){1001}/x/}$0") == BK_LIMIT_REACHED);
    TEST_CHECK(insert("${1/(x?){900}/x/}$0") == BK_LIMIT_REACHED);
    check_text("ab");
    TEST_CHECK(!is_open());
    snippet_world_close(&world);
}

// How the words of any language are found, with some sets of `\\p{L}` (#73).
static void the_words_of_any_language(void) {
    snippet_world_open(&world, "añB  éc");
    const bk_selection all = range_of(0, 0, 9);
    (void)bk_editor_select(&world.editor, &all, 1);
    TEST_CHECK(
        insert("${TM_SELECTED_TEXT/([\\p{L}\\d]+)[^\\p{L}\\d]*(\\p{L})([^\\p{L}]?)/$1-$2/u}") ==
        BK_OK);
    check_text("añB-éc");
    snippet_world_close(&world);
}

static void each_line_gets_the_indentation(void) {
    snippet_world_open(&world, "  ab");
    const bk_selection at = range_of(0, 4, 4);
    (void)bk_editor_select(&world.editor, &at, 1);
    TEST_CHECK(insert("{\r\n\t$1\r\n}$0") == BK_OK);
    // The tab of the template goes to the next stop of the tabs, as `normalizeIndentation` says.
    check_text("  ab{\n    \n  }");
    check_cursor(0, range_of(1, 4, 4));
    snippet_world_close(&world);
}

static void a_reader_only_editor_takes_none(void) {
    snippet_world_open(&world, "ab");
    world.editor.settings.is_read_only = true;
    TEST_CHECK(insert("$1x$0") == BK_NOTHING_TO_DO);
    check_text("ab");
    snippet_world_close(&world);
}

// `issue #78975` and `issue #315131`: the pair that a completion writes is one that the editor
// closed. Typing its end goes over it, and deleting its start takes both.
static void the_pair_of_a_completion_is_closed(void) {
    app_memory memory = {.allocations = 0};
    const blk_grammar *grammars[] = {blk_grammar_c()};
    const blk_allocator allocator = app_allocator(&memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &languages) == BK_OK);
    snippet_world_open(&world, "<div id");
    bk_editor_language(&world.editor, languages, 0);
    const bk_selection name = range_of(0, 5, 7);
    (void)bk_editor_select(&world.editor, &name, 1);
    TEST_CHECK(insert("id=\"$0\"") == BK_OK);
    check_text("<div id=\"\"");
    type_key("a");
    check_text("<div id=\"a\"");
    type_key("\"");
    check_text("<div id=\"a\"");
    check_cursor(0, range_of(0, 11, 11));
    snippet_world_close(&world);
    snippet_world_open(&world, "flo");
    bk_editor_language(&world.editor, languages, 0);
    const bk_selection start = range_of(0, 0, 3);
    (void)bk_editor_select(&world.editor, &start, 1);
    TEST_CHECK(insert("floor($0)") == BK_OK);
    check_text("floor()");
    TEST_CHECK(run(BK_DO_DELETE_LEFT) == BK_OK);
    check_text("floor");
    snippet_world_close(&world);
    bk_languages_destroy(languages);
}

// Leaving a place whose text grew past the room of snippets: its transform is left out.
static void a_transform_that_does_not_fit_is_left_out(void) {
    snippet_world_open(&world, "");
    TEST_CHECK(insert("<${1:a}|${1/(a)/${1:/upcase}/g}>$0") == BK_OK);
    static char large[65];
    for (uint32_t at = 0; at + 1U < sizeof(large); at += 1) large[at] = 'a';
    uint32_t typed = 0;
    while (typed < world.editor.snippets.room.text_max) {
        type(large);
        typed += (uint32_t)sizeof(large) - 1U;
    }
    const uint64_t version = world.document->version;
    // The cursor moves, and the answer says what was left out.
    const bk_done done = bk_editor_do(&world.editor, &(bk_do){.kind = BK_DO_SNIPPET_NEXT});
    TEST_CHECK(done.result == BK_OK || done.result == BK_NOTHING_TO_DO);
    TEST_CHECK(done.transforms_left_out == 1);
    TEST_CHECK(world.document->version == version);
    TEST_CHECK(!is_open());
    snippet_world_close(&world);
}

int main(void) {
    const test_case cases[] = {
        TEST_CASE(places_of_one_number_change_together),
        TEST_CASE(it_ends_when_the_cursor_leaves),
        TEST_CASE(undo_ends_it),
        TEST_CASE(undo_of_one_inside_gives_the_outer_one_back),
        TEST_CASE(many_go_one_inside_of_another),
        TEST_CASE(one_inside_without_text_stays),
        TEST_CASE(undo_of_two_at_once),
        TEST_CASE(hidden_places_keep_their_order),
        TEST_CASE(leaving_keeps_the_primary_cursor),
        TEST_CASE(a_snippet_goes_inside_of_another),
        TEST_CASE(leaving_a_place_transforms_it),
        TEST_CASE(the_choice_of_a_place),
        TEST_CASE(edits_are_one_snippet),
        TEST_CASE(edits_that_overlap_change_nothing),
        TEST_CASE(what_does_not_fit_changes_nothing),
        TEST_CASE(an_unknown_transform_changes_nothing),
        TEST_CASE(the_words_of_any_language),
        TEST_CASE(each_line_gets_the_indentation),
        TEST_CASE(a_reader_only_editor_takes_none),
        TEST_CASE(the_pair_of_a_completion_is_closed),
        TEST_CASE(a_transform_that_does_not_fit_is_left_out),
        TEST_CASE(finishing_does_what_each_step_does),
        TEST_CASE(each_cursor_has_its_line),
        TEST_CASE(a_tiny_room_changes_nothing),
        TEST_CASE(slow_transforms_share_their_steps),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
