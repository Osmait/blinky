#include "language/given_model.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/tokens.h"
#include "language/given_tokens.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/followers.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 8192U
#define GIVEN_MAX 700U
#define ANSWER_MAX 900U
#define EDITS_MAX 4U
#define MISSED_MAX 600U
#define LINE_TOKENS_MAX 24U
#define PAINT_NONE 0U
#define PAINT_VALUES (1U << 20U)

// Which token each byte is of. Every token has its own number: its value, and `PAINT_VALUES` for
// each piece that was made before it, because an answer in the middle of a token leaves two.
typedef struct painting {
    uint32_t bytes;
    uint32_t of[TEXT_MAX];
} painting;

typedef struct missed_edit {
    uint32_t start;
    uint32_t end_old;
    uint32_t end_new;
    bool has_break;
    bool is_word;
} missed_edit;

typedef struct model {
    bk_document *document;
    bk_given given;
    painting shown;
    painting late;
    uint32_t tokens; // The last value given.
    uint32_t pieces;
    // The text that somebody was asked about, and what came later.
    uint64_t asked_version;
    uint32_t asked_bytes;
    uint32_t missed_count;
    missed_edit missed[MISSED_MAX];
} model;

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_given[64U * 1024U];
static model the_model;
static bk_given_token the_answer[ANSWER_MAX];

static uint32_t source_take(source *from, uint32_t limit) {
    const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
    from->at += 1;
    return byte % limit;
}

static uint32_t source_place(source *from, uint32_t first, uint32_t last) {
    TEST_CHECK(first <= last);
    const uint32_t wide = (source_take(from, 256) << 8U) | source_take(from, 256);
    return first + (wide % (last - first + 1U));
}

// Painting ---------------------------------------------------------------------------------------

static void painting_edit(painting *paint, const missed_edit *edit, bool keeps_lines) {
    const uint32_t added = edit->end_new - edit->start;
    const uint32_t rest = paint->bytes - edit->end_old;
    TEST_CHECK(edit->end_new + rest <= TEXT_MAX);
    const uint32_t left = edit->start > 0 ? paint->of[edit->start - 1U] : PAINT_NONE;
    const uint32_t right = rest > 0 ? paint->of[edit->end_old] : PAINT_NONE;
    memmove(&paint->of[edit->end_new], &paint->of[edit->end_old], rest * sizeof(uint32_t));
    paint->bytes = edit->end_new + rest;
    const bool is_inside = left != PAINT_NONE && left == right;
    uint32_t written = PAINT_NONE;
    if (is_inside) {
        written = left;
    } else if (edit->is_word) {
        written = left != PAINT_NONE ? left : right;
    }
    const bool is_cut = is_inside && added > 0 && edit->has_break && !keeps_lines;
    if (is_cut) written = PAINT_NONE;
    for (uint32_t at = edit->start; at < edit->end_new; at += 1) paint->of[at] = written;
    if (!is_cut) return;
    for (uint32_t at = edit->end_new; at < paint->bytes && paint->of[at] == left; at += 1) {
        paint->of[at] = PAINT_NONE;
    }
}

static void model_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const model *self = context;
    (void)moves_all;
    TEST_CHECK(bk_reader_end(reader).of[BK_SUM_BYTES] == self->shown.bytes);
    TEST_CHECK(change->end_old.of[BK_SUM_BYTES] <= self->shown.bytes);
}

static void model_follow(void *context, const bk_reader *reader, const bk_change *change) {
    model *self = context;
    missed_edit edit = {.start = change->start.of[BK_SUM_BYTES],
        .end_old = change->end_old.of[BK_SUM_BYTES],
        .end_new = change->end_new.of[BK_SUM_BYTES]};
    uint8_t text[TEXT_MAX];
    const uint32_t added = edit.end_new - edit.start;
    TEST_CHECK(bk_reader_copy(reader, (bk_byte){edit.start}, text, added) == added);
    for (uint32_t at = 0; at < added; at += 1) {
        if (text[at] == '\n') edit.has_break = true;
    }
    if (added == 1) {
        const uint8_t small = text[0] | 32U;
        edit.is_word = (small >= 'a' && small <= 'z') || (text[0] >= '0' && text[0] <= '9');
    }
    painting_edit(&self->shown, &edit, self->given.keeps_lines);
    TEST_CHECK(self->missed_count < MISSED_MAX);
    self->missed[self->missed_count] = edit;
    self->missed_count += 1;
}

