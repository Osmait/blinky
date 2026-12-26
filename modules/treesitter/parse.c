#include "treesitter/parse.h"

#include "base/assert.h"
#include "blinky.h"
#include "treesitter/block.h"
#include "treesitter/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define TS_NEAR_BYTES 1024U // That are painted again at each side of a change, at the most.
#define TS_QUOTE_BYTES 8U   // Of what opens or closes a string: `R"abc(` is one of the longest.
#define TS_ABOVE_MAX 8U     // Nodes that are looked at around a word.
// What a text may use before it is taken as one that never ends. A few that do end need as many:
// 400 tags of TSX without a parent take 1,077 steps in 1,600 bytes.
#define TS_STEPS_LEAST 500U // Of any text, and as many more for each KiB.
// Above this its size cannot be the reason. A file takes up to 26 steps for each KiB and 30 bytes
// of the block for each one, and tokens of one letter some 50 steps and 280 bytes.
#define TS_LONG_STEPS 100U
#define TS_LONG_BLOCK 512U
#define TS_LONG_BLOCK_LEAST (64U << 10U)

// That tree-sitter does between two times that it asks whether to pause.
#define TS_STEP_OPERATIONS 100U

void bk_ts_parse_open(bk_ts_parse *parse, const TSLanguage *grammar, uint64_t steps_max) {
    BK_ASSERT(grammar != NULL);
    BK_ASSERT(steps_max > 0);
    parse->grammar = grammar;
    parse->parser = NULL;
    parse->tree = NULL;
    parse->cursor = NULL;
    parse->edits = (bk_ts_edits){.count = 0};
    parse->is_running = false;
    parse->is_paused = false;
    parse->gave_up_bytes = 0;
    parse->steps_max = steps_max;
    parse->steps_most = steps_max;
    parse->steps_total = 0;
    parse->steps_left = 0;
    parse->operations = 0;
    parse->parts_count = 0;
    parse->is_reach_at_end = false;
    parse->is_reach_done = false;
}

void bk_ts_edits_add(bk_ts_edits *edits, const TSInputEdit *edit) {
    BK_ASSERT(edits->count <= TS_EDITS_MAX);
    BK_ASSERT(edit->start_byte <= edit->old_end_byte);
    BK_ASSERT(edit->start_byte <= edit->new_end_byte);
    if (edits->count == TS_EDITS_MAX) {
        edits->is_lost = true;
        return;
    }
    edits->list[edits->count] = *edit;
    edits->count += 1;
}

bool bk_ts_parse_must_wait(const bk_ts_parse *parse, uint32_t text_bytes, bool is_asked) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(parse->gave_up_bytes == 0 || parse->tree == NULL);
    if (parse->gave_up_bytes == 0 || is_asked) return false;
    return text_bytes > parse->gave_up_bytes / 2U;
}

void bk_ts_parse_begin(bk_ts_parse *parse, const bk_ts_edits *edits) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(parse->cursor == NULL);
    BK_ASSERT(edits->count <= TS_EDITS_MAX);
    parse->edits = *edits;
    parse->is_running = true;
    parse->steps_total = 0;
    parse->parts_count = 0;
}

// Whether a text did not fit because of its size, and not of what is wrong in it. Then the next one
// may be good although it is as long.
static bool parse_is_too_long(const bk_ts_parse *parse, uint32_t text_bytes) {
    BK_ASSERT(parse->steps_total <= parse->steps_most);
    BK_ASSERT(parse->steps_most <= parse->steps_max);
    if (parse->block.end == TS_BLOCK_FULL) {
        const uint64_t most = TS_LONG_BLOCK_LEAST + ((uint64_t)text_bytes * TS_LONG_BLOCK);
        return parse->block.size_bytes <= most;
    }
    if (parse->block.end != TS_BLOCK_DONE || parse->steps_total < parse->steps_max) return false;
    return parse->steps_max <= TS_LONG_STEPS + ((uint64_t)text_bytes * TS_LONG_STEPS / 1024U);
}

void bk_ts_parse_forget(bk_ts_parse *parse, uint32_t text_bytes) {
    BK_ASSERT(parse->block.used_bytes == 0);
    BK_ASSERT(parse->block.out == NULL);
    parse->parser = NULL;
    parse->tree = NULL;
    parse->cursor = NULL;
    parse->is_running = false;
    parse->parts_count = 0;
    parse->gave_up_bytes = 0;
    if (!parse_is_too_long(parse, text_bytes)) return;
    parse->gave_up_bytes = text_bytes == 0 ? 1U : text_bytes;
}

