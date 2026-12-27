#include "features/completion_slow.h"

#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "features/completion.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_session.h"
#include "features/completion_world.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 700U
#define TYPING_MAX 300U // Nothing is typed after so many bytes.
#define STEPS_MAX 60U   // Fewer than the groups of undo that there are.
#define ITEMS_MAX 256U
#define TAB_SIZE 4U
#define TEXTS_MAX (STEPS_MAX * 3U)

// Columns are bytes of the line, and what is after the end of the range is counted from the end of
// the line, because nothing changes there.
typedef struct slow_item {
    uint32_t request;
    uint32_t start;
    // The same, and where the cursor was, in units: undo may change the letters before them.
    uint32_t start_units;
    uint32_t place_units;
    uint32_t after_insert;
    uint32_t after_replace;
    const char *label;
    const char *insert;
    bool has_edits; // They came late.
} slow_item;

typedef struct slow_text {
    char text[TEXT_MAX];
    uint32_t size;
    uint32_t cursor;
} slow_text;

typedef struct slow {
    completion_world world;
    const uint8_t *bytes;
    uint32_t bytes_count;
    uint32_t at;
    slow_text now;
    slow_text before; // Before what was accepted.
    slow_text asked;  // When the proposals were asked.
    uint32_t request;
    slow_text past[TEXTS_MAX];
    uint32_t past_count;
    slow_item items[ITEMS_MAX]; // By their number, that goes around.
    uint32_t next_id;
    uint32_t late_id;    // The last one that was accepted without its other edits.
    uint32_t last_id;    // The last one that was accepted.
    slow_text late_from; // What the other edits that come late are of.
    bool is_late_known;
    uint32_t late_same;  // As far as here, it was always the same text since then.
    uint32_t late_sure;  // As far as here, nothing was written, not even the same letters.
    bool is_late_undone; // Maybe: the edits of what was taken back do not go in.
    bool is_other_mode;
    bool is_known;       // What the last accepted one writes.
    bool is_after_known; // What there is after where the proposals were asked.
} slow;

static slow world;

static uint32_t byte_next(slow *self, uint32_t most) {
    const uint32_t byte = self->at < self->bytes_count ? self->bytes[self->at] : 0;
    self->at += 1;
    return byte % most;
}

static bool is_letter_start(const slow_text *text, uint32_t at) {
    return at >= text->size || ((uint8_t)text->text[at] & 0xC0U) != 0x80U;
}

static uint32_t left_of(const slow_text *text, uint32_t at) {
    if (at == 0) return 0;
    uint32_t place = at - 1U;
    while (!is_letter_start(text, place)) place -= 1U;
    return place;
}

static uint32_t right_of(const slow_text *text, uint32_t at) {
    if (at == text->size) return at;
    uint32_t place = at + 1U;
    while (!is_letter_start(text, place)) place += 1U;
    return place;
}

static uint32_t line_start(const slow_text *text) {
    uint32_t start = text->cursor;
    while (start > 0 && text->text[start - 1U] != '\n') start -= 1U;
    return start;
}

static uint32_t line_end(const slow_text *text) {
    uint32_t end = text->cursor;
    while (end < text->size && text->text[end] != '\n') end += 1U;
    return end;
}

static uint32_t units_of(const char *text, uint32_t size) {
    uint32_t units = 0;
    for (uint32_t at = 0; at < size; at += 1) {
        const uint8_t byte = (uint8_t)text[at];
        if ((byte & 0xC0U) != 0x80U) units += byte >= 0xF0U ? 2U : 1U;
    }
    return units;
}

// Where the letter of a unit starts, or the end of the line.
static uint32_t byte_of(const char *line, uint32_t units) {
    uint32_t at = 0;
    for (uint32_t before = 0; before < units && line[at] != '\0' && line[at] != '\n';) {
        const uint32_t start = at;
        at += 1;
        while (((uint8_t)line[at] & 0xC0U) == 0x80U) at += 1;
        before += units_of(&line[start], at - start);
        if (before > units) return start;
    }
    return at;
}

