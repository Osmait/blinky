// Plays what `oracle/guides.mjs` recorded: the guides that Monaco paints in the rows of a view,
// with wrapping, hidden lines and hints. It only uses what an app has.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "test.h"
#include "text/app.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 18U)
#define NODES_MAX (1U << 16U)
#define TEXT_BYTES_MAX (1U << 14U)
#define GUIDES_MAX 4096U
#define NUMBERS_OF_GUIDE 6U
#define NARROW 8U
#define LEVELS 30U // Monaco has colours for so many.

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

typedef struct player {
    json record;
    uint32_t line;
    uint32_t failures;
    uint32_t guides;
    view_world world;
    blk_languages *languages;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
} player;

static uint32_t item(const player *self, uint32_t list, uint32_t at) {
    const uint32_t node = json_item(&self->record, list, at);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

static uint32_t number(const player *self, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, node, &value));
    TEST_CHECK(value >= 0 && value <= UINT32_MAX);
    return (uint32_t)value;
}

static uint32_t number_at(const player *self, uint32_t list, uint32_t at) {
    return number(self, item(self, list, at));
}

static uint32_t member(const player *self, const char *name) {
    const uint32_t node = json_member(&self->record, 0, name);
    TEST_CHECK(node != JSON_NONE);
    return node;
}

static uint64_t place_of(const player *self, uint32_t line, uint32_t byte) {
    const blk_text *text = blk_document_text(self->world.document);
    uint64_t start = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_text_line(text, line, &start, &end) == BLK_OK);
    TEST_CHECK(start + byte <= end);
    return start + byte;
}

