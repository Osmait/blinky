#include "treesitter/parse.h"

#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/reader.h"
#include "treesitter/block.h"
#include "treesitter/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tree_sitter/api.h>

void ts_parse_open(ts_parse *parse, const TSLanguage *grammar, uint64_t steps_max) {
    BK_ASSERT(grammar != NULL);
    BK_ASSERT(steps_max > 0);
    parse->grammar = grammar;
    parse->parser = NULL;
    parse->tree = NULL;
    parse->edits = (ts_edits){.count = 0};
    parse->is_running = false;
    parse->gave_up_bytes = 0;
    parse->steps_max = steps_max;
    parse->steps_total = 0;
    parse->steps_left = 0;
    parse->parts_count = 0;
}

void ts_edits_add(ts_edits *edits, const TSInputEdit *edit) {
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

bool ts_parse_must_wait(const ts_parse *parse, uint32_t text_bytes, bool is_asked) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(parse->gave_up_bytes == 0 || parse->tree == NULL);
    if (parse->gave_up_bytes == 0 || is_asked) return false;
    return text_bytes > parse->gave_up_bytes / 2U;
}

void ts_parse_begin(ts_parse *parse, const ts_edits *edits) {
    BK_ASSERT(!parse->is_running);
    BK_ASSERT(edits->count <= TS_EDITS_MAX);
    parse->edits = *edits;
    parse->is_running = true;
    parse->steps_total = 0;
    parse->parts_count = 0;
}

void ts_parse_forget(ts_parse *parse, uint32_t text_bytes) {
    BK_ASSERT(parse->block.used_bytes == 0);
    BK_ASSERT(parse->block.out == NULL);
    parse->parser = NULL;
    parse->tree = NULL;
    parse->is_running = false;
    parse->parts_count = 0;
    parse->gave_up_bytes = text_bytes == 0 ? 1U : text_bytes;
}

// ------------------------------------------------------------------- What changed of colour

// Adds a part, which joins the ones that it touches. When there are too many, the two that are
// nearest would be the best ones to join, but the last one with it is enough.
static void parts_add(ts_parse *parse, ts_part part) {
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
        const ts_part *low = &parse->parts[first];
        const ts_part *high = &parse->parts[last - 1U];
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

// Up to whole lines, because a condition may look at what is next to a node.
static ts_part part_of_lines(const bk_reader *text, uint32_t start, uint32_t end) {
    const uint32_t size = bk_reader_end(text).of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= size);
    const bk_tree_sums first = bk_reader_place(text, (bk_byte){start});
    const bk_tree_sums last = bk_reader_place(text, (bk_byte){end});
    const bk_line_bytes line = bk_reader_line(text, (bk_line){last.of[BK_SUM_BREAKS]});
    return (ts_part){.start = bk_reader_line(text, (bk_line){first.of[BK_SUM_BREAKS]}).start,
        .end = line.end < size ? line.end + 1U : size};
}

// Where the letters of an edit are after the ones that came later.
static ts_part edit_now(const ts_edits *edits, uint32_t index) {
    BK_ASSERT(index < edits->count);
    BK_ASSERT(edits->count <= TS_EDITS_MAX);
    ts_part part = {.start = edits->list[index].start_byte, .end = edits->list[index].new_end_byte};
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
    ts_parse *parse;
    const bk_reader *text;
    uint32_t text_bytes;
    ts_parse_result result;
} parse_work;

static const char *text_read(void *context, uint32_t byte, TSPoint point, uint32_t *bytes) {
    (void)point;
    const parse_work *work = context;
    BK_ASSERT(work->text != NULL);
    BK_ASSERT(bytes != NULL);
    *bytes = 0;
    // tree-sitter may ask for what is after the end.
    if (byte >= work->text_bytes) return "";
    const bk_chunk chunk = bk_reader_chunk_after(work->text, (bk_byte){byte});
    *bytes = chunk.size_bytes;
    return (const char *)chunk.text;
}

