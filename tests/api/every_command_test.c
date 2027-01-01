// What is so of every command, whichever it is, over texts, cursors and orders made at random. A
// rule that somebody writes here is of the commands that come later too. The ones that break one on
// purpose are in `tests/known/commands.txt`, with their reason.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/command_world.h"
#include "growth/sweep_commands.h"
#include "known.h"
#include "odd.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROUNDS 240U
#define SEED_STEP UINT64_C(0xD6E8FEB86659FD93)
#define TEXT_MAX 240U // So that the commands that write more fit in what is seen.
#define PIECES_MAX 24U
#define CURSORS_MAX 6U
#define UNDO_MAX 8U
#define APP_TAG 7U
#define NAME_MAX 128U
#define CHANGES_MAX 64U
#define LETTERS_MAX 20U // Of a text that is made of them, with at most 11 bytes each.

typedef enum every_rule {
    RULE_CURSORS, // No cursor goes away, unless the text between it and another one did.
    RULE_ORDER,   // The order in which the app gives the cursors changes nothing.
    RULE_LINES,   // One more cursor in a line that has one changes nothing in the text.
    RULE_UNDO,    // Undo leaves the text and the cursors of before, and redo the ones of after.
    RULE_ALONE,   // Without an edit, each cursor goes where it goes alone.
    // The same with a whole line between the cursors, where no edit is over another one: a command
    // that breaks one only when they are close has to keep it here.
    RULE_CURSORS_FAR,
    RULE_ORDER_FAR,
    RULE_ALONE_FAR,
    RULE_STEP, // What it writes after an edit of the app is not in the step of undo of the app.
    // A letter as a person sees it may have several code points. With each cursor between two of
    // them, the command leaves each one between two, and no edit starts or ends inside of one.
    RULE_INSIDE,
    RULE_CUT,
    RULES,
} every_rule;

static const char *const rule_names[RULES] = {"a cursor goes away", "the order of the cursors",
    "two cursors in a line", "undo and redo", "a cursor that is alone", "a far cursor goes away",
    "the order of far cursors", "a far cursor that is alone", "the step of the app",
    "a cursor inside of a letter", "a letter that is cut"};

typedef struct every_case {
    uint8_t text[TEXT_MAX];
    uint32_t text_bytes;
    uint32_t language;
    blk_selection selections[CURSORS_MAX]; // In the order of the text, and none touches another.
    uint32_t count;
    bool is_far; // There is a whole line between each cursor and the next one.
} every_case;

/// What a rule compared with the end, to say it.
static command_seen other_seen;

typedef struct every_end {
    command_seen before;
    command_seen after;
    blk_result done;
    bool is_edited;
    uint32_t apart; // How many of the cursors have some text between them, after it.
    bool is_inside; // See RULE_INSIDE and RULE_CUT.
    bool is_cut;
} every_end;

static bool is_place(const every_case *self, uint32_t at) {
    return at == self->text_bytes || (self->text[at] & 0xC0U) != 0x80U;
}

/// Where the line after the next one starts, or after the end.
static uint32_t two_lines_after(const every_case *self, uint32_t at) {
    uint32_t breaks = 0;
    while (at < self->text_bytes && breaks < 2) {
        breaks += self->text[at] == '\n' ? 1U : 0U;
        at += 1;
    }
    return breaks == 2 ? at : self->text_bytes + 1U;
}

/// A third of the times the cursors are close, so that a line has several, and another third they
/// are far.
static void case_make(every_case *self, test_random *random) {
    const uint32_t shape = test_random_next(random) % 3U;
    *self = (every_case){.language = test_random_next(random) % 2U, .is_far = shape == 2};
    const uint32_t pieces = 1U + (test_random_next(random) % PIECES_MAX);
    self->text_bytes = odd_make(random, pieces, self->text, TEXT_MAX);
    // Inside of a document there is no `\r`, and a strange letter is not cut.
    uint32_t kept = 0;
    for (uint32_t at = 0; at < self->text_bytes; at += 1) {
        if (self->text[at] != '\r') self->text[kept++] = self->text[at];
    }
    self->text_bytes = kept;
    const uint32_t step = shape == 1 ? 24U : 4U;
    const bool has_selected = test_random_next(random) % 2U == 0;
    const uint32_t wanted = 1U + (test_random_next(random) % CURSORS_MAX);
    uint32_t at = test_random_next(random) % (step + 1U);
    while (self->count < wanted) {
        while (at < self->text_bytes && !is_place(self, at)) at += 1;
        if (at > self->text_bytes) break;
        uint32_t end = at;
        if (has_selected) end += test_random_next(random) % 5U;
        if (end > self->text_bytes) end = self->text_bytes;
        while (!is_place(self, end)) end += 1;
        const bool is_back = test_random_next(random) % 2U == 0;
        self->selections[self->count] = (blk_selection){
            .anchor = is_back ? end : at, .cursor = is_back ? at : end};
        self->count += 1;
        at = self->is_far ? two_lines_after(self, end) : end + 1U;
        at += test_random_next(random) % step;
    }
    if (self->count == 0) self->count = 1; // At the start.
}