static uint32_t value_of(uint32_t number) {
    TEST_CHECK(number != PAINT_NONE);
    return number % PAINT_VALUES;
}

// Another number for the token that starts at a byte.
static void painting_name(painting *paint, uint32_t at, uint32_t number) {
    const uint32_t old = paint->of[at];
    TEST_CHECK(old != PAINT_NONE);
    for (; at < paint->bytes && paint->of[at] == old; at += 1) paint->of[at] = number;
}

// Forgets the letters of a range, and nothing else. The two rests of a token are two tokens.
static void model_cut(model *self, uint32_t start, uint32_t end) {
    painting *paint = &self->shown;
    const uint32_t left = start > 0 ? paint->of[start - 1U] : PAINT_NONE;
    const uint32_t right = end < paint->bytes ? paint->of[end] : PAINT_NONE;
    TEST_CHECK(start < end);
    if (left != PAINT_NONE && left == right) {
        self->pieces += 1;
        TEST_CHECK(self->pieces < UINT32_MAX / PAINT_VALUES);
        painting_name(paint, end, value_of(left) + (self->pieces * PAINT_VALUES));
    }

    for (uint32_t at = start; at < end; at += 1) paint->of[at] = PAINT_NONE;
}

// Forgets the tokens that touch a range, also the ones that only end or start there.
static void painting_remove(painting *paint, uint32_t start, uint32_t end) {
    const uint32_t first = start > 0 ? start - 1U : 0;
    for (uint32_t at = first; at < paint->bytes && at <= end; at += 1) {
        const uint32_t token = paint->of[at];
        if (token == PAINT_NONE) continue;
        uint32_t from = at;
        while (from > 0 && paint->of[from - 1U] == token) from -= 1;
        for (; from < paint->bytes && paint->of[from] == token; from += 1) {
            paint->of[from] = PAINT_NONE;
        }
    }
}

static uint32_t painting_count(const painting *paint) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < paint->bytes; at += 1) {
        const bool is_first = at == 0 || paint->of[at - 1U] != paint->of[at];
        if (is_first && paint->of[at] != PAINT_NONE) count += 1;
    }
    return count;
}

// Checks -----------------------------------------------------------------------------------------

static void model_check_blocks(const bk_given *given) {
    const bk_given_list *list = &given->shown;
    TEST_CHECK(given->next.count == 0);
    TEST_CHECK(list->count + given->free_count == given->blocks_top);
    uint32_t tokens = 0;
    for (uint32_t at = 0; at < list->count; at += 1) {
        TEST_CHECK(list->counts[at] > 0);
        tokens += list->counts[at];
        // The sketch counts on it.
        if (at > 0) TEST_CHECK(list->counts[at - 1U] + list->counts[at] > BK_GIVEN_BLOCK_TOKENS);
    }
    TEST_CHECK(tokens == list->tokens);
}

static void model_check(const model *self) {
    const painting *paint = &self->shown;
    model_check_blocks(&self->given);
    bk_given_walk walk = bk_given_search(
        &self->given, (bk_mark_range){.start = 0, .end = paint->bytes});
    bk_given_token found;
    uint32_t at = 0;
    while (bk_given_next(&self->given, &walk, &found)) {
        while (at < paint->bytes && paint->of[at] == PAINT_NONE) at += 1;
        TEST_CHECK(at == found.start);
        TEST_CHECK(found.end <= paint->bytes);
        const uint32_t number = paint->of[at];
        TEST_CHECK(value_of(number) == found.value);
        while (at < paint->bytes && paint->of[at] == number) at += 1;
        TEST_CHECK(at == found.end);
    }
    while (at < paint->bytes && paint->of[at] == PAINT_NONE) at += 1;
    TEST_CHECK(at == paint->bytes);
}

