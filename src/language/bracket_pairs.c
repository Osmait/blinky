#include "language/bracket_pairs.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/bracket_lead.h"
#include "language/bracket_rest.h"
#include "language/bracket_tree.h"
#include "language/bracket_typing.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PAIRS_USUAL_BYTES 10U
#define PAIRS_USUAL_MORE 1000U
#define PAIRS_STEP_LINES 256U  // That go into the tree at once.
#define PAIRS_SAME_LINES 16U   // Of an edit, that are compared before they are read again.
#define PAIRS_LEAD_BYTES 2048U // Of lines without brackets. Less than what a gap can be.

uint32_t bk_bracket_pairs_usual(uint64_t text_bytes) {
    BK_ASSERT(text_bytes <= UINT32_MAX);
    const uint64_t count = (text_bytes / PAIRS_USUAL_BYTES) + PAIRS_USUAL_MORE;
    BK_ASSERT(count >= PAIRS_USUAL_MORE);
    return count < BK_BRACKET_ITEMS_MAX ? (uint32_t)count : BK_BRACKET_ITEMS_MAX;
}

bk_bracket_pairs bk_bracket_pairs_create(
    bk_arena *arena, const bk_languages *languages, uint32_t brackets_max) {
    BK_ASSERT(languages != NULL);
    BK_ASSERT(brackets_max > 0);
    uint32_t text_max = 1;
    for (uint32_t kind = 1; kind < languages->bracket_kinds.count; kind += 1) {
        const uint32_t size = bk_bracket_kind_at(languages, kind)->size;
        if (size > text_max) text_max = size;
    }
    return (bk_bracket_pairs){
        .tree = bk_bracket_tree_create(arena, languages, brackets_max),
        .languages = languages,
        .text_max = text_max,
        .language = BK_INDEX_NONE,
        .document = NULL,
        .line = bk_arena_take(arena, BK_LINE_BYTES_MAX, 1),
    };
}

// The lines -------------------------------------------------------------------------------------

static bk_reader pairs_reader(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->lines_known <= pairs->lines);
    return bk_document_reader(pairs->document);
}

// The first key of the brackets of a line, or of what is after the text.
static uint32_t pairs_key(const bk_reader *reader, uint32_t line, uint32_t lines) {
    BK_ASSERT(line <= lines);
    BK_ASSERT(lines > 0);
    if (line == lines) return bk_reader_end(reader).of[BK_SUM_BYTES] + 1U;
    return bk_line_start(reader, (bk_line){line}).of[BK_SUM_BYTES] + 1U;
}

// Only the lines before this one are known from now on.
static void pairs_forget(bk_bracket_pairs *pairs, const bk_reader *reader, uint32_t line) {
    BK_ASSERT(line <= pairs->lines);
    BK_ASSERT(line <= pairs->lines_known);
    bk_bracket_tree_cut(&pairs->tree, pairs_key(reader, line, pairs->lines));
    pairs->tree.is_cut = false;
    pairs->version += 1;
    pairs->lines_known = line;
    pairs->lead_tail = line == 0 ? BK_BRACKET_LEAD_NONE : BK_BRACKET_LEAD_UNKNOWN;
    uint32_t count = 0;
    while (count < pairs->pending_count && pairs->pending[count].first < line) count += 1;
    pairs->pending_count = count;
    if (count > 0 && pairs->pending[count - 1U].last >= line) {
        pairs->pending[count - 1U].last = line - 1U;
    }
}

// After a change of the tree that may have had no room: the lines whose brackets went are not
// known. `has_room` says whether the change ended, in the line `line` if not.
static void pairs_check_room(
    bk_bracket_pairs *pairs, const bk_reader *reader, bool has_room, uint32_t line) {
    BK_ASSERT(line <= pairs->lines);
    if (has_room && !pairs->tree.is_cut) return;
    uint32_t first = line;
    if (has_room) {
        // The last item that is left may be in a line that lost others.
        const uint32_t size = pairs->tree.size;
        first = size == 0 ? 0U
                          : bk_reader_locate(reader, BK_SUM_BYTES, size - 1U).of[BK_SUM_BREAKS];
    }
    BK_ASSERT(first < pairs->lines);
    pairs->is_full = true;
    if (first < pairs->lines_known) {
        pairs_forget(pairs, reader, first);
    } else {
        pairs_forget(pairs, reader, pairs->lines_known);
    }
}

