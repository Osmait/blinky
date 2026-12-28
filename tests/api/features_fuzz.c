// An app with everything open at once: find, suggestions, a suggested edit, the formatter, the
// signatures, marks, tokens of a server, brackets and a view. After each thing that it does, it
// reads all of what each one says, also what an edit left for the next steps.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "fuzz_random.h"
#include "odd.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX 4096U
#define CURSORS_MAX 4U
#define ROWS_MAX 24U
#define STEPS_MAX 120U
#define EDITS_MAX 4U
#define MARKS_MAX 8U
#define FOUND_MAX 6U
#define SHOWN_MAX 24U

typedef struct world {
    const uint8_t *data;
    size_t left;
    blk_allocator allocator;
    blk_document *document;
    blk_editor *editor;
    blk_view *view;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_decorations *decorations;
    blk_given *given;
    blk_finding *finding;
    blk_echoes *echoes;
    blk_suggestions *suggestions;
    blk_next_edit *next_edit;
    blk_formatting *formatting;
    blk_signatures *signatures;
    blk_smaller *smaller;
    blk_headings *headings;
    blk_mark marks[MARKS_MAX];
    uint64_t size; // Of the text now.
    uint32_t id;
} world;

static uint32_t take(world *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static const char *const words[] = {"\n", "\n  ", "{", "}", "(", ")", "\"", ",", "a", "ab", "foo",
    "Foo bar", " ", "// #region x\n", "// MARK: - y\n", "/*", "*/", "\xC3\xA9", "\xF0\x9F\x98\x80",
    "\xD0\xB0", "https://a.b/c", "#ff8800", "f(a, b)", "if (a) {\n  b();\n}\n", "[a-z]+", "$1",
    "(\\w)(\\w)", "\t", "\xE2\x80\xA8", "import a;\n", "", "a\nb"};

static blk_piece take_word(world *self) {
    const char *word = odd_word(words, sizeof(words) / sizeof(words[0]), take(self));
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

// Mostly a place of the text. Sometimes it is inside of a letter or after the end.
static uint64_t take_place(world *self) {
    const uint64_t any = ((uint64_t)take(self) << 8U) | take(self);
    if (any >= 0xFFF0) return any >= 0xFFF8 ? UINT64_MAX : self->size + 1U;
    uint64_t place = any % (self->size + 1U);
    if (any >= 0xF000) return place;
    blk_place found;
    while (blk_text_place(blk_document_text(self->document), place, &found) != BLK_OK) place -= 1;
    return place;
}

static blk_range take_range(world *self) {
    const uint64_t one = take_place(self);
    const uint64_t other = take(self) % 4U == 0 ? one : take_place(self);
    return (blk_range){.start = one < other ? one : other, .end = one < other ? other : one};
}

static void range_check(const world *self, blk_range range) {
    blk_place place;
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(range.start <= range.end && range.end <= self->size);
    TEST_CHECK(blk_text_place(text, range.start, &place) == BLK_OK);
    TEST_CHECK(blk_text_place(text, range.end, &place) == BLK_OK);
}

static void place_check(const world *self, uint64_t place) {
    range_check(self, (blk_range){.start = place, .end = place});
}

static blk_document_info info_of(const world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info;
}

// What each one says now
// ---------------------------------------------------------------------------

static void finding_read(world *self) {
    blk_finding_state state = {.size = sizeof(state)};
    const blk_result result = blk_finding_get(self->finding, &state);
    blk_range match;
    if (result == BLK_NOTHING_TO_DO) {
        TEST_CHECK(blk_finding_match(self->finding, 0, &match) == BLK_NOTHING_TO_DO);
        return;
    }
    TEST_CHECK(result == BLK_OK && state.at <= state.count);
    for (uint32_t at = 0; at < state.count && at < FOUND_MAX; at += 1) {
        TEST_CHECK(blk_finding_match(self->finding, at, &match) == BLK_OK);
        range_check(self, match);
    }
    TEST_CHECK(blk_finding_match(self->finding, state.count, &match) == BLK_NOTHING_TO_DO);
}

// Each part is painted alone, so it has whole letters.
static void letters_check(blk_piece text) {
    uint64_t at = 0;
    while (at < text.text_bytes) {
        const uint32_t letter = text.text[at];
        TEST_CHECK(letter < 0x80U || letter >= 0xC0U);
        at += letter < 0x80U ? 1U : (letter < 0xE0U ? 2U : (letter < 0xF0U ? 3U : 4U));
    }
    TEST_CHECK(at == text.text_bytes && at > 0);
}

static void suggestions_read(world *self) {
    for (uint32_t cursor = 0; cursor <= CURSORS_MAX; cursor += 1) {
        blk_suggestions_state state = {.size = sizeof(state)};
        if (blk_suggestions_state_get(self->suggestions, cursor, &state) != BLK_OK) continue;
        TEST_CHECK(
            state.count == 0 || state.index < state.count); // A proposal alone has only parts.
        TEST_CHECK((state.count == 0) == (state.id == UINT32_MAX));
        for (uint32_t at = 0; at < state.parts_count; at += 1) {
            place_check(self, state.parts[at].place);
            letters_check(state.parts[at].text);
            TEST_CHECK(at == 0 || state.parts[at - 1U].place <= state.parts[at].place);
        }
    }
    blk_next_edit_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_next_edit_state_get(self->next_edit, &state) == BLK_OK);
    uint64_t end = 0;
    for (uint32_t at = 0; at < state.pieces_count; at += 1) {
        const blk_edit *piece = &state.pieces[at];
        TEST_CHECK(piece->start >= end);
        range_check(self, (blk_range){.start = piece->start, .end = piece->end});
        end = piece->end;
    }
    TEST_CHECK(blk_next_edit_key(self->next_edit) <= BLK_KEY_ACCEPT);
}

// What is painted for the edit has only letters that there are, and asks for a room that there is.
static void shown_read(world *self) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    const uint32_t flags = take(self) % 32U;
    if (blk_next_edit_show(self->next_edit, flags, &shown) != BLK_OK) return;
    TEST_CHECK(shown.way <= BLK_WAY_LABEL && shown.side <= BLK_SIDE_BELOW);
    TEST_CHECK(shown.boxes_count <= SHOWN_MAX);
    TEST_CHECK(shown.way != BLK_WAY_HIDDEN || shown.boxes_count == 0);
    // What Tab would write is on the screen, or the label tells it. A new line without letters is
    // only a room.
    const bool is_seen = shown.boxes_count + shown.left_out > 0 || shown.room_height > 0 ||
                         shown.side != BLK_SIDE_SEEN;
    TEST_CHECK(is_seen || blk_next_edit_key(self->next_edit) != BLK_KEY_ACCEPT);
    for (uint32_t at = 0; at < shown.boxes_count; at += 1) {
        const blk_next_edit_box *box = &shown.boxes[at];
        TEST_CHECK(box->kind <= BLK_BOX_FAR && box->height > 0);
        if (box->kind == BLK_BOX_TEXT_OLD) {
            range_check(self, (blk_range){box->text, box->text + (uint64_t)box->text_bytes});
        }
        if (box->kind != BLK_BOX_TEXT) continue;
        for (uint32_t byte = 0; byte < box->text_bytes; byte += 1) {
            TEST_CHECK(shown.text[box->text + byte] != '\n');
            TEST_CHECK(shown.text[box->text + byte] != '\t');
        }
    }
    place_check(self, shown.room_place);
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(shown.line <= blk_text_end(text).line);
    TEST_CHECK(shown.room_line == UINT32_MAX || shown.room_line <= blk_text_end(text).line);
}

