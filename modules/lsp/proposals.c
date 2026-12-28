// The functions of `blinky_lsp.h` that read what a server offers: proposals, suggestions, problems,
// actions, signatures and what a person reads about them.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/answers.h"
#include "lsp/client.h"
#include "lsp/json.h"
#include "lsp/objects.h" // IWYU pragma: keep, for what is inside of `blk_lsp`
#include "lsp/structs.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The numbers of the protocol are not the ones of Monaco. Without one it is a property, as there.
static uint32_t proposal_kind(const bk_json *json, uint32_t item) {
    static const uint8_t kinds[] = {BLK_PROPOSAL_PROPERTY, BLK_PROPOSAL_TEXT, BLK_PROPOSAL_METHOD,
        BLK_PROPOSAL_FUNCTION, BLK_PROPOSAL_CONSTRUCTOR, BLK_PROPOSAL_FIELD, BLK_PROPOSAL_VARIABLE,
        BLK_PROPOSAL_CLASS, BLK_PROPOSAL_INTERFACE, BLK_PROPOSAL_MODULE, BLK_PROPOSAL_PROPERTY,
        BLK_PROPOSAL_UNIT, BLK_PROPOSAL_VALUE, BLK_PROPOSAL_ENUM, BLK_PROPOSAL_KEYWORD,
        BLK_PROPOSAL_SNIPPET, BLK_PROPOSAL_COLOR, BLK_PROPOSAL_FILE, BLK_PROPOSAL_REFERENCE,
        BLK_PROPOSAL_FOLDER, BLK_PROPOSAL_ENUM_MEMBER, BLK_PROPOSAL_CONSTANT, BLK_PROPOSAL_STRUCT,
        BLK_PROPOSAL_EVENT, BLK_PROPOSAL_OPERATOR, BLK_PROPOSAL_TYPE_PARAMETER};
    _Static_assert(sizeof(kinds) == 26, "the 25 of the protocol, and none");
    uint32_t kind = 0;
    BK_ASSERT(json != NULL);
    if (!bk_lsp_number_of(json, bk_json_member(json, item, "kind"), &kind)) kind = 0;
    if (kind >= sizeof(kinds)) kind = 0;
    BK_ASSERT(kinds[kind] < BLK_PROPOSAL_KINDS);
    return kinds[kind];
}

static bool list_has(const bk_json *json, uint32_t list, uint32_t number) {
    BK_ASSERT(json != NULL);
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return false;
    uint32_t node = bk_json_first(json, list);
    for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
        uint32_t value = 0;
        BK_ASSERT(node < json->nodes_count);
        if (bk_lsp_number_of(json, node, &value) && value == number) return true;
        node = json->nodes[node].next;
    }
    return false;
}

static bool list_has_any(const bk_json *json, uint32_t list) {
    BK_ASSERT(json != NULL);
    BK_ASSERT(json->nodes != NULL);
    return bk_json_is(json, list, BK_JSON_ARRAY) && json->nodes[list].count > 0;
}

// Of an item, or of all of them if it does not say it.
static uint32_t own_or_usual(const bk_json *json, uint32_t item, uint32_t usual, const char *key) {
    const uint32_t own = bk_json_member(json, item, key);
    BK_ASSERT(key != NULL);
    BK_ASSERT(own == BK_JSON_NONE || own < json->nodes_count);
    return own != BK_JSON_NONE ? own : bk_json_member(json, usual, key);
}

static bool unit_range_of(
    const blk_lsp *lsp, uint32_t node, const blk_text *text, blk_unit_range *units) {
    blk_range range = {.start = 0};
    blk_position start = {.line = 0};
    blk_position end = {.line = 0};
    BK_ASSERT(units != NULL);
    if (!bk_lsp_range_of(lsp, node, text, &range)) return false;
    const blk_result one = blk_text_position_of(text, range.start, BLK_ENCODING_UTF16, &start);
    const blk_result other = blk_text_position_of(text, range.end, BLK_ENCODING_UTF16, &end);
    BK_ASSERT(one == BLK_OK);
    BK_ASSERT(other == BLK_OK);
    *units = (blk_unit_range){.line = (uint32_t)start.line,
        .start = (uint32_t)start.column,
        .line_end = (uint32_t)end.line,
        .end = (uint32_t)end.column};
    return true;
}

