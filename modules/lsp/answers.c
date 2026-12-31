// The functions of `blinky_lsp.h` that read what is about places of a text.
#define BLK_UNSTABLE
#include "lsp/answers.h"

#include "base/assert.h"
#include "base/seen.h"
#include "base/sort.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/json.h"
#include "lsp/objects.h" // IWYU pragma: keep, for what is inside of `blk_lsp`
#include "lsp/sync.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_lsp_list bk_lsp_list_of(const blk_lsp *lsp, uint32_t value) {
    BK_ASSERT(lsp != NULL);
    const bk_json *json = &lsp->client.json;
    bk_lsp_list self = {.json = json, .next = BK_JSON_NONE};
    if (value >= json->nodes_count) return self;
    if (bk_json_is(json, value, BK_JSON_ARRAY)) {
        self.left = json->nodes[value].count;
        self.next = bk_json_first(json, value);
    } else if (bk_json_is(json, value, BK_JSON_OBJECT)) {
        self.left = 1;
        self.next = value;
    }
    BK_ASSERT(self.left == 0 || self.next < json->nodes_count);
    return self;
}

bool bk_lsp_list_next(bk_lsp_list *self, uint32_t *item) {
    BK_ASSERT(item != NULL);
    if (self->left == 0) return false;
    BK_ASSERT(self->next < self->json->nodes_count);
    *item = self->next;
    self->next = self->json->nodes[self->next].next;
    self->left -= 1;
    return true;
}

blk_piece bk_lsp_text_of(const bk_json *json, uint32_t node) {
    if (!bk_json_is(json, node, BK_JSON_STRING)) return (blk_piece){.text = NULL};
    const bk_json_node *text = &json->nodes[node];
    BK_ASSERT(text->start <= json->text_bytes);
    BK_ASSERT(text->count <= json->text_bytes - text->start);
    return (blk_piece){.text = &json->text[text->start], .text_bytes = text->count};
}

bool bk_lsp_number_of(const bk_json *json, uint32_t node, uint32_t *number) {
    int64_t value = 0;
    BK_ASSERT(json != NULL);
    BK_ASSERT(number != NULL);
    if (!bk_json_integer(json, node, &value) || value < 0 || value > UINT32_MAX) return false;
    *number = (uint32_t)value;
    return true;
}

// A line or a column. One that is larger than any text is past the end, whatever its number is.
static bool place_number_of(const bk_json *json, uint32_t node, uint32_t *number) {
    int64_t value = 0;
    BK_ASSERT(json != NULL);
    BK_ASSERT(number != NULL);
    const bool is_huge = bk_json_is_huge(json, node);
    if (!is_huge && (!bk_json_integer(json, node, &value) || value < 0)) return false;
    *number = is_huge || value > UINT32_MAX ? UINT32_MAX : (uint32_t)value;
    return true;
}

static bool position_of(const bk_json *json, uint32_t node, blk_position *position) {
    uint32_t line = 0;
    uint32_t column = 0;
    BK_ASSERT(json != NULL);
    BK_ASSERT(position != NULL);
    if (!place_number_of(json, bk_json_member(json, node, "line"), &line)) return false;
    if (!place_number_of(json, bk_json_member(json, node, "character"), &column)) return false;
    *position = (blk_position){.line = line, .column = column};
    return true;
}

bool bk_lsp_positions_of(
    const bk_json *json, uint32_t node, blk_position *start, blk_position *end) {
    blk_position first;
    blk_position last;
    BK_ASSERT(start != NULL);
    BK_ASSERT(end != NULL);
    if (!position_of(json, bk_json_member(json, node, "start"), &first)) return false;
    if (!position_of(json, bk_json_member(json, node, "end"), &last)) return false;
    *start = first;
    *end = last;
    return true;
}

