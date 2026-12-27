#include "language/indents.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define NONE UINT32_MAX
#define PAGE BK_INDENTS_PAGE_LINES
#define SUM_LINES 0U
#define SUM_TEXTS 1U // The lines that are not blank.
// Twice what a page has, so that no page starts where another one ends and the tree joins none.
#define SLOT_LINES (2U * PAGE)
// Two pages in a row never fit in one, so a full tree has two for each `PAGE` lines.
#define PAGE_LINES_MIN (PAGE / 2U)
#define PAGES_MORE 8U
#define PAGE_BYTES ((uint64_t)sizeof(uint16_t) * PAGE)
// What enters, and what is left of the pages at its ends and of their neighbours.
#define FRESH_LINES (5U * PAGE)
#define NODE_PAGES_MIN (BK_TREE_NODE_ITEMS_MAX / 3U)
#define KIND_SHIFT 14U
#define STEP_BYTES 65536U
// The end of a line is looked for in so many bytes. Then the tree finds it.
#define NEAR_BYTES 512U
#define START_BYTES 64U // Of a line, that are looked at first.
#define MARK_STEPS_MAX 1000000U
// Two lines that changed with so many others between them are read in one walk, with those. To look
// for one more costs about as much.
#define NEAR_LINES 4U

// Pages ------------------------------------------------------------------------------------------

static uint16_t *page_heads(const bk_indents *indents, uint32_t page) {
    BK_ASSERT(page < indents->pages_top);
    return &indents->heads[(uint64_t)page * PAGE];
}

static uint32_t page_take(bk_indents *indents) {
    uint32_t page = indents->free_first;
    BK_ASSERT(indents->pages_free > 0);
    indents->pages_free -= 1;
    if (page != NONE) {
        indents->free_first = indents->page_next[page];
    } else {
        page = indents->pages_top;
        BK_ASSERT(page < indents->pages_max);
        indents->pages_top += 1;
    }
    bk_memory_allow(page_heads(indents, page), PAGE_BYTES);
    bk_memory_undefined(page_heads(indents, page), PAGE_BYTES);
    return page;
}

static void page_release(bk_indents *indents, uint32_t page) {
    BK_ASSERT(page < indents->pages_top);
    BK_ASSERT(indents->pages_free < indents->pages_max);
    indents->page_next[page] = indents->free_first;
    indents->free_first = page;
    indents->pages_free += 1;
    bk_memory_forbid(page_heads(indents, page), PAGE_BYTES);
}

static uint32_t item_page(const bk_tree_item *item) {
    BK_ASSERT(item->slot % SLOT_LINES == 0);
    BK_ASSERT(item->sums.of[SUM_LINES] <= PAGE);
    return item->slot / SLOT_LINES;
}

static uint32_t heads_texts(const uint16_t *heads, uint32_t count) {
    BK_ASSERT(heads != NULL);
    BK_ASSERT(count <= PAGE);
    uint32_t texts = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        texts += (uint32_t)(heads[at] >> KIND_SHIFT) != (uint32_t)BK_HEAD_BLANK ? 1U : 0U;
    }
    BK_ASSERT(texts <= count);
    return texts;
}

// A page with some lines, that nobody has yet.
static bk_tree_item page_fill(bk_indents *indents, const uint16_t *heads, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= PAGE);
    const uint32_t page = page_take(indents);
    bk_memory_copy(page_heads(indents, page), heads, sizeof(uint16_t) * (uint64_t)count);
    return (bk_tree_item){.slot = page * SLOT_LINES,
        .sums = {.of = {[SUM_LINES] = count, [SUM_TEXTS] = heads_texts(heads, count)}}};
}

static bk_tree_found page_find(const bk_indents *indents, uint32_t sum, uint32_t target) {
    BK_ASSERT(indents->root != BK_TREE_NONE);
    BK_ASSERT(sum <= SUM_TEXTS);
    const bk_tree_goal goal = {.sum = sum, .target = target, .ends_inside = false};
    return bk_tree_find(&indents->nodes, indents->root, &goal);
}

static void tree_release_pages(bk_indents *indents, uint32_t tree) {
    const uint32_t lines = bk_tree_size(&indents->nodes, tree);
    BK_ASSERT(lines > 0);
    for (uint32_t line = 0; line < lines;) {
        bk_tree_sums before = {.of = {0}};
        const bk_tree_node *leaf = bk_tree_leaf(&indents->nodes, tree, line, &before);
        BK_ASSERT(before.of[SUM_LINES] == line);
        for (uint32_t at = 0; at < leaf->count; at += 1) {
            const bk_tree_item item = bk_tree_node_item(leaf, at);
            page_release(indents, item_page(&item));
            line += item.sums.of[SUM_LINES];
        }
    }
    bk_tree_release(&indents->nodes, tree);
}