static uint64_t first_of(blk_selection one) {
    return one.anchor < one.cursor ? one.anchor : one.cursor;
}

static int compare_selections(const void *left, const void *right) {
    const blk_selection *one = left;
    const blk_selection *other = right;
    if (first_of(*one) != first_of(*other)) return first_of(*one) < first_of(*other) ? -1 : 1;
    if (one->cursor != other->cursor) return one->cursor < other->cursor ? -1 : 1;
    return 0;
}

static bool is_same_set(const command_seen *left, const command_seen *right) {
    if (left->selections_count != right->selections_count) return false;
    command_seen one = *left;
    command_seen other = *right;
    qsort(one.selections, one.selections_count, sizeof(one.selections[0]), compare_selections);
    qsort(
        other.selections, other.selections_count, sizeof(other.selections[0]), compare_selections);
    for (uint32_t at = 0; at < one.selections_count; at += 1) {
        if (one.selections[at].anchor != other.selections[at].anchor) return false;
        if (one.selections[at].cursor != other.selections[at].cursor) return false;
    }
    return true;
}

/// The same, whichever end of each one has the cursor: of two selections that met, it is the one of
/// the cursor that came first.
static bool is_same_places(command_seen left, command_seen right) {
    for (uint32_t at = 0; at < COMMAND_CURSORS; at += 1) {
        blk_selection *one = &left.selections[at];
        blk_selection *other = &right.selections[at];
        const uint64_t start = first_of(*one);
        *one = (blk_selection){.anchor = start, .cursor = one->anchor + one->cursor - start};
        const uint64_t second = first_of(*other);
        *other = (blk_selection){
            .anchor = second, .cursor = other->anchor + other->cursor - second};
    }
    return is_same_set(&left, &right);
}

static bool is_fitting(const command_world *self) {
    return blk_text_end(blk_document_text(self->document)).byte <= COMMAND_TEXT_BYTES &&
           blk_editor_selections(self->editor, NULL, 0) <= COMMAND_CURSORS;
}

/// The place where what has `place` in it starts: a selection of the end, or only the place.
static uint64_t group_of(const command_seen *after, uint64_t place) {
    for (uint32_t index = 0; index < after->selections_count; index += 1) {
        const blk_selection one = after->selections[index];
        const uint64_t start = first_of(one);
        if (start <= place && place <= one.anchor + one.cursor - start) return start;
    }
    return place;
}

/// How many of the cursors of before have some text between them, and are not in one selection.
static uint32_t apart_of(const command_world *self, const blk_anchor *anchors, uint32_t count,
    const command_seen *after) {
    uint64_t places[COMMAND_CURSORS];
    uint32_t apart = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        uint64_t place = 0;
        TEST_CHECK(blk_anchor_place(self->document, anchors[index], &place) == BLK_OK);
        place = group_of(after, place);
        uint32_t at = 0;
        while (at < apart && places[at] != place) at += 1;
        if (at < apart) continue;
        places[apart] = place;
        apart += 1;
    }
    return apart;
}

/// Undo and redo, as a person does: by the editor, which has the cursors. The text of before may
/// also be there in the middle, as when what is selected is typed again, so the cursors say when it
/// is back.
static bool undo_is_right(command_world *self, const every_end *end) {
    static const sweep_command undo = {.kind = BLK_DO_UNDO};
    static const sweep_command redo = {.kind = BLK_DO_REDO};
    blk_editor_answer answer;
    command_seen now;
    uint32_t turns = 0;
    bool is_back = false;
    while (!is_back && turns < UNDO_MAX) {
        if (command_world_do(self, &undo, &answer, 0) != BLK_OK) return false;
        command_world_see(self, &now);
        const bool is_text = command_seen_is_text(&now, &end->before);
        if (is_text || turns == 0) other_seen = now;
        is_back = is_text && is_same_set(&now, &end->before);
        turns += 1;
    }
    if (!is_back) return false;
    for (uint32_t turn = 0; turn < turns; turn += 1) {
        if (command_world_do(self, &redo, &answer, 0) != BLK_OK) return false;
    }
    command_world_see(self, &now);
    other_seen = now;
    return command_seen_is_text(&now, &end->after) && is_same_set(&now, &end->after);
}