static void put(slow_text *text, uint32_t start, uint32_t end, const char *with) {
    const uint32_t size = (uint32_t)strlen(with);
    TEST_CHECK(start <= end && end <= text->size);
    TEST_CHECK(text->size < TEXT_MAX);
    TEST_CHECK(text->size + size < TEXT_MAX);
    memmove(&text->text[start + size], &text->text[end], text->size - end);
    memcpy(&text->text[start], with, size);
    text->size = text->size - (end - start) + size;
    text->text[text->size] = '\0';
    text->cursor = start + size;
}

// The text and the cursor of the core.
static slow_text text_read(const slow *self) {
    slow_text now = {.size = 0};
    const bk_reader reader = bk_document_reader(self->world.document);
    now.size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(now.size < TEXT_MAX);
    (void)bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)now.text, now.size);
    TEST_CHECK(self->world.editor.cursors.count == 1);
    const bk_spot spot = self->world.editor.cursors.cursors[0].place;
    now.cursor = bk_reader_line(&reader, spot.line).start + spot.column;
    return now;
}

static bool is_same(const slow_text *one, const slow_text *other) {
    return one->size == other->size && memcmp(one->text, other->text, one->size) == 0;
}

static void text_keep(slow *self) {
    TEST_CHECK(self->past_count < TEXTS_MAX);
    self->past[self->past_count] = self->now;
    self->past_count += 1;
}

static void text_check(slow *self) {
    const slow_text now = text_read(self);
    TEST_CHECK(is_same(&now, &self->now));
    TEST_CHECK(now.cursor == self->now.cursor);
    text_keep(self);
    // The ranges of the proposals are of the text where they were asked.
    if (self->request == self->world.completion.request.number) return;
    self->request = self->world.completion.request.number;
    self->asked = now;
    self->is_after_known = true;
}

static const slow_item *item_seen(const slow *self, uint32_t at) {
    const bk_completion *completion = &self->world.completion;
    const uint32_t index = bk_completion_model_item(&completion->model, at);
    return &self->items[completion->list.items[index].id % ITEMS_MAX];
}

static char lower_of(char letter) {
    return letter >= 'A' && letter <= 'Z' ? (char)(letter + ('a' - 'A')) : letter;
}

// The ones that are seen have the letters that are written, in order, and none is missing that
// starts by them.
static void list_check(const slow *self) {
    const bk_completion *completion = &self->world.completion;
    TEST_CHECK(
        (completion->seen >= BK_COMPLETION_OPEN) <= (completion->mode != BK_COMPLETION_IDLE));
    if (completion->seen < BK_COMPLETION_OPEN) return;
    TEST_CHECK(completion->model.shown_count > 0);
    TEST_CHECK(completion->selected < completion->model.shown_count);
    if (completion->seen != BK_COMPLETION_OPEN || completion->request.is_waiting) return;
    const uint32_t column = self->now.cursor - line_start(&self->now);
    const char *line = &self->now.text[line_start(&self->now)];
    // In the middle of another word it stays as it was.
    if (completion->model.column != units_of(line, column)) return;
    for (uint32_t at = 0; at < completion->model.shown_count; at += 1) {
        const slow_item *item = item_seen(self, at);
        const char *label = item->label;
        uint32_t first = byte_of(line, item->start_units);
        const uint32_t place = byte_of(line, item->place_units);
        // Blanks at the start, that were there when it was asked, do not count.
        while (first < place && line[first] == ' ') first += 1;
        for (uint32_t letter = first; letter < column; letter += 1) {
            while (*label != '\0' && lower_of(*label) != lower_of(line[letter])) label += 1;
            TEST_CHECK(*label != '\0');
            label += 1;
        }
    }
}

// Nothing is known of the end of the ranges once there are other letters after where they were
// asked.
static void items_forget(slow *self) {
    for (uint32_t at = 0; at < ITEMS_MAX; at += 1) self->items[at].request = UINT32_MAX;
    self->is_after_known = false;
}