// Whole pages change for one, or for nothing.
static void pages_put(bk_indents *indents, const bk_tree_sums *start, const bk_tree_sums *end,
    const bk_tree_item *item) {
    BK_ASSERT(start->of[SUM_LINES] <= end->of[SUM_LINES]);
    BK_ASSERT(indents->nodes.count_free >=
              bk_tree_nodes_needed(&indents->nodes, indents->root, BK_TREE_NONE));
    if (item == NULL && start->of[SUM_LINES] == end->of[SUM_LINES]) return;
    const bk_tree_change change = {
        .start = *start, .end = *end, .item = item, .tree = BK_TREE_NONE};
    bk_tree_run removed;
    const uint32_t tree = bk_tree_replace(&indents->nodes, &indents->root, &change, &removed);
    if (tree != BK_TREE_NONE) tree_release_pages(indents, tree);
    for (uint32_t at = 0; at < removed.count; at += 1) {
        page_release(indents, item_page(&removed.items[at]));
    }
    bk_tree_nodes_reclaim(&indents->nodes, UINT32_MAX);
}

// Changing lines ---------------------------------------------------------------------------------

// What some pages will have instead of what they have.
typedef struct indents_change {
    bk_tree_sums start; // The pages that go.
    bk_tree_sums end;
    uint32_t from; // Inside of `fresh`: there is room for a page before.
    uint32_t to;
} indents_change;

static void change_take_before(bk_indents *indents, indents_change *change, uint32_t lines_max) {
    if (change->start.of[SUM_LINES] == 0) return;
    const bk_tree_found left = page_find(indents, SUM_LINES, change->start.of[SUM_LINES] - 1U);
    const uint32_t count = left.item.sums.of[SUM_LINES];
    if (count > lines_max) return;
    BK_ASSERT(count <= change->from);
    BK_ASSERT(count > 0);
    change->from -= count;
    change->start = left.before;
    bk_memory_copy(&indents->fresh[change->from], page_heads(indents, item_page(&left.item)),
        sizeof(uint16_t) * (uint64_t)count);
}

static void change_take_after(bk_indents *indents, indents_change *change, uint32_t lines_max) {
    if (change->end.of[SUM_LINES] == indents->known) return;
    const bk_tree_found right = page_find(indents, SUM_LINES, change->end.of[SUM_LINES]);
    const uint32_t count = right.item.sums.of[SUM_LINES];
    if (count > lines_max) return;
    BK_ASSERT(count <= FRESH_LINES - change->to);
    BK_ASSERT(count > 0);
    bk_memory_copy(&indents->fresh[change->to], page_heads(indents, item_page(&right.item)),
        sizeof(uint16_t) * (uint64_t)count);
    change->to += count;
    change->end = bk_tree_sums_add(&right.before, &right.item.sums);
}

static uint32_t change_pages(const indents_change *change) {
    BK_ASSERT(change->from <= change->to);
    BK_ASSERT(change->to <= FRESH_LINES);
    return (change->to - change->from + PAGE - 1U) / PAGE;
}

// The lines go in pages as equal as they can be, and each one has more than half of a page, unless
// there is only one.
static void indents_write(bk_indents *indents, const indents_change *change) {
    const uint32_t count = change->to - change->from;
    const uint32_t pages = change_pages(change);
    BK_ASSERT(change->end.of[SUM_LINES] <= indents->known);
    indents->known -= change->end.of[SUM_LINES] - change->start.of[SUM_LINES];
    indents->known += count;
    // The ones that go give their pages first.
    pages_put(indents, &change->start, &change->end, NULL);
    bk_tree_sums place = change->start;
    for (uint32_t page = 0; page < pages; page += 1) {
        const uint32_t from = change->from + (count * page / pages);
        const uint32_t to = change->from + (count * (page + 1U) / pages);
        const bk_tree_item item = page_fill(indents, &indents->fresh[from], to - from);
        pages_put(indents, &place, &place, &item);
        place = bk_tree_sums_add(&place, &item.sums);
    }
    BK_ASSERT(bk_tree_total(&indents->nodes, indents->root).of[SUM_LINES] == indents->known);
}