/// Which places of a text are between two letters, as a person sees them.
typedef struct every_letters {
    bool is_between[COMMAND_TEXT_BYTES + 1U];
} every_letters;

static void letters_see(const command_world *self, every_letters *letters) {
    const blk_text *text = blk_document_text(self->document);
    const uint64_t end = blk_text_end(text).byte;
    *letters = (every_letters){.is_between = {true}};
    uint64_t at = 0;
    while (at < end) {
        uint64_t next = 0;
        TEST_CHECK(blk_text_grapheme_after(text, at, &next) == BLK_OK);
        TEST_CHECK(next > at && next <= COMMAND_TEXT_BYTES);
        letters->is_between[next] = true;
        at = next;
    }
}

static bool letters_have(const every_letters *letters, const command_seen *seen) {
    bool is_right = true;
    for (uint32_t at = 0; at < seen->selections_count; at += 1) {
        const blk_selection one = seen->selections[at];
        is_right = is_right && letters->is_between[one.anchor] && letters->is_between[one.cursor];
    }
    return is_right;
}

/// An accent that is not over a letter, as one after a blank. There what is written before it joins
/// it, and for who looks for words it is a letter by itself: nobody writes one, so these two rules
/// are not of such a text.
static bool has_mark_alone(const command_seen *seen) {
    for (uint64_t at = 0; at + 1U < seen->text_bytes; at += 1) {
        const bool is_mark = seen->text[at] == 0xCCU && seen->text[at + 1U] == 0x81U;
        const uint8_t before = at == 0 ? 0 : seen->text[at - 1U];
        if (is_mark && (before < 'a' || before > 'z')) return true;
    }
    return false;
}

/// Whether a place of the change `at` is inside of a letter of the text before the command. Each
/// change has the places of its own moment, after the ones before it. One in what the same command
/// wrote is not of that text.
static bool cuts_before(
    const every_letters *before, const blk_change *changes, uint32_t at, uint64_t place) {
    while (at > 0) {
        at -= 1;
        const blk_change *one = &changes[at];
        if (place <= one->start.byte) continue;
        if (place < one->end_new.byte) return false;
        place = place - one->end_new.byte + one->end_old.byte;
    }
    return !before->is_between[place];
}

static void letters_check(const command_world *self, const every_letters *before, every_end *end) {
    if (!letters_have(before, &end->before)) return;
    static every_letters after;
    letters_see(self, &after);
    end->is_inside = !letters_have(&after, &end->after);
    if (!end->is_edited || blk_document_changes_since(self->document) != end->before.version)
        return;
    blk_change changes[CHANGES_MAX];
    const uint32_t count = blk_document_changes(self->document, changes, CHANGES_MAX);
    for (uint32_t at = 0; at < count && at < CHANGES_MAX; at += 1) {
        end->is_cut = end->is_cut || cuts_before(before, changes, at, changes[at].start.byte) ||
                      cuts_before(before, changes, at, changes[at].end_old.byte);
    }
}

/// The command over the cursors, in the order that is given. False if it leaves more than what is
/// seen, or if it needed something first that did not go.
static bool case_run(const every_case *self, const sweep_command *command,
    const blk_selection *selections, uint32_t count, every_end *end, bool *undo_is_good) {
    *end = (every_end){.is_inside = false};
    command_world world;
    const blk_piece text = {.text = self->text, .text_bytes = self->text_bytes};
    TEST_CHECK(command_world_open(&world, text, self->language, ROOM_LIMITS, 0));
    TEST_CHECK(blk_editor_select(world.editor, selections, count, NULL) == BLK_OK);
    // The cursors that the case has come back with some commands, as the ones of undo.
    command_world_see(&world, &end->before);
    static every_letters letters;
    letters_see(&world, &letters);
    const bool has_letters = letters_have(&letters, &end->before) && !has_mark_alone(&end->before);
    bool is_good = command_world_prepare(&world, command->kind) && is_fitting(&world);
    if (is_good) {
        command_world_see(&world, &end->before);
        if (undo_is_good != NULL) letters_see(&world, &letters);
        blk_anchor anchors[COMMAND_CURSORS];
        const uint32_t cursors = end->before.selections_count;
        for (uint32_t at = 0; at < cursors; at += 1) {
            TEST_CHECK(blk_anchor_add(world.document, end->before.selections[at].cursor,
                           BLK_SIDE_AFTER, &anchors[at]) == BLK_OK);
        }
        blk_editor_answer answer;
        end->done = command_world_do(&world, command, &answer, 0);
        end->is_edited = answer.is_edited != 0;
        is_good = is_fitting(&world);
        if (is_good) command_world_see(&world, &end->after);
        end->apart = is_good ? apart_of(&world, anchors, cursors, &end->after) : 0;
        const bool has_changed = is_good && !command_seen_is_text(&end->before, &end->after);
        // These two are of every command, without an exception.
        TEST_CHECK(!has_changed || end->is_edited);
        TEST_CHECK(
            !is_good || end->done == BLK_OK || command_seen_is_same(&end->before, &end->after));
        if (undo_is_good != NULL) {
            if (is_good && has_letters) letters_check(&world, &letters, end);
            *undo_is_good = !end->is_edited || undo_is_right(&world, end);
        }
    }
    command_world_close(&world);
    return is_good;
}

