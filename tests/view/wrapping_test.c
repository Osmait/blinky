#include "view/wrapping.h"

#include "base/result.h"
#include "base/utf8.h"
#include "json.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX 32768U
#define NODES_MAX 4096U
#define LINE_BYTES_MAX 2048U
#define NARROW 3700U

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static bk_wrapping_letters letters;

// A part of a line with its hints: some letters, or a hint that is never cut.
typedef struct line_state {
    bk_wrapping wrapping;
    bk_wrapping_options options;
    bk_wrapping_widths widths;
    uint32_t at;
    uint32_t bytes; // Of the whole line, with its hints.
    uint32_t cuts_count;
    uint32_t cuts; // The list of the record.
} line_state;

static int64_t member_number(const json *record, const char *key) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_member(record, 0, key), &value));
    return value;
}

static bool member_bool(const json *record, const char *key) {
    const uint32_t node = json_member(record, 0, key);
    TEST_CHECK(node != JSON_NONE);
    return nodes[node].kind == JSON_TRUE;
}

static int64_t item_number(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    return value;
}

static void cut_check(const json *record, line_state *state, uint32_t at, uint64_t width) {
    const uint32_t cut = json_item(record, state->cuts, state->cuts_count);
    TEST_CHECK(cut != JSON_NONE);
    TEST_CHECK(item_number(record, cut, 0) == at);
    // Monaco does not give it for a line with hints and no limit.
    TEST_CHECK(item_number(record, cut, 1) == (int64_t)width);
    state->cuts_count += 1;
}

static void piece_add(const json *record, line_state *state, const bk_wrapping_piece *piece) {
    bk_wrapping_cut cut = {.at = 0};
    if (bk_wrapping_add(&state->wrapping, &state->options, piece, &cut)) {
        cut_check(record, state, cut.at, cut.width);
    }
}

// Letters one by one, as the text is or as a hint without a width.
static void text_add(const json *record, line_state *state, const char *text, uint32_t bytes) {
    uint32_t at = 0;
    while (at < bytes) {
        const uint32_t point = bk_utf8_point((const uint8_t *)&text[at]);
        const uint32_t width = bk_wrapping_letter_width(
            &state->widths, point, state->wrapping.visible);
        const bk_wrapping_piece piece = {
            .at = state->at, .point = point, .visible = width, .width = width};
        piece_add(record, state, &piece);
        const uint32_t letter_bytes = bk_utf8_letter_bytes((const uint8_t *)&text[at], bytes - at);
        at += letter_bytes;
        state->at += letter_bytes;
    }
}

static void hint_add(
    const json *record, line_state *state, const char *text, uint32_t bytes, uint32_t width) {
    // Nothing comes after it, so there is nothing to cut.
    if (bytes == 0 && state->at == state->bytes) return;
    uint64_t visible = state->wrapping.visible;
    uint32_t at = 0;
    while (at < bytes) {
        const uint32_t point = bk_utf8_point((const uint8_t *)&text[at]);
        visible += bk_wrapping_letter_width(&state->widths, point, visible);
        at += bk_utf8_letter_bytes((const uint8_t *)&text[at], bytes - at);
    }
    const bk_wrapping_piece piece = {
        .at = state->at, .visible = (uint32_t)(visible - state->wrapping.visible), .width = width};
    piece_add(record, state, &piece);
    state->at += bytes;
}

// The width of the first blanks, or `UINT64_MAX` if the line has nothing else. A hint that is never
// cut ends them.
typedef struct blanks {
    uint64_t width;
    bool has_ended;
    bool has_text;
} blanks;

static void blanks_add(
    blanks *self, const bk_wrapping_widths *widths, const char *text, uint32_t bytes) {
    for (uint32_t at = 0; at < bytes && !self->has_text; at += 1) {
        const bool is_blank = text[at] == ' ' || text[at] == '\t';
        if (!is_blank) self->has_text = true;
        if (is_blank && !self->has_ended) {
            self->width += bk_wrapping_letter_width(widths, (uint8_t)text[at], self->width);
        }
    }
}