static void open(player *self) {
    static char text[TEXT_BYTES_MAX];
    static blk_grammar grammar;
    const uint32_t size = json_text(&self->record, member(self, "text"), text, sizeof(text) - 1U);
    TEST_CHECK(size < sizeof(text));
    text[size] = '\0';
    blk_view_settings settings = view_world_settings();
    settings.width = 2000;
    settings.height = 4000;
    settings.bar_width = 0;
    const uint32_t column = number(self, member(self, "column"));
    settings.wrap = column > 0 ? BLK_WRAP_COLUMN : BLK_WRAP_OFF;
    settings.wrap_column = column;
    settings.wrap_indent = number(self, member(self, "wrap"));
    view_world_open(&self->world, text, &settings);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    grammar_record_read(&self->record, item(self, member(self, "languages"), 0), 0, &grammar);
    const blk_grammar *const grammars[] = {&grammar};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = allocator,
        .languages = self->languages,
        .document = self->world.document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = allocator,
        .colours = self->colours,
        .document = self->world.document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .allocator = allocator,
        .languages = self->languages,
        .document = self->world.document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    blk_editor *editor = self->world.editor;
    const blk_editor_settings edits = {.size = sizeof(edits),
        .tab_size = number(self, member(self, "tab")),
        .indent_size = number(self, member(self, "indent"))};
    TEST_CHECK(blk_editor_language_set(editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(editor, self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(editor, self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_settings_set(editor, &edits) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self->colours, UINT32_MAX) == 1);
    TEST_CHECK(blk_document_brackets_run(self->brackets, UINT32_MAX) == 1);
    TEST_CHECK(blk_document_indents_run(self->indents, UINT32_MAX) == 1);
}

static void items_add(player *self) {
    static char letters[64];
    const uint32_t hints = member(self, "hints");
    for (uint32_t at = 0; at < self->record.nodes[hints].count; at += 1) {
        const uint32_t hint = item(self, hints, at);
        const uint32_t size = json_text(
            &self->record, item(self, hint, 3), letters, sizeof(letters));
        TEST_CHECK(size > 0 && size < sizeof(letters));
        const uint64_t place = place_of(self, number_at(self, hint, 0), number_at(self, hint, 1));
        const blk_hint made = {.size = sizeof(made),
            .start = place,
            .end = place,
            .is_after = number_at(self, hint, 2),
            .text = {.text = (const uint8_t *)letters, .text_bytes = size}};
        blk_mark added;
        TEST_CHECK(blk_view_hint_add(self->world.view, &made, &added) == BLK_OK);
    }
    const uint32_t hidden = member(self, "hidden");
    for (uint32_t at = 0; at < self->record.nodes[hidden].count; at += 1) {
        const uint32_t lines = item(self, hidden, at);
        TEST_CHECK(blk_view_lines_hide(self->world.view, number_at(self, lines, 0),
                       number_at(self, lines, 1)) == BLK_OK);
    }
}

static void close(player *self) {
    blk_editor *editor = self->world.editor;
    TEST_CHECK(blk_editor_indents_set(editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_indents_destroy(self->indents);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    blk_languages_destroy(self->languages);
    view_world_close(&self->world);
}

static bool guide_is(const player *self, const blk_guide *guide, uint32_t list, uint32_t first) {
    const uint32_t numbers[NUMBERS_OF_GUIDE] = {guide->row, guide->kind, guide->level % LEVELS,
        guide->is_active, (uint32_t)(guide->x / NARROW), (uint32_t)(guide->width / NARROW)};
    for (uint32_t at = 0; at < NUMBERS_OF_GUIDE; at += 1) {
        if (numbers[at] != number_at(self, list, first + at)) return false;
    }
    return guide->x % NARROW == 0 && guide->width % NARROW == 0;
}

static void ask_play(player *self, uint32_t which, uint32_t ask) {
    static blk_guide found[GUIDES_MAX];
    const uint64_t cursor = place_of(self, number_at(self, ask, 0), number_at(self, ask, 1));
    const blk_selection there = {.anchor = cursor, .cursor = cursor};
    TEST_CHECK(blk_editor_select(self->world.editor, &there, 1, NULL) == BLK_OK);
    blk_guides guides = {.size = sizeof(guides),
        .flags = number_at(self, ask, 4),
        .row_first = number_at(self, ask, 2),
        .rows_count = number_at(self, ask, 3),
        .guides = found,
        .guides_max = GUIDES_MAX};
    TEST_CHECK(blk_view_guides(self->world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.has_more == 0 && guides.is_guess == 0);
    const uint32_t list = item(self, ask, 5);
    const uint32_t numbers = self->record.nodes[list].count;
    bool is_same = numbers == guides.guides_count * NUMBERS_OF_GUIDE;
    for (uint32_t at = 0; at < guides.guides_count && is_same; at += 1) {
        is_same = guide_is(self, &found[at], list, at * NUMBERS_OF_GUIDE);
    }
    self->guides += guides.guides_count;
    if (is_same) return;
    self->failures += 1;
    if (self->failures > 10) return;
    (void)fprintf(stderr, "line %" PRIu32 ", ask %" PRIu32 ":\n  got      ", self->line, which);
    for (uint32_t at = 0; at < guides.guides_count; at += 1) {
        const blk_guide *one = &found[at];
        (void)fprintf(stderr,
            "%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu64 ",%" PRIu64 " ", one->row,
            one->kind, one->level, one->is_active, one->x / NARROW, one->width / NARROW);
    }
    const json_node *text = &self->record.nodes[ask];
    (void)fprintf(stderr, "\n  expected %.*s\n", (int)(text->end - text->start),
        &self->record.text[text->start]);
}

static const char *file_name = TEST_SOURCE_FOLDER "/parity/recorded/guides.jsonl";

static void as_in_monaco(void) {
    static player self;
    self = (player){.line = 0};
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        const size_t size = strlen(record_text);
        TEST_CHECK(record_text[size - 1U] == '\n');
        self.record = (json){.text = record_text,
            .text_bytes = (uint32_t)size,
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self.record));
        self.line += 1;
        open(&self);
        items_add(&self);
        while (blk_view_step(self.world.view) == 0) {
        }
        const uint32_t asks = member(&self, "asks");
        for (uint32_t at = 0; at < self.record.nodes[asks].count; at += 1) {
            ask_play(&self, at, item(&self, asks, at));
        }
        close(&self);
    }
    TEST_CHECK(fclose(file) == 0);
    (void)printf("%u texts with %u guides, %u asks wrong\n", self.line, self.guides, self.failures);
    TEST_CHECK(self.line > 0 && self.failures == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