/// The same cursors in another order. The first one stays, as it is the main one.
static bool order_is_right(const every_case *self, const sweep_command *command,
    const every_end *end, test_random *random) {
    blk_selection mixed[CURSORS_MAX];
    (void)memcpy(mixed, self->selections, sizeof(mixed));
    for (uint32_t at = self->count - 1U; at > 1U; at -= 1) {
        const uint32_t other = 1U + (test_random_next(random) % at);
        const blk_selection one = mixed[at];
        mixed[at] = mixed[other];
        mixed[other] = one;
    }
    every_end again;
    if (!case_run(self, command, mixed, self->count, &again, NULL)) return false;
    other_seen = again.after;
    return again.done == end->done && command_seen_is_text(&again.after, &end->after) &&
           is_same_places(again.after, end->after);
}

/// Without the last cursor, if there is another one in all of its lines.
static bool line_is_right(
    const every_case *self, const sweep_command *command, const every_end *end) {
    const blk_selection last = self->selections[self->count - 1U];
    const blk_selection other = self->selections[self->count - 2U];
    const uint64_t to = first_of(last) + (last.anchor + last.cursor - (2U * first_of(last)));
    for (uint64_t at = first_of(other); at < to; at += 1) {
        if (self->text[at] == '\n') return true; // They are in two lines.
    }
    every_end again;
    if (!case_run(self, command, self->selections, self->count - 1U, &again, NULL)) return true;
    other_seen = again.after;
    return command_seen_is_text(&again.after, &end->after);
}

/// Each cursor of the end is of one that went alone, or of several that met.
static bool alone_is_right(
    const every_case *self, const sweep_command *command, const every_end *end) {
    for (uint32_t index = 0; index < self->count; index += 1) {
        every_end alone;
        if (!case_run(self, command, &self->selections[index], 1, &alone, NULL)) return true;
        bool is_there = false;
        for (uint32_t at = 0; at < end->after.selections_count && !is_there; at += 1) {
            const blk_selection now = end->after.selections[at];
            const blk_selection one = alone.after.selections[0];
            const uint64_t start = first_of(now);
            const uint64_t stop = now.anchor + now.cursor - start;
            is_there = start <= first_of(one) && one.anchor + one.cursor - first_of(one) <= stop;
        }
        other_seen = alone.after;
        if (!is_there) return false;
    }
    return true;
}

/// The app writes something with a tag, as a rename in several documents, and then comes the
/// command. Undo by the tag takes back only what the app wrote (#804). Which edit it is depends on
/// the case, so that what is made at random is the same for the other rules.
static bool step_is_right(const every_case *self, const sweep_command *command) {
    static const sweep_command letter = {
        .kind = BLK_DO_TYPE, .flags = BLK_HOW_KEYBOARD, .text = "a"};
    const uint32_t chance = self->text_bytes + (3U * self->count);
    const blk_piece text = {.text = self->text, .text_bytes = self->text_bytes};
    blk_editor_answer answer;
    command_world world;
    TEST_CHECK(command_world_open(&world, text, self->language, ROOM_LIMITS, 0));
    TEST_CHECK(blk_editor_select(world.editor, self->selections, self->count, NULL) == BLK_OK);
    world.has_transform = true; // To leave the first place writes, and it is not a letter (#813).
    bool is_good = command_world_prepare(&world, command->kind);
    if (chance % 2U == 0) (void)command_world_do(&world, &letter, &answer, 0);
    const blk_text *now = blk_document_text(world.document);
    const uint64_t place = chance % 3U == 0 ? 0 : blk_text_end(now).byte;
    const blk_edit edit = {
        .start = place, .end = place, .text = (const uint8_t *)"R", .text_bytes = 1};
    const blk_command rename = {.size = sizeof(rename), .edits = &edit, .count = 1, .tag = APP_TAG};
    TEST_CHECK(blk_document_edit(world.document, &rename, NULL) == BLK_OK);
    is_good = is_good && command_world_do(&world, command, &answer, 0) == BLK_OK;
    uint32_t tag = 0;
    const bool has_step = blk_document_undo_tag(world.document, 0, &tag) == BLK_OK;
    const bool is_right = !is_good || answer.is_edited == 0 || !has_step || tag != APP_TAG;
    if (!is_right && is_fitting(&world)) command_world_see(&world, &other_seen);
    command_world_close(&world);
    return is_right;
}