// Some bytes with colours of their own, and the ones that were given over them.
static void model_merge(const model *self, source *from) {
    const uint32_t start = source_place(from, 0, self->shown.bytes);
    const uint32_t end = start + source_place(from, 0, self->shown.bytes - start) / 8U;
    bk_token tokens[LINE_TOKENS_MAX];
    bk_given_values values[LINE_TOKENS_MAX];
    uint32_t count = 0;
    for (uint32_t at = 0; count < LINE_TOKENS_MAX && (at == 0 || at < end - start);) {
        tokens[count] = (bk_token){.start = at, .type = count};
        values[count] = (bk_given_values){.of = {1000000U + count, 7}};
        count += 1;
        at += 1U + source_take(from, 12);
    }
    // Some part of it.
    const uint32_t part = source_place(from, 0, end - start);
    const uint32_t part_end = source_place(from, part, end - start);
    static bk_token merged_tokens[TEXT_MAX];
    static bk_given_values merged_values[TEXT_MAX];
    bk_given_merged merged = {.tokens = merged_tokens, .values = merged_values, .max = TEXT_MAX};
    const bk_given_line line = {.start = start,
        .first = part,
        .end = part_end,
        .tokens = tokens,
        .values = values,
        .count = count};
    bk_given_merge(&self->given, &line, 1, &merged);
    TEST_CHECK(merged.count > 0);
    TEST_CHECK(merged.left_out == 0);
    TEST_CHECK(merged_tokens[0].start == 0);
    uint32_t index = 0;
    uint32_t token = 0;
    for (uint32_t at = part; at < part_end; at += 1) {
        while (index + 1U < merged.count && merged_tokens[index + 1U].start <= at) index += 1;
        while (token + 1U < count && tokens[token + 1U].start <= at) token += 1;
        TEST_CHECK(merged_tokens[index].type == token);
        const uint32_t painted = self->shown.of[start + at];
        TEST_CHECK(merged_values[index].of[0] == 1000000U + token);
        TEST_CHECK(merged_values[index].of[1] ==
                   (painted != PAINT_NONE ? value_of(painted) : BK_GIVEN_NONE));
    }
    for (index = 1; index < merged.count; index += 1) {
        TEST_CHECK(merged_tokens[index].start > part);
        TEST_CHECK(merged_tokens[index].start < part_end);
        TEST_CHECK(merged_tokens[index - 1U].start < merged_tokens[index].start);
    }
    // With less room, the first ones are the same.
    static bk_token few_tokens[4];
    static bk_given_values few_values[4];
    bk_given_merged few = {
        .tokens = few_tokens, .values = few_values, .max = 1U + source_take(from, 4)};
    bk_given_merge(&self->given, &line, 1, &few);
    TEST_CHECK(few.count + few.left_out == merged.count);
    TEST_CHECK(few.count == (merged.count < few.max ? merged.count : few.max));
    for (index = 0; index < few.count; index += 1) {
        TEST_CHECK(few_tokens[index].start == merged_tokens[index].start);
        TEST_CHECK(few_values[index].of[1] == merged_values[index].of[1]);
    }
}

// Answers ----------------------------------------------------------------------------------------

static void model_ask(model *self) {
    self->asked_version = self->document->version;
    self->asked_bytes = self->shown.bytes;
    self->missed_count = 0;
}

static uint32_t place_follow(uint32_t place, bool is_end, const missed_edit *edit) {
    if (place < edit->start) return place;
    if (place > edit->end_old) return place - edit->end_old + edit->end_new;
    // Somebody wrote there, or took something away: all of it is in the range.
    return is_end ? edit->end_new : edit->start;
}