// The tokens of a line as far as somebody knows them: if not, one that is plain, as the default
// ones of Monaco.
static const bk_token *pairs_tokens(const bk_bracket_pairs *pairs, uint32_t line, uint32_t *count) {
    const bk_tokens *tokens = pairs->tokens;
    BK_ASSERT(line < pairs->lines);
    const bk_token *first = NULL;
    bool is_there = false;
    if (tokens->source == BK_TOKENS_COLOURS) {
        BK_ASSERT(tokens->colours->document == pairs->document);
        uint32_t lines = 0;
        is_there = bk_colours_show(tokens->colours, line, &lines, &first, count);
    } else {
        is_there = bk_tokens_line(tokens, pairs->document->version, line, &first, count);
    }
    if (is_there && first != NULL) return first;
    *count = 1;
    return bk_tokens_plain();
}

// Some lines while their brackets go into the tree, or while they are compared with it.
typedef struct pairs_scan {
    bk_bracket_pairs *pairs;
    const bk_reader *reader;
    bk_bracket_edit edit;
    bk_bracket_path path; // If it compares: the next item of the tree.
    uint32_t lead;        // Of the lines read since the last bracket.
    bool is_comparing;
} pairs_scan;

// The next bracket of the tree, which may be an item without one, or zero at its end.
static uint32_t pairs_path_kind(pairs_scan *scan, uint32_t *key) {
    const bk_bracket_tree *tree = &scan->pairs->tree;
    BK_ASSERT(scan->is_comparing);
    while (!bk_bracket_path_is_end(tree, &scan->path)) {
        const uint32_t at = scan->path.at[tree->levels - 1U];
        const uint32_t item = bk_bracket_path_leaf(tree, &scan->path)->of.leaf.items[at];
        *key = scan->path.before + bk_bracket_item_gap(item);
        if (bk_bracket_item_kind(item) != BK_BRACKET_NONE) return bk_bracket_item_kind(item);
        bk_bracket_path_next(tree, &scan->path);
    }
    return BK_BRACKET_NONE;
}

// Puts a bracket. False without room, or if it is not the one that the tree has.
static bool pairs_put(pairs_scan *scan, uint32_t key, uint32_t kind) {
    BK_ASSERT(kind != BK_BRACKET_NONE);
    if (scan->is_comparing) {
        uint32_t there = 0;
        if (pairs_path_kind(scan, &there) != kind || there != key) return false;
        bk_bracket_path_next(&scan->pairs->tree, &scan->path);
        return true;
    }
    const bk_bracket_put put = {.key = key, .kind = kind, .lead = scan->lead};
    if (!bk_bracket_tree_put(&scan->edit, &put)) return false;
    scan->lead = BK_BRACKET_LEAD_NONE;
    return true;
}

// Puts the brackets of a line with its tokens. False as `pairs_put`.
static bool pairs_put_line(
    pairs_scan *scan, bk_line_bytes bytes, const bk_token *tokens, uint32_t count) {
    bk_bracket_pairs *pairs = scan->pairs;
    const uint32_t size = bytes.end - bytes.start;
    BK_ASSERT(count > 0);
    // A longer line has none, as for the editor.
    if (size > BK_LINE_BYTES_MAX || size == 0) return true;
    const uint64_t copied = bk_reader_copy(scan->reader, (bk_byte){bytes.start}, pairs->line, size);
    BK_ASSERT(copied == size);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_token *token = &tokens[index];
        if (token->kind != BK_CODE_PLAIN || !token->has_brackets) continue;
        uint32_t end = index + 1U < count ? tokens[index + 1U].start : size;
        if (end > size) end = size;
        bk_bracket_part part = {
            .line = pairs->line, .from = index == 0 ? 0 : token->start, .end = end};
        const uint32_t language = token->language == BK_INDEX_NONE ? pairs->language
                                                                   : token->language;
        while (part.from < part.end) {
            uint32_t start = 0;
            const uint32_t kind = bk_bracket_next(pairs->languages, language, &part, &start);
            if (kind == BK_BRACKET_NONE) break;
            if (!pairs_put(scan, bytes.start + start + 1U, kind)) return false;
        }
    }
    return true;
}

