// Replacing all in several rounds, after what a person may do before and in the middle, against a
// slow model.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 8192U
#define SESSIONS 1500U
#define CURSORS_MAX 8U

typedef struct text_copy {
    uint8_t text[TEXT_MAX];
    uint32_t size;
} text_copy;

typedef struct box {
    view_world world;
    blk_finding *finding;
    uint32_t edits_max; // Of a round.
    test_random random;
} box;

static uint32_t draw(box *self, uint32_t below) {
    TEST_CHECK(below > 0);
    return test_random_next(&self->random) % below;
}

static void box_open_with(
    box *self, const char *text, uint32_t edits_max, uint32_t written_bytes_max) {
    view_world_open(&self->world, text, NULL);
    self->edits_max = edits_max;
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .text_bytes_max = 64,
        .matches_max = 64,
        .edits_max = edits_max,
        .written_bytes_max = written_bytes_max};
    TEST_CHECK(blk_finding_create(&options, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->world.editor) == BLK_OK);
}

static void box_open(box *self, const char *text, uint32_t edits_max) {
    box_open_with(self, text, edits_max, 256);
}

static void box_close(box *self) {
    blk_finding_destroy(self->finding);
    view_world_close(&self->world);
}

static void box_wait(box *self) {
    uint32_t calls = 0;
    while (blk_finding_step(self->finding, 256) == 0) {
        calls += 1;
        TEST_CHECK(calls < 100000);
    }
}

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void read_all(const box *self, text_copy *to) {
    uint64_t size = 0;
    const blk_text *now = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(now, 0, to->text, sizeof(to->text), &size) == BLK_OK);
    TEST_CHECK(size < sizeof(to->text));
    to->size = (uint32_t)size;
}

// Every `foo` is `instead`, and it says how many there were.
static uint32_t model(const text_copy *from, const char *instead, text_copy *to) {
    const uint32_t size = (uint32_t)strlen(instead);
    uint32_t count = 0;
    to->size = 0;
    for (uint32_t at = 0; at < from->size;) {
        TEST_CHECK(to->size + size + 1U < TEXT_MAX);
        const bool is_match = from->size - at >= 3U && memcmp(&from->text[at], "foo", 3) == 0;
        (void)memcpy(&to->text[to->size], is_match ? (const void *)instead : &from->text[at],
            is_match ? size : 1U);
        to->size += is_match ? size : 1U;
        at += is_match ? 3U : 1U;
        count += is_match ? 1U : 0U;
    }
    return count;
}

// Without the blanks of the lines that have nothing else: one round takes out the ones of Enter.
static void without_blanks(text_copy *self) {
    uint32_t size = 0;
    uint32_t start = 0;
    bool is_blank = true;
    for (uint32_t at = 0; at < self->size; at += 1) {
        const uint8_t byte = self->text[at];
        if (byte == '\n' && is_blank) size = start;
        self->text[size] = byte;
        size += 1;
        if (byte == '\n') start = size;
        is_blank = byte == '\n' || (is_blank && byte == ' ');
    }
    self->size = is_blank ? start : size;
}

static bool is_same(const text_copy *one, const text_copy *other) {
    return one->size == other->size && memcmp(one->text, other->text, one->size) == 0;
}

static blk_finding_state box_state(const box *self) {
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    return state;
}

/// Something that comes between two parts of replacing all. The document takes nothing meanwhile.
typedef void box_interrupt(box *self);

static bool is_replacing(const box *self) {
    const blk_command nothing = {.size = sizeof(nothing)}; // The search of later does not lock it.
    return blk_document_edit_room(self->world.document, &nothing, 0, 0, NULL) == BLK_BUSY;
}

