// Plays what `oracle/brackets.mjs` recorded: what Monaco answers about the brackets of the texts of
// its tests, and of random sessions of edits, over the line colours of small languages.
#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/brackets.h"
#include "edit/brackets_kept.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "json.h"
#include "language/bracket_find.h"
#include "language/bracket_guides.h"
#include "language/bracket_match.h"
#include "language/bracket_pairs.h"
#include "parity/grammar_record.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <inttypes.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 20U)
#define NODES_MAX (1U << 18U)
#define TEXT_BYTES_MAX (1U << 15U)
#define ANSWER_MAX 40000U
#define TOKENS_MAX 4096U
#define LINES_MAX 2048U
#define CURSORS_MAX 16U
#define FOUND_MAX 2000U

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

typedef struct answer {
    int64_t numbers[ANSWER_MAX];
    uint32_t count;
} answer;

typedef struct player {
    json record;
    uint32_t line;
    uint32_t step;
    uint32_t answers;
    uint32_t left_out; // Asked before Monaco had the tokens.
    uint32_t failures;
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    void *place;
    uint64_t place_bytes;
    bk_colours colours;
    bk_editor editor;
    bk_brackets slow; // It never has the tree.
    bk_bracket_pairs pairs;
    bk_bracket_match match;
    bk_token given[TOKENS_MAX];
    uint32_t line_first[LINES_MAX];
    bool is_done;  // Monaco had the tokens of every line.
    bool is_plain; // Or it did not need them.
} player;

// Reading the record -----------------------------------------------------------------------------

static uint32_t item(const player *self, uint32_t list, uint32_t at) {
    const uint32_t node = json_item(&self->record, list, at);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

static int64_t number(const player *self, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, item(self, list, at), &value));
    return value;
}

static uint32_t byte(const player *self, uint32_t list, uint32_t at) {
    const int64_t value = number(self, list, at);
    TEST_CHECK(value >= 0 && value < UINT32_MAX);
    return (uint32_t)value;
}

static const char *text_of(const player *self, uint32_t node, uint32_t *size) {
    static char text[TEXT_BYTES_MAX];
    *size = json_text(&self->record, node, text, TEXT_BYTES_MAX - 1U);
    TEST_CHECK(*size < TEXT_BYTES_MAX);
    text[*size] = 0;
    return text;
}

static void put(answer *to, int64_t value) {
    TEST_CHECK(to->count < ANSWER_MAX);
    to->numbers[to->count] = value;
    to->count += 1;
}

static void put_at(answer *to, bk_bracket_at at) {
    put(to, at.start);
    put(to, at.end);
}

static void put_place(answer *to, uint32_t place) {
    put(to, place == BK_INDEX_NONE ? -1 : (int64_t)place);
}

static void answer_check(player *self, const char *what, const answer *got, uint32_t expected) {
    self->answers += 1;
    const uint32_t count = self->record.nodes[expected].count;
    bool is_same = count == got->count;
    uint32_t node = expected + 1U;
    for (uint32_t index = 0; index < count && is_same; index += 1) {
        int64_t value = 0;
        TEST_CHECK(json_integer(&self->record, node, &value));
        is_same = value == got->numbers[index];
        node = self->record.nodes[node].next;
    }
    if (is_same) return;
    self->failures += 1;
    if (self->failures > 20) return;
    (void)fprintf(stderr, "line %" PRIu32 ", step %" PRIu32 ", %s:\n  got     ", self->line,
        self->step, what);
    for (uint32_t index = 0; index < got->count && index < 60U; index += 1) {
        (void)fprintf(stderr, " %" PRId64, got->numbers[index]);
    }
    const json_node *list = &self->record.nodes[expected];
    (void)fprintf(stderr, "\n  expected %.*s\n", (int)(list->end - list->start),
        &self->record.text[list->start]);
}

// The text and its editor ------------------------------------------------------------------------