bool bk_lsp_range_of(const blk_lsp *lsp, uint32_t node, const blk_text *text, blk_range *range) {
    blk_position start = {.line = 0};
    blk_position end = {.line = 0};
    BK_ASSERT(text != NULL);
    if (!bk_lsp_positions_of(&lsp->client.json, node, &start, &end)) return false;
    const uint32_t encoding = lsp->client.offers.encoding;
    const blk_result found = blk_text_range_find(
        text, start, end, encoding, &range->start, &range->end);
    BK_ASSERT(found == BLK_OK);
    return true;
}

bool bk_lsp_count(uint32_t *count, uint32_t count_max) {
    BK_ASSERT(count != NULL);
    BK_ASSERT(*count < UINT32_MAX);
    *count += 1;
    return *count <= count_max;
}

blk_result bk_lsp_counted(uint32_t count, uint32_t count_max) {
    BK_ASSERT(count < UINT32_MAX);
    const blk_result result = count > count_max ? BLK_LIMIT_REACHED : BLK_OK;
    BK_ASSERT(result <= BLK_OK);
    return result;
}

// Where an item says that it is.
static bool item_range(const blk_lsp *lsp, uint32_t item, const blk_text *text, blk_range *range) {
    const bk_json *json = &lsp->client.json;
    BK_ASSERT(text != NULL);
    BK_ASSERT(range != NULL);
    if (bk_lsp_range_of(lsp, item, text, range)) return true;
    if (bk_lsp_range_of(lsp, bk_json_member(json, item, "range"), text, range)) return true;
    blk_position position = {.line = 0};
    if (!position_of(json, bk_json_member(json, item, "position"), &position)) return false;
    const blk_result found = blk_text_position_find(
        text, position, lsp->client.offers.encoding, &range->start);
    BK_ASSERT(found == BLK_OK);
    range->end = range->start;
    return true;
}

blk_result blk_lsp_items_get(
    const blk_lsp_answer *from, blk_lsp_item *items, uint32_t items_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(items != NULL || items_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        blk_range range = {.start = 0};
        if (!item_range(lsp, item, text, &range)) continue;
        if (!bk_lsp_count(count, items_max)) continue;
        uint32_t kind = 0;
        if (!bk_lsp_number_of(list.json, bk_json_member(list.json, item, "kind"), &kind)) kind = 0;
        items[*count - 1U] = (blk_lsp_item){
            .start = range.start, .end = range.end, .value = item, .kind = kind};
    }
    return bk_lsp_counted(*count, items_max);
}