/// A text where every second letter has several code points, and cursors only between two letters:
/// for the rules of letters, which chance alone hardly ever gets to.
static void letters_make(every_case *self, test_random *random) {
    static const char *const letters[] = {"a", "b", "A", " ", "\t", "(", ".", "\xC3\x9F",
        "\xC4\xB0", "\n", "\n", "\n", "e\xCC\x81", "\xF0\x9F\x87\xA9\xF0\x9F\x87\xB4",
        "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7",
        "\xE0\xB8\x99\xE0\xB9\x89\xE0\xB8\xB3", "\xE1\x84\x92\xE1\x85\xA1\xE1\x86\xAB"};
    const uint32_t kinds = sizeof(letters) / sizeof(letters[0]);
    *self = (every_case){.language = test_random_next(random) % 2U};
    const uint32_t wanted = 1U + (test_random_next(random) % 3U);
    const uint32_t count = 1U + (test_random_next(random) % LETTERS_MAX);
    uint64_t places[LETTERS_MAX + 1U] = {0};
    for (uint32_t at = 0; at < count; at += 1) {
        const char *letter = letters[test_random_next(random) % kinds];
        const uint32_t bytes = (uint32_t)strlen(letter);
        (void)memcpy(&self->text[self->text_bytes], letter, bytes);
        self->text_bytes += bytes;
        places[at + 1U] = self->text_bytes;
    }
    uint32_t from = 0;
    while (self->count < wanted && from <= count) {
        const uint32_t first = from + (test_random_next(random) % (count - from + 1U));
        uint32_t last = first + (test_random_next(random) % 3U);
        if (last > count || test_random_next(random) % 2U == 0) last = first;
        self->selections[self->count] = (blk_selection){
            .anchor = places[first], .cursor = places[last]};
        self->count += 1;
        from = last + 1U;
    }
}

static bool is_asked_for(const char *name) {
    const char *asked = getenv("BLINKY_EVERY_COMMAND");
    return asked != NULL && strcmp(asked, name) == 0;
}

static void text_say(const uint8_t *text, uint64_t bytes) {
    (void)printf("\"");
    for (uint64_t at = 0; at < bytes; at += 1) {
        const bool is_plain = text[at] >= 0x20U && text[at] < 0x7FU;
        (void)printf(is_plain ? "%c" : "\\x%02X", text[at]);
    }
    (void)printf("\", cursors");
}

static void selections_say(const blk_selection *selections, uint32_t count) {
    for (uint32_t at = 0; at < count; at += 1) {
        (void)printf(" %u-%u", (uint32_t)selections[at].anchor, (uint32_t)selections[at].cursor);
    }
    (void)printf("\n");
}

static void case_say(const every_case *self, const every_end *end, const char *name) {
    (void)printf("%s, language %u\n  with  ", name, self->language);
    text_say(self->text, self->text_bytes);
    selections_say(self->selections, self->count);
    (void)printf("  after ");
    text_say(end->after.text, end->after.text_bytes);
    selections_say(end->after.selections, end->after.selections_count);
    (void)printf("  other ");
    text_say(other_seen.text, other_seen.text_bytes);
    selections_say(other_seen.selections, other_seen.selections_count);
}

static void name_make(char *name, const sweep_command *command, every_rule rule) {
    (void)snprintf(name, NAME_MAX, "%s: %s", command->name, rule_names[rule]);
}