static blk_result replace_all(box *self, const char *written, box_interrupt *interrupt) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_LOOPING | BLK_FINDING_MATCHING_CASE,
        .text = piece("foo"),
        .replacement = piece(written)};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    box_wait(self);
    TEST_CHECK(blk_finding_do(self->finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    while (interrupt != NULL && is_replacing(self)) {
        interrupt(self);
        (void)blk_finding_step(self->finding, 1U + draw(self, 16));
    }
    box_wait(self);
    return box_state(self).result;
}

// `written` goes in the box, and the document has `instead`. Then one undo takes all of it back.
static void replace_between(
    box *self, const char *written, const char *instead, box_interrupt *interrupt) {
    static text_copy before;
    static text_copy wanted;
    static text_copy found;
    read_all(self, &before);
    const uint32_t count = model(&before, instead, &wanted);
    TEST_CHECK(replace_all(self, written, interrupt) == BLK_OK);
    read_all(self, &found);
    if (count <= self->edits_max) {
        without_blanks(&wanted);
        without_blanks(&found);
    }
    TEST_CHECK(is_same(&found, &wanted));
    if (count == 0) return;
    TEST_CHECK(view_world_run(&self->world, BLK_DO_UNDO, NULL) == BLK_OK);
    read_all(self, &found);
    TEST_CHECK(is_same(&found, &before));
}

static void replace_and_check(box *self, const char *written, const char *instead) {
    replace_between(self, written, instead, NULL);
}

static blk_result put_snippet(box *self, const char *text) {
    const blk_snippet snippet = {.size = sizeof(snippet), .text = piece(text)};
    return blk_editor_snippet(self->world.editor, &snippet, NULL);
}

static blk_result enter(box *self) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"\n",
        .text_bytes = 1};
    return blk_editor_do(self->world.editor, &command, NULL);
}

// The next edit takes out the indentation that Enter left (#155).
static void after_an_enter(void) {
    static box self;
    box_open(&self, "    a\n    foo foo foo\n    foo foo\n    foo", 2);
    view_world_cursor(&self.world, 5);
    TEST_CHECK(enter(&self) == BLK_OK);
    view_world_cursor(&self.world, 15); // The box does it when it goes to a match.
    replace_and_check(&self, "bar!", "bar!");
    box_close(&self);
}

// The document writes less bytes than it was given (#155).
static void with_two_letters_in_a_line_break(void) {
    static box self;
    box_open(&self, "foo foo foo foo foo", 2);
    replace_and_check(&self, "a\r\nb", "a\nb");
    box_close(&self);
}

static const char *const with_breaks[][2] = {{"\n\r", "\n\n"}, {"\r", "\n"}, {"\r\n", "\n"},
    {"x\r\n\ry", "x\n\ny"}, {"\n", "\n"}, {"\nx\r", "\nx\n"}};
#define WITH_BREAKS (sizeof(with_breaks) / sizeof(with_breaks[0]))

// Each match writes the line breaks that the box has, wherever a round ends: the `\r` of one and
// the
// `\n` of the next one were one line break if they were of the same round (#625).
static void matches_that_touch_keep_their_line_breaks(void) {
    static const char *const texts[] = {"foofoo", "foofoofoo\nfoo", "foofoo\r\nfoofoo\r\n"};
    for (uint32_t index = 0; index < WITH_BREAKS; index += 1) {
        const char *const written = with_breaks[index][0];
        const uint32_t size = (uint32_t)strlen(written);
        for (uint32_t bytes_max = size; bytes_max < 6U * size; bytes_max += 1) {
            for (uint32_t text = 0; text < sizeof(texts) / sizeof(texts[0]); text += 1) {
                static box self;
                box_open_with(&self, texts[text], 1U + (bytes_max % 3U), bytes_max);
                replace_and_check(&self, written, with_breaks[index][1]);
                box_close(&self);
            }
        }
    }
}

// In a document with `\r\n` the edits of an app lose a `\r` at the end of a line, and not these.
static void one_match_keeps_its_line_breaks(void) {
    static const char *const texts[] = {"foo", "foo\r\nend"};
    for (uint32_t index = 0; index < 2U * WITH_BREAKS; index += 1) {
        const char *const *const what = with_breaks[index / 2U];
        static box self;
        static text_copy before;
        static text_copy wanted;
        static text_copy found;
        box_open(&self, texts[index % 2U], 4);
        read_all(&self, &before);
        (void)model(&before, what[1], &wanted);
        const blk_finding_asked asked = {
            .size = sizeof(asked), .text = piece("foo"), .replacement = piece(what[0])};
        TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
        box_wait(&self);
        const blk_selection first = {.anchor = 0, .cursor = 3};
        TEST_CHECK(blk_editor_select(self.world.editor, &first, 1, NULL) == BLK_OK);
        TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_REPLACE, 0) == BLK_OK);
        box_wait(&self);
        read_all(&self, &found);
        TEST_CHECK(is_same(&found, &wanted));
        box_close(&self);
    }
}