// Whether a known line has in the tree the brackets that it has with these tokens. Most lines do
// when they get their first colours, and to look is much faster than to change the tree.
static bool pairs_is_same(
    bk_bracket_pairs *pairs, uint32_t line, const bk_token *tokens, uint32_t count) {
    BK_ASSERT(line < pairs->lines_known);
    const bk_reader reader = pairs_reader(pairs);
    const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){line});
    pairs_scan scan = {.pairs = pairs, .reader = &reader, .is_comparing = true};
    scan.path = bk_bracket_tree_seek(&pairs->tree, bytes.start + 1U);
    if (!pairs_put_line(&scan, bytes, tokens, count)) return false;
    uint32_t key = 0;
    return pairs_path_kind(&scan, &key) == BK_BRACKET_NONE || key > bytes.end;
}

// After an edit: whether its lines have the brackets that the tree has there, which moved with the
// text. Most letters are no bracket.
static bool pairs_are_same(bk_bracket_pairs *pairs, bk_bracket_lines lines) {
    BK_ASSERT(lines.first <= lines.last);
    BK_ASSERT(lines.last < pairs->lines_known);
    if (lines.last - lines.first >= PAIRS_SAME_LINES) return false;
    for (uint32_t line = lines.first; line <= lines.last; line += 1) {
        uint32_t count = 0;
        const bk_token *tokens = pairs_tokens(pairs, line, &count);
        if (!pairs_is_same(pairs, line, tokens, count)) return false;
    }
    // Only their indentation may be another one.
    const bk_reader reader = pairs_reader(pairs);
    const uint32_t key = pairs_key(&reader, lines.first, pairs->lines);
    const uint32_t end = pairs_key(&reader, lines.last + 1U, pairs->lines);
    if (end > pairs->tree.size) pairs->lead_tail = BK_BRACKET_LEAD_UNKNOWN;
    bk_bracket_tree_forget_leads(&pairs->tree, key, end);
    return true;
}

// Reads some known lines again, with `given` tokens if there are any.
static void pairs_read(
    bk_bracket_pairs *pairs, bk_bracket_lines lines, const bk_token *given, uint32_t given_count) {
    BK_ASSERT(lines.first <= lines.last);
    BK_ASSERT(lines.last < pairs->lines_known);
    const bk_reader reader = pairs_reader(pairs);
    const uint32_t key = pairs_key(&reader, lines.first, pairs->lines);
    const uint32_t end = pairs_key(&reader, lines.last + 1U, pairs->lines);
    pairs->version += 1;
    // Nobody looks at their indentation here: the tree forgets it.
    pairs_scan scan = {.pairs = pairs, .reader = &reader, .lead = BK_BRACKET_LEAD_UNKNOWN};
    if (end > pairs->tree.size) pairs->lead_tail = BK_BRACKET_LEAD_UNKNOWN;
    scan.edit = bk_bracket_tree_begin(&pairs->tree, key, end);
    bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){lines.first});
    bool has_room = true;
    uint32_t line = lines.first;
    for (; line <= lines.last; line += 1) {
        uint32_t count = given_count;
        const bk_token *tokens = given != NULL ? given : pairs_tokens(pairs, line, &count);
        if (line > lines.first) bytes = bk_reader_line_next(&reader, (bk_line){line}, bytes);
        has_room = pairs_put_line(&scan, bytes, tokens, count);
        if (!has_room) break;
        scan.lead = BK_BRACKET_LEAD_UNKNOWN;
    }
    if (has_room) {
        line = lines.last;
        has_room = bk_bracket_tree_end(&scan.edit, end);
    }
    pairs_check_room(pairs, &reader, has_room, line);
    bk_bracket_tree_forget_leads(&pairs->tree, key, end);
}