// Some tokens of the text that was asked about: most of them side by side or close.
static uint32_t answer_make(model *self, source *from, uint32_t start, uint32_t end) {
    const uint32_t length = 1U + source_take(from, 9);
    const uint32_t gap = source_take(from, 5);
    const uint32_t odd = source_take(from, 16);
    uint32_t count = 0;
    uint32_t at = start;
    while (at < end && count < ANSWER_MAX) {
        const uint32_t bytes = 1U + ((count * 7U + odd) % length);
        self->tokens += 1;
        TEST_CHECK(self->tokens < PAINT_VALUES);
        the_answer[count] = (bk_given_token){.start = at, .end = at + bytes, .value = self->tokens};
        // Some are over the one before, have nothing, or go on after the text.
        if (odd == 3 && count % 5U == 1 && at > 0) the_answer[count].start = at - 1U;
        if (odd == 5 && count % 7U == 2) the_answer[count].end = at;
        at = the_answer[count].end + (gap > 0 ? count % gap : 0);
        count += 1;
    }
    return count;
}

static void model_answer(model *self, source *from) {
    const bool is_whole = source_take(from, 4) == 0;
    uint32_t start = is_whole ? 0 : source_place(from, 0, self->asked_bytes);
    uint32_t end = is_whole ? self->asked_bytes : source_place(from, start, self->asked_bytes);
    const uint32_t first = source_place(from, start, end);
    const bool is_empty = source_take(from, 6) == 0;
    const uint32_t count = is_empty ? 0 : answer_make(self, from, first, end);
    const bk_given_answer answer = {.version = self->asked_version,
        .range = {.start = start, .end = end},
        .tokens = the_answer,
        .count = count};
    uint32_t left_out = 0;
    const bk_result result = bk_given_set(&self->given, &answer, &left_out);
    if (self->missed_count > BK_GIVEN_CHANGES_MAX) {
        TEST_CHECK(result == BK_INVALID);
        return;
    }
    TEST_CHECK(result == BK_OK);
    for (uint32_t index = 0; index < count; index += 1) {
        if (the_answer[index].start < start) start = the_answer[index].start;
        if (the_answer[index].end > end) end = the_answer[index].end;
    }
    if (end > self->asked_bytes) end = self->asked_bytes;
    for (uint32_t index = 0; index < self->missed_count; index += 1) {
        start = place_follow(start, false, &self->missed[index]);
        end = place_follow(end, true, &self->missed[index]);
    }
    uint32_t expected_out = 0;
    if (self->given.keeps_lines) {
        if (start == end) { // Nothing is left of what it speaks of.
            TEST_CHECK(left_out == 0);
            return;
        }
        model_cut(self, start, end);
        // One more of them, and no room for it.
        if (painting_count(&self->shown) > GIVEN_MAX) {
            painting_name(&self->shown, end, PAINT_NONE);
            expected_out = 1;
        }
    } else {
        painting_remove(&self->shown, start, end);
    }
    uint32_t room = GIVEN_MAX - painting_count(&self->shown);
    memset(&self->late, 0, sizeof(self->late));
    self->late.bytes = self->asked_bytes;
    uint32_t last = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_given_token *token = &the_answer[index];
        const uint32_t from_byte = token->start > last ? token->start : last;
        if (from_byte >= token->end || from_byte >= self->asked_bytes) continue;
        last = token->end;
        if (room == 0) {
            expected_out += 1;
            continue;
        }
        room -= 1;
        for (uint32_t at = from_byte; at < token->end && at < self->asked_bytes; at += 1) {
            self->late.of[at] = token->value;
        }
    }
    TEST_CHECK(left_out == expected_out);
    for (uint32_t index = 0; index < self->missed_count; index += 1) {
        painting_edit(&self->late, &self->missed[index], self->given.keeps_lines);
    }
    TEST_CHECK(self->late.bytes == self->shown.bytes);
    for (uint32_t at = 0; at < self->shown.bytes; at += 1) {
        if (self->late.of[at] != PAINT_NONE) self->shown.of[at] = self->late.of[at];
    }
}