static bool parse_stops(TSParseState *state) {
    const parse_work *work = state->payload;
    ts_parse *parse = work->parse;
    BK_ASSERT(parse->is_running);
    BK_ASSERT(parse->steps_total <= parse->steps_max);
    if (parse->steps_left == 0 || parse->steps_total == parse->steps_max) return true;
    parse->steps_left -= 1;
    parse->steps_total += 1;
    return false;
}

static void parts_find(const parse_work *work, const TSTree *made) {
    ts_parse *parse = work->parse;
    BK_ASSERT(made != NULL);
    BK_ASSERT(parse->parts_count == 0);
    if (parse->tree == NULL) {
        parts_add(parse, (ts_part){.start = 0, .end = work->text_bytes});
        return;
    }
    for (uint32_t index = 0; index < parse->edits.count; index += 1) {
        const ts_part part = edit_now(&parse->edits, index);
        parts_add(parse, part_of_lines(work->text, part.start, part.end));
    }
    uint32_t count = 0;
    TSRange *ranges = ts_tree_get_changed_ranges(parse->tree, made, &count);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t size = work->text_bytes;
        const uint32_t start = ranges[index].start_byte;
        const uint32_t end = ranges[index].end_byte;
        parts_add(
            parse, part_of_lines(work->text, start < size ? start : size, end < size ? end : size));
    }
    blk_ts_block_free(ranges);
}

static void parse_go(void *context) {
    parse_work *work = context;
    ts_parse *parse = work->parse;
    BK_ASSERT(parse->is_running);
    if (parse->parser == NULL) {
        BK_ASSERT(parse->tree == NULL);
        parse->parser = ts_parser_new();
        const bool is_good = ts_parser_set_language(parse->parser, parse->grammar);
        BK_ASSERT(is_good); // `blk_ts_language_create` looked at its version.
    }
    if (parse->steps_total == 0 && parse->tree != NULL) {
        for (uint32_t index = 0; index < parse->edits.count; index += 1) {
            ts_tree_edit(parse->tree, &parse->edits.list[index]);
        }
        if (parse->edits.is_lost) {
            ts_tree_delete(parse->tree);
            parse->tree = NULL;
        }
    }
    const TSParseOptions options = {.payload = work, .progress_callback = parse_stops};
    const TSInput input = {
        .payload = work, .read = text_read, .encoding = TSInputEncodingUTF8, .decode = NULL};
    TSTree *made = ts_parser_parse_with_options(parse->parser, parse->tree, input, options);
    if (made == NULL) {
        work->result = TS_PARSE_MORE;
        return;
    }
    parts_find(work, made);
    if (parse->tree != NULL) ts_tree_delete(parse->tree);
    parse->tree = made;
    parse->edits = (ts_edits){.count = 0};
    work->result = TS_PARSE_DONE;
}

ts_parse_result ts_parse_run(ts_parse *parse, const bk_reader *text, uint32_t steps) {
    BK_ASSERT(parse->is_running);
    BK_ASSERT(steps > 0);
    parse_work work = {.parse = parse,
        .text = text,
        .text_bytes = bk_reader_end(text).of[BK_SUM_BYTES],
        .result = TS_PARSE_GAVE_UP};
    parse->steps_left = steps;
    const bool had_tree = parse->tree != NULL;
    const ts_block_end end = ts_block_run(&parse->block, parse_go, &work);
    if (end != TS_BLOCK_DONE) {
        ts_parse_forget(parse, work.text_bytes);
        if (!had_tree) return TS_PARSE_GAVE_UP;
        // The old tree was in the block too. Without it the text may fit, so it goes once more.
        ts_parse_begin(parse, &(ts_edits){.count = 0});
        return TS_PARSE_MORE;
    }
    if (work.result == TS_PARSE_MORE && parse->steps_total == parse->steps_max) {
        ts_block_drop(&parse->block);
        ts_parse_forget(parse, work.text_bytes);
        return TS_PARSE_GAVE_UP;
    }
    if (work.result == TS_PARSE_DONE) {
        parse->is_running = false;
        parse->gave_up_bytes = 0;
    }
    return work.result;
}