// Almost always all the proposals of an answer have the same range, which is found once.
typedef struct range_kept {
    blk_position start;
    blk_position end;
    blk_unit_range units;
    bool is_there;
} range_kept;

static bool unit_range_kept(const blk_lsp *lsp, uint32_t node, const blk_text *text,
    range_kept *kept, blk_unit_range *units) {
    blk_position start = {.line = 0};
    blk_position end = {.line = 0};
    BK_ASSERT(kept != NULL);
    if (!bk_lsp_positions_of(&lsp->client.json, node, &start, &end)) return false;
    const bool is_same = kept->is_there && kept->start.line == start.line &&
                         kept->start.column == start.column && kept->end.line == end.line &&
                         kept->end.column == end.column;
    if (!is_same) {
        kept->is_there = unit_range_of(lsp, node, text, &kept->units);
        kept->start = start;
        kept->end = end;
    }
    BK_ASSERT(kept->is_there);
    *units = kept->units;
    return true;
}

// The ranges of an edit, or of all the items: one, or one to insert and another one to replace.
static void proposal_ranges(const blk_lsp *lsp, uint32_t from, const blk_text *text,
    range_kept *kept, blk_proposal *proposal) {
    const bk_json *json = &lsp->client.json;
    BK_ASSERT(from < json->nodes_count);
    BK_ASSERT((proposal->flags & BLK_PROPOSAL_RANGE) == 0);
    const uint32_t insert = bk_json_member(json, from, "insert");
    const uint32_t replace = bk_json_member(json, from, "replace");
    if (insert != BK_JSON_NONE) {
        if (!unit_range_kept(lsp, insert, text, &kept[0], &proposal->range_insert)) return;
        if (!unit_range_kept(lsp, replace, text, &kept[1], &proposal->range_replace)) return;
    } else {
        const uint32_t range = bk_json_member(json, from, "range");
        const uint32_t node = range == BK_JSON_NONE ? from : range;
        if (!unit_range_kept(lsp, node, text, &kept[0], &proposal->range_insert)) return;
        proposal->range_replace = proposal->range_insert;
    }
    proposal->flags |= BLK_PROPOSAL_RANGE;
}

static uint32_t proposal_flags(const bk_json *json, uint32_t item, uint32_t usual) {
    uint32_t flags = 0;
    uint32_t number = 0;
    BK_ASSERT(item < json->nodes_count);
    const uint32_t format = own_or_usual(json, item, usual, "insertTextFormat");
    if (bk_lsp_number_of(json, format, &number) && number == 2) flags |= BLK_PROPOSAL_TEMPLATE;
    const uint32_t mode = own_or_usual(json, item, usual, "insertTextMode");
    if (bk_lsp_number_of(json, mode, &number) && number == 1) flags |= BLK_PROPOSAL_KEEPS_BLANKS;
    if (bk_json_is(json, bk_json_member(json, item, "preselect"), BK_JSON_TRUE)) {
        flags |= BLK_PROPOSAL_PRESELECTED;
    }
    if (bk_json_is(json, bk_json_member(json, item, "deprecated"), BK_JSON_TRUE) ||
        list_has(json, bk_json_member(json, item, "tags"), 1)) {
        flags |= BLK_PROPOSAL_IS_DEPRECATED;
    }
    if (list_has_any(json, bk_json_member(json, item, "additionalTextEdits"))) {
        flags |= BLK_PROPOSAL_EDITS;
    }
    BK_ASSERT((flags & BLK_PROPOSAL_RANGE) == 0);
    return flags;
}