// Lines take the place of others. They are in `fresh`, after two pages.
static void indents_replace(bk_indents *indents, uint32_t line, uint32_t removed, uint32_t added) {
    BK_ASSERT(line <= indents->known);
    BK_ASSERT(removed <= indents->known - line);
    BK_ASSERT(added <= PAGE);
    const bk_tree_sums total = bk_tree_total(&indents->nodes, indents->root);
    indents_change change = {.start = total, .end = total, .from = 2U * PAGE};
    change.to = change.from + added;
    // What stays of the pages that are cut.
    if (line < indents->known) {
        const bk_tree_found left = page_find(indents, SUM_LINES, line);
        const uint32_t kept = line - left.before.of[SUM_LINES];
        change.start = left.before;
        change.from -= kept;
        bk_memory_copy(&indents->fresh[change.from], page_heads(indents, item_page(&left.item)),
            sizeof(uint16_t) * (uint64_t)kept);
    }
    if (line + removed < indents->known) {
        const bk_tree_found right = page_find(indents, SUM_LINES, line + removed);
        const uint32_t cut = line + removed - right.before.of[SUM_LINES];
        const uint32_t kept = right.item.sums.of[SUM_LINES] - cut;
        change.end = right.before;
        if (cut > 0) {
            const uint16_t *heads = page_heads(indents, item_page(&right.item));
            bk_memory_copy(
                &indents->fresh[change.to], &heads[cut], sizeof(uint16_t) * (uint64_t)kept);
            change.to += kept;
            change.end = bk_tree_sums_add(&right.before, &right.item.sums);
        }
    }
    // A neighbour comes too if it fits with the page that will be next to it.
    uint32_t pages = change_pages(&change);
    const uint32_t first = pages == 0 ? 0 : (change.to - change.from) / pages;
    change_take_before(indents, &change, PAGE - first);
    pages = change_pages(&change);
    const uint32_t count = change.to - change.from;
    const uint32_t last = pages == 0 ? 0 : count - (count * (pages - 1U) / pages);
    change_take_after(indents, &change, PAGE - last);
    indents_write(indents, &change);
    indents->version += 1;
}

static void indents_cut(bk_indents *indents, uint32_t line) {
    BK_ASSERT(line <= indents->known);
    if (line == indents->known) return;
    indents_replace(indents, line, indents->known - line, 0);
    BK_ASSERT(indents->known == line);
}

// Reading ----------------------------------------------------------------------------------------

// Goes over the lines of a text, one after another. The piece that is near has where the line
// starts, unless that is the end of the text.
typedef struct lines_walk {
    const bk_reader *reader;
    bk_reader_seen seen;
} lines_walk;

static lines_walk lines_walk_open(const bk_reader *reader, uint32_t line) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(line < bk_line_count(reader));
    lines_walk walk = {.reader = reader, .seen = {.has_line = false}};
    (void)bk_reader_line_seen(reader, (bk_line){line}, &walk.seen);
    return walk;
}

// The next line, which has to exist.
static void lines_walk_next(lines_walk *walk) {
    bk_reader_seen *seen = &walk->seen;
    const uint32_t start = seen->bytes.end + 1U;
    const uint32_t chunk_end = seen->near.start + seen->near.chunk.size_bytes;
    BK_ASSERT(start > seen->bytes.start);
    if (start < chunk_end) {
        const uint32_t rest = chunk_end - start;
        const uint32_t near = rest < NEAR_BYTES ? rest : NEAR_BYTES;
        const uint8_t *text = &seen->near.chunk.text[start - seen->near.start];
        const uint32_t size = (uint32_t)bk_utf8_find_byte(text, near, '\n');
        if (size < near) {
            seen->bytes = (bk_line_bytes){.start = start, .end = start + size};
            seen->line += 1;
            return;
        }
    }
    // The lines that were found just above did not look for their end.
    if (seen->ahead.start < seen->near.start) seen->ahead = seen->near;
    (void)bk_reader_line_seen(walk->reader, (bk_line){seen->line + 1U}, seen);
    BK_ASSERT(seen->bytes.start == start);
}

// Most marks start with `^`, and then the rest of the line has nothing to say.
static bool mark_is_at_start(const bk_pattern *pattern) {
    BK_ASSERT(pattern->ops_count > 0);
    uint32_t at = 0;
    while (at < pattern->ops_count && pattern->ops[at].kind == BK_OP_SAVE) at += 1;
    return at < pattern->ops_count && pattern->ops[at].kind == BK_OP_TEXT_START;
}

// The start of a line, or all of it.
typedef struct mark_line {
    bk_name text;
    bool is_whole;
    bool is_enough; // Nobody looked for what comes after this text.
} mark_line;

// Where a pattern of the language starts in a line, or `NONE`.
static uint32_t mark_find(bk_indents *indents, uint32_t pattern, mark_line *line) {
    const bk_language *language = bk_indents_language(indents);
    BK_ASSERT(pattern <= language->own_patterns_count);
    BK_ASSERT(pattern > 0);
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    const bk_pattern *mark = &language->patterns_own[pattern - 1U];
    const bk_pattern_text where = {.text = line->text.text,
        .size_bytes = line->text.size,
        .is_anchored = mark_is_at_start(mark)};
    indents->room.steps_left = MARK_STEPS_MAX;
    const bk_match_result found = bk_pattern_match(mark, &indents->room, &where, places);
    if (!line->is_whole && indents->room.reach >= line->text.size) line->is_enough = false;
    return found == BK_MATCH_FOUND ? places[0] : NONE;
}