// It ended after the first round, and the group of undo with it (#160).
static void with_a_snippet_open(void) {
    static box self;
    box_open(&self, "\nfoo foo foo foo foo foo", 2);
    view_world_cursor(&self.world, 0);
    TEST_CHECK(put_snippet(&self, "for (${1:i}; $1 < ${2:n}; $1)") == BLK_OK);
    replace_and_check(&self, "bar", "bar");
    box_close(&self);
}

// What goes in the range of the cursor goes to the other ones too.
static void with_linked_ranges(void) {
    static box self;
    box_open(&self, "foo foo foo foo foo", 1);
    const blk_range ranges[] = {{.start = 0, .end = 3}, {.start = 8, .end = 11}};
    view_world_cursor(&self.world, 1);
    TEST_CHECK(blk_editor_link(self.world.editor, ranges, 2, NULL, NULL) == BLK_OK);
    replace_and_check(&self, "ab", "ab");
    box_close(&self);
}

static void read_only_set(box *self, bool is_read_only) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_editor_settings_get(self->world.editor, &settings) == BLK_OK);
    settings.flags &= ~BLK_SETTING_READ_ONLY;
    if (is_read_only) settings.flags |= BLK_SETTING_READ_ONLY;
    TEST_CHECK(blk_editor_settings_set(self->world.editor, &settings) == BLK_OK);
}

static void text_is(const box *self, const char *expected) {
    static text_copy now;
    read_all(self, &now);
    TEST_CHECK(now.size == strlen(expected));
    TEST_CHECK(memcmp(now.text, expected, now.size) == 0);
}

static blk_document_info info_of(const box *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->world.document, &info) == BLK_OK);
    return info;
}

// Nothing is left in the undo history, and the document can be edited again.
static void nothing_was_done(box *self, const char *text) {
    text_is(self, text);
    TEST_CHECK(info_of(self).can_undo == 0 && info_of(self).can_redo == 0);
    TEST_CHECK(blk_finding_moved(self->finding) == BLK_OK);
    TEST_CHECK(view_world_run(&self->world, BLK_DO_TYPE, "z") == BLK_OK);
}

typedef struct cursors {
    blk_selection of[CURSORS_MAX];
    uint32_t count;
} cursors;

static cursors cursors_of(const box *self) {
    cursors now = {.count = 0};
    now.count = blk_editor_selections(self->world.editor, now.of, CURSORS_MAX);
    TEST_CHECK(now.count > 0 && now.count <= CURSORS_MAX);
    return now;
}

static void cursors_check(const box *self, const cursors *expected) {
    const cursors now = cursors_of(self);
    TEST_CHECK(now.count == expected->count);
    for (uint32_t index = 0; index < now.count; index += 1) {
        TEST_CHECK(now.of[index].anchor == expected->of[index].anchor);
        TEST_CHECK(now.of[index].cursor == expected->of[index].cursor);
    }
}

typedef struct refused_kind {
    const char *text;
    const char *instead;
    uint32_t flags;
} refused_kind;

// The last two write the same text, and nothing at all.
static const refused_kind refused_kinds[] = {{"foo", "x", 0}, {"foo", "longer", 0},
    {"foo", "a\nb", 0}, {"foo", "", 0}, {"foo", "foo", 0}, {"^", "", BLK_FINDING_REGEX}};
#define REFUSED_KINDS (sizeof(refused_kinds) / sizeof(refused_kinds[0]))