blk_result blk_lsp_around_get(
    const blk_lsp_answer *from, blk_range *ranges, uint32_t ranges_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(ranges != NULL || ranges_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const bk_json *json = &lsp->client.json;
    *count = 0;
    // Each one is inside of the JSON of the one before, so it ends.
    for (uint32_t node = value; node < json->nodes_count;) {
        blk_range range = {.start = 0};
        if (!bk_lsp_range_of(lsp, bk_json_member(json, node, "range"), text, &range)) break;
        if (bk_lsp_count(count, ranges_max)) ranges[*count - 1U] = range;
        const uint32_t parent = bk_json_member(json, node, "parent");
        BK_ASSERT(parent == BK_JSON_NONE || parent > node);
        node = parent;
    }
    return bk_lsp_counted(*count, ranges_max);
}

// Edits ------------------------------------------------------------------------------------------

// Two at the same place stay as the server wrote them, and so do their texts in the message.
static bool edit_is_after(const void *context, uint32_t a, uint32_t b) {
    const blk_edit *edits = context;
    BK_ASSERT(edits != NULL);
    BK_ASSERT(a != b);
    if (edits[a].start != edits[b].start) return edits[a].start > edits[b].start;
    if (edits[a].end != edits[b].end) return edits[a].end > edits[b].end;
    return edits[a].text > edits[b].text;
}

static void edit_swap(void *context, uint32_t a, uint32_t b) {
    blk_edit *edits = context;
    BK_ASSERT(edits != NULL);
    BK_ASSERT(a != b);
    const blk_edit kept = edits[a];
    edits[a] = edits[b];
    edits[b] = kept;
}

blk_result blk_lsp_edits_get(
    const blk_lsp_answer *from, blk_edit *edits, uint32_t edits_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(edits != NULL || edits_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    bool is_wrong = false;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        const uint32_t with = bk_json_member(list.json, item, "newText");
        blk_range range = {.start = 0};
        // All of them are counted, so an app that asks how many there are knows that there is some.
        const bool fits = bk_lsp_count(count, edits_max);
        is_wrong = is_wrong || !bk_json_is(list.json, with, BK_JSON_STRING) ||
                   !bk_lsp_range_of(lsp, bk_json_member(list.json, item, "range"), text, &range);
        if (!fits || is_wrong) continue;
        const blk_piece letters = bk_lsp_text_of(list.json, with);
        edits[*count - 1U] = (blk_edit){.start = range.start,
            .end = range.end,
            .text = letters.text,
            .text_bytes = letters.text_bytes};
    }
    if (*count > edits_max) return BLK_LIMIT_REACHED;
    if (is_wrong) return BLK_INVALID;
    bk_sort(&(bk_sort_by){.is_after = edit_is_after, .swap = edit_swap, .context = edits}, *count);
    for (uint32_t index = 1; index < *count; index += 1) {
        if (edits[index].start < edits[index - 1U].end) return BLK_INVALID;
    }
    return BLK_OK;
}

// What each kind of change says of itself.
static uint32_t file_flags(const bk_json *json, uint32_t options) {
    static const struct {
        char key[20];
        uint32_t flag;
    } rows[] = {{"overwrite", BLK_LSP_FILE_OVERWRITES},
        {"ignoreIfExists", BLK_LSP_FILE_MAY_BE_THERE},
        {"ignoreIfNotExists", BLK_LSP_FILE_MAY_BE_THERE}, {"recursive", BLK_LSP_FILE_WITH_ALL}};
    uint32_t flags = 0;
    BK_ASSERT(json != NULL);
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const uint32_t node = bk_json_member(json, options, rows[index].key);
        if (bk_json_is(json, node, BK_JSON_TRUE)) flags |= rows[index].flag;
    }
    BK_ASSERT(flags < 8);
    return flags;
}

static blk_lsp_file_edit file_edited(
    const blk_lsp *lsp, blk_piece address, uint32_t version, uint32_t edits) {
    const bk_json *json = &lsp->client.json;
    BK_ASSERT(address.text != NULL);
    BK_ASSERT(edits < json->nodes_count);
    blk_lsp_file_edit file = {.address = address, .kind = BLK_LSP_FILE_EDITED, .edits = edits};
    const bk_lsp_document *document = bk_lsp_sync_find(&lsp->sync, address);
    if (document == NULL) return file;
    int64_t said = 0;
    file.document = document->number;
    const uint32_t request = lsp->client.answered;
    if (request > 0 && request <= document->request_closed) {
        BK_SEEN(LSP_CLOSED_SINCE);
        file.is_old = 1; // It was closed and opened since then, and its versions start again.
        return file;
    }
    if (bk_json_integer(json, version, &said)) {
        const bool is_other = said != bk_lsp_sync_version(document);
        file.is_old = is_other || bk_lsp_sync_is_old(&lsp->client, document, 0) ? 1 : 0;
        return file;
    }
    // The server does not say it, so it is of the text that it had when it was asked. If it was not
    // asked, nobody knows.
    if (request == 0) return file;
    file.is_old = bk_lsp_sync_is_old(&lsp->client, document, request) ? 1 : 0;
    return file;
}