/// The first case of each one is said, if no list has it, or all of the one that is asked for.
static void rule_broken(const every_case *self, const sweep_command *command, const every_end *end,
    every_rule rule, bool *is_broken) {
    char name[NAME_MAX];
    name_make(name, command, rule);
    if ((!is_broken[rule] && known_why(name) == NULL) || is_asked_for(name)) {
        case_say(self, end, name);
    }
    is_broken[rule] = true;
}

static void case_check(
    const every_case *self, const sweep_command *command, test_random *random, bool *is_broken) {
    every_end end;
    bool undo_is_good = true;
    if (!case_run(self, command, self->selections, self->count, &end, &undo_is_good)) return;
    // Edits may leave the same text, as a blank less here and one more there, and they move the
    // cursors as any others.
    const bool is_edited = end.is_edited;
    if (!undo_is_good) rule_broken(self, command, &end, RULE_UNDO, is_broken);
    if (!step_is_right(self, command)) rule_broken(self, command, &end, RULE_STEP, is_broken);
    if (end.is_inside) rule_broken(self, command, &end, RULE_INSIDE, is_broken);
    if (end.is_cut) rule_broken(self, command, &end, RULE_CUT, is_broken);
    if (end.done == BLK_OK) {
        if (is_edited && end.after.selections_count < end.apart) {
            rule_broken(
                self, command, &end, self->is_far ? RULE_CURSORS_FAR : RULE_CURSORS, is_broken);
        }
        if (self->count > 2 && !order_is_right(self, command, &end, random)) {
            rule_broken(self, command, &end, self->is_far ? RULE_ORDER_FAR : RULE_ORDER, is_broken);
        }
        if (self->count > 1 && is_edited && !line_is_right(self, command, &end)) {
            rule_broken(self, command, &end, RULE_LINES, is_broken);
        }
        if (self->count > 1 && !is_edited && !alone_is_right(self, command, &end)) {
            rule_broken(self, command, &end, self->is_far ? RULE_ALONE_FAR : RULE_ALONE, is_broken);
        }
    }
}

static void letters_rounds(
    const sweep_command *command, uint32_t rounds, uint64_t seed, bool *is_broken) {
    test_random random = {.state = seed};
    for (uint32_t round = 0; round < rounds; round += 1) {
        every_case one;
        letters_make(&one, &random);
        every_end end;
        bool is_undone = false;
        if (!case_run(&one, command, one.selections, one.count, &end, &is_undone)) continue;
        if (end.is_inside) rule_broken(&one, command, &end, RULE_INSIDE, is_broken);
        if (end.is_cut) rule_broken(&one, command, &end, RULE_CUT, is_broken);
    }
}

