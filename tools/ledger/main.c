// Usage: `ledger ROOT FILE` checks that a ledger of parity is complete, and says how much is done.
//
// Nothing of a closed phase may be missing. `docs/PARITY.md` says what each state means.
#include "json.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_BYTES_MAX (1U << 22U)
#define NODES_MAX (1U << 17U)
#define PATH_BYTES_MAX 1024U
#define TEXT_BYTES_MAX 200

static const char *const phases[] = {
    "1", "2a", "2b", "3", "4", "5a", "5b", "5c", "6", "7", "8", "9", "-", "?"};
#define PHASES (sizeof(phases) / sizeof(phases[0]))

// "skipped": a test that Monaco itself does not run (`test.skip`).
static const char *const states[] = {
    "pending", "ported", "different", "own", "app", "after 1.0", "skipped"};
#define STATES (sizeof(states) / sizeof(states[0]))

typedef struct ledger {
    json data;
    const char *root;
    uint32_t closed;
    uint32_t errors;
    uint32_t counts[PHASES][STATES];
} ledger;

static _Noreturn void stop(const char *reason, const char *detail) {
    (void)fprintf(stderr, "ledger: %s: %s\n", reason, detail);
    exit(EXIT_FAILURE);
}

static void complain(ledger *self, uint32_t row, const char *what) {
    const json_node *node = &self->data.nodes[row];
    const int32_t size = (int32_t)(node->end - node->start);
    (void)fprintf(stderr, "%s: %.*s\n", what, size < TEXT_BYTES_MAX ? size : TEXT_BYTES_MAX,
        &self->data.text[node->start]);
    self->errors += 1;
}

static uint32_t find(const ledger *self, uint32_t node, const char *const *names, uint32_t count) {
    uint32_t at = 0;
    while (at < count && !json_is_text(&self->data, node, names[at])) at += 1;
    return at;
}

static bool is_closed(const ledger *self, uint32_t phase) {
    for (uint32_t at = 0; at < self->data.nodes[self->closed].count; at += 1) {
        if (json_is_text(&self->data, json_item(&self->data, self->closed, at), phases[phase])) {
            return true;
        }
    }
    return false;
}

static bool has(const ledger *self, uint32_t row, const char *key) {
    const uint32_t node = json_member(&self->data, row, key);
    if (node == JSON_NONE || self->data.nodes[node].kind != JSON_STRING) return false;
    return self->data.nodes[node].end > self->data.nodes[node].start;
}

// A feature that is done says where it is, and that file has to exist.
static bool is_there(const ledger *self, uint32_t row) {
    if (!has(self, row, "here") || !has(self, row, "tests")) return false;
    char where[PATH_BYTES_MAX] = "";
    const uint32_t node = json_member(&self->data, row, "here");
    if (json_text(&self->data, node, where, sizeof(where) - 1U) >= sizeof(where)) return false;
    char path[PATH_BYTES_MAX];
    const int32_t size = snprintf(path, sizeof(path), "%s/%s", self->root, where);
    if (size < 0 || (size_t)size >= sizeof(path)) return false;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return false;
    return fclose(file) == 0;
}

static void row_check(ledger *self, uint32_t row, bool is_feature) {
    const uint32_t phase = find(self, json_member(&self->data, row, "phase"), phases, PHASES);
    const uint32_t state = find(self, json_member(&self->data, row, "state"), states, STATES);
    if (phase == PHASES || state == STATES) {
        complain(self, row, "there is no such phase or state");
        return;
    }
    const uint32_t names = json_member(&self->data, row, "names");
    const uint32_t count = names == JSON_NONE ? 1 : self->data.nodes[names].count;
    self->counts[phase][state] += count;
    if (count == 0) complain(self, row, "it has no names");

    const char *name = states[state];
    const bool is_pending = strcmp(name, "pending") == 0;
    const bool is_later = strcmp(name, "after 1.0") == 0;
    if (is_pending && is_closed(self, phase)) complain(self, row, "pending in a closed phase");
    // Once the tokens start, somebody has to have decided where each option goes.
    if (strcmp(phases[phase], "?") == 0 && is_closed(self, 1)) complain(self, row, "no phase");
    const bool needs_reason = strcmp(name, "different") == 0 || is_later ||
                              strcmp(name, "own") == 0 || strcmp(name, "skipped") == 0;
    if (needs_reason && !has(self, row, "why")) complain(self, row, "it does not say why");
    if (is_later && !has(self, row, "approved")) complain(self, row, "nobody approved it");
    if (is_feature && strcmp(name, "ported") == 0 && !is_there(self, row)) {
        complain(self, row, "it does not say where it is and how it is tested");
    }
}

static void list_check(ledger *self, const char *key) {
    const uint32_t list = json_member(&self->data, 0, key);
    if (list == JSON_NONE || self->data.nodes[list].kind != JSON_ARRAY) stop("no list", key);
    uint32_t row = list + 1U;
    for (uint32_t at = 0; at < self->data.nodes[list].count; at += 1) {
        row_check(self, row, strcmp(key, "features") == 0);
        row = self->data.nodes[row].next;
    }
}

static void counts_print(const ledger *self) {
    (void)printf("%-6s", "phase");
    for (uint32_t state = 0; state < STATES; state += 1) (void)printf(" %10s", states[state]);
    (void)printf("\n");
    for (uint32_t phase = 0; phase < PHASES; phase += 1) {
        (void)printf("%-6s", phases[phase]);
        for (uint32_t state = 0; state < STATES; state += 1) {
            (void)printf(" %10u", self->counts[phase][state]);
        }
        (void)printf("\n");
    }
}

int main(int argc, char **argv) {
    if (argc != 3) stop("usage", "ledger ROOT FILE");
    static char text[FILE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(argv[2], "rb");
    if (file == NULL) stop("cannot open", argv[2]);
    const size_t size = fread(text, 1, sizeof(text), file);
    if (ferror(file) != 0 || size == sizeof(text)) stop("cannot read", argv[2]);
    (void)fclose(file);
    ledger self = {
        .data = {.text = text,
            .text_bytes = (uint32_t)size,
            .nodes = nodes,
            .nodes_max = NODES_MAX},
        .root = argv[1],
    };
    if (!json_parse(&self.data)) stop("not JSON", argv[2]);
    self.closed = json_member(&self.data, 0, "closed");
    if (self.closed == JSON_NONE) stop("no list", "closed");
    list_check(&self, "features");
    list_check(&self, "options");
    list_check(&self, "tests");
    counts_print(&self);
    return self.errors == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