static void requests_read(world *self) {
    blk_formatting_state format = {.size = sizeof(format)};
    TEST_CHECK(blk_formatting_state_get(self->formatting, &format) == BLK_OK);
    if (format.request != 0) {
        range_check(self, (blk_range){.start = format.start, .end = format.end});
    }
    blk_signatures_state sign = {.size = sizeof(sign)};
    TEST_CHECK(blk_signatures_state_get(self->signatures, &sign) == BLK_OK);
    TEST_CHECK(sign.seen == 0 ? sign.count == 0 : sign.active < sign.count);
    if (sign.request == 0) return;
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(sign.line <= blk_text_end(text).line && sign.request > sign.seen);
}

static void marks_read(world *self) {
    blk_decoration_found found[FOUND_MAX];
    const blk_range all = {.start = 0, .end = self->size};
    const uint32_t count = blk_decorations_find(
        self->decorations, all.start, all.end, found, FOUND_MAX);
    for (uint32_t at = 0; at < count && at < FOUND_MAX; at += 1) {
        range_check(self, (blk_range){.start = found[at].start, .end = found[at].end});
        blk_decoration_options one = {.size = sizeof(one)};
        TEST_CHECK(blk_decorations_get(self->decorations, found[at].mark, &one) == BLK_OK);
        TEST_CHECK(one.start == found[at].start && one.end == found[at].end);
    }
    blk_echo echoes[FOUND_MAX];
    const uint32_t echoes_count = blk_echoes_find(
        self->echoes, all.start, all.end, echoes, FOUND_MAX);
    for (uint32_t at = 0; at < echoes_count && at < FOUND_MAX; at += 1) {
        range_check(self, echoes[at].range);
    }
}

static void brackets_read(world *self) {
    blk_document_brackets_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_brackets_info_get(self->brackets, &info) == BLK_OK);
    uint64_t at = 0;
    for (uint32_t step = 0; step < FOUND_MAX; step += 1) {
        blk_range bracket;
        if (blk_document_brackets_next(self->brackets, at, 0, &bracket) != BLK_OK) break;
        range_check(self, bracket);
        TEST_CHECK(bracket.start >= at && bracket.end > bracket.start);
        blk_range back;
        TEST_CHECK(blk_document_brackets_next(self->brackets, bracket.end, 1, &back) == BLK_OK);
        TEST_CHECK(back.start == bracket.start && back.end == bracket.end);
        at = bracket.end;
    }
}