// One of `documentChanges`. False if it makes no sense.
static bool file_of(const blk_lsp *lsp, uint32_t change, blk_lsp_file_edit *file) {
    const bk_json *json = &lsp->client.json;
    const uint32_t kind = bk_json_member(json, change, "kind");
    BK_ASSERT(change < json->nodes_count);
    BK_ASSERT(file != NULL);
    if (kind == BK_JSON_NONE) {
        const uint32_t document = bk_json_member(json, change, "textDocument");
        const blk_piece address = bk_lsp_text_of(json, bk_json_member(json, document, "uri"));
        const uint32_t edits = bk_json_member(json, change, "edits");
        if (address.text == NULL || !bk_json_is(json, edits, BK_JSON_ARRAY)) return false;
        *file = file_edited(lsp, address, bk_json_member(json, document, "version"), edits);
        return true;
    }
    const bool is_renamed = bk_json_is_text(json, kind, "rename");
    *file = (blk_lsp_file_edit){
        .edits = BLK_LSP_NONE, .flags = file_flags(json, bk_json_member(json, change, "options"))};
    file->address = bk_lsp_text_of(
        json, bk_json_member(json, change, is_renamed ? "oldUri" : "uri"));
    if (file->address.text == NULL) return false;
    const bk_lsp_document *open = bk_lsp_sync_find(&lsp->sync, file->address);
    if (open != NULL) file->document = open->number;
    if (is_renamed) {
        file->kind = BLK_LSP_FILE_RENAMED;
        file->address_new = bk_lsp_text_of(json, bk_json_member(json, change, "newUri"));
        return file->address_new.text != NULL;
    }
    if (bk_json_is_text(json, kind, "create")) {
        file->kind = BLK_LSP_FILE_CREATED;
        return true;
    }
    file->kind = BLK_LSP_FILE_DELETED;
    return bk_json_is_text(json, kind, "delete");
}

blk_result blk_lsp_files_get(
    const blk_lsp_answer *from, blk_lsp_file_edit *files, uint32_t files_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(files != NULL || files_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const bk_json *json = &lsp->client.json;
    *count = 0;
    if (value >= json->nodes_count) return BLK_OK;
    const uint32_t changes = bk_json_member(json, value, "documentChanges");
    if (bk_json_is(json, changes, BK_JSON_ARRAY)) {
        bk_lsp_list list = bk_lsp_list_of(lsp, changes);
        uint32_t item = 0;
        while (bk_lsp_list_next(&list, &item)) {
            blk_lsp_file_edit file = {.kind = 0};
            if (!file_of(lsp, item, &file)) return BLK_INVALID;
            if (bk_lsp_count(count, files_max)) files[*count - 1U] = file;
        }
        return bk_lsp_counted(*count, files_max);
    }
    const uint32_t map = bk_json_member(json, value, "changes");
    if (!bk_json_is(json, map, BK_JSON_OBJECT)) return BLK_OK;
    uint32_t key = map + 1U;
    for (uint32_t index = 0; index < json->nodes[map].count; index += 1) {
        const uint32_t edits = key + 1U;
        if (!bk_json_is(json, edits, BK_JSON_ARRAY)) return BLK_INVALID;
        if (bk_lsp_count(count, files_max)) {
            const blk_piece address = bk_lsp_text_of(json, key);
            files[*count - 1U] = file_edited(lsp, address, BK_JSON_NONE, edits);
        }
        key = json->nodes[edits].next;
    }
    return bk_lsp_counted(*count, files_max);
}

// Places and symbols -----------------------------------------------------------------------------

// What has the address, in each of the things that say a place.
static uint32_t reference_place(const bk_json *json, uint32_t item) {
    static const char keys[][12] = {"location", "from", "to"};
    BK_ASSERT(json != NULL);
    BK_ASSERT(item < json->nodes_count);
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        const uint32_t node = bk_json_member(json, item, keys[index]);
        if (bk_json_is(json, node, BK_JSON_OBJECT)) return node;
    }
    return item;
}