// `computeRanges` looks for both marks at once, and the first one of the line says what it is. If
// the patterns have different flags it cannot, and the one that opens comes before.
static bk_head_kind line_kind(bk_indents *indents, mark_line *line) {
    const bk_language *language = bk_indents_language(indents);
    if (language == NULL) return BK_HEAD_TEXT;
    const bk_own_rules *own = &language->own;
    BK_ASSERT((own->fold_open == 0) == (own->fold_close == 0));
    if (own->fold_open == 0) return BK_HEAD_TEXT;
    const uint32_t opens = mark_find(indents, own->fold_open, line);
    const uint32_t flags = language->own_sources[own->fold_open - 1U].flags;
    const bool is_one = flags == language->own_sources[own->fold_close - 1U].flags;
    if (opens == 0 || (opens != NONE && !is_one)) return BK_HEAD_OPENS;
    const uint32_t closes = mark_find(indents, own->fold_close, line);
    if (opens == NONE && closes == NONE) return BK_HEAD_TEXT;
    BK_ASSERT(opens != NONE || closes != NONE);
    return closes < opens ? BK_HEAD_CLOSES : BK_HEAD_OPENS;
}

// The text of the start of a line of the walk that is in several pieces: so many bytes, or some
// less, because no letter is cut.
static bk_name line_copy(bk_indents *indents, const lines_walk *walk, uint32_t size) {
    const bk_line_bytes bytes = walk->seen.bytes;
    BK_ASSERT(size <= bytes.end - bytes.start);
    BK_ASSERT(size <= indents->line_bytes_max);
    bk_reader_near from = walk->seen.near;
    (void)bk_reader_copy_near(walk->reader, (bk_byte){bytes.start}, indents->line, size, &from);
    if (size < bytes.end - bytes.start) {
        while (size > 1U && bk_utf8_is_tail(indents->line[size - 1U])) size -= 1;
        if (size > 1U && indents->line[size - 1U] >= 0x80U) size -= 1;
    }
    return (bk_name){.text = indents->line, .size = size};
}

// Its blanks, and how many columns they take.
static uint32_t blanks_count(bk_name text, uint32_t tab, uint32_t *depth) {
    const uint32_t most = text.size < BK_HEAD_BLANKS_MAX ? text.size : BK_HEAD_BLANKS_MAX;
    BK_ASSERT(text.text != NULL);
    BK_ASSERT(tab > 0);
    uint32_t at = 0;
    *depth = 0;
    for (; at < most; at += 1) {
        if (text.text[at] == ' ') {
            *depth += 1;
        } else if (text.text[at] == '\t') {
            *depth += tab - (*depth % tab);
        } else {
            break;
        }
    }
    return at;
}

static uint16_t line_head(bk_indents *indents, const lines_walk *walk) {
    const bk_line_bytes bytes = walk->seen.bytes;
    const bk_reader_near *near = &walk->seen.near;
    const uint32_t size = bytes.end - bytes.start;
    const uint32_t tab = indents->rules.tab_size;
    BK_ASSERT(indents->line_bytes_max >= BK_HEAD_BLANKS_MAX);
    if (size == 0) return (uint16_t)((uint32_t)BK_HEAD_BLANK << KIND_SHIFT);
    // A line that was cut many times is in as many pieces, and its start says nearly always what it
    // is.
    const uint32_t part = size < START_BYTES ? size : START_BYTES;
    const bool is_near = bytes.end <= near->start + near->chunk.size_bytes;
    mark_line line = {.is_whole = is_near || part == size, .is_enough = true};
    if (is_near) {
        line.text = (bk_name){.text = &near->chunk.text[bytes.start - near->start], .size = size};
    } else {
        line.text = line_copy(indents, walk, part);
    }
    uint32_t depth = 0;
    uint32_t blanks = blanks_count(line.text, tab, &depth);
    if (blanks == line.text.size && !line.is_whole) {
        const uint32_t most = size < BK_HEAD_BLANKS_MAX ? size : BK_HEAD_BLANKS_MAX;
        line = (mark_line){
            .text = line_copy(indents, walk, most), .is_whole = most == size, .is_enough = true};
        blanks = blanks_count(line.text, tab, &depth);
    }
    if (blanks == size) return (uint16_t)((uint32_t)BK_HEAD_BLANK << KIND_SHIFT);
    bk_head_kind kind = BK_HEAD_TEXT;
    if (size <= indents->line_bytes_max) {
        kind = line_kind(indents, &line);
        if (!line.is_enough) {
            line = (mark_line){.text = line_copy(indents, walk, size), .is_whole = true};
            kind = line_kind(indents, &line);
        }
    }
    const uint32_t kept = depth < BK_HEAD_DEPTH_MAX ? depth : BK_HEAD_DEPTH_MAX;
    return (uint16_t)(((uint32_t)kind << KIND_SHIFT) | kept);
}