static blk_proposal proposal_of(
    const blk_lsp *lsp, uint32_t item, uint32_t usual, const blk_text *text, range_kept *kept) {
    const bk_json *json = &lsp->client.json;
    BK_ASSERT(item < json->nodes_count);
    blk_proposal proposal = {.label = bk_lsp_text_of(json, bk_json_member(json, item, "label")),
        .filter = bk_lsp_text_of(json, bk_json_member(json, item, "filterText")),
        .sort = bk_lsp_text_of(json, bk_json_member(json, item, "sortText")),
        .insert = bk_lsp_text_of(json, bk_json_member(json, item, "insertText")),
        .kind = proposal_kind(json, item),
        .id = item,
        .flags = proposal_flags(json, item, usual)};
    const uint32_t edit = bk_json_member(json, item, "textEdit");
    const uint32_t range = bk_json_member(json, usual, "editRange");
    if (bk_json_is(json, edit, BK_JSON_OBJECT)) {
        proposal.insert = bk_lsp_text_of(json, bk_json_member(json, edit, "newText"));
        proposal_ranges(lsp, edit, text, kept, &proposal);
    } else if (bk_json_is(json, range, BK_JSON_OBJECT)) {
        proposal.insert = bk_lsp_text_of(json, bk_json_member(json, item, "textEditText"));
        proposal_ranges(lsp, range, text, kept, &proposal);
    }
    if (proposal.insert.text == NULL) proposal.insert = proposal.label;
    BK_ASSERT(proposal.id == item);
    return proposal;
}

blk_result blk_lsp_proposals_get(const blk_lsp_answer *from, blk_proposal *proposals,
    uint32_t proposals_max, uint32_t *count, uint32_t *is_incomplete) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(proposals != NULL || proposals_max == 0);
    BK_ASSERT(count != NULL);
    BK_ASSERT(is_incomplete != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const bk_json *json = &lsp->client.json;
    // A list alone, or one with more things around it.
    const bool is_object = value < json->nodes_count && bk_json_is(json, value, BK_JSON_OBJECT);
    const uint32_t items = is_object ? bk_json_member(json, value, "items") : value;
    const uint32_t usual = is_object ? bk_json_member(json, value, "itemDefaults") : BK_JSON_NONE;
    *count = 0;
    *is_incomplete = is_object && bk_json_is(json, bk_json_member(json, value, "isIncomplete"),
                                      BK_JSON_TRUE)
                         ? 1
                         : 0;
    bk_lsp_list list = bk_lsp_list_of(lsp, items);
    range_kept kept[2] = {{.is_there = false}, {.is_there = false}};
    uint32_t item = 0;
    while (bk_lsp_list_next(&list, &item)) {
        if (!bk_json_is(json, bk_json_member(json, item, "label"), BK_JSON_STRING)) continue;
        if (!bk_lsp_count(count, proposals_max)) continue;
        proposals[*count - 1U] = proposal_of(lsp, item, usual, text, kept);
    }
    return bk_lsp_counted(*count, proposals_max);
}