// The first step is the one of `blk_document_undo_tag`, and there is an end.
static void steps_read(const world *self, uint32_t is_redo) {
    uint32_t tag = 0;
    uint32_t next = 0;
    uint32_t place = 0;
    uint32_t steps = 0;
    const blk_result known = blk_document_undo_tag(self->document, is_redo, &tag);
    blk_result found = blk_document_undo_step(self->document, is_redo, &place, &next);
    TEST_CHECK(found == known);
    TEST_CHECK(found != BLK_OK || next == tag);
    while (found == BLK_OK) {
        const uint32_t before = place;
        steps += 1;
        found = blk_document_undo_step(self->document, is_redo, &place, &next);
        TEST_CHECK(found == BLK_OK ? place > before : place == before);
    }
    TEST_CHECK(found == BLK_NOTHING_TO_DO);
    TEST_CHECK(steps <= place);
}

static void everything_read(world *self) {
    self->size = blk_text_end(blk_document_text(self->document)).byte;
    finding_read(self);
    suggestions_read(self);
    requests_read(self);
    shown_read(self);
    marks_read(self);
    brackets_read(self);
    blk_change changes[2];
    const uint32_t count = blk_document_changes(self->document, changes, 2);
    TEST_CHECK(count == blk_document_changes(self->document, NULL, 0));
    steps_read(self, 0);
    steps_read(self, 1);
}

// What an app asks about a place, with no change
// -----------------------------------------------------

static void ask_pairs(world *self, uint64_t place, uint32_t how) {
    static const char letters[] = "(){}[]\"'`a>*/";
    const uint8_t letter = (uint8_t)letters[take(self) % (sizeof(letters) - 1U)];
    uint32_t does = 0;
    blk_piece close = {.text = NULL};
    const blk_result asked = blk_editor_pair_typed(
        self->editor, place, (blk_piece){.text = &letter, .text_bytes = 1}, how, &does, &close);
    TEST_CHECK(how == 0 || asked != BLK_NEEDS_TOKENS);
    if (asked == BLK_OK) TEST_CHECK((does == BLK_PAIR_CLOSES) == (close.text_bytes > 0));
    blk_range pair = {.start = 0};
    if (blk_editor_pair_deleted(self->editor, place, &pair) == BLK_OK) {
        range_check(self, pair);
        TEST_CHECK(pair.start < place && place < pair.end);
        TEST_CHECK(blk_editor_pair_closed(self->editor, place, pair) != BLK_INVALID);
    }
    blk_block_indent indent = {.inside = 0};
    const blk_result block = blk_editor_new_block_indent(self->editor, place, 0, 0, how, &indent);
    TEST_CHECK(how == 0 || block != BLK_NEEDS_TOKENS);
}

static void act_ask(world *self) {
    const uint64_t place = take_place(self);
    blk_range range;
    if (blk_editor_word(self->editor, place, &range) == BLK_OK) {
        range_check(self, range);
        TEST_CHECK(range.start <= place && place <= range.end);
    }
    if (blk_editor_block(self->editor, place, &range) == BLK_OK) range_check(self, range);
    uint32_t columns = 0;
    const uint32_t how = (take(self) % 2U) * BLK_HOW_WITHOUT_TOKENS;
    const blk_result asked = blk_editor_new_line_indent(self->editor, place, 0, 0, how, &columns);
    TEST_CHECK(asked == BLK_OK || asked == BLK_NOTHING_TO_DO || asked == BLK_NEEDS_TOKENS ||
               asked == BLK_INVALID);
    TEST_CHECK(how == 0 || asked != BLK_NEEDS_TOKENS);
    ask_pairs(self, place, how);
    blk_hint_place hint = {.size = sizeof(hint)};
    if (blk_editor_hint_place(self->editor, place, &hint) == BLK_OK) {
        range_check(self, (blk_range){.start = hint.start, .end = hint.end});
        TEST_CHECK(hint.start <= place && place <= hint.end);
    }
    uint32_t is_on_code = 0;
    TEST_CHECK(blk_actions_on_code(self->editor, &is_on_code) == BLK_OK && is_on_code <= 1);
    uint8_t seed[32];
    uint32_t seed_bytes = 0;
    const uint32_t seed_max = take(self) % 33U;
    if (blk_editor_seed(self->editor, take(self) % 8U, seed, seed_max, &seed_bytes) == BLK_OK) {
        TEST_CHECK(seed_bytes <= seed_max);
    }
}

static void act_read_text(world *self) {
    const blk_text *text = blk_document_text(self->document);
    static uint8_t copy[TEXT_BYTES_MAX];
    uint64_t copied = 0;
    TEST_CHECK(blk_text_read(text, 0, copy, sizeof(copy), &copied) == BLK_OK);
    TEST_CHECK(copied == self->size);
    uint64_t at = 0;
    while (at < self->size) {
        const uint8_t *letters = NULL;
        uint64_t letters_bytes = 0;
        TEST_CHECK(blk_text_chunk(text, at, &letters, &letters_bytes) == BLK_OK);
        TEST_CHECK(letters_bytes > 0 && letters_bytes <= self->size - at);
        TEST_CHECK(memcmp(letters, &copy[at], (size_t)letters_bytes) == 0);
        at += letters_bytes;
    }
    const uint64_t lines = blk_text_end(text).line + 1U;
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t next = 0;
    for (uint64_t line = 0; line < lines; line += 1) {
        TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
        TEST_CHECK(start == next && end >= start);
        next = end + 1U;
    }
    TEST_CHECK(end == self->size && blk_text_line(text, lines, &start, &end) == BLK_INVALID);
    uint32_t tab_size = 4;
    uint32_t inserts_spaces = 1;
    blk_text_guess_indentation(text, &tab_size, &inserts_spaces);
    TEST_CHECK(tab_size > 0 && inserts_spaces <= 1);
    TEST_CHECK(blk_text_has_unusual_breaks(text) <= 1);
}

