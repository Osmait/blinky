#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/occurrences.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 4096U
#define CURSORS_MAX 64U
#define FIND_MAX 8U
#define ROUNDS 2000U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(world *self, const char *text, uint32_t find_bytes_max) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = 16,
        .text_bytes_max = 256,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 64,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .find_bytes_max = find_bytes_max,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .match_mode = BK_MATCH_CASE}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    bk_editor_focus(&self->editor, true);
    bk_editor_text_focus(&self->editor, true);
}

static void world_close(world *self) {
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_done world_do(world *self, bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    return bk_editor_do(&self->editor, &command);
}

static void world_select(world *self, bk_selection selection) {
    TEST_CHECK(bk_editor_select(&self->editor, &selection, 1).result == BK_OK);
}

// A text longer than the room is a limit, and nothing changes; without room, every command is.
static void long_texts_are_a_limit(void) {
    world self;
    world_open(&self, "abcdefghij abcdefghij", FIND_MAX);
    const bk_find_change change = {
        .fields = BK_FIND_TEXT, .text = {.text = (const uint8_t *)"abcdefghij", .size = 10}};
    TEST_CHECK(bk_editor_find(&self.editor, &change) == BK_LIMIT_REACHED);
    TEST_CHECK(self.editor.find.text_bytes == 0);
    world_select(&self, (bk_selection){.anchor = {{0}, 0}, .place = {{0}, 10}});
    TEST_CHECK(world_do(&self, BK_DO_ADD_NEXT_MATCH).result == BK_LIMIT_REACHED);
    TEST_CHECK(self.editor.cursors.count == 1);
    TEST_CHECK(!self.editor.occurrences.is_open);
    world_select(&self, (bk_selection){.anchor = {{0}, 0}, .place = {{0}, 8}});
    TEST_CHECK(world_do(&self, BK_DO_ADD_NEXT_MATCH).result == BK_OK);
    TEST_CHECK(self.editor.cursors.count == 2);
    world_close(&self);
    world_open(&self, "abc abc", 0);
    TEST_CHECK(world_do(&self, BK_DO_SELECT_MATCHES).result == BK_LIMIT_REACHED);
    world_close(&self);
}

// The box of find has the regular expressions. No command searches one as if it was a text, nor
// changes anything (#473).
static void the_regex_of_find_is_unsupported(void) {
    world self;
    world_open(&self, "abc abc", FIND_MAX);
    bk_editor_text_focus(&self.editor, false);
    const bk_find_change change = {.fields = BK_FIND_ALL,
        .text = {.text = (const uint8_t *)"a.c", .size = 3},
        .is_revealed = true,
        .is_regex = true};
    TEST_CHECK(bk_editor_find(&self.editor, &change) == BK_OK);
    static const bk_do_kind kinds[] = {BK_DO_SELECT_MATCHES, BK_DO_ADD_NEXT_MATCH,
        BK_DO_ADD_PREVIOUS_MATCH, BK_DO_MOVE_NEXT_MATCH, BK_DO_MOVE_PREVIOUS_MATCH};
    for (uint32_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index += 1) {
        TEST_CHECK(world_do(&self, kinds[index]).result == BK_UNSUPPORTED);
        TEST_CHECK(self.editor.cursors.count == 1);
        TEST_CHECK(!self.editor.occurrences.is_open);
        const bk_selection now = bk_cursor_selection(&self.editor.cursors.cursors[0]);
        TEST_CHECK(now.anchor.column == 0 && now.place.column == 0);
    }
    // One without special letters finds the same as its text, as in a test of Monaco.
    const bk_find_change plain = {
        .fields = BK_FIND_TEXT, .text = {.text = (const uint8_t *)"bc", .size = 2}};
    TEST_CHECK(bk_editor_find(&self.editor, &plain) == BK_OK);
    TEST_CHECK(world_do(&self, BK_DO_SELECT_MATCHES).result == BK_UNSUPPORTED);
    TEST_CHECK(world_do(&self, BK_DO_MOVE_NEXT_MATCH).result == BK_OK);
    const bk_selection found = bk_cursor_selection(&self.editor.cursors.cursors[0]);
    TEST_CHECK(found.anchor.column == 1 && found.place.column == 3);
    TEST_CHECK(bk_editor_find(&self.editor, &change) == BK_OK);
    // In the text, the occurrences are the ones of the selection, and not of find.
    world_select(&self, (bk_selection){.anchor = {{0}, 0}, .place = {{0}, 0}});
    bk_editor_text_focus(&self.editor, true);
    TEST_CHECK(world_do(&self, BK_DO_MOVE_NEXT_MATCH).result == BK_OK);
    const bk_selection word = bk_cursor_selection(&self.editor.cursors.cursors[0]);
    TEST_CHECK(word.anchor.column == 0 && word.place.column == 3);
    world_close(&self);
}

static void find_text(world *self, const char *text) {
    const bk_find_change change = {.fields = BK_FIND_TEXT | BK_FIND_REVEALED,
        .text = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)},
        .is_revealed = true};
    TEST_CHECK(bk_editor_find(&self->editor, &change) == BK_OK);
}