blk_result blk_lsp_suggestions_get(const blk_lsp_answer *from, blk_suggestion *suggestions,
    uint32_t suggestions_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(suggestions != NULL || suggestions_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const bk_json *json = &lsp->client.json;
    const bool is_object = value < json->nodes_count && bk_json_is(json, value, BK_JSON_OBJECT);
    bk_lsp_list list = bk_lsp_list_of(
        lsp, is_object ? bk_json_member(json, value, "items") : value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        // One that is a snippet needs a client that says that it understands them.
        const uint32_t insert = bk_json_member(json, item, "insertText");
        if (!bk_json_is(json, insert, BK_JSON_STRING)) continue;
        blk_range range = {.start = from->place, .end = from->place};
        const uint32_t node = bk_json_member(json, item, "range");
        if (node != BK_JSON_NONE && !bk_lsp_range_of(lsp, node, text, &range)) continue;
        if (!bk_lsp_count(count, suggestions_max)) continue;
        // The core takes no other line break in a suggestion.
        bk_json_lines(json, insert);
        suggestions[*count - 1U] = (blk_suggestion){.start = range.start,
            .end = range.end,
            .text = bk_lsp_text_of(json, insert),
            .id = item};
    }
    return bk_lsp_counted(*count, suggestions_max);
}

blk_result blk_lsp_problems_get(const blk_lsp_answer *from, uint32_t file, blk_problem *problems,
    uint32_t problems_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    const blk_text *text = from->text;
    BK_ASSERT(problems != NULL || problems_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        blk_range range = {.start = 0};
        if (!bk_lsp_range_of(lsp, bk_json_member(list.json, item, "range"), text, &range)) continue;
        if (!bk_lsp_count(count, problems_max)) continue;
        // From 1, an error, to 4, an advice. Without one it is an error.
        uint32_t severity = 1;
        const uint32_t node = bk_json_member(list.json, item, "severity");
        if (!bk_lsp_number_of(list.json, node, &severity) || severity - 1U > 3U) severity = 1;
        problems[*count - 1U] = (blk_problem){.start = range.start,
            .end = range.end,
            .file = file,
            .severity = 5U - severity,
            .id = item};
    }
    return bk_lsp_counted(*count, problems_max);
}

blk_result blk_lsp_actions_get(
    const blk_lsp_answer *from, blk_action *actions, uint32_t actions_max, uint32_t *count) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(actions != NULL || actions_max == 0);
    BK_ASSERT(count != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    bk_lsp_list list = bk_lsp_list_of(lsp, value);
    uint32_t item = 0;
    *count = 0;
    while (bk_lsp_list_next(&list, &item)) {
        const bk_json *json = list.json;
        if (!bk_json_is(json, bk_json_member(json, item, "title"), BK_JSON_STRING)) continue;
        if (!bk_lsp_count(count, actions_max)) continue;
        uint32_t flags = 0;
        if (list_has_any(json, bk_json_member(json, item, "diagnostics"))) {
            flags |= BLK_ACTION_SOLVES;
        }
        if (bk_json_is(json, bk_json_member(json, item, "isPreferred"), BK_JSON_TRUE)) {
            flags |= BLK_ACTION_PREFERRED;
        }
        if (bk_json_is(json, bk_json_member(json, item, "disabled"), BK_JSON_OBJECT)) {
            flags |= BLK_ACTION_DISABLED;
        }
        if (list_has(json, bk_json_member(json, item, "tags"), 1)) flags |= BLK_ACTION_OF_AI;
        actions[*count - 1U] = (blk_action){
            .kind = bk_lsp_text_of(json, bk_json_member(json, item, "kind")),
            .id = item,
            .flags = flags};
    }
    return bk_lsp_counted(*count, actions_max);
}

// The item of a list, or BLK_LSP_NONE.
static uint32_t list_item(const bk_json *json, uint32_t list, uint32_t index) {
    BK_ASSERT(json != NULL);
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return BLK_LSP_NONE;
    if (index >= json->nodes[list].count) return BLK_LSP_NONE;
    uint32_t node = bk_json_first(json, list);
    for (uint32_t at = 0; at < index; at += 1) node = json->nodes[node].next;
    BK_ASSERT(node < json->nodes_count);
    return node;
}

static blk_lsp_signatures signatures_read(const bk_json *json, uint32_t value) {
    blk_lsp_signatures own = {
        .active = BLK_LSP_NONE, .signature = BLK_LSP_NONE, .parameter = BLK_LSP_NONE};
    if (value >= json->nodes_count) return own;
    const uint32_t list = bk_json_member(json, value, "signatures");
    if (!list_has_any(json, list)) return own;
    own.count = json->nodes[list].count;
    uint32_t active = 0;
    const uint32_t node = bk_json_member(json, value, "activeSignature");
    // One that is not there is the first one, as the protocol says.
    const bool is_there = bk_lsp_number_of(json, node, &active) && active < own.count;
    own.active = is_there ? active : 0;
    own.signature = list_item(json, list, own.active);
    // The signature may say its own, and null is no parameter.
    const uint32_t which = own_or_usual(json, own.signature, value, "activeParameter");
    if (bk_json_is(json, which, BK_JSON_NULL)) return own;
    uint32_t parameter = 0;
    const uint32_t all = bk_json_member(json, own.signature, "parameters");
    if (!bk_lsp_number_of(json, which, &parameter)) parameter = 0;
    own.parameter = list_item(json, all, parameter);
    return own;
}

blk_result blk_lsp_signatures_get(const blk_lsp_answer *from, blk_lsp_signatures *signatures) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(from->lsp != NULL);
    BK_ASSERT(signatures != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const blk_result known = bk_app_lsp_signatures_fits(signatures);
    if (known != BLK_OK) return known;
    const blk_lsp_signatures own = signatures_read(&from->lsp->client.json, from->value);
    bk_app_lsp_signatures_write(signatures, &own);
    return BLK_OK;
}

// Words ------------------------------------------------------------------------------------------

static void words_add(bk_lsp_write *write, blk_piece piece) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(piece.text != NULL || piece.text_bytes == 0);
    if (piece.text_bytes > 0) bk_lsp_write_letters(write, piece.text, piece.text_bytes);
}