// Reads the next lines, up to `count` of them, or up to where they have no room.
static void pairs_append(
    bk_bracket_pairs *pairs, uint32_t count, const bk_token *given, uint32_t given_count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= pairs->lines - pairs->lines_known);
    const bk_reader reader = pairs_reader(pairs);
    const uint32_t first = pairs->lines_known;
    const uint32_t key = pairs_key(&reader, first, pairs->lines);
    pairs->version += 1;
    pairs_scan scan = {.pairs = pairs, .reader = &reader, .lead = pairs->lead_tail};
    scan.edit = bk_bracket_tree_begin(&pairs->tree, key, key);
    bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){first});
    for (uint32_t line = first; line < first + count; line += 1) {
        if (line > first) bytes = bk_reader_line_next(&reader, (bk_line){line}, bytes);
        // Where there are few brackets, an item without one keeps the indentation of some lines.
        if (bytes.start > scan.edit.key + PAIRS_LEAD_BYTES) {
            const bk_bracket_put put = {
                .key = bytes.start, .kind = BK_BRACKET_NONE, .lead = scan.lead};
            if (!bk_bracket_tree_put(&scan.edit, &put)) {
                pairs_check_room(pairs, &reader, false, line);
                return;
            }
            scan.lead = BK_BRACKET_LEAD_NONE;
            pairs->lead_tail = BK_BRACKET_LEAD_NONE;
        }
        uint32_t tokens_count = given_count;
        const bk_token *tokens = given != NULL ? given : pairs_tokens(pairs, line, &tokens_count);
        const uint32_t lead = bk_bracket_lead_line(&reader, bytes, pairs->tab_size);
        if (lead < scan.lead) scan.lead = lead;
        // An unknown one is greater than any other, and it stays.
        if (pairs->lead_tail == BK_BRACKET_LEAD_UNKNOWN) scan.lead = BK_BRACKET_LEAD_UNKNOWN;
        const uint32_t size = pairs->tree.size;
        const bool has_room = pairs_put_line(&scan, bytes, tokens, tokens_count);
        if (pairs->tree.size != size) pairs->lead_tail = BK_BRACKET_LEAD_NONE;
        if (!has_room || pairs->tree.is_cut) {
            pairs_check_room(pairs, &reader, has_room, line);
            return;
        }
        pairs->lead_tail = scan.lead;
        pairs->lines_known = line + 1U;
    }
}

// Pending lines ---------------------------------------------------------------------------------

// Two ranges of lines beside each other become one, with the lines in the middle.
static void pairs_pending_join(bk_bracket_pairs *pairs, uint32_t index) {
    BK_ASSERT(index + 1U < pairs->pending_count);
    bk_bracket_lines *lines = pairs->pending;
    if (lines[index + 1U].last > lines[index].last) lines[index].last = lines[index + 1U].last;
    for (uint32_t next = index + 1U; next + 1U < pairs->pending_count; next += 1) {
        lines[next] = lines[next + 1U];
    }
    pairs->pending_count -= 1;
}