static void act_scan(world *self) {
    const blk_text *text = blk_document_text(self->document);
    static const uint32_t allowed[] = {0xE9, 0x2028};
    const blk_lookalike_options options = {.size = sizeof(options),
        .kinds = take(self) % 8U,
        .languages = blk_lookalike_language("es", 2),
        .allowed_count = take(self) % 3U,
        .allowed = allowed};
    const uint32_t what = take(self) % 3U;
    const uint32_t line = take(self) % ((uint32_t)blk_text_end(text).line + 1U);
    blk_scan scan = {.size = sizeof(scan)};
    if (blk_scan_open(text, what, line, &scan) != BLK_OK) return;
    uint64_t last = 0;
    for (uint32_t step = 0; step < 200; step += 1) {
        blk_scan_found found;
        uint64_t bytes = 32U + (take(self) * 4U);
        const blk_result result = blk_scan_next(text, &scan, &options, self->size, &bytes, &found);
        if (result == BLK_BUSY) continue;
        if (result != BLK_OK) break;
        range_check(self, found.range);
        TEST_CHECK(found.range.start >= last && found.range.end > found.range.start);
        last = found.range.start;
        (void)blk_lookalike_usual_in(&options, found.looks_like);
        uint8_t written[BLK_TINT_TEXT_MAX];
        uint32_t written_bytes = 0;
        if (what != BLK_SCAN_TINTS) continue;
        TEST_CHECK(blk_tint_write(&found.tint, step % 3U, written, &written_bytes) == BLK_OK);
        TEST_CHECK(written_bytes > 0 && written_bytes <= BLK_TINT_TEXT_MAX);
    }
}

static void act_headings(world *self) {
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(blk_headings_open(self->headings, text, NULL, 0) == BLK_OK);
    const uint32_t work = 1U + (take(self) * 8U);
    for (uint32_t step = 0; step < 100; step += 1) {
        blk_heading heading;
        const blk_result result = blk_headings_next(self->headings, work, &heading);
        if (result == BLK_NOTHING_TO_DO) break;
        if (result == BLK_BUSY) continue;
        TEST_CHECK(result == BLK_OK);
        range_check(self, heading.range);
        range_check(self, heading.label);
    }
}

// What changes the text or the cursors
// ----------------------------------------------------------------

static void act_command(world *self) {
    static const uint32_t kinds[] = {BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_PASTE,
        BLK_DO_LEFT, BLK_DO_RIGHT, BLK_DO_DOWN, BLK_DO_UNDO, BLK_DO_REDO, BLK_DO_DELETE_LEFT,
        BLK_DO_SEQUENCE_CONTINUE, BLK_DO_SEQUENCE_CANCEL, BLK_DO_ONE_CURSOR};
    const blk_piece text = take_word(self);
    const uint32_t which = take(self) % (sizeof(kinds) / sizeof(kinds[0]));
    // The first one is of the app, and the ones after it of the keyboard.
    const bool is_keyboard = which != 0 && kinds[which] == BLK_DO_TYPE;
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kinds[which],
        .flags = is_keyboard ? BLK_HOW_KEYBOARD : 0U,
        .count = 1,
        .text = text.text,
        .text_bytes = text.text_bytes};
    (void)blk_editor_do(self->editor, &command, NULL);
    blk_signatures_follow(self->signatures);
}