static bool is_after_asked(const slow *self) {
    const uint32_t left = line_end(&self->now) - self->now.cursor;
    return left < line_end(&self->asked) - self->asked.cursor;
}

static void type(slow *self) {
    static const char *const letters[] = {
        "f", "o", "b", "a", "r", ".", "-", "\u00E9", "\U0001F600"};
    const char *letter = letters[byte_next(self, sizeof(letters) / sizeof(letters[0]))];
    if (self->now.size > TYPING_MAX) return;
    if (is_after_asked(self)) items_forget(self);
    const bk_name name = completion_world_name(letter);
    TEST_CHECK(!bk_completion_will_type(&self->world.completion, name, (bk_name){.text = NULL}));
    completion_world_do(&self->world,
        (bk_do){
            .kind = BK_DO_TYPE, .text = name.text, .text_bytes = name.size, .is_keyboard = true},
        BK_COMPLETION_EVENT_TYPED);
    put(&self->now, self->now.cursor, self->now.cursor, letter);
}

// Where Backspace deletes from: a letter, or in the blanks at the start of a line, all the ones
// after the last place where a Tab goes (`useTabStops`).
static uint32_t delete_start(const slow_text *text) {
    const uint32_t line = line_start(text);
    uint32_t at = line;
    while (at < text->cursor && text->text[at] == ' ') at += 1;
    if (at < text->cursor || at == line) return left_of(text, text->cursor);
    return line + ((at - line - 1U) / TAB_SIZE * TAB_SIZE);
}

static void delete_left(slow *self) {
    if (is_after_asked(self)) items_forget(self);
    completion_world_do(
        &self->world, (bk_do){.kind = BK_DO_DELETE_LEFT}, BK_COMPLETION_EVENT_DELETED_LEFT);
    put(&self->now, delete_start(&self->now), self->now.cursor, "");
}

static void move(slow *self) {
    const bool is_left = byte_next(self, 2) == 0;
    completion_world_do(&self->world, (bk_do){.kind = is_left ? BK_DO_LEFT : BK_DO_RIGHT},
        BK_COMPLETION_EVENT_MOVED);
    self->now.cursor = is_left ? left_of(&self->now, self->now.cursor)
                               : right_of(&self->now, self->now.cursor);
}

static void propose(slow *self, uint32_t source) {
    static const char *const labels[] = {"foo", "fooBar", "bar", "Foo.bar", "oof", "a", "foo-bar"};
    static const char *const inserts[] = {
        "foo", "", "one\ntwo", "\u00E9\U0001F600", "a$1}", "a text that is too long to go in"};
    const slow_text *now = &self->asked;
    const uint32_t line = line_start(now);
    uint32_t start = now->cursor;
    for (uint32_t left = byte_next(self, 5); left > 0 && start > line; left -= 1) {
        start = left_of(now, start);
    }
    uint32_t end = now->cursor;
    for (uint32_t left = byte_next(self, 3); left > 0 && end < line_end(now); left -= 1) {
        end = right_of(now, end);
    }
    uint32_t replace = end;
    if (byte_next(self, 2) == 1 && replace < line_end(now)) replace = right_of(now, replace);
    slow_item *item = &self->items[self->next_id % ITEMS_MAX];
    *item = (slow_item){.request = self->is_after_known ? self->request : UINT32_MAX,
        .start = start - line,
        .start_units = units_of(&now->text[line], start - line),
        .place_units = units_of(&now->text[line], now->cursor - line),
        .after_insert = line_end(now) - end,
        .after_replace = line_end(now) - replace,
        .label = labels[byte_next(self, sizeof(labels) / sizeof(labels[0]))],
        .insert = inserts[byte_next(self, sizeof(inserts) / sizeof(inserts[0]))]};
    const uint32_t row = self->world.completion.request.spot.line.at;
    const uint32_t from = units_of(&now->text[line], start - line);
    const bk_completion_range insert = {
        .line = row, .start = from, .line_end = row, .end = units_of(&now->text[line], end - line)};
    bk_completion_range whole = insert;
    whole.end = units_of(&now->text[line], replace - line);
    const bk_completion_proposal proposal = {.label = completion_world_name(item->label),
        .insert = completion_world_name(item->insert),
        .id = self->next_id,
        .is_keeping_blanks = true,
        .has_range = true,
        .range_insert = insert,
        .range_replace = whole};
    self->next_id += 1;
    const uint32_t missing = bk_completion_add_some(
        &self->world.completion, source, byte_next(self, 4) == 0, &proposal, 1);
    TEST_CHECK(missing <= 1);
}