static void pairs_pending_add(bk_bracket_pairs *pairs, bk_bracket_lines added) {
    BK_ASSERT(added.first <= added.last);
    BK_ASSERT(added.last < pairs->lines_known);
    bk_bracket_lines *lines = pairs->pending;
    if (pairs->pending_count == BK_BRACKET_PENDING_MAX) {
        uint32_t best = 0;
        for (uint32_t index = 1; index + 1U < pairs->pending_count; index += 1) {
            const uint32_t gap = lines[index + 1U].first - lines[index].last;
            if (gap < lines[best + 1U].first - lines[best].last) best = index;
        }
        pairs_pending_join(pairs, best);
    }
    uint32_t at = pairs->pending_count;
    for (; at > 0 && lines[at - 1U].first > added.first; at -= 1) lines[at] = lines[at - 1U];
    lines[at] = added;
    pairs->pending_count += 1;
    if (at > 0 && lines[at - 1U].last + 1U >= added.first) {
        at -= 1;
        pairs_pending_join(pairs, at);
    }
    while (at + 1U < pairs->pending_count && lines[at].last + 1U >= lines[at + 1U].first) {
        pairs_pending_join(pairs, at);
    }
}

// The lines `start` to `end_old` became `start` to `end_new`.
static void pairs_pending_move(
    bk_bracket_pairs *pairs, uint32_t start, uint32_t end_old, uint32_t end_new) {
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < pairs->pending_count; index += 1) {
        bk_bracket_lines lines = pairs->pending[index];
        // What is inside the change is read again anyway.
        if (lines.first >= start && lines.last <= end_old) continue;
        if (lines.first >= start) {
            lines.first = lines.first > end_old ? lines.first - end_old + end_new : end_new;
        }
        if (lines.last >= start) {
            lines.last = lines.last > end_old ? lines.last - end_old + end_new : end_new;
        }
        pairs->pending[kept] = lines;
        kept += 1;
    }
    pairs->pending_count = kept;
}

// Following ---------------------------------------------------------------------------------------

static void pairs_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const bk_bracket_pairs *pairs = context;
    BK_ASSERT(change->end_old.of[BK_SUM_BREAKS] < pairs->lines);
    BK_ASSERT(bk_line_count(reader) == pairs->lines);
    (void)moves_all; // Brackets are where the text says, and never at a side of it.
}

// Whether the tree has some bracket with a key from one on and before another.
static bool pairs_has_some(bk_bracket_pairs *pairs, uint32_t key_first, uint32_t key_end) {
    BK_ASSERT(key_first > 0);
    BK_ASSERT(key_first <= key_end);
    if (key_first == key_end) return false;
    pairs_scan scan = {.pairs = pairs, .is_comparing = true};
    scan.path = bk_bracket_tree_seek(&pairs->tree, key_first);
    uint32_t key = 0;
    return pairs_path_kind(&scan, &key) != BK_BRACKET_NONE && key < key_end;
}

static void pairs_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_bracket_pairs *pairs = context;
    const uint32_t start = change->start.of[BK_SUM_BREAKS];
    const uint32_t end_old = change->end_old.of[BK_SUM_BREAKS];
    const uint32_t end_new = change->end_new.of[BK_SUM_BREAKS];
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    BK_ASSERT(end_old < pairs->lines);
    pairs->lines = pairs->lines - end_old + end_new;
    BK_ASSERT(pairs->lines == bk_line_count(reader));
    if (start >= pairs->lines_known) return;
    if (end_old >= pairs->lines_known) {
        // The known lines end inside the change.
        pairs->lines_known = start;
        pairs_forget(pairs, reader, start);
        return;
    }
    pairs->lines_known = pairs->lines_known - end_old + end_new;
    pairs_pending_move(pairs, start, end_old, end_new);
    const uint32_t byte = change->start.of[BK_SUM_BYTES];
    if (pairs_has_some(pairs, byte + 1U, change->end_old.of[BK_SUM_BYTES] + 1U))
        pairs->version += 1;
    bk_bracket_edit edit = bk_bracket_tree_begin(
        &pairs->tree, byte + 1U, change->end_old.of[BK_SUM_BYTES] + 1U);
    const bool has_room = bk_bracket_tree_end(&edit, change->end_new.of[BK_SUM_BYTES] + 1U);
    pairs_pending_add(pairs, (bk_bracket_lines){.first = start, .last = end_new});
    pairs_check_room(pairs, reader, has_room, start);
    // The lines that an insertion takes out of the room of the colours are plain from now on.
    if (pairs->tokens->source != BK_TOKENS_COLOURS || end_new <= end_old) return;
    const uint32_t coloured = pairs->tokens->colours->limits.lines_max - 1U;
    uint32_t last = coloured + (end_new - end_old);
    if (last > pairs->lines_known) last = pairs->lines_known;
    if (coloured < last) {
        pairs_pending_add(pairs, (bk_bracket_lines){.first = coloured, .last = last - 1U});
    }
}