static void make(player *self, bk_arena *arena) {
    const bk_colours_limits limits = {
        .lines_max = LINES_MAX, .tokens_max = 1024, .command_lines = LINES_MAX};
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = 64,
        .text_bytes_max = 256,
        .undo_groups_max = 32,
        .undo_selections_max = 256,
        .line_bytes_max = TEXT_BYTES_MAX,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 8,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = 2,
            .is_merging_overlaps = true}};
    self->editor = bk_editor_create(arena, &options);
    self->colours = bk_colours_create(arena, self->languages, &limits);
    self->slow = bk_brackets_create(arena, TEXT_BYTES_MAX);
    self->pairs = bk_bracket_pairs_create(arena, self->languages, TEXT_BYTES_MAX);
    self->match = (bk_bracket_match){.selections = bk_arena_take(arena,
                                         sizeof(bk_selection) * CURSORS_MAX, alignof(bk_selection)),
        .count_max = CURSORS_MAX};
}

static void open(player *self) {
    static blk_grammar grammars[GRAMMAR_RECORDS];
    const blk_grammar *pointers[GRAMMAR_RECORDS];
    const uint32_t list = json_member(&self->record, 0, "languages");
    const uint32_t count = self->record.nodes[list].count;
    TEST_CHECK(count <= GRAMMAR_RECORDS);
    for (uint32_t index = 0; index < count; index += 1) {
        pointers[index] = &grammars[index];
        grammar_record_read(&self->record, item(self, list, index), index, &grammars[index]);
    }
    self->memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, pointers, count, &self->languages) == BK_OK);
    uint32_t size = 0;
    const char *text = text_of(self, json_member(&self->record, 0, "text"), &size);
    self->document = app_document(&self->memory, text, TEXT_BYTES_MAX);
    bk_arena arena = bk_arena_measure();
    make(self, &arena);
    self->place_bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->place_bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->place_bytes);
    make(self, &arena);
    bk_arena_seal(&arena);
    bk_colours_open(&self->colours, self->document, 0);
    bk_editor_language(&self->editor, self->languages, 0);
    bk_brackets_language(&self->slow, self->languages, 0);
    self->editor.tokens = (bk_tokens){
        .source = BK_TOKENS_COLOURS, .colours = &self->colours, .is_complete = true};
    const uint32_t tab = json_member(&self->record, 0, "tab");
    int64_t tab_size = 4;
    if (tab != JSON_NONE) TEST_CHECK(json_integer(&self->record, tab, &tab_size));
    const bk_bracket_text_of of = {.document = self->document,
        .language = 0,
        .tokens = &self->editor.tokens,
        .tab_size = (uint32_t)tab_size};
    TEST_CHECK(bk_bracket_pairs_open(&self->pairs, &of) == BK_OK);
    bk_brackets_index_set(&self->editor.brackets, &self->pairs.index);
    self->is_done = true;
    self->is_plain = false;
}

static void close(player *self) {
    bk_bracket_pairs_close(&self->pairs);
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->place_bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

// The tokens that a test of Monaco gave to each line.
static void play_tokens(player *self, uint32_t lines) {
    uint32_t count = 0;
    const uint32_t lines_count = self->record.nodes[lines].count;
    TEST_CHECK(lines_count < LINES_MAX);
    for (uint32_t line = 0; line < lines_count; line += 1) {
        self->line_first[line] = count;
        const uint32_t list = item(self, lines, line);
        for (uint32_t at = 0; at < self->record.nodes[list].count; at += 3) {
            TEST_CHECK(count < TOKENS_MAX);
            self->given[count] = (bk_token){.start = byte(self, list, at),
                .kind = byte(self, list, at + 1U),
                .language = byte(self, list, at + 2U),
                .has_brackets = true};
            count += 1;
        }
    }
    self->line_first[lines_count] = count;
    self->is_plain = true;
    for (uint32_t at = 0; at < count; at += 1) {
        if (self->given[at].kind != BK_CODE_PLAIN) self->is_plain = false;
    }
    self->editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self->document->version,
        .tokens = self->given,
        .line_first = self->line_first,
        .lines_count = lines_count,
        .is_complete = true};
    bk_bracket_pairs_reset(&self->pairs, 0, &self->editor.tokens);
}

// As the app does when it has nothing else to do, and `forceTokenization` of Monaco.
static void read_all(player *self) {
    uint32_t lines = UINT32_MAX;
    if (self->editor.tokens.source == BK_TOKENS_COLOURS) {
        TEST_CHECK(bk_colours_run(&self->colours, &lines));
    }
    lines = UINT32_MAX;
    TEST_CHECK(bk_bracket_pairs_run(&self->pairs, &lines));
}

// The questions ----------------------------------------------------------------------------------