static void answer(slow *self) {
    bk_completion *completion = &self->world.completion;
    const bk_completion_request *request = &completion->request;
    if (!request->is_waiting) return;
    // Now and then it is an answer to what nobody waits for.
    if (byte_next(self, 8) == 0) {
        TEST_CHECK(!bk_completion_open(completion, request->number - 1U));
        return;
    }
    const uint64_t sources = request->sources;
    TEST_CHECK(bk_completion_open(completion, request->number));
    for (uint32_t source = 0; source < 2; source += 1) {
        if ((sources >> source & 1U) == 0) continue;
        for (uint32_t left = byte_next(self, 4); left > 0; left -= 1) propose(self, source);
    }
    bk_completion_show(completion, NULL, 0);
}

// The other edits that come late
// --------------------------------------------------------------------

static uint32_t common_of(const slow_text *one, const slow_text *other) {
    uint32_t same = 0;
    while (same < one->size && same < other->size && one->text[same] == other->text[same]) {
        same += 1;
    }
    return same;
}

static uint32_t least(uint32_t one, uint32_t other) {
    return one < other ? one : other;
}

// After each step. What a cursor writes starts in its line, or takes out the end of the one before.
static void late_watch(slow *self, const slow_text *was, uint64_t version) {
    const uint32_t line = least(line_start(was), line_start(&self->now));
    self->late_same = least(self->late_same, common_of(&self->late_from, &self->now));
    if (self->world.document->version == version) return;
    self->late_sure = least(self->late_sure, line == 0 ? 0 : line - 1U);
}

// `text` is what there was before the one that is accepted now.
static void late_start(slow *self, const slow_text *text, bool is_known) {
    self->late_from = *text;
    self->is_late_known = is_known;
    self->late_same = text->size;
    self->late_sure = text->size;
    self->is_late_undone = false;
}

static uint32_t row_of(const slow_text *text, uint32_t at) {
    uint32_t row = 0;
    for (uint32_t before = 0; before < at; before += 1) row += text->text[before] == '\n';
    return row;
}

static uint32_t units_at(slow_text text, uint32_t at) {
    text.cursor = at;
    const uint32_t line = line_start(&text);
    return units_of(&text.text[line], at - line);
}

// What accepting does to the text that there was.
static void put_item(slow *self, const slow_item *item, bool is_replacing) {
    const uint32_t line = line_start(&self->now);
    uint32_t start = line + item->start;
    uint32_t end = line_end(&self->now) - (is_replacing ? item->after_replace : item->after_insert);
    // The cursor may have gone out of the range, and the text goes where it is.
    if (start > self->now.cursor) start = self->now.cursor;
    if (end < self->now.cursor) end = self->now.cursor;
    put(&self->now, start, end, item->insert);
}