// How many of `lines` lines went to `fresh`, after `STEP_BYTES` no more.
static uint32_t indents_read(
    bk_indents *indents, const bk_reader *reader, uint32_t line, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= PAGE);
    lines_walk walk = lines_walk_open(reader, line);
    uint32_t bytes = 0;
    for (uint32_t at = 0; at < lines; at += 1) {
        if (at > 0) lines_walk_next(&walk);
        indents->fresh[(2U * PAGE) + at] = line_head(indents, &walk);
        const uint32_t size = walk.seen.bytes.end - walk.seen.bytes.start;
        bytes += size < indents->line_bytes_max ? size : indents->line_bytes_max;
        if (bytes >= STEP_BYTES) return at + 1U;
    }
    return lines;
}

// Following the text -----------------------------------------------------------------------------

// The lines that wait, as they are now. In a page with as many lines with text as before,
// they only take their place.
static void touched_read(bk_indents *indents, const bk_reader *reader) {
    uint32_t line = indents->touched;
    const uint32_t end = line + indents->touched_lines;
    const uint32_t fresh_first = 2U * PAGE; // Where `indents_read` writes.
    BK_ASSERT(end <= indents->known);
    indents->touched_lines = 0;
    while (line < end) {
        const bk_tree_found page = page_find(indents, SUM_LINES, line);
        const uint32_t inside = line - page.before.of[SUM_LINES];
        const uint32_t rest = page.item.sums.of[SUM_LINES] - inside;
        const uint32_t count = indents_read(
            indents, reader, line, rest < end - line ? rest : end - line);
        const uint16_t *fresh = &indents->fresh[fresh_first];
        uint16_t *own = &page_heads(indents, item_page(&page.item))[inside];
        const uint64_t bytes = sizeof(uint16_t) * (uint64_t)count;
        if (bk_memory_is_equal(own, fresh, bytes)) {
            line += count;
            continue;
        }
        if (heads_texts(own, count) == heads_texts(fresh, count)) {
            bk_memory_copy(own, fresh, bytes);
            indents->version += 1;
        } else {
            indents_replace(indents, line, count, count);
        }
        line += count;
    }
    BK_ASSERT(indents->touched_lines == 0);
}

// More lines to read when the command ends, which are known.
static void touched_add(
    bk_indents *indents, const bk_reader *reader, uint32_t line, uint32_t lines) {
    BK_ASSERT(lines > 0);
    BK_ASSERT(lines <= indents->known - line);
    const uint32_t first = indents->touched;
    const uint32_t end = first + indents->touched_lines;
    BK_ASSERT(indents->touched_lines == 0 || end <= indents->known);
    const bool is_near = line + lines + NEAR_LINES > first && line <= end + NEAR_LINES;
    if (indents->touched_lines == 0 || !is_near) {
        if (indents->touched_lines > 0) touched_read(indents, reader);
        indents->touched = line;
        indents->touched_lines = lines;
        return;
    }
    indents->touched = line < first ? line : first;
    indents->touched_lines = (line + lines > end ? line + lines : end) - indents->touched;
}

// Where the lines that wait are after a change. The ones that it touches are part of it.
static void touched_move(bk_indents *indents, uint32_t line, uint32_t removed, uint32_t added) {
    if (indents->touched_lines == 0) return;
    BK_ASSERT(removed > 0);
    BK_ASSERT(added > 0);
    const uint32_t end_old = line + removed;
    uint32_t first = indents->touched;
    uint32_t end = first + indents->touched_lines;
    if (first >= end_old) {
        first = first - removed + added;
    } else if (first > line) {
        first = line;
    }
    if (end >= end_old) {
        end = end - removed + added;
    } else if (end > line) {
        end = line + added;
    }
    BK_ASSERT(first < end);
    indents->touched = first;
    indents->touched_lines = end - first;
}

// From a line on, nothing is known, and nothing waits.
static void indents_forget(bk_indents *indents, uint32_t line) {
    indents_cut(indents, line);
    BK_ASSERT(indents->known <= line);
    const uint32_t end = indents->touched + indents->touched_lines;
    if (indents->touched_lines == 0 || end <= line) return;
    indents->touched_lines = indents->touched < line ? line - indents->touched : 0;
    BK_ASSERT(indents->touched_lines == 0 || indents->touched + indents->touched_lines == line);
}