// Starts to replace all, and after so many short steps somebody makes the editor read only. False
// if it had ended by then.
static bool replace_refused(box *self, const refused_kind *kind, uint32_t steps) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = kind->flags,
        .text = piece(kind->text),
        .replacement = piece(kind->instead)};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    box_wait(self);
    const uint64_t matches = box_state(self).count;
    TEST_CHECK(blk_finding_do(self->finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
    if (matches == 0) return false;
    for (uint32_t step = 0; step < steps; step += 1) {
        if (blk_finding_step(self->finding, 1) == 1) return false;
    }
    read_only_set(self, true);
    box_wait(self);
    read_only_set(self, false);
    return box_state(self).result != BLK_OK;
}

// One that stops in the middle left only the first cursor, as the first round takes the others
// away. It is as if nobody had asked for it, also with the focus in the box.
static void its_cursors_come_back(void) {
    static const char text[] = "foo\nfoo\nfoo\nfoo";
    const cursors before = {.of = {{.anchor = 9, .cursor = 5}, {.anchor = 1, .cursor = 1},
                                {.anchor = 12, .cursor = 15}},
        .count = 3};
    for (uint32_t kind = 0; kind < 2U * REFUSED_KINDS; kind += 1) {
        uint32_t refused = 0;
        for (uint32_t steps = 0; refused == steps; steps += 1) {
            static box self;
            TEST_CHECK(steps < 1000);
            box_open(&self, text, 1);
            blk_editor_focus_set(self.world.editor, kind % 2U);
            TEST_CHECK(blk_editor_select(self.world.editor, before.of, 3, NULL) == BLK_OK);
            if (replace_refused(&self, &refused_kinds[kind / 2U], steps)) {
                refused += 1;
                text_is(&self, text);
                cursors_check(&self, &before);
            }
            box_close(&self);
        }
        TEST_CHECK(refused > 4);
    }
}

// So many short steps after it starts, somebody makes the editor read only: all of it, or nothing
// (#462). Replacing one match looks for it first, and it is the same.
static void it_becomes_read_only(void) {
    static const char text[] = "foo foo foo foo";
    static const uint32_t commands[] = {BLK_FINDING_REPLACE_ALL, BLK_FINDING_REPLACE};
    static const char *const replaced[] = {"x x x x", "x foo foo foo"};
    bool has_stopped_written = false; // With some of the matches written, and not all.
    for (uint32_t index = 0; index < 2; index += 1) {
        uint32_t stopped = 0;
        bool is_over = false;
        for (uint32_t steps = 0; !is_over; steps += 1) {
            static box self;
            TEST_CHECK(steps < 1000);
            box_open(&self, text, 1);
            const blk_finding_asked asked = {.size = sizeof(asked),
                .flags = BLK_FINDING_LOOPING,
                .text = piece("foo"),
                .replacement = piece("x")};
            TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
            box_wait(&self);
            const blk_selection first = {.anchor = 0, .cursor = 3};
            TEST_CHECK(blk_editor_select(self.world.editor, &first, 1, NULL) == BLK_OK);
            TEST_CHECK(blk_finding_do(self.finding, commands[index], 0) == BLK_OK);
            for (uint32_t step = 0; step < steps; step += 1) {
                is_over = is_over || blk_finding_step(self.finding, 1) == 1;
            }
            if (!is_over) {
                static text_copy before;
                read_all(&self, &before);
                // Written to the end, and only the search that comes later is left.
                const bool is_replaced = before.size == strlen(replaced[index]) &&
                                         memcmp(before.text, replaced[index], before.size) == 0;
                read_only_set(&self, true);
                box_wait(&self);
                TEST_CHECK(box_state(&self).result == (is_replaced ? BLK_OK : BLK_BUSY));
                TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "z") == BLK_NOTHING_TO_DO);
                read_only_set(&self, false);
                if (is_replaced) text_is(&self, replaced[index]);
                if (!is_replaced) nothing_was_done(&self, text);
                has_stopped_written = has_stopped_written ||
                                      (!is_replaced && before.size != sizeof(text) - 1U);
                stopped += 1;
            }
            box_close(&self);
        }
        TEST_CHECK(stopped > 1);
    }
    TEST_CHECK(has_stopped_written);
}

static void separators_set(box *self, const uint8_t *separators) {
    const blk_editor_settings settings = {.size = sizeof(settings),
        .word_separators = separators,
        .word_separators_bytes = separators == NULL ? 0 : 1U};
    TEST_CHECK(blk_editor_settings_set(self->world.editor, &settings) == BLK_OK);
}

