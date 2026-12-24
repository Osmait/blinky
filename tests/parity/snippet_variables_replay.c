// Plays what `oracle/snippet-variables.mjs` recorded: snippets with variables, with the text, the
// clipboard and the time that Monaco had, and the names in paths.
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/path_name.h"
#include "edit/snippet.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "edit/snippet_variables.h"
#include "edit/snippet_world.h"
#include "edit/spots.h"
#include "json.h"
#include "rules/names.h"
#include "test.h"
#include "text/document.h"
#include "text/reader.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 17U)
#define NODES_MAX (1U << 10U)
#define TEXT_BYTES_MAX (1U << 15U)

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

typedef struct player {
    json record;
    uint32_t line;
    uint32_t failures;
    uint32_t paths;
    uint32_t snippets;
} player;

static void player_check(player *self, const char *what, bk_name got, bk_name expected) {
    const bool is_same = got.size == expected.size &&
                         (got.size == 0 || memcmp(got.text, expected.text, got.size) == 0);
    if (is_same) return;
    self->failures += 1;
    if (self->failures > 20) return;
    (void)fprintf(stderr, "line %" PRIu32 ", %s:\n  got      [%.*s]\n  expected [%.*s]\n",
        self->line, what, (int)got.size, (const char *)got.text, (int)expected.size,
        (const char *)expected.text);
}

static bk_name string_at(const player *self, uint32_t node, char *to) {
    TEST_CHECK(node != JSON_NONE);
    const uint32_t size = json_text(&self->record, node, to, TEXT_BYTES_MAX - 1U);
    TEST_CHECK(size < TEXT_BYTES_MAX);
    to[size] = 0;
    return (bk_name){.text = (const uint8_t *)to, .size = size};
}

static int64_t integer_at(const player *self, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(node != JSON_NONE);
    TEST_CHECK(json_integer(&self->record, node, &value));
    return value;
}

static uint32_t member(const player *self, const char *key) {
    return json_member(&self->record, 0, key);
}

static void play_path(player *self) {
    static char path_text[TEXT_BYTES_MAX];
    static char expected[TEXT_BYTES_MAX];
    const bk_name path = string_at(self, member(self, "path"), path_text);
    for (uint32_t is_windows = 0; is_windows < 2; is_windows += 1) {
        const uint32_t both = member(self, is_windows == 1 ? "win32" : "posix");
        player_check(self, "base", bk_path_base(path, is_windows == 1),
            string_at(self, json_item(&self->record, both, 0), expected));
        player_check(self, "folder", bk_path_folder(path, is_windows == 1),
            string_at(self, json_item(&self->record, both, 1), expected));
    }
    self->paths += 1;
}

static bk_spot spot_at(const player *self, const bk_reader *reader, uint32_t index) {
    const uint32_t node = json_item(&self->record, member(self, "selection"), index);
    return bk_spot_at(reader, (uint64_t)integer_at(self, node));
}

// The core has `\n` for every line break in a text that it writes, and Monaco leaves that for the
// model. So both are compared with the breaks that the text of the document gets.
static bk_name inside(uint8_t *text, uint32_t size) {
    uint32_t write = 0;
    for (uint32_t at = 0; at < size; at += 1) {
        const bool is_pair = text[at] == '\r' && at + 1U < size && text[at + 1U] == '\n';
        if (is_pair) continue;
        text[write] = text[at] == '\r' ? (uint8_t)'\n' : text[at];
        write += 1;
    }
    return (bk_name){.text = text, .size = write};
}

static void play_snippet(player *self) {
    static char text[TEXT_BYTES_MAX];
    static char clipboard[TEXT_BYTES_MAX];
    static char zone[TEXT_BYTES_MAX];
    static char source[TEXT_BYTES_MAX];
    static char expected[TEXT_BYTES_MAX];
    static uint8_t made[TEXT_BYTES_MAX];
    snippet_world world;
    bk_snippet_room *room = snippet_room_open((bk_snippet_limits){1024, 1U << 17U});
    (void)string_at(self, member(self, "text"), text);
    snippet_world_open(&world, text);
    const bk_reader reader = bk_document_reader(world.document);
    bk_snippet_values values = {.path = snippet_name("/foo/files/text.txt"),
        .relative_path = snippet_name("files/text.txt"),
        .workspace_name = snippet_name("work"),
        .workspace_folder = snippet_name("/home/work"),
        .timezone = string_at(self, member(self, "zone"), zone),
        .time_ms = integer_at(self, member(self, "time")),
        .offset_minutes = (int32_t)integer_at(self, member(self, "offset")),
        .has_time = true};
    const uint32_t clip = member(self, "clipboard");
    if (self->record.nodes[clip].kind == JSON_STRING) {
        values.clipboard = string_at(self, clip, clipboard);
    }
    const bool is_spreading = self->record.nodes[member(self, "spread")].kind == JSON_TRUE;
    world.editor.settings.multi_paste = is_spreading ? BK_PASTE_SPREAD : BK_PASTE_FULL;
    const bk_snippet_place place = {.editor = &world.editor,
        .values = &values,
        .selection = {.anchor = spot_at(self, &reader, 0), .place = spot_at(self, &reader, 1)},
        .index = (uint32_t)integer_at(self, member(self, "index")),
        .count = (uint32_t)integer_at(self, member(self, "count"))};
    const uint32_t root = bk_snippet_parse(room, string_at(self, member(self, "template"), source),
        (bk_snippet_final){.is_inserted = true});
    const bk_snippet_front front = bk_snippet_front_open();
    bk_snippet_variables(room, &place, root, 0, &front);
    TEST_CHECK(room->result == BK_OK);
    snippet_check(room, root);
    const uint32_t size = bk_snippet_write(room, root, NULL);
    TEST_CHECK(size <= sizeof(made));
    (void)bk_snippet_write(room, root, made);
    const uint32_t expected_size = string_at(self, member(self, "result"), expected).size;
    player_check(self, source, inside(made, size), inside((uint8_t *)expected, expected_size));
    snippet_world_close(&world);
    self->snippets += 1;
}

static void recorded_variables(void) {
    static player self;
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/snippet-variables.jsonl", "re");
    TEST_CHECK(file != NULL);
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        self.line += 1;
        self.record = (json){.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self.record));
        if (member(&self, "path") != JSON_NONE) {
            play_path(&self);
        } else {
            play_snippet(&self);
        }
    }
    TEST_CHECK(fclose(file) == 0);
    (void)printf("%" PRIu32 " paths, %" PRIu32 " snippets, %" PRIu32 " failures\n", self.paths,
        self.snippets, self.failures);
    TEST_CHECK(self.paths == 3000);
    TEST_CHECK(self.snippets == 6000);
    TEST_CHECK(self.failures == 0);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(recorded_variables)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
