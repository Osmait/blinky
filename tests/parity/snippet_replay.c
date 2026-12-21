// Plays what `oracle/snippets.mjs` recorded: templates of snippets with the trees that Monaco makes
// of them, and texts in another case.
#include "base/result.h"
#include "edit/snippet.h"
#include "edit/snippet_change.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "edit/snippet_template.h"
#include "json.h"
#include "rules/names.h"
#include "test.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 18U)
#define NODES_MAX (1U << 14U)
#define TEXT_BYTES_MAX (1U << 16U)

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];

typedef struct player {
    bk_snippet_room room;
    json record;
    uint32_t line;
    uint32_t failures;
    uint32_t templates;
    uint32_t cases;
    uint32_t unsupported;
} player;

// Says which line is wrong, with both texts, and goes on.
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

static bk_name player_string(const player *self, uint32_t node, char *to) {
    const uint32_t size = json_text(&self->record, node, to, TEXT_BYTES_MAX);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    return (bk_name){.text = (const uint8_t *)to, .size = size};
}

static bk_name player_member(const player *self, const char *key, char *to) {
    const uint32_t node = json_member(&self->record, 0, key);
    TEST_CHECK(node != JSON_NONE);
    return player_string(self, node, to);
}

// The tree as text -------------------------------------------------------------------------------

typedef struct dump {
    char text[TEXT_BYTES_MAX];
    uint32_t size;
} dump;

static void dump_bytes(dump *self, const void *bytes, uint32_t size) {
    TEST_CHECK(size <= sizeof(self->text) - self->size);
    if (size > 0) (void)memcpy(self->text + self->size, bytes, size);
    self->size += size;
}

static void dump_letters(dump *self, const char *letters) {
    dump_bytes(self, letters, (uint32_t)strlen(letters));
}

static void dump_number(dump *self, uint64_t number) {
    char digits[32];
    const int size = snprintf(digits, sizeof(digits), "%" PRIu64, number);
    TEST_CHECK(size > 0);
    dump_bytes(self, digits, (uint32_t)size);
}

static void dump_slice(dump *self, const bk_snippet_room *room, bk_slice slice) {
    const bk_name text = bk_slice_name(room, slice);
    dump_number(self, text.size);
    dump_letters(self, ":");
    dump_bytes(self, text.text, text.size);
}

static void dump_format(dump *self, const bk_snippet_room *room, const bk_marker *format) {
    if (format->kind == BK_MARKER_TEXT) {
        dump_letters(self, "t");
        dump_slice(self, room, format->text);
        return;
    }
    TEST_CHECK(format->kind == BK_MARKER_FORMAT);
    dump_letters(self, "f");
    dump_number(self, format->index);
    dump_letters(self, ",");
    dump_number(self, format->shape);
    dump_letters(self, ",");
    dump_slice(self, room, format->text);
    dump_slice(self, room, format->other);
}

static void dump_transform(dump *self, const bk_snippet_room *room, uint32_t marker) {
    if (marker == BK_MARKER_NONE) return;
    const bk_marker *transform = &room->markers[marker];
    dump_letters(self, "/");
    dump_number(self, transform->shape);
    dump_letters(self, "[");
    for (uint32_t cell = transform->first; cell != BK_MARKER_NONE; cell = room->cells[cell].next) {
        dump_format(self, room, &room->markers[room->cells[cell].marker]);
    }
    dump_letters(self, "]");
}

static void dump_enter(dump *self, const bk_snippet_room *room, const bk_marker *marker) {
    if (marker->kind == BK_MARKER_TEXT) {
        dump_format(self, room, marker);
        return;
    }
    if (marker->kind == BK_MARKER_PLACEHOLDER) {
        dump_letters(self, "p");
        dump_number(self, marker->index);
    }
    if (marker->kind == BK_MARKER_VARIABLE) {
        dump_letters(self, "v");
        dump_slice(self, room, marker->text);
    }
    if (marker->kind == BK_MARKER_CHOICE) dump_letters(self, "c");
    dump_transform(self, room, marker->transform);
    dump_letters(self, "(");
}

static bk_name dump_tree(dump *self, const bk_snippet_room *room, uint32_t root) {
    self->size = 0;
    uint32_t at = root;
    dump_enter(self, room, &room->markers[at]);
    for (;;) {
        uint32_t cell = room->markers[at].first;
        while (cell == BK_MARKER_NONE) {
            if (room->markers[at].kind != BK_MARKER_TEXT) dump_letters(self, ")");
            if (at == root) return (bk_name){(const uint8_t *)self->text, self->size};
            // What a child says of its parent has to be true.
            const uint32_t parent = room->markers[at].parent;
            TEST_CHECK(room->cells[room->markers[at].cell].marker == at);
            cell = room->cells[room->markers[at].cell].next;
            at = parent;
        }
        const uint32_t child = room->cells[cell].marker;
        TEST_CHECK(room->markers[child].parent == at);
        TEST_CHECK(room->markers[child].cell == cell);
        at = child;
        dump_enter(self, room, &room->markers[at]);
    }
}

// Templates --------------------------------------------------------------------------------------

static bk_name tree_text(const bk_snippet_room *room, uint32_t root, uint8_t *to) {
    const uint32_t size = bk_snippet_write(room, root, NULL);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    TEST_CHECK(bk_snippet_write(room, root, to) == size);
    return (bk_name){.text = to, .size = size};
}

static bk_name tree_template(const bk_snippet_room *room, uint32_t root, uint8_t *to) {
    const uint32_t size = bk_snippet_template(room, root, NULL);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    TEST_CHECK(bk_snippet_template(room, root, to) == size);
    return (bk_name){.text = to, .size = size};
}