static bool ask_place(player *self, const char *name, uint32_t step, answer *got) {
    const uint32_t place = byte(self, step, 1);
    bk_bracket_pair pair;
    bk_bracket_at at;
    if (strcmp(name, "match") == 0 || strcmp(name, "around") == 0) {
        const bool is_found = name[0] == 'm'
                                  ? bk_bracket_find_match(&self->pairs, place, &pair)
                                  : bk_bracket_find_enclosing(&self->pairs, place, &pair);
        if (!is_found) return true;
        put_at(got, pair.open);
        put_at(got, pair.close);
        return true;
    }
    if (strcmp(name, "previous") == 0) {
        if (bk_bracket_find_previous(&self->pairs, place, &at)) put_at(got, at);
        return true;
    }
    if (strcmp(name, "next") != 0) return false;
    if (bk_bracket_find_next(&self->pairs, place, &at)) put_at(got, at);
    return true;
}

// What typing asks: the same with the tree and without it.
static void ask_typing(player *self, bool is_up, uint32_t step, answer *got) {
    uint32_t size = 0;
    const char *text = text_of(self, item(self, step, 1), &size);
    const uint32_t place = byte(self, step, 2);
    const uint32_t name = bk_names_find(
        &self->languages->names, (bk_name){.text = (const uint8_t *)text, .size = size});
    const bk_reader reader = bk_document_reader(self->document);
    self->editor.tokens.is_complete = self->is_done;
    answer answers[2];
    for (uint32_t which = 0; which < 2U; which += 1) {
        bk_brackets *brackets = which == 0 ? &self->editor.brackets : &self->slow;
        answers[which].count = 0;
        bk_tokens_ask ask = {
            .tokens = &self->editor.tokens, .document = self->document, .lines = LINES_MAX};
        uint64_t open_at = 0;
        bool is_found = false;
        if (name != BK_NAME_NONE && is_up) {
            is_found = bk_brackets_open_of(brackets, &reader, &ask, name, place, &open_at);
        } else if (name != BK_NAME_NONE) {
            is_found = bk_brackets_unmatched_after(
                brackets, &reader, &ask, name, place, &(bk_brackets_last){.is_known = false});
        }
        if (!is_up) put(&answers[which], is_found ? 1 : 0);
        if (is_up && is_found) put(&answers[which], (int64_t)open_at);
    }
    TEST_CHECK(answers[0].count == answers[1].count);
    TEST_CHECK(answers[0].count == 0 || answers[0].numbers[0] == answers[1].numbers[0]);
    for (uint32_t at = 0; at < answers[0].count; at += 1) put(got, answers[0].numbers[at]);
}

static void ask_marks(player *self, uint32_t step, answer *got) {
    static bk_bracket_mark marks[FOUND_MAX];
    bk_bracket_found_marks found = {.marks = marks, .max = FOUND_MAX};
    const bk_bracket_range range = {.start = byte(self, step, 1), .end = byte(self, step, 2)};
    bk_bracket_find_marks(&self->pairs, range, byte(self, step, 3) == 1U, &found);
    TEST_CHECK(!found.has_more);
    for (uint32_t index = 0; index < found.count; index += 1) {
        put_at(got, marks[index].at);
        put(got, marks[index].level);
        put(got, marks[index].level_same);
        put(got, marks[index].is_unexpected ? 1 : 0);
    }
}

static void ask_pairs(player *self, uint32_t step, answer *got) {
    static bk_bracket_pair pairs[FOUND_MAX];
    bk_bracket_found_pairs found = {.pairs = pairs, .max = FOUND_MAX};
    const bk_bracket_range range = {.start = byte(self, step, 1), .end = byte(self, step, 2)};
    bk_bracket_find_pairs(&self->pairs, range, &found);
    TEST_CHECK(!found.has_more);
    for (uint32_t index = 0; index < found.count; index += 1) {
        const bk_bracket_pair *pair = &pairs[index];
        put_at(got, pair->open);
        put(got, pair->is_closed ? (int64_t)pair->close.start : -1);
        put(got, pair->is_closed ? (int64_t)pair->close.end : -1);
        put(got, pair->end);
        put(got, pair->level);
        put(got, pair->level_same);
    }
}