static void primary_is(const world *self, uint32_t start, uint32_t end) {
    const bk_selection primary = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    TEST_CHECK(primary.anchor.column == start && primary.place.column == end);
}

// A selection does not end the word that it cuts, for the match before it nor for the next one. The
// box of find had the same mistake (#464).
static void a_word_does_not_end_at_the_selection(void) {
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        world self;
        world_open(&self, kind == 0 ? "barbar bar" : "bar\nbar\nbarbar\nbar", FIND_MAX);
        self.editor.settings.match_mode = BK_MATCH_FIND;
        const bk_find_change change = {.fields = BK_FIND_WHOLE_WORD, .is_whole_word = true};
        TEST_CHECK(bk_editor_find(&self.editor, &change) == BK_OK);
        const uint32_t line = kind == 0 ? 0U : 2U;
        const bk_do_kind kinds[] = {BK_DO_MOVE_PREVIOUS_MATCH, BK_DO_MOVE_NEXT_MATCH};
        for (uint32_t index = 0; index < 2; index += 1) {
            const uint32_t start = index == 0 ? 3U : 0U;
            const bk_selection part = {.anchor = {{line}, start}, .place = {{line}, start + 3U}};
            world_select(&self, part);
            TEST_CHECK(world_do(&self, kinds[index]).result == BK_OK);
            const bk_selection found = bk_cursor_selection(&self.editor.cursors.cursors[0]);
            const uint32_t expected = kind == 0 ? 0U : (index == 0 ? 1U : 3U);
            TEST_CHECK(found.anchor.line.at == expected);
            TEST_CHECK(found.anchor.column == (kind == 0 ? 7U : 0U));
        }
        world_close(&self);
    }
}

// What is written in find while it has the focus is what the next command searches (#470).
static void another_text_of_find_is_another_session(void) {
    world self;
    world_open(&self, "cat dog cat dog", FIND_MAX);
    bk_editor_text_focus(&self.editor, false);
    find_text(&self, "cat");
    TEST_CHECK(world_do(&self, BK_DO_MOVE_NEXT_MATCH).result == BK_OK);
    primary_is(&self, 0, 3);
    find_text(&self, "cat");
    TEST_CHECK(self.editor.occurrences.is_open);
    find_text(&self, "dog");
    TEST_CHECK(world_do(&self, BK_DO_MOVE_NEXT_MATCH).result == BK_OK);
    primary_is(&self, 4, 7);
    find_text(&self, "cat");
    TEST_CHECK(world_do(&self, BK_DO_SELECT_MATCHES).result == BK_OK);
    TEST_CHECK(self.editor.cursors.count == 2);
    primary_is(&self, 0, 3);
    // Without a text, it is the selection again.
    find_text(&self, "");
    TEST_CHECK(!self.editor.occurrences.is_open);
    // One that started from the selection goes on while find has not the focus.
    world_select(&self, (bk_selection){.anchor = {{0}, 4}, .place = {{0}, 7}});
    bk_editor_text_focus(&self.editor, true);
    TEST_CHECK(world_do(&self, BK_DO_ADD_NEXT_MATCH).result == BK_OK);
    find_text(&self, "cat");
    TEST_CHECK(self.editor.occurrences.is_open);
    world_close(&self);
}

// A session from a caret overrides find while it lasts; an edit that moves the cursors ends it.
static void an_edit_ends_the_session(void) {
    world self;
    world_open(&self, "foo bar foo", FIND_MAX);
    TEST_CHECK(world_do(&self, BK_DO_ADD_NEXT_MATCH).result == BK_OK);
    TEST_CHECK(self.editor.occurrences.is_open);
    TEST_CHECK(bk_find_is_whole_word(&self.editor.find));
    TEST_CHECK(bk_find_is_matching_case(&self.editor.find));
    TEST_CHECK(!self.editor.find.is_whole_word);
    const bk_do typed = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"x", .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &typed).result == BK_OK);
    TEST_CHECK(!self.editor.occurrences.is_open);
    TEST_CHECK(!bk_find_is_whole_word(&self.editor.find));
    world_close(&self);
}