static void accept(slow *self, uint32_t at, bool is_instead) {
    bk_completion *completion = &self->world.completion;
    const slow_item *item = item_seen(self, at);
    const slow_text was = self->now;
    if (!is_instead) self->is_other_mode = byte_next(self, 2) == 1;
    bk_snippet_values values = {.random = {1, 2}};
    const bk_completion_accept how = {.at = at,
        .is_other_mode = self->is_other_mode,
        .has_others = true,
        .is_instead = is_instead,
        .is_late = byte_next(self, 2) == 1,
        .values = &values};
    const bool is_replacing = completion->settings.is_replacing != self->is_other_mode;
    const bk_completion_accepted accepted = bk_completion_accept_one(completion, &how);
    completion_world_tokens(&self->world);
    if (strlen(item->insert) > completion->insert_bytes_max) {
        TEST_CHECK(accepted.done.result == BK_LIMIT_REACHED);
        return;
    }
    uint32_t content = 0;
    if (is_instead && !bk_document_group_content(self->world.document, &content) &&
        accepted.done.result == BK_NOTHING_TO_DO) {
        // There is nothing to undo, so Monaco does nothing either.
        self->now = text_read(self);
        return;
    }
    TEST_CHECK(accepted.done.result == BK_OK);
    if (how.is_late) self->late_id = accepted.id;
    self->last_id = accepted.id;
    if (is_instead) {
        self->now = self->before;
    } else {
        self->before = self->now;
    }
    // Its end is as far from the cursor as it was, and there may be other letters now. The sessions
    // of Monaco have what is written then.
    if (!is_instead) self->is_known = item->request == self->request;
    if (is_instead && item->request != self->request) self->is_known = false;
    if (how.is_late)
        late_start(self, is_instead ? &self->before : &was, !is_instead || self->is_known);
    if (self->is_known) {
        put_item(self, item, is_replacing);
    } else {
        self->now = text_read(self);
    }
}

static void accept_step(slow *self) {
    const bk_completion *completion = &self->world.completion;
    if (completion->selected == BK_INDEX_NONE) return;
    accept(self, completion->selected, false);
}

// The next one that has no other edits. If all of them have some, the same one again.
static uint32_t other_find(const slow *self, uint32_t was, bool is_next) {
    const uint32_t count = self->world.completion.model.shown_count;
    for (uint32_t far = 1; far < count; far += 1) {
        const uint32_t at = (was + (is_next ? far : count - far)) % count;
        if (!item_seen(self, at)->has_edits) return at;
    }
    return was;
}

static void other_step(slow *self) {
    bk_completion *completion = &self->world.completion;
    const bk_completion_others *others = &completion->others;
    const uint32_t was = others->is_on ? others->at : 0;
    const bool is_next = byte_next(self, 2) == 0;
    // Undo and redo leave the same text, and still somebody else touched it.
    const uint32_t content = completion->editor->document->content;
    const bool is_mine = content == others->after || content == others->content;
    const uint32_t which = bk_completion_other(completion, is_next);
    TEST_CHECK((which == BK_INDEX_NONE) == !(others->is_on && is_mine));
    if (which == BK_INDEX_NONE) return;
    TEST_CHECK(which == other_find(self, was, is_next));
    accept(self, which, true);
}

// Undo goes to a text that there was. How many letters it takes is of another test.
static void undo_step(slow *self, bk_do_kind kind) {
    self->late_sure = 0; // It may write anywhere.
    self->is_late_undone = true;
    completion_world_do(&self->world, (bk_do){.kind = kind}, BK_COMPLETION_EVENT_OTHER);
    self->now = text_read(self);
    bool is_known = false;
    for (uint32_t at = 0; at < self->past_count && !is_known; at += 1) {
        is_known = is_same(&self->past[at], &self->now);
    }
    TEST_CHECK(is_known);
    items_forget(self);
}