static void act_edit(world *self) {
    const blk_piece text = take_word(self);
    const blk_range range = take_range(self);
    const blk_edit edit = {
        .start = range.start, .end = range.end, .text = text.text, .text_bytes = text.text_bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    (void)blk_document_edit(self->document, &command, NULL);
}

static void act_select(world *self) {
    blk_selection selections[CURSORS_MAX];
    const uint32_t count = 1U + (take(self) % CURSORS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        const blk_range range = take_range(self);
        selections[at] = (blk_selection){.anchor = range.start, .cursor = range.end};
    }
    (void)blk_editor_select(self->editor, selections, count, NULL);
}

static void act_finding(world *self) {
    const uint32_t kind = take(self) % 8U;
    if (kind == 0) {
        if (blk_finding_open(self->finding, self->editor) == BLK_NOTHING_TO_DO) {
            blk_finding_close(self->finding);
        }
    }
    if (kind == 1 || kind == 2) {
        const blk_finding_asked asked = {.size = sizeof(asked),
            .flags = take(self) % 64U,
            .text = take_word(self),
            .replacement = take_word(self)};
        (void)blk_finding_change(self->finding, &asked);
    }
    if (kind == 3) {
        const blk_range scopes[2] = {take_range(self), take_range(self)};
        const uint32_t flags = take(self) % 2U == 0 ? BLK_FINDING_MOVING : 0U;
        (void)blk_finding_scopes_set(self->finding, scopes, take(self) % 3U, flags);
    }
    if (kind == 4) (void)blk_finding_scopes_take(self->finding, BLK_FINDING_TRIMMED);
    if (kind == 5 || kind == 6) {
        (void)blk_finding_do(self->finding, take(self) % 7U, take(self) % 8U);
    }
    if (kind == 7) (void)blk_finding_moved(self->finding);
    (void)blk_finding_step(self->finding, 1U + (take(self) * 16U));
}

static blk_suggestion take_suggestion(world *self) {
    const blk_range range = take_range(self);
    self->id += 1;
    return (blk_suggestion){
        .start = range.start, .end = range.end, .text = take_word(self), .id = self->id};
}

// What is painted at a cursor is written there, whole or a part of it, and the other cursors go
// away.
static void suggestions_accept(world *self) {
    const blk_range range = take_range(self);
    const blk_edit other = {.start = range.start, .end = range.end};
    const uint32_t part = take(self) % 3U;
    const uint32_t others = take(self) % 2U;
    uint32_t painted = 0;
    bool is_painted = false;
    for (uint32_t cursor = 0; cursor < CURSORS_MAX; cursor += 1) {
        blk_suggestions_state state = {.size = sizeof(state)};
        if (blk_suggestions_state_get(self->suggestions, cursor, &state) != BLK_OK) break;
        if (cursor == 0) is_painted = state.count > 0 && state.parts_count > 0;
        painted += state.parts_count > 0 ? 1U : 0U;
    }
    const blk_result done = blk_suggestions_accept(self->suggestions, part, &other, others, NULL);
    TEST_CHECK(is_painted || done != BLK_OK);
    if (done != BLK_OK) return;
    TEST_CHECK(blk_editor_selections(self->editor, NULL, 0) == painted);
}

static void act_suggestions(world *self) {
    const uint32_t kind = take(self) % 5U;
    if (kind <= 1) {
        blk_suggestion list[3];
        const uint32_t count = take(self) % 4U;
        for (uint32_t at = 0; at < count; at += 1) {
            list[at] = take_suggestion(self);
        }
        (void)blk_suggestions_set(self->suggestions, list, count, take(self) % 2U);
    }
    if (kind == 2) blk_suggestions_select(self->suggestions, take(self) % 2U);
    if (kind == 3) {
        const blk_suggestion one = take_suggestion(self);
        const blk_edit proposal = {.start = one.start,
            .end = one.end,
            .text = one.text.text,
            .text_bytes = one.text.text_bytes};
        const bool is_open = take(self) % 3U != 0;
        (void)blk_suggestions_behind(
            self->suggestions, is_open ? &proposal : NULL, take(self) % 3U, take(self) % 2U);
    }
    if (kind == 4) suggestions_accept(self);
}

static void act_next_edit(world *self) {
    const uint32_t kind = take(self) % 8U;
    if (kind <= 1) {
        const blk_suggestion one = take_suggestion(self);
        (void)blk_next_edit_set(self->next_edit, take(self) % 8U == 0 ? NULL : &one);
    }
    if (kind == 2) (void)blk_next_edit_accept(self->next_edit, NULL);
    if (kind == 3) {
        const blk_suggestion one = take_suggestion(self);
        blk_rename_guess guess = {.size = sizeof(guess)};
        if (blk_next_edit_rename(self->next_edit, &one, &guess) != BLK_OK) return;
        TEST_CHECK(guess.names_count > 0);
        place_check(self, guess.place);
    }
    if (kind == 4) {
        blk_offer one = {.size = sizeof(one),
            .flags = take(self) % 16U,
            .edit = take_suggestion(self),
            .label = take_place(self)};
        if (take(self) % 4U == 0) one.edit.id -= 1U; // The same one again.
        (void)blk_next_edit_offer(self->next_edit, &one);
    }
    if (kind == 5) {
        // As Tab does, and what it says is right.
        const uint32_t key = blk_next_edit_key(self->next_edit);
        blk_result done = BLK_OK;
        if (key == BLK_KEY_JUMP) done = blk_next_edit_jump(self->next_edit);
        if (key == BLK_KEY_ACCEPT) done = blk_next_edit_accept(self->next_edit, NULL);
        TEST_CHECK(done != BLK_NOTHING_TO_DO);
    }
    if (kind == 6) (void)blk_next_edit_reject(self->next_edit);
    if (kind == 7) {
        blk_next_edit_end end = {.size = sizeof(end)};
        if (blk_next_edit_end_get(self->next_edit, &end) != BLK_OK) return;
        TEST_CHECK(end.ending <= BLK_END_REJECTED && end.way <= BLK_WAY_LABEL);
        TEST_CHECK(end.ending != BLK_END_REJECTED || end.way != BLK_WAY_HIDDEN);
    }
}

// A server that formats: some edits, which are made smaller before.
static void act_formatting(world *self) {
    const uint32_t kind = take(self) % 6U;
    if (kind == 0)
        TEST_CHECK(blk_formatting_flags_set(self->formatting, take(self) % 4U) == BLK_OK);
    if (kind == 1) (void)blk_formatting_letters_set(self->formatting, take_word(self));
    if (kind == 2) {
        const blk_range range = take_range(self);
        (void)blk_formatting_ask(self->formatting, take(self) % 2U == 0 ? NULL : &range);
    }
    if (kind == 3) blk_formatting_cancel(self->formatting);
    if (kind < 4) return;
    blk_edit edits[EDITS_MAX];
    const uint32_t count = take(self) % (EDITS_MAX + 1U);
    for (uint32_t at = 0; at < count; at += 1) {
        const blk_range range = take_range(self);
        const blk_piece text = take_word(self);
        edits[at] = (blk_edit){.start = range.start,
            .end = range.end,
            .text = text.text,
            .text_bytes = text.text_bytes};
    }
    const blk_smaller_question question = {.size = sizeof(question),
        .flags = take(self) % 2U,
        .edits = edits,
        .count = count,
        .steps_max = take(self)};
    blk_smaller_answer answer = {.size = sizeof(answer)};
    if (blk_smaller_run(self->smaller, self->document, &question, &answer) != BLK_OK) return;
    TEST_CHECK(answer.count == 0 || answer.edits != NULL);
    blk_formatting_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_formatting_state_get(self->formatting, &state) == BLK_OK);
    (void)blk_formatting_answer(self->formatting, state.request, answer.edits, answer.count, NULL);
}