bool bk_ts_parse_pauses(bk_ts_parse *parse) {
    BK_ASSERT(parse->steps_total <= parse->steps_most);
    BK_ASSERT(parse->block.out != NULL); // Only tree-sitter asks.
    parse->is_paused = parse->steps_left == 0 || parse->steps_total == parse->steps_most;
    if (parse->is_paused) return true;
    parse->steps_left -= 1;
    parse->steps_total += 1;
    return false;
}

void bk_ts_parse_spend(bk_ts_parse *parse, uint32_t operations) {
    BK_ASSERT(parse->operations < TS_STEP_OPERATIONS);
    BK_ASSERT(operations <= UINT32_MAX - TS_STEP_OPERATIONS);
    const uint32_t all = parse->operations + operations;
    const uint32_t steps = all / TS_STEP_OPERATIONS;
    parse->operations = all % TS_STEP_OPERATIONS;
    parse->steps_left -= steps < parse->steps_left ? steps : parse->steps_left;
}

// ------------------------------------------------------------------- What changed of colour

// Adds a part, which joins the ones that it touches. When there are too many, the two that are
// nearest would be the best ones to join, but the last one with it is enough.
static void parts_add(bk_ts_parse *parse, bk_ts_part part) {
    BK_ASSERT(part.start <= part.end);
    BK_ASSERT(parse->parts_count <= TS_PARTS_MAX);
    if (part.start == part.end) return;
    uint32_t first = 0;
    while (first < parse->parts_count && parse->parts[first].end < part.start) first += 1;
    uint32_t last = first;
    while (last < parse->parts_count && parse->parts[last].start <= part.end) last += 1;
    if (first == last && parse->parts_count == TS_PARTS_MAX) {
        if (first == parse->parts_count) first -= 1;
        if (last == first) last += 1;
    }
    if (first < last) {
        const bk_ts_part *low = &parse->parts[first];
        const bk_ts_part *high = &parse->parts[last - 1U];
        if (low->start < part.start) part.start = low->start;
        if (high->end > part.end) part.end = high->end;
        parse->parts[first] = part;
        const uint32_t gone = last - first - 1U;
        for (uint32_t at = last; at < parse->parts_count; at += 1) {
            parse->parts[at - gone] = parse->parts[at];
        }
        parse->parts_count -= gone;
        return;
    }
    for (uint32_t at = parse->parts_count; at > first; at -= 1) {
        parse->parts[at] = parse->parts[at - 1U];
    }
    parse->parts[first] = part;
    parse->parts_count += 1;
}

static uint32_t text_size(const blk_text *text) {
    const uint64_t size = blk_text_end(text).byte;
    BK_ASSERT(text != NULL);
    BK_ASSERT(size <= UINT32_MAX);
    return (uint32_t)size;
}

// The bytes of the line where a place is, without its break.
static bk_ts_part line_of(const blk_text *text, uint32_t byte) {
    blk_place place = {.byte = 0};
    const blk_result found = blk_text_place(text, byte, &place);
    BK_ASSERT(found == BLK_OK);
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_result line = blk_text_line(text, place.line, &start, &end);
    BK_ASSERT(line == BLK_OK);
    return (bk_ts_part){.start = (uint32_t)start, .end = (uint32_t)end};
}

// Up to a place between two letters, before or after it.
static uint32_t place_between(const blk_text *text, uint32_t byte, bool is_after) {
    BK_ASSERT(byte <= text_size(text));
    blk_place place = {.byte = 0};
    // The start and the end of a text are always one.
    while (blk_text_place(text, byte, &place) != BLK_OK) {
        BK_ASSERT(byte > 0);
        byte = is_after ? byte + 1U : byte - 1U;
    }
    return byte;
}

// Up to whole lines, because the colour of a word also depends on what is next to it. In a very
// long line, only what is near.
static bk_ts_part part_near(const blk_text *text, uint32_t start, uint32_t end) {
    const uint32_t size = text_size(text);
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= size);
    const uint32_t line_end = line_of(text, end).end;
    bk_ts_part part = {
        .start = line_of(text, start).start, .end = line_end < size ? line_end + 1U : size};
    if (start - part.start > TS_NEAR_BYTES) {
        part.start = place_between(text, start - TS_NEAR_BYTES, false);
    }
    if (part.end - end > TS_NEAR_BYTES) part.end = place_between(text, end + TS_NEAR_BYTES, true);
    return part;
}