static void ask_guides(player *self, uint32_t step, answer *got) {
    static bk_bracket_pair pairs[FOUND_MAX];
    static bk_bracket_guide guides[FOUND_MAX * 4U];
    bk_bracket_found_pairs room = {.pairs = pairs, .max = FOUND_MAX};
    bk_bracket_found_guides found = {.guides = guides, .max = FOUND_MAX * 4U};
    const int64_t active = number(self, step, 3);
    const uint32_t across = byte(self, step, 6);
    const bk_bracket_guides_options options = {.line_first = byte(self, step, 1),
        .line_last = byte(self, step, 2),
        .active = active < 0 ? BK_INDEX_NONE : (uint32_t)active,
        .has_inactive = byte(self, step, 4) == 1U,
        .highlights_active = byte(self, step, 5) == 1U,
        .across = (bk_bracket_across)across,
        .by_kind = byte(self, step, 7) == 1U};
    bk_bracket_guides(&self->pairs, &options, &room, &found);
    TEST_CHECK(!found.has_more);
    for (uint32_t index = 0; index < found.count; index += 1) {
        const bk_bracket_guide *guide = &guides[index];
        put(got, guide->line);
        put(got, guide->visible == 0 ? -1 : (int64_t)guide->visible);
        put_place(got, guide->from);
        put_place(got, guide->to);
        put_place(got, guide->after);
        put_place(got, guide->before);
        put(got, guide->level % 30U);
        put(got, guide->is_across ? 1 : 0);
        put(got, guide->is_across && guide->is_top ? 1 : 0);
        put(got, guide->is_active ? 1 : 0);
    }
}

// The commands -----------------------------------------------------------------------------------

static uint32_t byte_of(const player *self, bk_spot spot) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_line_start(&reader, spot.line).of[BK_SUM_BYTES] + spot.column;
}

static bk_spot spot_of(const player *self, uint32_t at) {
    const bk_reader reader = bk_document_reader(self->document);
    const bk_line line = {bk_reader_place(&reader, (bk_byte){at}).of[BK_SUM_BREAKS]};
    return (bk_spot){.line = line, .column = at - bk_line_start(&reader, line).of[BK_SUM_BYTES]};
}

static void put_selections(player *self, answer *got) {
    bk_selection selections[CURSORS_MAX];
    const uint32_t count = bk_editor_selections(&self->editor, selections, CURSORS_MAX);
    TEST_CHECK(count <= CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        put(got, byte_of(self, selections[index].anchor));
        put(got, byte_of(self, selections[index].place));
    }
}

static void select_all(player *self, uint32_t list) {
    bk_selection selections[CURSORS_MAX];
    const uint32_t count = self->record.nodes[list].count / 2U;
    TEST_CHECK(count > 0 && count <= CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        selections[index].anchor = spot_of(self, byte(self, list, 2U * index));
        selections[index].place = spot_of(self, byte(self, list, (2U * index) + 1U));
    }
    // From one cursor, as `oracle/brackets.mjs` does.
    TEST_CHECK(bk_editor_select(&self->editor, selections, 1).result == BK_OK);
    TEST_CHECK(bk_editor_select(&self->editor, selections, count).result == BK_OK);
}

static void play_show(player *self, uint32_t step) {
    static answer got;
    got.count = 0;
    read_all(self);
    bk_bracket_shown shown[BK_BRACKET_SHOWN_MAX];
    const uint32_t show = byte(self, step, 1);
    const uint32_t count = bk_bracket_match_show(
        &self->pairs, &self->editor, (bk_bracket_show)show, shown);
    for (uint32_t index = 0; index < count; index += 1) {
        put_at(&got, shown[index].open);
        put_at(&got, shown[index].close);
        put(&got, shown[index].has_ruler ? 1 : 0);
    }
    answer_check(self, "show", &got, item(self, step, 2));
    TEST_CHECK(
        bk_bracket_match_show(&self->pairs, &self->editor, BK_BRACKET_SHOW_NEVER, shown) == 0);
}

static void play_text(player *self, const char *text, uint32_t size) {
    static char own[TEXT_BYTES_MAX];
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t own_bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(own_bytes < TEXT_BYTES_MAX);
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)own, own_bytes) == own_bytes);
    if (own_bytes == size && memcmp(own, text, size) == 0) return;
    self->failures += 1;
    if (self->failures <= 20U) {
        (void)fprintf(stderr,
            "line %" PRIu32 ", step %" PRIu32 ", the text is\n%.*s\nand not\n%s\n", self->line,
            self->step, (int)own_bytes, own, text);
    }
    // What comes after is about the other text.
    app_edit(self->document, 0, own_bytes, text);
}