static void check_places(player *self, uint32_t root, bk_slice value, char *expected) {
    bk_snippet_room *room = &self->room;
    const uint32_t places = json_member(&self->record, 0, "places");
    const uint32_t transforms = json_member(&self->record, 0, "transforms");
    uint32_t count = 0;
    uint32_t transforms_count = 0;
    uint32_t at = bk_marker_next(room, root, root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        if (room->markers[at].kind != BK_MARKER_PLACEHOLDER) continue;
        int64_t numbers[2] = {-1, -1};
        for (uint32_t each = 0; each < 2; each += 1) {
            const uint32_t node = json_item(&self->record, places, (2U * count) + each);
            TEST_CHECK(json_integer(&self->record, node, &numbers[each]));
        }
        TEST_CHECK(bk_snippet_offset(room, root, at) == numbers[0]);
        TEST_CHECK(bk_snippet_write(room, at, NULL) == numbers[1]);
        count += 1;
        if (room->markers[at].transform == BK_MARKER_NONE) continue;
        const bk_slice made = bk_snippet_transform(room, room->markers[at].transform, value);
        TEST_CHECK(room->result == BK_OK);
        const uint32_t node = json_item(&self->record, transforms, transforms_count);
        player_check(
            self, "transform", bk_slice_name(room, made), player_string(self, node, expected));
        transforms_count += 1;
    }
    TEST_CHECK(self->record.nodes[places].count == 2U * count);
    TEST_CHECK(self->record.nodes[transforms].count == transforms_count);
}

static void resolve_all(player *self, uint32_t root, bk_slice value) {
    bk_snippet_room *room = &self->room;
    uint32_t at = bk_marker_next(room, root, root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        if (room->markers[at].kind != BK_MARKER_VARIABLE) continue;
        const uint32_t transform = room->markers[at].transform;
        const bool is_changed = transform != BK_MARKER_NONE;
        bk_marker_text_set(
            room, at, is_changed ? bk_snippet_transform(room, transform, value) : value);
        TEST_CHECK(room->result == BK_OK);
    }
}

static void play_template(player *self) {
    static char input[TEXT_BYTES_MAX];
    static char expected[TEXT_BYTES_MAX];
    static uint8_t made[TEXT_BYTES_MAX];
    static dump tree;
    bk_snippet_room *room = &self->room;
    bk_snippet_room_clear(room);
    int64_t final = 0;
    TEST_CHECK(json_integer(&self->record, json_member(&self->record, 0, "final"), &final));
    const uint32_t root = bk_snippet_parse(room, player_member(self, "template", input),
        (bk_snippet_final){.is_inserted = final % 2 == 1, .is_enforced = final >= 2});
    self->templates += 1;
    if (room->result == BK_UNSUPPORTED) {
        self->unsupported += 1;
        return;
    }
    TEST_CHECK(room->result == BK_OK);
    player_check(self, "tree", dump_tree(&tree, room, root), player_member(self, "tree", expected));
    player_check(self, "text", tree_text(room, root, made), player_member(self, "text", expected));
    player_check(self, "template", tree_template(room, root, made),
        player_member(self, "textmate", expected));
    const bk_slice value = bk_snippet_put(room, player_member(self, "value", input));
    check_places(self, root, value, expected);
    // A copy is another tree with the same inside.
    const uint32_t cell = room->markers[root].first;
    if (cell != BK_MARKER_NONE) {
        const uint32_t child = room->cells[cell].marker;
        const uint32_t copy = bk_marker_clone(room, child);
        TEST_CHECK(copy != child);
        const bk_name one = tree_template(room, child, made);
        const bk_name other = tree_template(room, copy, (uint8_t *)expected);
        player_check(self, "copy", other, one);
    }
    resolve_all(self, root, value);
    player_check(
        self, "resolved", tree_text(room, root, made), player_member(self, "resolved", expected));
}

static void play_cases(player *self, uint32_t list) {
    static char name[TEXT_BYTES_MAX];
    static char value[TEXT_BYTES_MAX];
    static char expected[TEXT_BYTES_MAX];
    bk_snippet_room *room = &self->room;
    for (uint32_t index = 0; index < self->record.nodes[list].count; index += 1) {
        const uint32_t item = json_item(&self->record, list, index);
        bk_snippet_room_clear(room);
        const bk_slice text = bk_snippet_put(
            room, player_string(self, json_item(&self->record, item, 1), value));
        const bk_name shorthand = player_string(self, json_item(&self->record, item, 0), name);
        const bk_slice made = bk_snippet_shorthand(room, shorthand, text);
        TEST_CHECK(room->result == BK_OK);
        player_check(self, name, bk_slice_name(room, made),
            player_string(self, json_item(&self->record, item, 2), expected));
        self->cases += 1;
    }
}

static void recorded_snippets(void) {
    static player self;
    self.room = *snippet_room_open((bk_snippet_limits){16384, 1U << 18U});
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/snippets.jsonl", "re");
    TEST_CHECK(file != NULL);
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        self.line += 1;
        self.record = (json){.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self.record));
        const uint32_t cases = json_member(&self.record, 0, "cases");
        if (cases != JSON_NONE) play_cases(&self, cases);
        if (cases == JSON_NONE) play_template(&self);
    }
    TEST_CHECK(fclose(file) == 0);
    (void)printf("%" PRIu32 " templates, %" PRIu32 " that need more of the engine, %" PRIu32
                 " cases, %" PRIu32 " failures\n",
        self.templates, self.unsupported, self.cases, self.failures);
    TEST_CHECK(self.templates > 6000);
    TEST_CHECK(self.cases > 30000);
    TEST_CHECK(self.unsupported == 0);
    TEST_CHECK(self.failures == 0);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(recorded_snippets)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