// Some lines are others now, and nobody reads them yet: a command may cut or join a line once for
// each cursor, and at its end every line is read once. Until then they start as the old ones did.
static void lines_wait(bk_indents *indents, uint32_t line, uint32_t removed, uint32_t added) {
    BK_ASSERT(added <= PAGE);
    BK_ASSERT(removed <= indents->known - line);
    if (removed != added) {
        const uint32_t fresh_first = 2U * PAGE; // Where `indents_replace` reads.
        uint16_t *fresh = &indents->fresh[fresh_first];
        for (uint32_t at = 0; at < added; at += 1) {
            if (at >= removed) {
                fresh[at] = fresh[at - 1U];
                continue;
            }
            const bk_tree_found page = page_find(indents, SUM_LINES, line + at);
            fresh[at] = page_heads(
                indents, item_page(&page.item))[line + at - page.before.of[SUM_LINES]];
        }
        indents_replace(indents, line, removed, added);
    }
    touched_move(indents, line, removed, added);
}

static void indents_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_indents *indents = context;
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    const uint32_t removed = change->end_old.of[BK_SUM_BREAKS] - line + 1U;
    const uint32_t added = change->end_new.of[BK_SUM_BREAKS] - line + 1U;
    if (line >= indents->known) return;
    BK_ASSERT(removed > 0);
    BK_ASSERT(added > 0);
    // What would take long, or would leave a hole, is for the steps.
    const uint32_t bytes = change->end_new.of[BK_SUM_BYTES] - change->start.of[BK_SUM_BYTES];
    const bool is_cut = removed > indents->known - line || added > PAGE ||
                        (bytes >= STEP_BYTES && added > 1U &&
                            indents_read(indents, reader, line, added) < added);
    if (is_cut) {
        indents_forget(indents, line);
        return;
    }
    lines_wait(indents, line, removed, added);
    touched_add(indents, reader, line, added);
    if (indents->known > indents->lines_max) indents_forget(indents, indents->lines_max);
}

static void indents_finish(void *context, const bk_reader *reader) {
    bk_indents *indents = context;
    BK_ASSERT(indents->document != NULL);
    BK_ASSERT(reader != NULL);
    if (indents->touched_lines > 0) touched_read(indents, reader);
}

// The object -------------------------------------------------------------------------------------

bk_indents_room bk_indents_room_create(bk_arena *arena, uint32_t lines_max) {
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(lines_max <= BK_INDENTS_LINES_MAX);
    const uint32_t pages = (lines_max / PAGE_LINES_MIN) + PAGES_MORE;
    bk_indents_room room = {
        .heads = bk_arena_take(
            arena, sizeof(uint16_t) * (uint64_t)PAGE * pages, BK_ARENA_ALIGNMENT_BYTES_MAX),
        .page_next = bk_arena_take(arena, sizeof(uint32_t) * (uint64_t)pages, alignof(uint32_t)),
        .nodes = bk_tree_nodes_empty(),
        .pages_max = pages,
        .lines_max = lines_max,
    };
    // The room for a change grows with the levels of the tree.
    uint32_t levels = 1;
    for (uint32_t left = pages; left > NODE_PAGES_MIN; left /= NODE_PAGES_MIN) levels += 1;
    BK_ASSERT(levels < BK_TREE_HEIGHT_MAX);
    const uint32_t count = (pages / NODE_PAGES_MIN) + 1U + (2U * (8U + (6U * (levels + 1U))));
    const uint32_t chunks = (count + BK_TREE_CHUNK_NODES - 1U) / BK_TREE_CHUNK_NODES;
    bk_tree_nodes_add(&room.nodes, arena, chunks * BK_TREE_CHUNK_NODES);
    if (!bk_arena_is_measuring(arena)) bk_memory_forbid(room.heads, PAGE_BYTES * pages);
    return room;
}

// No line is in it yet.
static void indents_room_use(bk_indents *indents, const bk_indents_room *room) {
    BK_ASSERT(room->pages_max > 0);
    BK_ASSERT(room->lines_max > 0);
    indents->heads = room->heads;
    indents->page_next = room->page_next;
    indents->nodes = room->nodes;
    indents->root = BK_TREE_NONE;
    indents->pages_max = room->pages_max;
    indents->pages_top = 0;
    indents->pages_free = room->pages_max;
    indents->free_first = NONE;
    indents->lines_max = room->lines_max;
}