// A word of the mouse goes on by words, until an occurrence is added: from there on it is a
// selection as any other, also if it is the only occurrence (`setSelections`).
static void a_word_is_a_usual_selection_after(void) {
    world self;
    world_open(&self, "one two three", FIND_MAX);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        const bk_do word = {.kind = BK_DO_WORD_SELECT, .spot = {{0}, 5}};
        TEST_CHECK(bk_editor_do(&self.editor, &word).result == BK_OK);
        if (turn == 1) TEST_CHECK(world_do(&self, BK_DO_ADD_NEXT_MATCH).result == BK_OK);
        const bk_do start = {.kind = BK_DO_TOP, .is_selecting = true};
        TEST_CHECK(bk_editor_do(&self.editor, &start).result == BK_OK);
        TEST_CHECK(self.editor.cursors.count == 1);
        const bk_selection selection = bk_cursor_selection(&self.editor.cursors.cursors[0]);
        TEST_CHECK(selection.anchor.column == (turn == 0 ? 7U : 4U));
        TEST_CHECK(selection.place.column == 0);
    }
    world_close(&self);
}

// The model -----------------------------------------------------------------------------------

static const char *const find_words[] = {"cat", "dog", "owl", "", "c.t", "d.*"};

static bool selects_word(const world *self, const char *text, uint32_t index, const char *word) {
    const bk_selection selection = bk_cursor_selection(&self->editor.cursors.cursors[index]);
    const uint32_t size = selection.place.column - selection.anchor.column;
    return size == strlen(word) && memcmp(&text[selection.anchor.column], word, size) == 0;
}

// What a command has to leave selected when find has the focus and a text, whatever was before.
static void model_command(world *self, const char *text, test_random *random) {
    static const bk_do_kind kinds[] = {BK_DO_MOVE_NEXT_MATCH, BK_DO_MOVE_PREVIOUS_MATCH,
        BK_DO_SELECT_MATCHES, BK_DO_ADD_NEXT_MATCH, BK_DO_ADD_PREVIOUS_MATCH};
    const uint32_t count = self->editor.cursors.count;
    // With several ones that are not the same, the next one is each word at them.
    const bk_do_kind kind = kinds[test_random_next(random) % (count == 1 ? 5U : 3U)];
    const bk_find *find = &self->editor.find;
    char word[FIND_MAX + 1U] = {0};
    memcpy(word, find->text, find->text_bytes);
    const bool is_find = find->is_revealed && find->text_bytes > 0;
    const bool is_regex = find->is_regex;
    const bk_selection before = bk_cursor_selection(&self->editor.cursors.cursors[0]);
    const bk_done done = world_do(self, kind);
    if (!is_find) return;
    const bool is_pattern = is_regex && strpbrk(word, ".*") != NULL;
    if (is_pattern || (is_regex && kind == BK_DO_SELECT_MATCHES)) {
        const bk_selection now = bk_cursor_selection(&self->editor.cursors.cursors[0]);
        TEST_CHECK(done.result == BK_UNSUPPORTED);
        TEST_CHECK(self->editor.cursors.count == count);
        TEST_CHECK(bk_spot_is_same(now.anchor, before.anchor));
        TEST_CHECK(bk_spot_is_same(now.place, before.place));
        return;
    }
    TEST_CHECK(done.result == BK_OK);
    uint32_t matches = 0;
    for (const char *at = strstr(text, word); at != NULL; at = strstr(at + 1, word)) matches += 1;
    if (matches == 0) return;
    const uint32_t last = self->editor.cursors.count - 1U;
    TEST_CHECK(selects_word(self, text, last, word));
    if (kind == BK_DO_SELECT_MATCHES) TEST_CHECK(last + 1U == matches);
}

// Find changes in any way between the commands, and none of them searches what it had (#470).
static void what_find_has_is_what_is_searched(void) {
    test_random random = {.state = 470};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[64] = {0};
        for (uint32_t index = 0; index < 8; index += 1) {
            if (index > 0) test_text_add(text, sizeof(text), " ");
            test_text_add(text, sizeof(text), find_words[test_random_next(&random) % 3U]);
        }
        world self;
        world_open(&self, text, FIND_MAX);
        bk_editor_text_focus(&self.editor, false);
        for (uint32_t step = 0; step < 12; step += 1) {
            const char *word = find_words[test_random_next(&random) % 6U];
            const bk_find_change change = {.fields = test_random_next(&random) % 8U,
                .text = {.text = (const uint8_t *)word, .size = (uint32_t)strlen(word)},
                .is_revealed = test_random_next(&random) % 4U != 0,
                .is_regex = test_random_next(&random) % 4U == 0};
            TEST_CHECK(bk_editor_find(&self.editor, &change) == BK_OK);
            model_command(&self, text, &random);
        }
        world_close(&self);
    }
}