static bool play_command(player *self, const char *name, uint32_t step) {
    static const char *const names[] = {"jump", "select", "inside", "remove"};
    static answer got;
    for (uint32_t what = 0; what < 4U; what += 1) {
        if (strcmp(name, names[what]) != 0) continue;
        const uint64_t version = self->document->version;
        const bk_done done = bk_bracket_match_do(
            &self->match, &self->pairs, &self->editor, (bk_bracket_do)what);
        TEST_CHECK(done.result == BK_OK || done.result == BK_NOTHING_TO_DO);
        got.count = 0;
        put_selections(self, &got);
        answer_check(self, name, &got, item(self, step, 1));
        if (what != BK_BRACKET_REMOVE) {
            TEST_CHECK(self->document->version == version);
            return true;
        }
        uint32_t size = 0;
        const char *text = text_of(self, item(self, step, 2), &size);
        play_text(self, text, size);
        return true;
    }
    return false;
}

// The steps --------------------------------------------------------------------------------------

static void play_step(player *self, uint32_t step) {
    char name[16];
    const uint32_t name_bytes = json_text(
        &self->record, item(self, step, 0), name, sizeof(name) - 1U);
    TEST_CHECK(name_bytes < sizeof(name));
    name[name_bytes] = 0;
    if (strcmp(name, "tokens") == 0) {
        play_tokens(self, item(self, step, 1));
        return;
    }
    if (strcmp(name, "done") == 0) {
        self->is_done = byte(self, step, 1) == 1U;
        return;
    }
    if (strcmp(name, "edit") == 0) {
        uint32_t size = 0;
        const uint32_t start = byte(self, step, 1);
        const char *text = text_of(self, item(self, step, 3), &size);
        app_edit(self->document, start, start + byte(self, step, 2), text);
        return;
    }
    if (strcmp(name, "set") == 0) {
        select_all(self, item(self, step, 1));
        return;
    }
    if (strcmp(name, "show") == 0) {
        play_show(self, step);
        return;
    }
    if (play_command(self, name, step)) return;
    static answer got;
    got.count = 0;
    read_all(self);
    const uint32_t expected = item(self, step, self->record.nodes[step].count - 1U);
    if (!self->is_done && !self->is_plain && strcmp(name, "unmatched") != 0) {
        self->left_out += 1;
        return;
    }
    if (strcmp(name, "up") == 0 || strcmp(name, "unmatched") == 0) {
        ask_typing(self, name[1] == 'p', step, &got);
    } else if (strcmp(name, "marks") == 0) {
        ask_marks(self, step, &got);
    } else if (strcmp(name, "pairs") == 0) {
        ask_pairs(self, step, &got);
    } else if (strcmp(name, "guides") == 0) {
        ask_guides(self, step, &got);
    } else {
        TEST_CHECK(ask_place(self, name, step, &got));
    }
    answer_check(self, name, &got, expected);
}

static void play_file(player *self, const char *path) {
    FILE *file = fopen(path, "re");
    TEST_CHECK(file != NULL);
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        self->line += 1;
        self->record = (json){.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self->record));
        open(self);
        const uint32_t steps = json_member(&self->record, 0, "steps");
        TEST_CHECK(steps != JSON_NONE);
        uint32_t step = steps + 1U;
        for (self->step = 0; self->step < self->record.nodes[steps].count; self->step += 1) {
            play_step(self, step);
            step = self->record.nodes[step].next;
        }
        close(self);
    }
    TEST_CHECK(fclose(file) == 0);
    (void)printf("%" PRIu32 " texts, %" PRIu32 " answers, %" PRIu32 " left out, %" PRIu32
                 " different\n",
        self->line, self->answers, self->left_out, self->failures);
}

static void the_brackets_are_those_of_monaco(void) {
    static player self;
    play_file(&self, TEST_PARITY_FOLDER "/recorded/brackets.jsonl");
    TEST_CHECK(self.failures == 0);
}

// With files, only those.
int main(int argc, char **argv) {
    static player self;
    for (int32_t index = 1; index < argc; index += 1) play_file(&self, argv[index]);
    if (argc > 1) return self.failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    static const test_case cases[] = {TEST_CASE(the_brackets_are_those_of_monaco)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