static void words_mark(bk_lsp_write *write, const char *mark) {
    uint32_t bytes = 0;
    BK_ASSERT(mark != NULL);
    while (mark[bytes] != '\0') bytes += 1;
    BK_ASSERT(bytes > 0);
    bk_lsp_write_letters(write, (const uint8_t *)mark, bytes);
}

// How many back quotes go around a code: more than any run of them that could close it, which is
// one at the start of a line, after three blanks at most.
static uint32_t words_fence(blk_piece code) {
    uint32_t longest = 0;
    uint32_t run = 0;
    uint32_t blanks = 0;
    bool is_start = true;
    BK_ASSERT(code.text != NULL || code.text_bytes == 0);
    for (uint64_t at = 0; at < code.text_bytes; at += 1) {
        const uint8_t letter = code.text[at];
        if (letter == '\n' || letter == '\r') {
            is_start = true;
            run = 0;
            blanks = 0;
        } else if (is_start && letter == '`') {
            run += 1;
            if (run > longest) longest = run;
        } else if (is_start && letter == ' ' && run == 0 && blanks < 3) {
            blanks += 1;
        } else {
            is_start = false;
        }
    }
    BK_ASSERT(longest <= code.text_bytes);
    return longest < 3 ? 3 : longest + 1U;
}

// Whether a value is the `contents` of a hover: its key is the node before it.
static bool words_are_hover(const bk_json *json, uint32_t node) {
    BK_ASSERT(node < json->nodes_count);
    return node > 0 && bk_json_is_text(json, node - 1U, "contents");
}

// A text, `MarkupContent`, or `MarkedString` with its language. Whether it is Markdown: a text
// alone only is if it is a `MarkedString`.
static bool words_one(bk_lsp_write *write, const bk_json *json, uint32_t node, bool is_marked) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(node < json->nodes_count);
    if (bk_json_is(json, node, BK_JSON_STRING)) {
        words_add(write, bk_lsp_text_of(json, node));
        return is_marked;
    }
    const blk_piece text = bk_lsp_text_of(json, bk_json_member(json, node, "value"));
    const uint32_t language = bk_json_member(json, node, "language");
    if (language == BK_JSON_NONE) {
        words_add(write, text);
        return !bk_json_is_text(json, bk_json_member(json, node, "kind"), "plaintext");
    }
    const uint32_t fence = words_fence(text);
    for (uint32_t left = fence; left > 0; left -= 1) words_mark(write, "`");
    words_add(write, bk_lsp_text_of(json, language));
    words_mark(write, "\n");
    words_add(write, text);
    words_mark(write, "\n");
    for (uint32_t left = fence; left > 0; left -= 1) words_mark(write, "`");
    return true;
}

blk_result blk_lsp_words_get(const blk_lsp_answer *from, uint8_t *words, uint32_t words_max,
    uint32_t *words_bytes, uint32_t *is_markdown) {
    BK_ASSERT(from != NULL);
    const blk_lsp *lsp = from->lsp;
    const uint32_t value = from->value;
    BK_ASSERT(words != NULL || words_max == 0);
    BK_ASSERT(words_bytes != NULL);
    BK_ASSERT(is_markdown != NULL);
    if (from->reserved != 0) return BLK_UNSUPPORTED;
    const bk_json *json = &lsp->client.json;
    *words_bytes = 0;
    *is_markdown = 0;
    if (value >= json->nodes_count || bk_json_is(json, value, BK_JSON_NULL)) return BLK_OK;
    bk_lsp_write write = bk_lsp_write_plain(words, words_max);
    if (bk_json_is(json, value, BK_JSON_ARRAY)) {
        bk_lsp_list list = bk_lsp_list_of(lsp, value);
        uint32_t item = 0;
        while (bk_lsp_list_next(&list, &item)) {
            if (write.wanted > 0) words_mark(&write, "\n\n");
            (void)words_one(&write, json, item, true);
        }
        *is_markdown = 1;
    } else if (words_one(&write, json, value, words_are_hover(json, value))) {
        *is_markdown = 1;
    }
    // The back quotes around a code of back quotes may take twice as much as it.
    *words_bytes = write.wanted < UINT32_MAX ? (uint32_t)write.wanted : UINT32_MAX;
    return write.is_full ? BLK_LIMIT_REACHED : BLK_OK;
}