blk_result blk_lsp_references_get(const blk_lsp_answer *from, blk_reference *references,
    uint32_t references_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(references != NULL || references_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        const bk_json *json = list.json;
        // `LocationLink`, which has the whole symbol too; or `Location`; or a symbol with one; or a
        // call, which has the symbol at its other side.
        const uint32_t location = bk_json_member(json, item, "location");
        const uint32_t place = reference_place(json, item);
        blk_piece file = bk_lsp_text_of(json, bk_json_member(json, item, "targetUri"));
        uint32_t range = bk_json_member(json, item, "targetSelectionRange");
        if (file.text == NULL) {
            file = bk_lsp_text_of(json, bk_json_member(json, place, "uri"));
            range = bk_json_member(json, place, "selectionRange");
            if (range == BK_JSON_NONE) range = bk_json_member(json, place, "range");
        }
        blk_position start = {.line = 0};
        blk_position end = {.line = 0};
        if (file.text == NULL) continue;
        // A symbol of the workspace may come without its range, and say it later.
        const bool has_range = bk_lsp_positions_of(json, range, &start, &end);
        if (!has_range && location == BK_JSON_NONE) continue;
        if (!bk_lsp_count(count, references_max)) continue;
        if (start.line > end.line || (start.line == end.line && start.column > end.column)) {
            const blk_position kept = start;
            start = end;
            end = kept;
        }
        references[*count - 1U] = (blk_reference){.file = file,
            .line = (uint32_t)start.line,
            .unit = (uint32_t)start.column,
            .line_end = (uint32_t)end.line,
            .unit_end = (uint32_t)end.column,
            .id = item};
    }
    return bk_lsp_counted(*count, references_max);
}

// The last symbol that was found, while the nodes are read in their order.
typedef struct symbol_walk {
    uint32_t list;
    uint32_t last; // BK_JSON_NONE before the first one, and after one that has none around it.
    uint32_t depth;
} symbol_walk;

// Whether a node is a symbol: only what is in the list, or in the `children` of another symbol, is
// one. The walk goes up only over the ones that ended, so all of them take what the list does.
static bool symbol_next(const bk_json *json, symbol_walk *walk, uint32_t node) {
    BK_ASSERT(node > walk->list);
    BK_ASSERT(node < json->nodes_count);
    if (json->nodes[node].kind != BK_JSON_OBJECT) return false;
    while (walk->last != BK_JSON_NONE && json->nodes[walk->last].next <= node) {
        const uint32_t list = json->nodes[walk->last].start;
        walk->last = walk->depth == 0 ? BK_JSON_NONE : json->nodes[list].start;
        walk->depth -= walk->depth == 0 ? 0U : 1U;
    }
    const uint32_t around = json->nodes[node].start;
    if (walk->last == BK_JSON_NONE) {
        if (around != walk->list) return false;
    } else {
        if (json->nodes[around].kind != BK_JSON_ARRAY) return false;
        if (json->nodes[around].start != walk->last) return false;
        if (!bk_json_is_text(json, around - 1U, "children")) return false;
        walk->depth += 1;
    }
    walk->last = node;
    return true;
}