// The line colours found the tokens of a line.
static void pairs_coloured(void *context, uint32_t line, const bk_token *tokens, uint32_t count) {
    bk_bracket_pairs *pairs = context;
    BK_ASSERT(line < pairs->lines);
    BK_ASSERT(count > 0);
    if (pairs->language == BK_INDEX_NONE) return;
    if (line < pairs->lines_known) {
        if (pairs_is_same(pairs, line, tokens, count)) return;
        pairs_read(pairs, (bk_bracket_lines){.first = line, .last = line}, tokens, count);
    } else if (line == pairs->lines_known && !pairs->is_full) {
        pairs_append(pairs, 1, tokens, count);
    }
}

// Opening ----------------------------------------------------------------------------------------

void bk_bracket_pairs_reset(bk_bracket_pairs *pairs, uint32_t language, const bk_tokens *tokens) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(language == BK_INDEX_NONE || language < pairs->languages->count);
    if (pairs->tokens != NULL && pairs->tokens->source == BK_TOKENS_COLOURS) {
        bk_colours_listen(pairs->tokens->colours, NULL);
    }
    bk_bracket_tree_clear(&pairs->tree);
    const bk_reader reader = bk_document_reader(pairs->document);
    pairs->language = language;
    pairs->tokens = tokens;
    pairs->version_told = pairs->document->version;
    pairs->lines = bk_line_count(&reader);
    pairs->lines_known = 0;
    pairs->is_full = false;
    pairs->version += 1;
    pairs->lead_tail = BK_BRACKET_LEAD_NONE;
    pairs->pending_count = 0;
    pairs->fresh_line = BK_INDEX_NONE;
    if (tokens->source == BK_TOKENS_COLOURS) bk_colours_listen(tokens->colours, &pairs->listener);
}

bk_result bk_bracket_pairs_open(bk_bracket_pairs *pairs, const bk_bracket_text_of *text) {
    BK_ASSERT(pairs->document == NULL);
    BK_ASSERT(text->tokens != NULL);
    const bk_follower follower = {.context = pairs, .leave = pairs_leave, .follow = pairs_follow};
    const bk_result result = bk_followers_add(text->document, &follower);
    if (result != BK_OK) return result;
    pairs->document = text->document;
    pairs->tokens = NULL;
    pairs->tab_size = text->tab_size;
    pairs->index = bk_bracket_typing_index(pairs);
    pairs->listener = (bk_colours_listener){.context = pairs, .line = pairs_coloured};
    bk_bracket_pairs_reset(pairs, text->language, text->tokens);
    return BK_OK;
}

void bk_bracket_pairs_close(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->tokens != NULL);
    if (pairs->tokens->source == BK_TOKENS_COLOURS) bk_colours_listen(pairs->tokens->colours, NULL);
    bk_followers_remove(pairs->document, pairs);
    pairs->document = NULL;
}

void bk_bracket_pairs_tab_size(bk_bracket_pairs *pairs, uint32_t tab_size) {
    BK_ASSERT(tab_size > 0);
    BK_ASSERT(pairs->document != NULL);
    if (tab_size == pairs->tab_size) return;
    pairs->tab_size = tab_size;
    pairs->lead_tail = BK_BRACKET_LEAD_UNKNOWN;
    bk_bracket_tree_forget_leads(&pairs->tree, 1U, UINT32_MAX);
}