// The word, string or comment that has a letter, with what only opens and closes it, as its quotes.
// Nothing if the letter is between two of them.
static bk_ts_part word_of(const TSTree *tree, uint32_t byte) {
    BK_ASSERT(tree != NULL);
    TSNode node = ts_node_descendant_for_byte_range(ts_tree_root_node(tree), byte, byte + 1U);
    bk_ts_part word = {.start = byte, .end = byte};
    if (ts_node_is_null(node) || ts_node_child_count(node) > 0) return word;
    const uint32_t start = ts_node_start_byte(node);
    const uint32_t end = ts_node_end_byte(node);
    if (start > byte || end <= byte) return word;
    // To look for each one takes longer in a deep tree, so only a few.
    for (uint32_t above = 0; above < TS_ABOVE_MAX && !ts_node_is_null(node); above += 1) {
        const bk_ts_part wide = {.start = ts_node_start_byte(node), .end = ts_node_end_byte(node)};
        BK_ASSERT(wide.start <= start);
        BK_ASSERT(wide.end >= end);
        if (start - wide.start > TS_QUOTE_BYTES || wide.end - end > TS_QUOTE_BYTES) return word;
        word = wide;
        node = ts_node_parent(node);
    }
    return word;
}

// Around an edit. A condition may look at a word that is longer than what is near, and then all of
// it may have another colour, but not more than its lines.
static bk_ts_part part_of_edit(const blk_text *text, const TSTree *made, bk_ts_part edit) {
    const uint32_t size = text_size(text);
    BK_ASSERT(edit.start <= edit.end);
    BK_ASSERT(edit.end <= size);
    bk_ts_part part = part_near(text, edit.start, edit.end);
    const bk_ts_part first = line_of(text, edit.start);
    const bk_ts_part last = line_of(text, edit.end);
    // The letters before and after it, which may be of two words.
    const uint32_t places[] = {edit.start > 0 ? edit.start - 1U : 0, edit.end};
    for (uint32_t index = 0; index < 2; index += 1) {
        if (places[index] >= size) continue;
        const bk_ts_part word = word_of(made, places[index]);
        const uint32_t start = word.start > first.start ? word.start : first.start;
        const uint32_t end = word.end < last.end ? word.end : last.end;
        if (start < part.start) part.start = start;
        if (end > part.end) part.end = end;
    }
    // At the end nothing may be left, and what is before it may still have another colour.
    if (part.start == part.end && part.start > 0) {
        part.start = place_between(text, part.start - 1U, false);
    }
    return part;
}

// Where the letters of an edit are after the ones that came later.
static bk_ts_part edit_now(const bk_ts_edits *edits, uint32_t index) {
    BK_ASSERT(index < edits->count);
    BK_ASSERT(edits->count <= TS_EDITS_MAX);
    bk_ts_part part = {
        .start = edits->list[index].start_byte, .end = edits->list[index].new_end_byte};
    for (uint32_t later = index + 1U; later < edits->count; later += 1) {
        const TSInputEdit *edit = &edits->list[later];
        if (part.end < edit->start_byte) continue;
        if (part.start > edit->old_end_byte) {
            part.start = part.start - edit->old_end_byte + edit->new_end_byte;
            part.end = part.end - edit->old_end_byte + edit->new_end_byte;
            continue;
        }
        if (part.start > edit->start_byte) part.start = edit->start_byte;
        const uint32_t end = part.end > edit->old_end_byte ? part.end : edit->old_end_byte;
        part.end = end - edit->old_end_byte + edit->new_end_byte;
    }
    return part;
}

// ----------------------------------------------------------------------------- Inside of it

typedef struct parse_work {
    bk_ts_parse *parse;
    const blk_text *text;
    uint32_t text_bytes;
    bk_ts_parse_result result;
} parse_work;

static const char *text_read(void *context, uint32_t byte, TSPoint point, uint32_t *bytes) {
    (void)point;
    const parse_work *work = context;
    BK_ASSERT(work->text != NULL);
    BK_ASSERT(bytes != NULL);
    *bytes = 0;
    // tree-sitter may ask for what is after the end.
    if (byte >= work->text_bytes) return "";
    const uint8_t *letters = NULL;
    uint64_t count = 0;
    const blk_result found = blk_text_chunk(work->text, byte, &letters, &count);
    BK_ASSERT(found == BLK_OK);
    *bytes = (uint32_t)count;
    return (const char *)letters;
}

static bool parse_stops(TSParseState *state) {
    const parse_work *work = state->payload;
    BK_ASSERT(work->parse != NULL);
    BK_ASSERT(work->parse->is_running);
    return bk_ts_parse_pauses(work->parse);
}