blk_result blk_lsp_symbols_get(const blk_lsp_answer *from, blk_symbol *symbols, uint32_t *values,
    uint32_t symbols_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(symbols != NULL || symbols_max == 0);
    BK_ASSERT(values != NULL || symbols_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const bk_json *json = &lsp->client.json;
    *count = 0;
    if (value >= json->nodes_count || !bk_json_is(json, value, BK_JSON_ARRAY)) return BLK_OK;
    symbol_walk walk = {.list = value, .last = BK_JSON_NONE};
    for (uint32_t node = value + 1U; node < json->nodes[value].next; node += 1) {
        if (!symbol_next(json, &walk, node)) continue;
        blk_range range = {.start = 0};
        // `SymbolInformation`, the old way, has its range in a location, and no children.
        uint32_t where = bk_json_member(json, node, "range");
        if (where == BK_JSON_NONE) {
            where = bk_json_member(json, bk_json_member(json, node, "location"), "range");
        }
        // The ones inside would hang from another one.
        if (!bk_lsp_range_of(lsp, where, text, &range)) return BLK_INVALID;
        if (!bk_lsp_count(count, symbols_max)) continue;
        symbols[*count - 1U] = (blk_symbol){
            .start = range.start, .end = range.end, .depth = walk.depth};
        values[*count - 1U] = node;
    }
    return bk_lsp_counted(*count, symbols_max);
}

blk_result blk_lsp_folds_get(
    const blk_lsp_answer *from, blk_fold_given *folds, uint32_t folds_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(folds != NULL || folds_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        const bk_json *json = list.json;
        blk_fold_given fold = {.kind = BLK_FOLD_PLAIN};
        if (!bk_lsp_number_of(json, bk_json_member(json, item, "startLine"), &fold.start_line)) {
            continue;
        }
        if (!bk_lsp_number_of(json, bk_json_member(json, item, "endLine"), &fold.end_line))
            continue;
        const uint32_t kind = bk_json_member(json, item, "kind");
        if (bk_json_is_text(json, kind, "comment")) fold.kind = BLK_FOLD_COMMENT;
        if (bk_json_is_text(json, kind, "imports")) fold.kind = BLK_FOLD_IMPORTS;
        if (bk_json_is_text(json, kind, "region")) fold.kind = BLK_FOLD_REGION;
        if (bk_lsp_count(count, folds_max)) folds[*count - 1U] = fold;
    }
    return bk_lsp_counted(*count, folds_max);
}

// Semantic tokens --------------------------------------------------------------------------------

blk_result blk_lsp_numbers_get(
    const blk_lsp_answer *from, uint32_t *numbers, uint32_t numbers_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(numbers != NULL || numbers_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        uint32_t number = 0;
        if (!bk_lsp_number_of(list.json, item, &number)) return BLK_INVALID;
        if (bk_lsp_count(count, numbers_max)) numbers[*count - 1U] = number;
    }
    return bk_lsp_counted(*count, numbers_max);
}

// At the same place one that only writes goes first, as the other one ends after it. Two that write
// stay as the server wrote them, and so do their numbers. One without numbers has no place for
// them.
static bool token_edit_is_after(const void *context, uint32_t a, uint32_t b) {
    const blk_server_edit *edits = context;
    BK_ASSERT(edits != NULL);
    BK_ASSERT(a != b);
    if (edits[a].start != edits[b].start) return edits[a].start > edits[b].start;
    if (edits[a].removed != edits[b].removed) return edits[a].removed > edits[b].removed;
    if (edits[a].count == 0 || edits[b].count == 0) return edits[a].count > edits[b].count;
    return edits[a].numbers > edits[b].numbers;
}

static void token_edit_swap(void *context, uint32_t a, uint32_t b) {
    blk_server_edit *edits = context;
    BK_ASSERT(edits != NULL);
    BK_ASSERT(a != b);
    const blk_server_edit kept = edits[a];
    edits[a] = edits[b];
    edits[b] = kept;
}

blk_result blk_lsp_token_edits_get(const blk_lsp_answer *from, blk_server_edit *edits,
    uint32_t edits_max, uint32_t *count, uint32_t *numbers, uint32_t numbers_max) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(edits != NULL || edits_max == 0);
    BK_ASSERT(numbers != NULL || numbers_max == 0);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    uint32_t used = 0;
    bool fits = true;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        // After the first ones that do not fit the others are only counted.
        const uint32_t left = fits ? numbers_max - used : 0;
        blk_server_edit edit = {.numbers = left == 0 ? NULL : &numbers[used]};
        const bk_json *json = list.json;
        if (!bk_lsp_number_of(json, bk_json_member(json, item, "start"), &edit.start) ||
            !bk_lsp_number_of(json, bk_json_member(json, item, "deleteCount"), &edit.removed)) {
            return BLK_INVALID;
        }
        const uint32_t data = bk_json_member(json, item, "data");
        const blk_result read = blk_lsp_numbers_get(&(blk_lsp_answer){.lsp = lsp, .value = data},
            left == 0 ? NULL : &numbers[used], left, &edit.count);
        if (read == BLK_LIMIT_REACHED) {
            fits = false;
            edit.numbers = NULL;
        } else if (read != BLK_OK) {
            return read;
        } else {
            used += edit.count;
        }
        if (bk_lsp_count(count, edits_max)) edits[*count - 1U] = edit;
    }
    if (*count > edits_max || !fits) return BLK_LIMIT_REACHED;
    const bk_sort_by by = {
        .is_after = token_edit_is_after, .swap = token_edit_swap, .context = edits};
    bk_sort(&by, *count);
    return BLK_OK;
}