void bk_indents_grow(bk_indents *indents, const bk_indents_room *room) {
    BK_ASSERT(room->lines_max > indents->lines_max);
    BK_ASSERT(indents->touched_lines == 0);
    const bk_indents before = *indents;
    indents_room_use(indents, room);
    bk_tree_sums place = {.of = {0}};
    while (place.of[SUM_LINES] < before.known) {
        bk_tree_sums leaf_start = {.of = {0}};
        const bk_tree_node *leaf = bk_tree_leaf(
            &before.nodes, before.root, place.of[SUM_LINES], &leaf_start);
        BK_ASSERT(leaf_start.of[SUM_LINES] == place.of[SUM_LINES]);
        for (uint32_t at = 0; at < leaf->count; at += 1) {
            const bk_tree_item old = bk_tree_node_item(leaf, at);
            const bk_tree_item item = page_fill(
                indents, page_heads(&before, item_page(&old)), old.sums.of[SUM_LINES]);
            pages_put(indents, &place, &place, &item);
            place = bk_tree_sums_add(&place, &item.sums);
        }
    }
    // The same lines, and as they were, so the version is the same too.
    BK_ASSERT(place.of[SUM_LINES] == before.known);
}

bk_indents bk_indents_create(bk_arena *arena, const bk_indents_limits *limits) {
    BK_ASSERT(limits->line_bytes_max >= BK_HEAD_BLANKS_MAX);
    BK_ASSERT(limits->pattern_ways_max > 0);
    const bk_indents_room room = bk_indents_room_create(arena, limits->lines_max);
    bk_indents indents = {
        .version = 1,
        .line = bk_arena_take(arena, limits->line_bytes_max, 1),
        .line_bytes_max = limits->line_bytes_max,
        .room = bk_pattern_room_create(
            arena, limits->pattern_ways_max, limits->pattern_marks_words),
        .fresh = bk_arena_take(arena, sizeof(uint16_t) * (uint64_t)FRESH_LINES, alignof(uint16_t)),
    };
    indents_room_use(&indents, &room);
    return indents;
}

bk_result bk_indents_attach(
    bk_indents *indents, bk_document *document, const bk_indents_rules *rules) {
    BK_ASSERT(indents->document == NULL);
    BK_ASSERT(indents->touched_lines == 0);
    BK_ASSERT(document != NULL);
    BK_ASSERT(rules->tab_size > 0);
    BK_ASSERT(rules->tab_size <= BK_HEAD_DEPTH_MAX);
    const bk_follower follower = {
        .context = indents, .follow = indents_follow, .finish = indents_finish};
    const bk_result result = bk_followers_add(document, &follower);
    if (result != BK_OK) return result;
    indents_cut(indents, 0);
    indents->document = document;
    indents->rules = *rules;
    return BK_OK;
}

void bk_indents_detach(bk_indents *indents) {
    BK_ASSERT(indents->document != NULL);
    bk_followers_remove(indents->document, indents);
    indents->document = NULL;
}

void bk_indents_rules_set(bk_indents *indents, const bk_indents_rules *rules) {
    BK_ASSERT(rules->tab_size > 0);
    BK_ASSERT(rules->tab_size <= BK_HEAD_DEPTH_MAX);
    const bk_indents_rules *old = &indents->rules;
    const bool is_same = old->languages == rules->languages && old->language == rules->language;
    if (is_same && old->tab_size == rules->tab_size) return;
    indents->rules = *rules;
    indents_cut(indents, 0);
    indents->version += 1;
}

bool bk_indents_is_whole(const bk_indents *indents) {
    BK_ASSERT(indents->document != NULL);
    BK_ASSERT(indents->known <= indents->lines_max);
    const bk_reader reader = bk_document_reader(indents->document);
    return indents->known == bk_line_count(&reader);
}

bool bk_indents_is_done(const bk_indents *indents) {
    BK_ASSERT(indents->known <= indents->lines_max);
    return indents->known == indents->lines_max || bk_indents_is_whole(indents);
}

bool bk_indents_step(bk_indents *indents) {
    if (bk_indents_is_done(indents)) return false;
    const bk_reader reader = bk_document_reader(indents->document);
    const uint32_t count = bk_line_count(&reader);
    const uint32_t end = count < indents->lines_max ? count : indents->lines_max;
    BK_ASSERT(indents->known < end);
    // Up to where the last page is full, so that nothing moves.
    uint32_t lines = PAGE;
    if (indents->known > 0) {
        const uint32_t last = page_find(indents, SUM_LINES, indents->known).item.sums.of[SUM_LINES];
        if (last < PAGE) lines = PAGE - last;
    }
    if (lines > end - indents->known) lines = end - indents->known;
    const uint32_t read = indents_read(indents, &reader, indents->known, lines);
    BK_ASSERT(read > 0);
    indents_replace(indents, indents->known, 0, read);
    return true;
}