/// The smallest text for each name of the list that the others find a few times or never, so that
/// the list does not depend on how many there are. The order is a matter of chance: some turns.
#define FIRST_TURNS 16U
static const struct every_first {
    const char *name;
    const char *text;
    uint32_t language;
    bool is_far;
    uint32_t count;
    blk_selection selections[CURSORS_MAX];
} firsts[] = {
    // This one is right: the text of before is there in the middle of undo, with other cursors.
    {"type two words: undo and redo", "one", COMMAND_TYPESCRIPT, false, 1, {{0, 3}}},
    // And this one, where the brace moves its line, and chance hardly ever makes one.
    {"type a close brace: the step of the app", "{\n  a\n      ", COMMAND_TYPESCRIPT, false, 1,
        {{12, 12}}},
    {"type a close brace: a cursor goes away", "    ", COMMAND_RUBY, false, 2, {{2, 2}, {3, 3}}},
    {"type Enter: a cursor goes away", "\n  \n", COMMAND_RUBY, false, 2, {{1, 1}, {2, 2}}},
    {"type Enter: the order of the cursors", "\\\n  \n ", COMMAND_RUBY, false, 3,
        {{0, 0}, {2, 2}, {3, 3}}},
    {"DELETE_LEFT: the order of the cursors", "    ", COMMAND_RUBY, false, 3,
        {{0, 0}, {1, 1}, {3, 3}}},
    {"DELETE_RIGHT: a cursor goes away", "e\xCC\x81\n\n\n", COMMAND_TYPESCRIPT, false, 2,
        {{0, 0}, {1, 5}}},
    {"DELETE_RIGHT: the order of the cursors", "'e\xCC\x81", COMMAND_RUBY, false, 4,
        {{0, 0}, {1, 1}, {2, 2}, {4, 4}}},
    {"paste a line that was whole: the order of the cursors", "    ", COMMAND_TYPESCRIPT, false, 3,
        {{0, 0}, {1, 3}, {4, 4}}},
    {"paste a line that was whole: the order of far cursors", "if (a) {\n  b();\n}\n\n  \n\n41",
        COMMAND_RUBY, true, 3, {{1, 1}, {20, 17}, {25, 25}}},
    {"CUT: the order of the cursors", "\n\n\n\n\n\n\n  \n", COMMAND_TYPESCRIPT, false, 5,
        {{0, 0}, {3, 3}, {4, 4}, {8, 8}, {10, 10}}},
    {"TAB: a cursor goes away", " ", COMMAND_TYPESCRIPT, false, 2, {{0, 0}, {1, 1}}},
    {"TAB: the order of the cursors", "\n  \n", COMMAND_RUBY, false, 3, {{0, 0}, {1, 2}, {3, 4}}},
    {"OUTDENT: a cursor goes away", "     ", COMMAND_RUBY, false, 3, {{2, 2}, {4, 4}, {5, 5}}},
    {"INDENT: a cursor goes away", " ", COMMAND_RUBY, false, 2, {{0, 0}, {1, 1}}},
    {"COMPOSE: a cursor goes away", "/*", COMMAND_TYPESCRIPT, false, 2, {{0, 0}, {1, 2}}},
    {"WORD_DELETE_RIGHT: a cursor goes away", "/*\n", COMMAND_TYPESCRIPT, false, 2,
        {{0, 0}, {1, 3}}},
    {"WORD_DELETE_RIGHT by parts: a cursor goes away", "    \\", COMMAND_TYPESCRIPT, false, 2,
        {{0, 0}, {3, 5}}},
    {"WORD_DELETE_RIGHT with its spaces: a cursor goes away", "*/$1", COMMAND_RUBY, false, 2,
        {{1, 1}, {2, 4}}},
    {"DUPLICATE: the order of the cursors", "\n  \n}\\$1", COMMAND_TYPESCRIPT, false, 3,
        {{0, 1}, {4, 2}, {7, 7}}},
    {"SORT_LINES: a cursor goes away", " \n\tx\n\n", COMMAND_RUBY, false, 2, {{3, 0}, {4, 6}}},
    {"SORT_LINES down: a cursor goes away", "\n  \n\"", COMMAND_RUBY, false, 2, {{2, 0}, {5, 3}}},
    {"CASE snake: two cursors in a line", "'fooBar_baz", COMMAND_RUBY, false, 2, {{0, 0}, {4, 4}}},
    {"LINE_COMMENT: a cursor goes away", "// b\nword''", COMMAND_TYPESCRIPT, false, 3,
        {{0, 1}, {3, 5}, {6, 6}}},
    {"LINE_COMMENT: the order of the cursors", "*/\n  \no", COMMAND_RUBY, false, 3,
        {{1, 1}, {3, 4}, {5, 7}}},
    {"BLOCK_COMMENT: a cursor goes away", "\n\n\n/**/", COMMAND_TYPESCRIPT, false, 2,
        {{5, 1}, {7, 7}}},
    {"BLOCK_COMMENT: the order of the cursors", "*/*/", COMMAND_TYPESCRIPT, false, 3,
        {{0, 0}, {1, 1}, {2, 4}}},
    {"CURSOR_UNDO: a far cursor that is alone", "\n\n\n", COMMAND_RUBY, true, 2, {{1, 1}, {3, 3}}},
    {"INDENTATION_TO_SPACES: a cursor goes away", "\t$1'", COMMAND_RUBY, false, 2,
        {{3, 1}, {4, 4}}},
    {"INDENTATION_TO_TABS: a cursor goes away", "    $1", COMMAND_RUBY, false, 3,
        {{0, 0}, {2, 4}, {6, 6}}},
    {"REINDENT: undo and redo", " \n  \n", COMMAND_RUBY, false, 2, {{3, 2}, {4, 5}}},
    {"ADD_NEXT_MATCH: the order of the cursors", "foo\nfoo\n\n\n\n", COMMAND_TYPESCRIPT, false, 3,
        {{4, 3}, {8, 9}, {11, 10}}},
    {"ADD_NEXT_MATCH: a cursor that is alone", "\n\n\n", COMMAND_RUBY, false, 2, {{0, 0}, {1, 3}}},
    {"ADD_NEXT_MATCH: a far cursor that is alone", ")\t\nx \t\n\n\n\n", COMMAND_TYPESCRIPT, true, 2,
        {{1, 1}, {9, 7}}},
    {"ADD_PREVIOUS_MATCH: the order of far cursors", "\\\n  \n\n\tx\n[a]/*\n  \nword}",
        COMMAND_TYPESCRIPT, true, 3, {{4, 5}, {10, 13}, {21, 23}}},
    {"DROP: two cursors in a line", "$1\"", COMMAND_TYPESCRIPT, false, 2, {{0, 0}, {1, 2}}},
    {"VALUE_PREVIOUS: a far cursor goes away", "$1\n\n\n", COMMAND_RUBY, true, 2, {{1, 1}, {5, 5}}},
    {"VALUE_NEXT: a far cursor goes away", "41\n\n\n", COMMAND_RUBY, true, 2, {{0, 0}, {4, 4}}},
    {"BRACKET_REMOVE: the order of the cursors", "\"a b\"[a][a]\n  \n", COMMAND_RUBY, false, 4,
        {{4, 4}, {8, 8}, {9, 9}, {15, 15}}},
    {"LINE_BREAK: a cursor goes away", "    ", COMMAND_RUBY, false, 2, {{1, 1}, {3, 4}}},
    {"LINE_BREAK: the order of the cursors", "\n  \n    ", COMMAND_RUBY, false, 3,
        {{1, 1}, {3, 4}, {6, 7}}},
};