// Steps ------------------------------------------------------------------------------------------

static uint32_t model_place(const model *self, source *from, uint32_t first, uint32_t span) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t left = self->shown.bytes - first;
    uint32_t byte = source_place(from, first, first + (left < span ? left : span));
    while (!bk_reader_is_place(&reader, byte)) byte -= 1;
    return byte;
}

static void model_edit(model *self, source *from) {
    static const char *const texts[] = {"", "", "a", "7", "Z", "_", "\n", "\xC3\xB1", "xyz",
        "  abc\ndef  ", "one two three four five six seven eight nine ten "};
    blk_edit edits[EDITS_MAX];
    const uint32_t count = 1U + source_take(from, EDITS_MAX);
    const uint32_t span = source_take(from, 24) == 0 ? TEXT_MAX : 14U;
    uint32_t start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        start = model_place(self, from, start, TEXT_MAX);
        const char *text = texts[source_take(from, 11)];
        const bool removes = source_take(from, 2) == 0;
        const uint32_t end = removes ? model_place(self, from, start, span) : start;
        edits[index] = (blk_edit){
            .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
        start = end;
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
}

static void model_step(model *self, source *from) {
    const uint32_t action = source_take(from, 32);
    bk_answer answer;
    if (self->missed_count > MISSED_MAX - (4U * EDITS_MAX)) model_ask(self);
    if (action < 5) {
        model_ask(self);
        model_answer(self, from);
    } else if (action < 9) {
        model_answer(self, from);
    } else if (action < 11) {
        model_ask(self);
    } else if (action == 11) {
        // Rarely, because it leaves nothing to look at.
        if (source_take(from, 8) != 0) return;
        bk_given_clear(&self->given);
        for (uint32_t at = 0; at < self->shown.bytes; at += 1) self->shown.of[at] = PAINT_NONE;
    } else if (action < 15) {
        model_merge(self, from);
    } else if (action < 17) {
        // There may be nothing to undo or to do again.
        TEST_CHECK(bk_document_undo(self->document, &answer) != BK_INVALID);
    } else if (action < 19) {
        TEST_CHECK(bk_document_redo(self->document, &answer) != BK_INVALID);
    } else {
        model_edit(self, from);
    }
}

void given_model_run(const uint8_t *actions, uint32_t action_bytes) {
    static const char line[] = "let one = \xC3\xB1 + two_\xE4\xBD\xA0(three, 4);\n";
    static char text[(48U * (sizeof(line) - 1U)) + 1U];
    for (uint32_t index = 0; index < 48; index += 1) {
        memcpy(&text[index * (sizeof(line) - 1U)], line, sizeof(line));
    }
    source from = {.bytes = actions, .count = action_bytes};
    app_memory memory = {.allocations = 0};
    bk_arena arena = bk_arena_open(memory_of_given, sizeof(memory_of_given));
    model *self = &the_model;
    memset(self, 0, sizeof(*self));
    self->document = app_document(&memory, text, TEXT_MAX);
    self->given = bk_given_create(&arena, GIVEN_MAX, source_take(&from, 3) == 0);
    self->shown.bytes = sizeof(text) - 1U;
    TEST_CHECK(bk_given_attach(&self->given, self->document) == BK_OK);
    const bk_follower follower = {.context = self, .leave = model_leave, .follow = model_follow};
    TEST_CHECK(bk_followers_add(self->document, &follower) == BK_OK);
    model_ask(self);
    while (from.at < from.count) {
        model_step(self, &from);
        model_check(self);
    }
    bk_followers_remove(self->document, self);
    bk_given_detach(&self->given);
    TEST_CHECK(self->given.shown.count == 0);
    TEST_CHECK(self->given.free_count == self->given.blocks_top);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}