// Questions --------------------------------------------------------------------------------------

bk_head bk_head_of(uint16_t kept) {
    const uint32_t kind = (uint32_t)kept >> KIND_SHIFT;
    BK_ASSERT(kind <= (uint32_t)BK_HEAD_CLOSES);
    return (bk_head){.kind = (bk_head_kind)kind, .depth = kept & BK_HEAD_DEPTH_MAX};
}

const bk_language *bk_indents_language(const bk_indents *indents) {
    const bk_indents_rules *rules = &indents->rules;
    if (rules->languages == NULL || rules->language == BK_INDEX_NONE) return NULL;
    BK_ASSERT(rules->language < rules->languages->count);
    BK_ASSERT(rules->tab_size > 0);
    return &rules->languages->languages[rules->language];
}

bool bk_indents_text(bk_indents *indents, const bk_reader *reader, bk_line line, bk_name *text) {
    const bk_line_bytes bytes = bk_reader_line(reader, line);
    const uint32_t size = bytes.end - bytes.start;
    BK_ASSERT(bytes.start <= bytes.end);
    if (size > indents->line_bytes_max) return false;
    const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){bytes.start});
    *text = (bk_name){.text = chunk.text, .size = size};
    if (chunk.size_bytes >= size) return true;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){bytes.start}, indents->line, size);
    BK_ASSERT(copied == size);
    text->text = indents->line;
    return true;
}

bk_heads bk_indents_around(const bk_indents *indents, uint32_t line) {
    BK_ASSERT(indents->touched_lines == 0);
    BK_ASSERT(line < indents->known);
    const bk_tree_spot spot = bk_tree_find_spot(&indents->nodes, indents->root, line, false);
    BK_ASSERT(spot.slot % SLOT_LINES == 0);
    BK_ASSERT(spot.start <= line);
    return (bk_heads){
        .of = page_heads(indents, spot.slot / SLOT_LINES), .line = spot.start, .lines = spot.size};
}

bk_head bk_indents_at(bk_indents *indents, const bk_reader *reader, bk_line line) {
    BK_ASSERT(indents->document != NULL);
    BK_ASSERT(line.at < bk_line_count(reader));
    if (line.at < indents->known) {
        const bk_heads heads = bk_indents_around(indents, line.at);
        return bk_head_of(heads.of[line.at - heads.line]);
    }
    const lines_walk walk = lines_walk_open(reader, line.at);
    return bk_head_of(line_head(indents, &walk));
}

static bool head_is_blank(uint16_t kept) {
    _Static_assert((uint32_t)BK_HEAD_CLOSES < (1U << (16U - KIND_SHIFT)), "a kind has two bits");
    return ((uint32_t)kept >> KIND_SHIFT) == (uint32_t)BK_HEAD_BLANK;
}

uint32_t bk_indents_text_before(const bk_indents *indents, uint32_t line) {
    BK_ASSERT(line < indents->known);
    bk_tree_found page = page_find(indents, SUM_LINES, line);
    uint32_t end = line - page.before.of[SUM_LINES];
    // In its page, or else in the closest one before that has some.
    for (uint32_t round = 0; round < 2; round += 1) {
        const uint16_t *heads = page_heads(indents, item_page(&page.item));
        while (end > 0) {
            end -= 1;
            if (!head_is_blank(heads[end])) return page.before.of[SUM_LINES] + end;
        }
        const uint32_t texts = page.before.of[SUM_TEXTS];
        if (texts == 0) return NONE;
        page = page_find(indents, SUM_TEXTS, texts - 1U);
        end = page.item.sums.of[SUM_LINES];
    }
    BK_ASSERT(false);
    return NONE;
}

uint32_t bk_indents_text_after(const bk_indents *indents, uint32_t line) {
    BK_ASSERT(line < indents->known);
    const uint32_t texts_all = bk_tree_total(&indents->nodes, indents->root).of[SUM_TEXTS];
    bk_tree_found page = page_find(indents, SUM_LINES, line);
    uint32_t at = line - page.before.of[SUM_LINES] + 1U;
    for (uint32_t round = 0; round < 2; round += 1) {
        const uint16_t *heads = page_heads(indents, item_page(&page.item));
        for (; at < page.item.sums.of[SUM_LINES]; at += 1) {
            if (!head_is_blank(heads[at])) return page.before.of[SUM_LINES] + at;
        }
        const uint32_t texts = page.before.of[SUM_TEXTS] + page.item.sums.of[SUM_TEXTS];
        if (texts == texts_all) return NONE;
        page = page_find(indents, SUM_TEXTS, texts);
        at = 0;
    }
    BK_ASSERT(false);
    return NONE;
}