static uint32_t model_line_end(const char *text, uint32_t at) {
    while (text[at] != '\0' && text[at] != '\n') at += 1;
    return at;
}

// `findNextMatch` of a text of one line with the same case: the first one from `from`, or else the
// first one of all.
static int64_t model_next(const char *text, const char *pattern, uint32_t from) {
    const char *found = strstr(text + from, pattern);
    if (found == NULL) found = strstr(text, pattern);
    return found == NULL ? -1 : found - text;
}

static uint32_t model_byte(const char *text, bk_spot spot) {
    uint32_t at = 0;
    for (uint32_t line = 0; line < spot.line.at; line += 1) at = model_line_end(text, at) + 1U;
    return at + spot.column;
}

// The selections of the editor are the model's: `count` of `length` bytes, from `starts`.
static void selects_the_model(
    const world *self, const char *text, const uint32_t *starts, uint32_t count, uint32_t length) {
    TEST_CHECK(self->editor.cursors.count == count);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&self->editor.cursors.cursors[index]);
        TEST_CHECK(model_byte(text, selection.anchor) == starts[index]);
        TEST_CHECK(model_byte(text, selection.place) == starts[index] + length);
    }
}

// The spot of the byte `at`.
static bk_spot model_spot(const char *text, uint32_t at) {
    bk_spot spot = {{0}, 0};
    for (uint32_t index = 0; index < at; index += 1) {
        spot.line.at += text[index] == '\n' ? 1U : 0U;
        spot.column = text[index] == '\n' ? 0U : spot.column + 1U;
    }
    return spot;
}

// Ctrl+D again and again from `length` bytes at `start`. Each one adds the next match after the
// last selection, until it finds one that is there already, or one that overlaps another, which
// joins it and the model leaves out.
static void add_next_from(const char *text, uint32_t start, uint32_t length) {
    char pattern[4] = {0};
    memcpy(pattern, text + start, length);
    world self;
    world_open(&self, text, FIND_MAX);
    world_select(&self, (bk_selection){.anchor = model_spot(text, start),
                            .place = model_spot(text, start + length)});
    uint32_t starts[CURSORS_MAX] = {start};
    uint32_t count = 1;
    for (uint32_t step = 0; step < 8U; step += 1) {
        const int64_t found = model_next(text, pattern, starts[count - 1U] + length);
        TEST_CHECK(found >= 0);
        bool is_there = false;
        bool overlaps = false;
        for (uint32_t index = 0; index < count; index += 1) {
            is_there = is_there || starts[index] == found;
            overlaps = overlaps || (starts[index] != found && starts[index] < found + length &&
                                       found < starts[index] + length);
        }
        if (overlaps) break;
        TEST_CHECK(world_do(&self, BK_DO_ADD_NEXT_MATCH).result == BK_OK);
        if (!is_there) starts[count++] = (uint32_t)found;
        selects_the_model(&self, text, starts, count, length);
        if (is_there) break;
    }
    world_close(&self);
}

static void add_next_is_the_model(void) {
    test_random random = {.state = 41};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        char text[40] = {0};
        const uint32_t size = 1U + test_random_next(&random) % 38U;
        for (uint32_t at = 0; at < size; at += 1) text[at] = "ab\n"[test_random_next(&random) % 3U];
        const uint32_t start = test_random_next(&random) % size;
        const uint32_t end = model_line_end(text, start);
        if (end == start) continue;
        const uint32_t most = end - start < 3U ? end - start : 3U;
        add_next_from(text, start, 1U + test_random_next(&random) % most);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(long_texts_are_a_limit),
        TEST_CASE(the_regex_of_find_is_unsupported),
        TEST_CASE(a_word_does_not_end_at_the_selection),
        TEST_CASE(another_text_of_find_is_another_session),
        TEST_CASE(an_edit_ends_the_session),
        TEST_CASE(a_word_is_a_usual_selection_after),
        TEST_CASE(what_find_has_is_what_is_searched),
        TEST_CASE(add_next_is_the_model),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