// Any range of the text that they are of. They go in if nothing was written before its end, and
// what they take out is what there was.
static void late_step(slow *self) {
    const slow_text *from = &self->late_from;
    const bool is_on = self->world.completion.late.is_on;
    uint32_t start = 0;
    uint32_t end = 0;
    if (is_on && self->is_late_known) {
        start = byte_next(self, 256) % (from->size + 1U);
        while (!is_letter_start(from, start)) start -= 1;
        end = start;
        for (uint32_t left = byte_next(self, 5); left > 0; left -= 1) end = right_of(from, end);
    }
    const bk_completion_edit edit = {.range = {.line = row_of(from, start),
                                         .start = units_at(*from, start),
                                         .line_end = row_of(from, end),
                                         .end = units_at(*from, end)},
        .text = completion_world_name("i-")};
    const bk_done done = bk_completion_late_edits(&self->world.completion, &edit, 1);
    completion_world_tokens(&self->world);
    TEST_CHECK(done.result == BK_OK || done.result == BK_NOTHING_TO_DO);
    if (!is_on) TEST_CHECK(done.result == BK_NOTHING_TO_DO);
    if (is_on && end <= self->late_sure && !self->is_late_undone) {
        TEST_CHECK(done.result == BK_OK);
    }
    if (is_on && end > self->late_same) TEST_CHECK(done.result == BK_NOTHING_TO_DO);
    if (!is_on) return;
    self->items[self->late_id % ITEMS_MAX].has_edits = true;
    if (done.result != BK_OK) return;
    // Those of one from before are a group of undo of their own. Putting another instead of the
    // last one undoes one group, as in Monaco, so it is these and not what the last one wrote.
    if (self->late_id != self->last_id) self->is_known = false;
    // A cursor at the start may stay there or not: it is of the edits.
    put(&self->now, start, end, "i-");
    self->now.cursor = text_read(self).cursor;
}

static void step(slow *self) {
    bk_completion *completion = &self->world.completion;
    switch (byte_next(self, 20)) {
    case 0:
        bk_completion_ask(completion);
        break;
    case 1:
        bk_completion_cancel(completion);
        break;
    case 2:
        undo_step(self, BK_DO_UNDO);
        break;
    case 3:
        undo_step(self, BK_DO_REDO);
        break;
    case 4:
        late_step(self);
        break;
    case 5:
        other_step(self);
        break;
    case 6:
        bk_completion_select(completion, BK_COMPLETION_GO_NEXT);
        break;
    case 7:
        bk_completion_select(completion, BK_COMPLETION_GO_PREVIOUS);
        break;
    case 8:
        move(self);
        break;
    case 9:
        delete_left(self);
        break;
    case 10:
    case 11:
        (void)completion_world_tick(&self->world);
        break;
    case 12:
    case 13:
    case 14:
        answer(self);
        break;
    case 15:
        accept_step(self);
        break;
    default:
        type(self);
        break;
    }
}

void completion_slow_run(const uint8_t *bytes, uint32_t bytes_count) {
    slow *self = &world;
    static const char text[] = "foo.bar oof\n\nfo \u00E9\U0001F600o";
    static const char *const letters[] = {".", "a"};
    bk_completion_limits limits = completion_world_limits;
    limits.insert_bytes_max = 16;
    limits.items_max = 4;
    self->bytes = bytes;
    self->bytes_count = bytes_count;
    self->at = 0;
    self->past_count = 0;
    self->next_id = 0;
    self->late_id = 0;
    self->is_late_known = false;
    self->request = 0;
    self->now = (slow_text){.size = sizeof(text) - 1U};
    memcpy(self->now.text, text, sizeof(text));
    completion_world_open(&self->world, text, &limits);
    completion_world_sources(&self->world, 2, letters);
    bk_completion *completion = &self->world.completion;
    // Without the letters that may change places, a proposal has all of what is written in order.
    completion->settings.is_graceful = false;
    completion->settings.is_replacing = byte_next(self, 2) == 1;
    completion->settings.is_reopening = byte_next(self, 2) == 1;
    if (byte_next(self, 2) == 1) {
        completion_world_select(&self->world, 2, 0);
        self->now.cursor = text_read(self).cursor;
    }
    text_keep(self);
    for (uint32_t steps = 0; steps < STEPS_MAX && self->at < bytes_count; steps += 1) {
        const slow_text was = self->now;
        const uint64_t version = self->world.document->version;
        step(self);
        text_check(self);
        late_watch(self, &was, version);
        list_check(self);
    }
    for (uint32_t steps = 0; steps < STEPS_MAX * 2U; steps += 1) undo_step(self, BK_DO_UNDO);
    TEST_CHECK(is_same(&self->now, &self->past[0]));
    completion_world_close(&self->world);
}