static void act_signatures(world *self) {
    const uint32_t kind = take(self) % 7U;
    if (kind == 0)
        TEST_CHECK(blk_signatures_flags_set(self->signatures, take(self) % 4U) == BLK_OK);
    if (kind == 1) {
        (void)blk_signatures_letters_set(self->signatures, take_word(self), take_word(self));
    }
    if (kind == 2) blk_signatures_tick(self->signatures);
    if (kind == 3) blk_signatures_ask(self->signatures);
    if (kind == 4) blk_signatures_cancel(self->signatures);
    if (kind == 5) blk_signatures_select(self->signatures, take(self) % 2U);
    if (kind != 6) return;
    blk_signatures_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_signatures_state_get(self->signatures, &state) == BLK_OK);
    const uint32_t count = take(self) % 4U;
    (void)blk_signatures_answer(self->signatures, state.request, count, take(self) % 4U);
}

static void act_decorations(world *self) {
    const uint32_t which = take(self) % MARKS_MAX;
    const uint32_t kind = take(self) % 5U;
    const blk_range range = take_range(self);
    const blk_decoration_options options = {.size = sizeof(options),
        .marks = take(self) % 8U,
        .start = range.start,
        .end = range.end,
        .decoration = {.look = 1,
            .owner = take(self) % 2U,
            .paint = (uint16_t)(1U << (take(self) % 8U)),
            .flags = (uint8_t)take(self),
            .lane = (uint8_t)(take(self) % 4U)}};
    if (kind <= 1) (void)blk_decorations_add(self->decorations, &options, &self->marks[which]);
    if (kind == 2) {
        (void)blk_decorations_change(self->decorations, self->marks[which], &options);
    }
    if (kind == 3) (void)blk_decorations_remove(self->decorations, self->marks[which]);
    if (kind == 4) blk_decorations_clear(self->decorations, take(self) % 2U);
}

static uint32_t value_of(void *context, uint32_t type, uint32_t modifiers) {
    (void)context;
    return type % 8U == 7U ? BLK_PIECE_NO_TYPE : type + modifiers;
}

// Tokens as a server writes them, for all of the text.
static void act_given(world *self) {
    if (take(self) % 8U == 0) {
        blk_given_clear(self->given);
        return;
    }
    uint32_t numbers[25];
    for (uint32_t at = 0; at < 25; at += 1) {
        numbers[at] = take(self) % (at % 5U == 0 ? 3U : 12U);
    }
    const blk_server_tokens said = {.size = sizeof(said),
        .encoding = take(self) % 3U,
        .numbers = numbers,
        .count = 25,
        .value_of = value_of};
    blk_given_token tokens[5];
    uint32_t count = 0;
    uint32_t wrong = 0;
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(blk_server_tokens_read(text, &said, tokens, &count, &wrong) == BLK_OK);
    TEST_CHECK(count + wrong <= 5);
    const uint64_t version = info_of(self).version;
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = count,
        .version = version - (take(self) % 8U == 0 && version > 0 ? 1U : 0U),
        .end = self->size,
        .tokens = tokens};
    uint32_t left_out = 0;
    (void)blk_given_set(self->given, &answer, &left_out);
}

static void act_view(world *self) {
    const uint32_t kind = take(self) % 6U;
    if (kind == 0) blk_view_finding_set(self->view, take(self) % 4U == 0 ? NULL : self->finding);
    if (kind == 1) {
        const blk_given *given = take(self) % 4U == 0 ? NULL : self->given;
        (void)blk_view_given_set(self->view, take(self) % 3U, given);
    }
    if (kind == 2) {
        blk_range ranges[2];
        uint32_t count = 0;
        if (blk_view_near(self->view, take(self), ranges, 2, &count) != BLK_OK) return;
        for (uint32_t at = 0; at < count && at < 2; at += 1) {
            range_check(self, ranges[at]);
        }
    }
    if (kind == 3) {
        blk_reader_page page = {.size = sizeof(page)};
        if (blk_view_reader_page(self->view, take(self) % 12U, &page) != BLK_OK) return;
        range_check(self, (blk_range){.start = page.start, .end = page.end});
        range_check(self, (blk_range){.start = page.skipped_start, .end = page.skipped_end});
    }
    if (kind < 4) return;
    blk_frame frame = {.size = sizeof(frame)};
    TEST_CHECK(blk_view_frame(self->view, &frame) == BLK_OK);
    for (uint32_t at = 0; at < frame.pieces_count; at += 1) {
        const uint8_t *name = NULL;
        uint64_t name_bytes = 0;
        if (frame.pieces[at].token == BLK_PIECE_NO_TYPE) continue;
        TEST_CHECK(blk_document_colours_type(
                       self->colours, frame.pieces[at].token, &name, &name_bytes) == BLK_OK);
    }
}