static void firsts_check(const sweep_command *command, test_random *random, bool *is_broken) {
    const size_t bytes = strlen(command->name);
    for (size_t at = 0; at < sizeof(firsts) / sizeof(firsts[0]); at += 1) {
        const struct every_first *first = &firsts[at];
        const bool is_of = strncmp(first->name, command->name, bytes) == 0 &&
                           first->name[bytes] == ':';
        if (!is_of) continue;
        every_case one = {.text_bytes = (uint32_t)strlen(first->text),
            .language = first->language,
            .count = first->count,
            .is_far = first->is_far};
        (void)memcpy(one.text, first->text, one.text_bytes);
        (void)memcpy(one.selections, first->selections, sizeof(one.selections));
        for (uint32_t turn = 0; turn < FIRST_TURNS; turn += 1) {
            case_check(&one, command, random, is_broken);
        }
    }
}

typedef struct every_asked {
    uint32_t part;
    uint32_t parts;
    uint32_t rounds;
    uint64_t seed; // Zero is the usual one, with which every case of the list is found.
} every_asked;

/// The commands whose number is one more than a multiple of `parts` are of the first part.
static uint32_t commands_check(const every_asked *asked) {
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < sweep_commands_count; index += 1) {
        const sweep_command *command = &sweep_commands[index];
        if (command->keys != NULL) continue;
        bool is_broken[RULES] = {false};
        const bool is_mine = index % asked->parts == asked->part;
        test_random random = {.state = (1U + index) ^ (asked->seed * SEED_STEP)};
        if (is_mine) firsts_check(command, &random, is_broken);
        for (uint32_t round = 0; is_mine && round < asked->rounds; round += 1) {
            every_case one;
            case_make(&one, &random);
            case_check(&one, command, &random, is_broken);
        }
        if (is_mine) letters_rounds(command, asked->rounds, ~random.state, is_broken);
        for (uint32_t rule = 0; rule < RULES; rule += 1) {
            char name[NAME_MAX];
            name_make(name, command, (every_rule)rule);
            // What is of another part is seen there, and what another seed does not find is still
            // so.
            const bool is_checked = is_mine && (asked->seed == 0 || is_broken[rule]);
            const bool is_right = is_checked ? known_check(name, is_broken[rule]) : true;
            if (!is_checked) (void)known_is(name);
            wrong += is_right ? 0U : 1U;
        }
    }
    return wrong + known_unseen();
}

/// `every_command_test LIST PART PARTS [ROUNDS SEED]`. The night gives another seed each day.
int main(int count, char **arguments) {
    test_seen_start();
    TEST_CHECK(count == 4 || count == 6);
    known_read(arguments[1]);
    const every_asked asked = {.part = (uint32_t)strtoul(arguments[2], NULL, 10),
        .parts = (uint32_t)strtoul(arguments[3], NULL, 10),
        .rounds = count == 6 ? (uint32_t)strtoul(arguments[4], NULL, 10) : ROUNDS,
        .seed = count == 6 ? strtoull(arguments[5], NULL, 10) : 0};
    TEST_CHECK(asked.part < asked.parts);
    TEST_CHECK(asked.rounds > 0);
    command_languages_open();
    const uint32_t wrong = commands_check(&asked);
    command_languages_close();
    (void)printf("%u are not as `%s` says\n", wrong, arguments[1]);
    return wrong == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