// Goes over the parts of a line: once to measure its first blanks, and once to cut it.
static void parts_add(const json *record, line_state *state, blanks *measured) {
    static char text[LINE_BYTES_MAX];
    static char hint[LINE_BYTES_MAX];
    const uint32_t bytes = json_text(record, json_member(record, 0, "text"), text, LINE_BYTES_MAX);
    TEST_CHECK(bytes < LINE_BYTES_MAX);
    const uint32_t hints = json_member(record, 0, "hints");
    uint32_t start = 0;
    for (uint32_t index = 0; json_item(record, hints, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(record, hints, index);
        const uint32_t place = (uint32_t)item_number(record, item, 0);
        const uint32_t size = json_text(record, json_item(record, item, 1), hint, LINE_BYTES_MAX);
        const bool has_width = nodes[json_item(record, item, 2)].kind != JSON_NULL;
        TEST_CHECK(place >= start && place <= bytes);
        if (measured != NULL) {
            blanks_add(measured, &state->widths, &text[start], place - start);
            if (has_width) measured->has_ended = true;
            blanks_add(measured, &state->widths, hint, size);
        } else {
            text_add(record, state, &text[start], place - start);
            if (has_width) {
                hint_add(record, state, hint, size, (uint32_t)item_number(record, item, 2));
            } else {
                text_add(record, state, hint, size);
            }
        }
        if (measured != NULL) state->bytes += size;
        start = place;
    }
    if (measured != NULL) {
        blanks_add(measured, &state->widths, &text[start], bytes - start);
        state->bytes += bytes;
    } else {
        text_add(record, state, &text[start], bytes - start);
    }
}

static void letters_check(const json *record) {
    static char before[LINE_BYTES_MAX];
    static char after[LINE_BYTES_MAX];
    const uint32_t before_bytes = json_text(
        record, json_member(record, 0, "before"), before, LINE_BYTES_MAX);
    const uint32_t after_bytes = json_text(
        record, json_member(record, 0, "after"), after, LINE_BYTES_MAX);
    TEST_CHECK(bk_wrapping_letters_set(&letters, (const uint8_t *)before, before_bytes,
                   (const uint8_t *)after, after_bytes) == BK_OK);
}

// `wrapOnEscapedLineFeeds` only looks at lines that have a quote and a `\n`.
static bool has_escapes(const json *record) {
    static char text[LINE_BYTES_MAX];
    const uint32_t bytes = json_text(record, json_member(record, 0, "text"), text, LINE_BYTES_MAX);
    TEST_CHECK(bytes < LINE_BYTES_MAX);
    text[bytes] = '\0';
    return strchr(text, '"') != NULL && strstr(text, "\\n") != NULL;
}

static void line_check(const json *record) {
    letters_check(record);
    const uint32_t wide = (uint32_t)member_number(record, "wide");
    line_state state = {.cuts = json_member(record, 0, "cuts")};
    state.widths = (bk_wrapping_widths){.narrow = NARROW,
        .wide = member_bool(record, "two") ? 2U * NARROW : wide,
        .control = wide,
        .tab_size = (uint32_t)member_number(record, "tab")};
    const int64_t column = member_number(record, "column");
    const bool is_one_row = nodes[state.cuts].kind == JSON_NULL;
    // Lines that never wrap, and the ones of a letter, do not get here in Monaco.
    if (column < 0) {
        TEST_CHECK(is_one_row);
        return;
    }
    blanks measured = {.width = 0};
    parts_add(record, &state, &measured);
    const uint64_t row_width = (uint64_t)column * NARROW;
    const int64_t indent_number = member_number(record, "indent");
    TEST_CHECK(
        indent_number >= BK_WRAPPING_INDENT_NONE && indent_number <= BK_WRAPPING_INDENT_DEEP);
    const bk_wrapping_indent indent = (bk_wrapping_indent)indent_number;
    const uint64_t start_width = measured.has_text ? bk_wrapping_start_width(&state.widths, indent,
                                                         measured.width, row_width)
                                                   : 0;
    state.options = (bk_wrapping_options){.letters = &letters,
        .row_width = row_width,
        .start_width = start_width,
        .is_keeping_words = member_bool(record, "keep"),
        .is_cutting_escaped = member_bool(record, "escapes") && has_escapes(record)};
    state.wrapping = bk_wrapping_begin(&state.options);
    if (is_one_row) {
        // A cut would look for its place in `null`, and fail.
        parts_add(record, &state, NULL);
        TEST_CHECK(state.cuts_count == 0);
        return;
    }
    parts_add(record, &state, NULL);
    const uint32_t last = json_item(record, state.cuts, state.cuts_count);
    TEST_CHECK(last != JSON_NONE);
    TEST_CHECK(json_item(record, state.cuts, state.cuts_count + 1U) == JSON_NONE);
    TEST_CHECK(item_number(record, last, 0) == state.at);
    TEST_CHECK(state.at == state.bytes);
    // Monaco does not measure the start of a line of one letter, which has no other row.
    if (state.cuts_count > 0)
        TEST_CHECK(member_number(record, "start") * NARROW == (int64_t)start_width);
}

static void the_cuts_of_monaco(void) {
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/wrapping.jsonl", "r");
    TEST_CHECK(file != NULL);
    uint32_t count = 0;
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        line_check(&record);
        count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(count == 1626);
}

static void the_classes_of_letters(void) {
    TEST_CHECK(bk_wrapping_letters_set(&letters, (const uint8_t *)"(\xC2\xA3+", 4,
                   (const uint8_t *)"+ \xE3\x80\x82\xE3\x83\xBC", 8) == BK_OK);
    TEST_CHECK(bk_wrapping_class_of(&letters, '(') == BK_WRAPPING_BEFORE);
    TEST_CHECK(bk_wrapping_class_of(&letters, 0xA3) == BK_WRAPPING_BEFORE);
    TEST_CHECK(bk_wrapping_class_of(&letters, '+') == BK_WRAPPING_AFTER);
    TEST_CHECK(bk_wrapping_class_of(&letters, 0x3002) == BK_WRAPPING_AFTER);
    // Of Kana, whatever the options say.
    TEST_CHECK(bk_wrapping_class_of(&letters, 0x30FC) == BK_WRAPPING_IDEOGRAPHIC);
    TEST_CHECK(bk_wrapping_class_of(&letters, 0x4F55) == BK_WRAPPING_IDEOGRAPHIC);
    TEST_CHECK(bk_wrapping_class_of(&letters, 0x3001) == BK_WRAPPING_NONE);
    TEST_CHECK(bk_wrapping_class_of(&letters, 0x1F388) == BK_WRAPPING_NONE);
    TEST_CHECK(bk_wrapping_class_of(&letters, 'a') == BK_WRAPPING_NONE);
}

static void too_many_letters_are_refused(void) {
    static uint8_t text[(BK_WRAPPING_LETTERS_MAX + 1U) * 2U];
    for (uint32_t at = 0; at < sizeof(text); at += 2) {
        const uint32_t point = 0x100U + (at / 2U);
        text[at] = (uint8_t)(0xC0U | (point >> 6U));
        text[at + 1U] = (uint8_t)(0x80U | (point & 0x3FU));
    }
    const uint32_t bytes = BK_WRAPPING_LETTERS_MAX * 2U;
    TEST_CHECK(bk_wrapping_letters_set(&letters, text, bytes, NULL, 0) == BK_OK);
    // The same ones again take no more room.
    TEST_CHECK(bk_wrapping_letters_set(&letters, text, bytes, text, bytes) == BK_OK);
    TEST_CHECK(bk_wrapping_class_of(&letters, 0x100) == BK_WRAPPING_AFTER);
    TEST_CHECK(bk_wrapping_letters_set(&letters, text, bytes + 2U, NULL, 0) == BK_LIMIT_REACHED);
}

// The stop of a tab after a width that does not fit in 32 bits.
static void a_tab_in_a_very_long_line(void) {
    const bk_wrapping_widths widths = {
        .narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 7};
    const uint64_t tab = 7ULL * NARROW;
    const uint64_t starts[] = {0, 1000, UINT32_MAX, 1ULL << 40U, UINT64_MAX / 4U};
    for (uint32_t at = 0; at < sizeof(starts) / sizeof(starts[0]); at += 1) {
        for (uint64_t width = starts[at]; width < starts[at] + (2U * tab); width += 777) {
            TEST_CHECK(bk_wrapping_letter_width(&widths, '\t', width) == tab - (width % tab));
        }
    }
}

static bool is_same_state(const bk_wrapping *a, const bk_wrapping *b) {
    return a->visible == b->visible && a->width == b->width && a->row_end == b->row_end &&
           a->row_start == b->row_start && a->row_visible == b->row_visible && a->good == b->good &&
           (a->good == 0 ||
               (a->good_visible == b->good_visible && a->good_width == b->good_width)) &&
           a->last == b->last && a->last_class == b->last_class;
}

typedef struct run_case {
    uint8_t text[600];
    uint32_t bytes;
    bk_wrapping_options options;
} run_case;

// Letters of ASCII or of Han, or both, with others in the middle.
static run_case run_case_make(uint32_t seed) {
    static const char *const others[] = {"a", "b", "c", " ", "(", ",", ".", ")", "\\", "n", "\t",
        "\x01", "~", "{", "\"", "\xc3\xa9", "\xe4\xb7\xbf", "\xe3\x80\x82", "\xe3\x81\x82",
        "\xea\x80\x80", "\xf0\x9f\x98\x80"};
    static const char *const han[] = {"\xe4\xb8\x80", "\xe9\xbf\xbf", "\xe5\xad\x97"};
    test_random random = {.state = seed};
    run_case own = {.bytes = 0};
    const uint32_t kinds = seed % 2U == 0 ? 6U : (uint32_t)(sizeof(others) / sizeof(others[0]));
    const uint32_t han_part = seed / 2U % 3U * 48U;
    while (own.bytes + 4U <= sizeof(own.text)) {
        const bool is_han = test_random_next(&random) % 100U < han_part;
        const uint32_t which = test_random_next(&random);
        const char *letter = is_han ? han[which % 3U] : others[which % kinds];
        while (*letter != '\0') {
            own.text[own.bytes] = (uint8_t)*letter;
            own.bytes += 1;
            letter += 1;
        }
    }
    own.options = (bk_wrapping_options){.letters = &letters,
        .row_width = 14ULL + (test_random_next(&random) % 280U),
        .is_keeping_words = seed % 5U == 0};
    return own;
}

// Adds the same letters in both ways, and gives their bytes.
static uint32_t run_add(const run_case *own, bk_wrapping *one, bk_wrapping *many, uint32_t at) {
    const uint8_t *text = &own->text[at];
    const bool is_han = *text >= 0xE4U && *text <= 0xE9U;
    const uint32_t size = is_han ? BK_WRAPPING_HAN_BYTES : 1U;
    const uint32_t width = is_han ? 14U : 7U;
    const bk_wrapping_run run = {
        .text = text, .count = (own->bytes - at) / size, .at = at, .width = width};
    const uint32_t taken = is_han ? bk_wrapping_add_han(many, &own->options, &run)
                                  : bk_wrapping_add_run(many, &own->options, &run);
    TEST_CHECK(taken <= run.count);
    for (uint32_t index = 0; index < taken; index += 1) {
        bk_wrapping_cut cut;
        const bk_wrapping_piece piece = {.at = at + (index * size),
            .point = bk_utf8_point(&text[(size_t)index * size]),
            .visible = width,
            .width = width};
        TEST_CHECK(!bk_wrapping_add(one, &own->options, &piece, &cut));
    }
    return taken * size;
}

static void a_run_is_as_one_by_one(void) {
    TEST_CHECK(bk_wrapping_letters_set(&letters, (const uint8_t *)"({", 2,
                   (const uint8_t *)" ,.)}\xe3\x80\x82", 8) == BK_OK);
    const bk_wrapping_widths widths = {.narrow = 7, .wide = 14, .control = 7, .tab_size = 4};
    uint32_t in_runs = 0;
    for (uint32_t seed = 0; seed < 3000; seed += 1) {
        const run_case own = run_case_make(seed);
        bk_wrapping one = bk_wrapping_begin(&own.options);
        bk_wrapping many = one;
        uint32_t at = 0;
        while (at < own.bytes) {
            const uint32_t taken = run_add(&own, &one, &many, at);
            in_runs += taken;
            at += taken;
            TEST_CHECK(is_same_state(&one, &many));
            if (at == own.bytes) break;
            const uint32_t point = bk_utf8_point(&own.text[at]);
            const uint32_t width = bk_wrapping_letter_width(&widths, point, one.visible);
            const bk_wrapping_piece piece = {
                .at = at, .point = point, .visible = width, .width = width};
            bk_wrapping_cut cut = {.at = 0};
            bk_wrapping_cut other = {.at = 0};
            const bool is_cut = bk_wrapping_add(&one, &own.options, &piece, &cut);
            TEST_CHECK(bk_wrapping_add(&many, &own.options, &piece, &other) == is_cut);
            TEST_CHECK(other.at == cut.at);
            TEST_CHECK(other.width == cut.width);
            at += bk_utf8_letter_bytes(&own.text[at], own.bytes - at);
        }
    }
    TEST_CHECK(in_runs > 1000000);
}

// Each letter of ASCII with a width of its own, some with none, and some that are not known.
static void a_run_with_widths_is_as_one_by_one(void) {
    TEST_CHECK(bk_wrapping_letters_set(&letters, (const uint8_t *)"({", 2,
                   (const uint8_t *)" ,.)}\xe3\x80\x82", 8) == BK_OK);
    uint32_t widths[128];
    for (uint32_t letter = 0; letter < 128; letter += 1) {
        widths[letter] = letter % 11U == 0 ? 0 : 3U + (letter % 9U);
    }
    widths['~'] = UINT32_MAX;
    uint32_t in_runs = 0;
    for (uint32_t seed = 0; seed < 3000; seed += 1) {
        const run_case own = run_case_make(seed);
        bk_wrapping one = bk_wrapping_begin(&own.options);
        bk_wrapping many = one;
        uint32_t at = 0;
        while (at < own.bytes) {
            const bk_wrapping_plain run = {.text = &own.text[at],
                .widths = widths,
                .space = 7,
                .count = own.bytes - at,
                .at = at};
            const uint32_t taken = bk_wrapping_add_plain(&many, &own.options, &run);
            in_runs += taken;
            const uint32_t stop = at + taken;
            bk_wrapping_cut cut = {.at = 0};
            bk_wrapping_cut other = {.at = 0};
            for (; at < stop; at += 1) {
                const uint8_t letter = own.text[at];
                TEST_CHECK(letter >= ' ' && letter < '~');
                TEST_CHECK(own.text[at + 1U] < 0x80U);
                const uint32_t width = letter == ' ' ? 7U : widths[letter];
                const bk_wrapping_piece piece = {
                    .at = at, .point = letter, .visible = width, .width = width};
                TEST_CHECK(!bk_wrapping_add(&one, &own.options, &piece, &cut));
            }
            TEST_CHECK(is_same_state(&one, &many));
            const uint32_t point = bk_utf8_point(&own.text[at]);
            const bool is_plain = point > ' ' && point < '~';
            const uint32_t width = is_plain ? widths[point] : 7U;
            const bk_wrapping_piece piece = {
                .at = at, .point = point, .visible = width, .width = width};
            const bool is_cut = bk_wrapping_add(&one, &own.options, &piece, &cut);
            TEST_CHECK(bk_wrapping_add(&many, &own.options, &piece, &other) == is_cut);
            TEST_CHECK(other.at == cut.at);
            at += bk_utf8_letter_bytes(&own.text[at], own.bytes - at);
        }
    }
    TEST_CHECK(in_runs > 300000);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_cuts_of_monaco),
        TEST_CASE(the_classes_of_letters),
        TEST_CASE(too_many_letters_are_refused),
        TEST_CASE(a_tab_in_a_very_long_line),
        TEST_CASE(a_run_is_as_one_by_one),
        TEST_CASE(a_run_with_widths_is_as_one_by_one),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