// Once others are set, the app may use the same memory for the next ones (#465). So where they are
// does not say whether they are the same.
static void the_separators_change_in_the_same_place(void) {
    static const char text[] = "a-a a-a a-a";
    static const blk_range scopes[] = {
        {.start = 0, .end = 3}, {.start = 4, .end = 7}, {.start = 8, .end = 11}};
    for (uint32_t is_same = 0; is_same < 2; is_same += 1) {
        static box self;
        uint8_t first = '-';
        uint8_t second = '.';
        box_open(&self, text, 1);
        separators_set(&self, &first);
        const blk_finding_asked asked = {.size = sizeof(asked),
            .flags = BLK_FINDING_LOOPING | BLK_FINDING_WHOLE_WORD,
            .text = piece("a"),
            .replacement = piece("X")};
        TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
        TEST_CHECK(blk_finding_scopes_set(self.finding, scopes, 3, 0) == BLK_OK);
        box_wait(&self);
        TEST_CHECK(box_state(&self).count == 6);
        TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
        static text_copy now;
        for (read_all(&self, &now); now.text[0] == 'a'; read_all(&self, &now)) {
            TEST_CHECK(blk_finding_step(self.finding, 1) == 0);
        }
        separators_set(&self, NULL);
        first = '.';
        separators_set(&self, is_same == 1 ? &first : &second);
        box_wait(&self);
        TEST_CHECK(box_state(&self).result == BLK_BUSY);
        TEST_CHECK(box_state(&self).count == 0);
        nothing_was_done(&self, text);
        box_close(&self);
    }
}

static uint64_t draw_place(box *self) {
    const uint64_t end = blk_text_end(blk_document_text(self->world.document)).byte;
    return draw(self, (uint32_t)end + 1U);
}

static void act(box *self) {
    static const char *const words[] = {"foo", " ", "x", "foo foo", "(", "\"", "fo"};
    static const char *const templates[] = {
        "$1 foo $1 ${2:foo}$0", "for (${1:i}; $1 < ${2:n}; $1) {\n\tfoo\n}", "<$1>foo</$1>"};
    static const uint32_t kinds[] = {
        BLK_DO_DELETE_LEFT, BLK_DO_DOWN, BLK_DO_END, BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_DUPLICATE};
    const uint32_t what = draw(self, 10);
    if (what < 3) (void)view_world_run(&self->world, BLK_DO_TYPE, words[draw(self, 7)]);
    if (what == 3 || what == 4) (void)enter(self);
    if (what == 5) (void)view_world_run(&self->world, kinds[draw(self, 6)], NULL);
    if (what == 6) (void)put_snippet(self, templates[draw(self, 3)]);
    if (what == 7) (void)view_world_run(&self->world, BLK_DO_SNIPPET_NEXT, NULL);
    if (what == 8) {
        blk_selection selections[3];
        const uint32_t count = 1U + draw(self, 3);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint64_t place = draw_place(self);
            const uint64_t other = draw(self, 2) == 0 ? place : draw_place(self);
            selections[index] = (blk_selection){.anchor = place, .cursor = other};
        }
        TEST_CHECK(blk_editor_select(self->world.editor, selections, count, NULL) == BLK_OK);
    }
    if (what == 9) {
        static text_copy now;
        read_all(self, &now);
        blk_range ranges[4];
        uint32_t count = 0;
        for (uint32_t at = 0; at + 3U <= now.size && count < 4U; at += 1) {
            if (memcmp(&now.text[at], "foo", 3) != 0) continue;
            ranges[count] = (blk_range){.start = at, .end = at + 3U};
            count += 1;
        }
        if (count == 0) return;
        view_world_cursor(&self->world, ranges[draw(self, count)].start + draw(self, 4));
        (void)blk_editor_link(self->world.editor, ranges, count, NULL, NULL);
    }
}

static void press_right(box *self) {
    TEST_CHECK(view_world_run(&self->world, BLK_DO_RIGHT, NULL) == BLK_OK);
}

static void press_letter(box *self) {
    TEST_CHECK(view_world_run(&self->world, BLK_DO_TYPE, "x") == BLK_BUSY);
}

static void press_undo(box *self) {
    TEST_CHECK(view_world_run(&self->world, BLK_DO_UNDO, NULL) == BLK_BUSY);
}