static void parts_find(const parse_work *work, const TSTree *made) {
    bk_ts_parse *parse = work->parse;
    BK_ASSERT(made != NULL);
    BK_ASSERT(parse->parts_count == 0);
    parse->is_reach_at_end = false;
    parse->is_reach_done = parse->tree == NULL; // There is nothing out of the whole text.
    if (parse->tree == NULL) {
        parts_add(parse, (bk_ts_part){.start = 0, .end = work->text_bytes});
        return;
    }
    for (uint32_t index = 0; index < parse->edits.count; index += 1) {
        const bk_ts_part part = edit_now(&parse->edits, index);
        parts_add(parse, part_of_edit(work->text, made, part));
    }
    uint32_t count = 0;
    TSRange *ranges = ts_tree_get_changed_ranges(parse->tree, made, &count);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t size = work->text_bytes;
        const uint32_t start = ranges[index].start_byte;
        const uint32_t end = ranges[index].end_byte;
        parts_add(
            parse, part_near(work->text, start < size ? start : size, end < size ? end : size));
    }
    blk_ts_block_free(ranges);
}

static void parse_go(void *context) {
    parse_work *work = context;
    bk_ts_parse *parse = work->parse;
    BK_ASSERT(parse->is_running);
    if (parse->parser == NULL) {
        BK_ASSERT(parse->tree == NULL);
        parse->parser = ts_parser_new();
        const bool is_good = ts_parser_set_language(parse->parser, parse->grammar);
        BK_ASSERT(is_good); // `blk_ts_language_create` looked at its version.
    }
    if (parse->steps_total == 0 && parse->tree != NULL) {
        if (parse->edits.is_lost) {
            ts_tree_delete(parse->tree);
            parse->tree = NULL;
            parse->edits.count = 0;
        }
        for (uint32_t index = 0; index < parse->edits.count; index += 1) {
            ts_tree_edit(parse->tree, &parse->edits.list[index]);
        }
    }
    const TSParseOptions options = {.payload = work, .progress_callback = parse_stops};
    const TSInput input = {
        .payload = work, .read = text_read, .encoding = TSInputEncodingUTF8, .decode = NULL};
    TSTree *made = ts_parser_parse_with_options(parse->parser, parse->tree, input, options);
    if (made == NULL) {
        // Without a pause it will never give one, as when the scanner of a grammar fails.
        if (parse->is_paused) work->result = TS_PARSE_MORE;
        return;
    }
    parts_find(work, made);
    if (parse->tree != NULL) ts_tree_delete(parse->tree);
    parse->tree = made;
    parse->edits = (bk_ts_edits){.count = 0};
    work->result = TS_PARSE_DONE;
}

bk_ts_parse_result bk_ts_parse_run(bk_ts_parse *parse, const blk_text *text, uint32_t steps) {
    BK_ASSERT(parse->is_running);
    BK_ASSERT(steps > 0);
    parse_work work = {
        .parse = parse, .text = text, .text_bytes = text_size(text), .result = TS_PARSE_GAVE_UP};
    const uint64_t steps_most = TS_STEPS_LEAST +
                                ((uint64_t)work.text_bytes * TS_STEPS_LEAST / 1024U);
    parse->steps_most = steps_most < parse->steps_max ? steps_most : parse->steps_max;
    parse->steps_left = steps;
    parse->is_paused = false;
    const bool had_tree = parse->tree != NULL;
    const bk_ts_block_end end = bk_ts_block_run(&parse->block, parse_go, &work);
    BK_ASSERT(end == TS_BLOCK_DONE || work.result == TS_PARSE_GAVE_UP);
    if (work.result == TS_PARSE_GAVE_UP) {
        if (end == TS_BLOCK_DONE) bk_ts_block_drop(&parse->block);
        bk_ts_parse_forget(parse, work.text_bytes);
        if (!had_tree) return TS_PARSE_GAVE_UP;
        // The old tree was in the block too, and it has the edits already. Without it the text may
        // fit, so it goes once more.
        bk_ts_parse_begin(parse, &(bk_ts_edits){.count = 0});
        return TS_PARSE_MORE;
    }
    if (work.result == TS_PARSE_MORE && parse->steps_total == parse->steps_most) {
        bk_ts_block_drop(&parse->block);
        bk_ts_parse_forget(parse, work.text_bytes);
        return TS_PARSE_GAVE_UP;
    }
    if (work.result == TS_PARSE_DONE) {
        parse->is_running = false;
        parse->gave_up_bytes = 0;
    }
    return work.result;
}