void bk_bracket_pairs_given(bk_bracket_pairs *pairs, uint32_t line_first, uint32_t line_last) {
    BK_ASSERT(pairs->tokens->source == BK_TOKENS_GIVEN);
    BK_ASSERT(line_first <= line_last);
    BK_ASSERT(line_last < pairs->lines);
    pairs->version_told = pairs->document->version;
    if (line_first >= pairs->lines_known) return;
    const uint32_t last = line_last < pairs->lines_known ? line_last : pairs->lines_known - 1U;
    pairs_pending_add(pairs, (bk_bracket_lines){.first = line_first, .last = last});
}

// Reading ----------------------------------------------------------------------------------------

// The last line with a right state got it from the one before, and nobody told its tokens yet.
static void pairs_freshen(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->tokens != NULL);
    if (pairs->tokens->source != BK_TOKENS_COLOURS) return;
    bk_colours *colours = pairs->tokens->colours;
    bk_colours_follow(colours);
    BK_ASSERT(colours->document == pairs->document);
    if (colours->known == 0) return;
    const uint32_t line = colours->known - 1U;
    if (line >= pairs->lines_known) return;
    const bool is_same = line == pairs->fresh_line && colours->epoch == pairs->fresh_epoch;
    if (is_same && colours->version == pairs->fresh_version) return;
    pairs->fresh_line = line;
    pairs->fresh_epoch = colours->epoch;
    pairs->fresh_version = colours->version;
    const bk_bracket_lines lines = {.first = line, .last = line};
    if (!pairs_are_same(pairs, lines)) pairs_read(pairs, lines, NULL, 0);
}

// Given tokens are of one version of the text. After an edit, its lines are plain and go on waiting
// until the app gives the ones of the text as it is now.
static bool pairs_is_told(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->tokens != NULL);
    if (pairs->tokens->source != BK_TOKENS_GIVEN) return true;
    BK_ASSERT(pairs->version_told <= pairs->document->version);
    return pairs->tokens->version == pairs->document->version;
}

void bk_bracket_pairs_ready(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->pending_count <= BK_BRACKET_PENDING_MAX);
    if (pairs->language == BK_INDEX_NONE) {
        pairs->pending_count = 0;
        return;
    }
    // From the last one: if there is no room, the lines after it are not known any more.
    const bool is_told = pairs_is_told(pairs);
    for (uint32_t index = pairs->pending_count; index > 0; index -= 1) {
        if (index > pairs->pending_count) continue;
        const bk_bracket_lines lines = pairs->pending[index - 1U];
        if (is_told) pairs->pending_count = index - 1U;
        if (!pairs_are_same(pairs, lines)) pairs_read(pairs, lines, NULL, 0);
    }
    pairs_freshen(pairs);
}

bool bk_bracket_pairs_is_complete(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->lines_known <= pairs->lines);
    return pairs->lines_known == pairs->lines || pairs->language == BK_INDEX_NONE;
}

bool bk_bracket_pairs_run(bk_bracket_pairs *pairs, uint32_t *lines) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(lines != NULL);
    bk_bracket_pairs_ready(pairs);
    // It tries again when an eighth of the nodes is free.
    const bk_bracket_tree *tree = &pairs->tree;
    const uint32_t left = tree->nodes_max - tree->nodes_top + tree->nodes_free;
    if (left > tree->nodes_max / 8U + BK_BRACKET_LEVELS_MAX) pairs->is_full = false;
    if (!pairs_is_told(pairs)) return false;
    while (!bk_bracket_pairs_is_complete(pairs) && *lines > 0 && !pairs->is_full) {
        uint32_t count = pairs->lines - pairs->lines_known;
        if (count > PAIRS_STEP_LINES) count = PAIRS_STEP_LINES;
        if (count > *lines) count = *lines;
        pairs_append(pairs, count, NULL, 0);
        *lines -= count;
        BK_ASSERT(pairs->lines_known <= pairs->lines);
        bk_bracket_rest_settle(&pairs->tree);
    }
    return bk_bracket_pairs_is_complete(pairs);
}