static void act_later(world *self) {
    const uint32_t kind = take(self) % 6U;
    if (kind == 0) (void)blk_document_colours_run(self->colours, take(self));
    if (kind == 1) (void)blk_document_brackets_run(self->brackets, take(self));
    if (kind == 2) (void)blk_echoes_of_selection(self->echoes, take(self) % 2U, 0);
    if (kind == 3) (void)blk_echoes_of_word(self->echoes);
    if (kind == 4) (void)blk_echoes_step(self->echoes, take(self) * 8U);
    if (kind == 5) {
        blk_echoes_close(self->echoes);
        TEST_CHECK(blk_echoes_open(self->echoes, self->editor) == BLK_OK);
    }
}

// Opening and closing
// ------------------------------------------------------------------------------

// They never change, so every run has the same ones.
static const blk_languages *languages_get(void) {
    static app_memory memory;
    static blk_languages *languages;
    if (languages == NULL) {
        const blk_allocator allocator = app_allocator(&memory);
        const blk_grammar *const grammars[] = {blk_grammar_typescript()};
        TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
    }
    return languages;
}

static void editor_open(world *self) {
    static const char text[] = "// #region a\nfoo(bar, \"b\");\nif (foo) {\n  bar = [1];\n}\n";
    const blk_document_options document = {.size = sizeof(document),
        .allocator = self->allocator,
        .text = (const uint8_t *)text,
        .text_bytes = take(self) % sizeof(text),
        .text_bytes_max = TEXT_BYTES_MAX};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS_MAX,
        .allocator = self->allocator,
        .document = self->document,
        .edits_max = 32,
        .text_bytes_max = 1024,
        .undo_groups_max = 16,
        .undo_selections_max = 64,
        .line_bytes_max = 1024,
        .closed_max = 8,
        .sort_lines_max = 16};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .command_lines = 2,
        .allocator = self->allocator,
        .languages = languages_get(),
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, languages_get(), 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .brackets_max = 64,
        .allocator = self->allocator,
        .colours = self->colours,
        .document = self->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
}

static void view_open(world *self) {
    blk_view_options options = {.size = sizeof(options),
        .spans_max = 256,
        .zones_max = 4,
        .tall_max = 4,
        .hints_max = 8,
        .hint_bytes_max = 256,
        .letters_max = 64,
        .rows_max = ROWS_MAX,
        .text_bytes_max = 4096,
        .row_bytes_max = 200,
        .pieces_max = 512,
        .tokens_max = 64,
        .decorations_max = 32,
        .selections_max = 32,
        .guides_max = 16,
        .allocator = self->allocator,
        .editor = self->editor};
    blk_view_settings settings = {.size = sizeof(settings)};
    options.settings = &settings;
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = 40U + take(self);
    settings.height = 10U + (take(self) % 200U);
    settings.row_height = 10;
    settings.units = 2;
    settings.narrow = 8;
    settings.wide = 16;
    settings.control = 8;
    settings.wrap = take(self) % 4U;
    settings.wrap_column = 8U + (take(self) % 30U);
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self->view, self->decorations) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(self->view, 0, self->echoes) == BLK_OK);
}

static void marks_open(world *self) {
    const blk_allocator *allocator = &self->allocator;
    TEST_CHECK(blk_decorations_create(allocator, self->document, 6, &self->decorations) == BLK_OK);
    const uint32_t flags = take(self) % 2U;
    TEST_CHECK(blk_given_create(allocator, self->document, 8, flags, &self->given) == BLK_OK);
    const blk_decoration look = {.look = 2, .paint = 1};
    const blk_finding_options finding = {.size = sizeof(finding),
        .text_bytes_max = 64,
        .allocator = self->allocator,
        .matches_max = 1U + (take(self) % 16U),
        .shown_max = 16,
        .scopes_max = 1U + (take(self) % 2U),
        .edits_max = 1U + (take(self) % 8U),
        .written_bytes_max = 256,
        .selections_max = 4,
        .looks = {.match = look, .current = look, .current_line = look, .scope = look}};
    TEST_CHECK(blk_finding_create(&finding, &self->finding) == BLK_OK);
    const blk_echoes_options echoes = {.size = sizeof(echoes),
        .text_bytes_max = 64,
        .matches_max = 8,
        .allocator = self->allocator,
        .looks = {look, look, look}};
    TEST_CHECK(blk_echoes_create(&echoes, &self->echoes) == BLK_OK);
    TEST_CHECK(blk_echoes_open(self->echoes, self->editor) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->editor) == BLK_OK);
}