// Each one of them ended the step of undo, also when it was refused (#565).
static void a_key_between_two_rounds(void) {
    static box_interrupt *const keys[] = {press_right, press_letter, press_undo};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        static box self;
        box_open(&self, "foo foo foo foo foo foo foo foo", 2);
        replace_between(&self, "bar!", "bar!", keys[index]);
        TEST_CHECK(info_of(&self).can_undo == 0);
        box_close(&self);
    }
}

// The rounds before go back when one of them fails, whatever came in between: it ended the app.
static void a_key_and_then_it_fails(void) {
    static const char text[] = "foo foo foo foo foo foo foo foo";
    for (uint32_t rounds = 1; rounds < 8; rounds += 1) {
        static box self;
        box_open(&self, text, 1);
        const blk_finding_asked asked = {
            .size = sizeof(asked), .text = piece("foo"), .replacement = piece("x")};
        TEST_CHECK(blk_finding_change(self.finding, &asked) == BLK_OK);
        box_wait(&self);
        TEST_CHECK(blk_finding_do(self.finding, BLK_FINDING_REPLACE_ALL, 0) == BLK_OK);
        static text_copy now;
        for (uint32_t round = 1; round <= rounds; round += 1) {
            for (read_all(&self, &now); now.size > sizeof(text) - 1U - ((size_t)round * 2U);) {
                TEST_CHECK(blk_finding_step(self.finding, 1) == 0);
                read_all(&self, &now);
            }
            press_letter(&self);
        }
        read_only_set(&self, true);
        box_wait(&self);
        TEST_CHECK(box_state(&self).result == BLK_BUSY);
        read_only_set(&self, false);
        nothing_was_done(&self, text);
        box_close(&self);
    }
}

static void act_sometimes(box *self) {
    if (draw(self, 3) == 0) act(self);
}

static void after_anything(void) {
    static box self;
    self.random = (test_random){.state = 155};
    for (uint32_t session = 0; session < SESSIONS; session += 1) {
        box_open(&self, "    foo a\n  foo foo\n\n    b foo\nfoo", 1U + draw(&self, 3));
        const uint32_t count = 1U + draw(&self, 8);
        for (uint32_t step = 0; step < count; step += 1) act(&self);
        static const char *const written[][2] = {
            {"", ""}, {"ab", "ab"}, {"long word", "long word"}, {"a\r\n b", "a\n b"}};
        const uint32_t which = draw(&self, 4);
        box_interrupt *interrupt = draw(&self, 2) == 0 ? act_sometimes : NULL;
        replace_between(&self, written[which][0], written[which][1], interrupt);
        box_close(&self);
    }
}

// The same after anything, in any step of it.
static void refused_after_anything(void) {
    static box self;
    uint32_t refused = 0;
    self.random = (test_random){.state = 788};
    for (uint32_t session = 0; session < SESSIONS; session += 1) {
        static text_copy text;
        static text_copy now;
        box_open(&self, "    foo a\n  foo foo\n\n    b foo\nfoo", 1U + draw(&self, 3));
        blk_editor_focus_set(self.world.editor, draw(&self, 2));
        const uint32_t count = 1U + draw(&self, 8);
        for (uint32_t step = 0; step < count; step += 1) act(&self);
        read_all(&self, &text);
        const cursors before = cursors_of(&self);
        const uint32_t steps = draw(&self, 40) * (1U + draw(&self, 3));
        if (replace_refused(&self, &refused_kinds[draw(&self, REFUSED_KINDS)], steps)) {
            refused += 1;
            read_all(&self, &now);
            TEST_CHECK(is_same(&now, &text));
            cursors_check(&self, &before);
        }
        box_close(&self);
    }
    TEST_CHECK(refused > SESSIONS / 4U);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(after_an_enter),
        TEST_CASE(with_two_letters_in_a_line_break),
        TEST_CASE(matches_that_touch_keep_their_line_breaks),
        TEST_CASE(one_match_keeps_its_line_breaks),
        TEST_CASE(with_a_snippet_open),
        TEST_CASE(with_linked_ranges),
        TEST_CASE(it_becomes_read_only),
        TEST_CASE(its_cursors_come_back),
        TEST_CASE(the_separators_change_in_the_same_place),
        TEST_CASE(a_key_between_two_rounds),
        TEST_CASE(a_key_and_then_it_fails),
        TEST_CASE(after_anything),
        TEST_CASE(refused_after_anything),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