static void helpers_open(world *self) {
    const blk_suggestions_options suggestions = {.size = sizeof(suggestions),
        .mode = take(self) % 3U,
        .allocator = self->allocator,
        .editor = self->editor,
        .count_max = 3,
        .text_bytes_max = 64,
        .parts_max = 4,
        .edits_max = 2,
        .proposal_bytes_max = 32};
    TEST_CHECK(blk_suggestions_create(&suggestions, &self->suggestions) == BLK_OK);
    const blk_next_edit_options next_edit = {.size = sizeof(next_edit),
        .allocator = self->allocator,
        .editor = self->editor,
        .pieces_max = 4,
        .text_bytes_max = 128,
        .lines_max = 8,
        .boxes_max = SHOWN_MAX,
        .lines_bytes_max = 96};
    TEST_CHECK(blk_next_edit_create(&next_edit, &self->next_edit) == BLK_OK);
    const blk_formatting_options formatting = {.size = sizeof(formatting),
        .flags = 3,
        .allocator = self->allocator,
        .editor = self->editor};
    TEST_CHECK(blk_formatting_create(&formatting, &self->formatting) == BLK_OK);
    const blk_signatures_options signatures = {.size = sizeof(signatures),
        .flags = 3,
        .allocator = self->allocator,
        .editor = self->editor};
    TEST_CHECK(blk_signatures_create(&signatures, &self->signatures) == BLK_OK);
    const blk_piece open = {.text = (const uint8_t *)"(,", .text_bytes = 2};
    const blk_piece again = {.text = (const uint8_t *)")", .text_bytes = 1};
    TEST_CHECK(blk_signatures_letters_set(self->signatures, open, again) == BLK_OK);
    TEST_CHECK(blk_formatting_letters_set(self->formatting, open) == BLK_OK);
    const blk_smaller_options smaller = {.size = sizeof(smaller),
        .letters_max = 64,
        .allocator = self->allocator,
        .edits_max = 8,
        .text_bytes_max = 256,
        .rounds_max = 8};
    TEST_CHECK(blk_smaller_create(&smaller, &self->smaller) == BLK_OK);
    const blk_headings_options headings = {
        .size = sizeof(headings), .flags = 3, .allocator = self->allocator};
    TEST_CHECK(blk_headings_create(&headings, &self->headings) == BLK_OK);
}

static void world_close(world *self) {
    blk_view_destroy(self->view);
    blk_headings_destroy(self->headings);
    blk_smaller_destroy(self->smaller);
    blk_signatures_destroy(self->signatures);
    blk_formatting_destroy(self->formatting);
    blk_next_edit_destroy(self->next_edit);
    blk_suggestions_destroy(self->suggestions);
    blk_echoes_destroy(self->echoes);
    blk_finding_destroy(self->finding);
    blk_given_destroy(self->given);
    blk_decorations_destroy(self->decorations);
    blk_editor_destroy(self->editor);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
}

static void act(world *self) {
    typedef void (*action)(world *);
    static const action actions[] = {act_command, act_command, act_command, act_edit, act_select,
        act_finding, act_finding, act_finding, act_suggestions, act_suggestions, act_next_edit,
        act_formatting, act_signatures, act_decorations, act_given, act_view, act_view, act_later,
        act_ask, act_read_text, act_scan, act_headings};
    actions[take(self) % (sizeof(actions) / sizeof(actions[0]))](self);
}

static void world_open(world *self) {
    editor_open(self);
    marks_open(self);
    helpers_open(self);
    view_open(self);
    everything_read(self);
}

// The bytes say `(` and a command. Only a letter of the keyboard asks for something.
static void typing_check(uint8_t kind, bool is_keyboard) {
    static world self;
    app_memory memory = {.allocations = 0};
    self = (world){.allocator = app_allocator(&memory)};
    world_open(&self);
    const uint8_t bytes[] = {4, kind};
    self.data = bytes;
    self.left = sizeof(bytes);
    act_command(&self);
    TEST_CHECK(self.left == 0);
    self.data = NULL; // They go away before the world does.
    blk_signatures_tick(self.signatures);
    blk_signatures_state asked = {.size = sizeof(asked)};
    TEST_CHECK(blk_signatures_state_get(self.signatures, &asked) == BLK_OK);
    blk_formatting_state format = {.size = sizeof(format)};
    TEST_CHECK(blk_formatting_state_get(self.formatting, &format) == BLK_OK);
    TEST_CHECK((asked.request != 0) == is_keyboard && (format.request != 0) == is_keyboard);
    if (is_keyboard) {
        TEST_CHECK(asked.cause == BLK_SIGNATURES_LETTER && asked.letter == '(');
        TEST_CHECK(format.cause == BLK_FORMATTING_TYPED && format.letter == '(');
    }
    world_close(&self);
    TEST_CHECK(memory.alive == 0);
}

// Before any input: with a generator that never asks, all of them would pass.
void fuzz_start(int count, char *const *arguments) {
    (void)count;
    (void)arguments;
    typing_check(0, false);
    typing_check(1, true);
    typing_check(2, true);
}

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static world self;
    app_memory memory = {.allocations = 0};
    self = (world){.data = data, .left = size, .allocator = app_allocator(&memory)};
    world_open(&self);
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) {
        act(&self);
        everything_read(&self);
    }
    world_close(&self);
    TEST_CHECK(memory.alive == 0);
    return 0;
}
