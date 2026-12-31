#include "language/bracket_pairs.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/stretches.h"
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
#define PAIRS_WAIT_LINES 1024U // That edits bring, and a question reads before it answers.
#define PAIRS_WAIT_MORE 4096U  // The same, if else many more would be read again, and for a frame.
#define PAIRS_SHOW_LINES 256U  // That wait, and a frame colours whatever its limit is.
#define PAIRS_SAME_LINES 16U   // Of an edit, that are compared before they are read again.
#define PAIRS_LEAD_BYTES 2048U // Of lines without brackets. Less than what a gap can be.

uint32_t bk_bracket_pairs_usual(uint64_t text_bytes) {
    BK_ASSERT(text_bytes <= UINT32_MAX);
    const uint64_t count = (text_bytes / PAIRS_USUAL_BYTES) + PAIRS_USUAL_MORE;
    BK_ASSERT(count >= PAIRS_USUAL_MORE);
    return count < BK_BRACKET_ITEMS_MAX ? (uint32_t)count : BK_BRACKET_ITEMS_MAX;
}

static uint32_t pairs_pending_max(uint32_t brackets_max) {
    BK_ASSERT(brackets_max > 0);
    BK_ASSERT(brackets_max <= BK_BRACKET_ITEMS_MAX);
    if (brackets_max < BK_BRACKET_PENDING_MIN) return BK_BRACKET_PENDING_MIN;
    return brackets_max < BK_BRACKET_PENDING_MAX ? brackets_max : BK_BRACKET_PENDING_MAX;
}

bk_bracket_pairs_room bk_bracket_pairs_room_create(bk_arena *arena, uint32_t brackets_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(brackets_max > 0);
    return (bk_bracket_pairs_room){
        .tree = bk_bracket_room_create(arena, brackets_max),
        .pending = bk_stretches_create(arena, pairs_pending_max(brackets_max)),
    };
}

void bk_bracket_pairs_grow(bk_bracket_pairs *pairs, const bk_bracket_pairs_room *room) {
    BK_ASSERT(room->pending.count_max >= pairs->pending.count_max);
    BK_ASSERT(!pairs->tree.is_cut);
    bk_bracket_tree_grow(&pairs->tree, &room->tree);
    bk_stretches pending = room->pending;
    bk_stretches_clear(&pending, pairs->pending.total);
    const uint32_t count = bk_stretches_count(&pairs->pending);
    for (uint32_t at = 0; at < count; at += 1) {
        bk_stretches_add(&pending, bk_stretches_at(&pairs->pending, at));
    }
    pairs->pending = pending;
    pairs->is_full = false;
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
        .pending = bk_stretches_create(arena, pairs_pending_max(brackets_max)),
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
    bk_stretches_cut(&pairs->pending, line);
}

// The line of the last item of the tree, or the first one without items. An item without a bracket,
// between two that are far from each other, may be inside of a letter.
static uint32_t pairs_last_line(const bk_bracket_pairs *pairs, const bk_reader *reader) {
    if (pairs->tree.size == 0) return 0;
    uint32_t place = pairs->tree.size - 1U;
    BK_ASSERT(place <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    while (!bk_reader_is_place(reader, place)) place -= 1U;
    BK_ASSERT(place < pairs->tree.size);
    return bk_reader_place(reader, (bk_byte){place}).of[BK_SUM_BREAKS];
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
        first = pairs_last_line(pairs, reader);
    }
    BK_ASSERT(first < pairs->lines);
    pairs->is_full = true;
    if (first < pairs->lines_known) {
        pairs_forget(pairs, reader, first);
    } else {
        pairs_forget(pairs, reader, pairs->lines_known);
    }
}

// The tokens of a line as far as somebody knows them, or NULL.
static const bk_token *pairs_tokens_known(
    const bk_bracket_pairs *pairs, uint32_t line, uint32_t *count) {
    const bk_tokens *tokens = pairs->tokens;
    BK_ASSERT(line < pairs->lines);
    const bk_token *first = NULL; // It stays so if it is not there.
    bool is_there = false;
    if (tokens->source == BK_TOKENS_COLOURS) {
        BK_ASSERT(tokens->colours->document == pairs->document);
        uint32_t lines = 0;
        is_there = bk_colours_show(tokens->colours, line, &lines, &first, count);
    } else {
        is_there = bk_tokens_line(tokens, pairs->document->version, line, &first, count);
    }
    if (!is_there || first != NULL) return first;
    *count = 1; // There are no colours, so every line is plain.
    return bk_tokens_plain();
}

// The same, but if nobody knows them, one that is plain, as the default ones of Monaco.
static const bk_token *pairs_tokens(const bk_bracket_pairs *pairs, uint32_t line, uint32_t *count) {
    const bk_token *first = pairs_tokens_known(pairs, line, count);
    BK_ASSERT(first == NULL || *count > 0);
    if (first != NULL) return first;
    *count = 1;
    return bk_tokens_plain();
}

// Some lines while their brackets go into the tree, or while they are compared with it.
typedef struct pairs_scan {
    bk_bracket_pairs *pairs;
    const bk_reader *reader;
    bk_bracket_edit edit;
    bk_bracket_path path; // If it compares: the next item of the tree.
    uint32_t path_end;    // And only the ones before this key.
    uint32_t lead;        // Of the lines read since the last bracket.
    bool is_comparing;
} pairs_scan;

// The next bracket of the tree, or `BK_BRACKET_NONE` if there is none before the end of the scan. A
// text without brackets has items without one, and nobody goes over all of them for each line.
static uint32_t pairs_path_kind(pairs_scan *scan, uint32_t *key) {
    const bk_bracket_tree *tree = &scan->pairs->tree;
    BK_ASSERT(scan->is_comparing);
    BK_ASSERT(scan->path_end > 0);
    while (!bk_bracket_path_is_end(tree, &scan->path)) {
        const uint32_t at = scan->path.at[tree->levels - 1U];
        const uint32_t item = bk_bracket_path_leaf(tree, &scan->path)->of.leaf.items[at];
        *key = scan->path.before + bk_bracket_item_gap(item);
        if (*key >= scan->path_end) break;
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
        const uint32_t language = bk_token_language(token, pairs->language);
        if (language == BK_INDEX_NONE) continue;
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
    pairs_scan scan = {
        .pairs = pairs, .reader = &reader, .path_end = bytes.end + 1U, .is_comparing = true};
    scan.path = bk_bracket_tree_seek(&pairs->tree, bytes.start + 1U);
    if (!pairs_put_line(&scan, bytes, tokens, count)) return false;
    uint32_t key = 0;
    return pairs_path_kind(&scan, &key) == BK_BRACKET_NONE;
}

static void pairs_forget_leads(bk_bracket_pairs *pairs, bk_stretch lines) {
    const bk_reader reader = pairs_reader(pairs);
    BK_ASSERT(lines.start < lines.end);
    BK_ASSERT(lines.end <= pairs->lines);
    const uint32_t key = pairs_key(&reader, lines.start, pairs->lines);
    const uint32_t end = pairs_key(&reader, lines.end, pairs->lines);
    if (end > pairs->tree.size) pairs->lead_tail = BK_BRACKET_LEAD_UNKNOWN;
    bk_bracket_tree_forget_leads(&pairs->tree, key, end);
}

// After an edit: whether its lines have the brackets that the tree has there, which moved with the
// text. Most letters are no bracket.
static bool pairs_are_same(bk_bracket_pairs *pairs, bk_stretch lines) {
    BK_ASSERT(lines.start < lines.end);
    BK_ASSERT(lines.end <= pairs->lines_known);
    if (lines.end - lines.start > PAIRS_SAME_LINES) return false;
    for (uint32_t line = lines.start; line < lines.end; line += 1) {
        uint32_t count = 0;
        const bk_token *tokens = pairs_tokens(pairs, line, &count);
        if (!pairs_is_same(pairs, line, tokens, count)) return false;
    }
    pairs_forget_leads(pairs, lines); // Only their indentation may be another one.
    return true;
}

// Reads some known lines again, with `given` tokens if there are any.
static void pairs_read(
    bk_bracket_pairs *pairs, bk_stretch lines, const bk_token *given, uint32_t given_count) {
    BK_ASSERT(lines.start < lines.end);
    BK_ASSERT(lines.end <= pairs->lines_known);
    const bk_reader reader = pairs_reader(pairs);
    const uint32_t key = pairs_key(&reader, lines.start, pairs->lines);
    const uint32_t end = pairs_key(&reader, lines.end, pairs->lines);
    pairs->version += 1;
    // Nobody looks at their indentation here: the tree forgets it.
    pairs_scan scan = {.pairs = pairs, .reader = &reader, .lead = BK_BRACKET_LEAD_UNKNOWN};
    if (end > pairs->tree.size) pairs->lead_tail = BK_BRACKET_LEAD_UNKNOWN;
    scan.edit = bk_bracket_tree_begin(&pairs->tree, key, end);
    bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){lines.start});
    bool has_room = true;
    uint32_t line = lines.start;
    for (; line < lines.end; line += 1) {
        uint32_t count = given_count;
        const bk_token *tokens = given != NULL ? given : pairs_tokens(pairs, line, &count);
        if (line > lines.start) bytes = bk_reader_line_next(&reader, (bk_line){line}, bytes);
        has_room = pairs_put_line(&scan, bytes, tokens, count);
        if (!has_room) break;
        scan.lead = BK_BRACKET_LEAD_UNKNOWN;
    }
    if (has_room) {
        line = lines.end - 1U;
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

// Room for one more. Without it some lines that nobody changed wait too.
static void pairs_pending_room(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->pending.count_max > 1);
    if (!bk_stretches_is_full(&pairs->pending)) return;
    bk_stretches_squeeze(&pairs->pending);
    pairs->pending_is_rough = true;
    BK_ASSERT(!bk_stretches_is_full(&pairs->pending));
}

static void pairs_pending_add(bk_bracket_pairs *pairs, bk_stretch added) {
    BK_ASSERT(added.start < added.end);
    BK_ASSERT(added.end <= pairs->lines_known);
    pairs_pending_room(pairs);
    bk_stretches_join(&pairs->pending, added);
}

// So many lines more wait at once, besides one for each edit: a cut for each cursor, or a letter,
// is no more work than the edit was.
static void pairs_brought(bk_bracket_pairs *pairs, uint32_t lines) {
    BK_ASSERT(pairs->brought <= PAIRS_WAIT_MORE + 1U);
    BK_ASSERT(lines <= pairs->lines);
    pairs->brought += lines; // Both are lines of the text, and it stops far before 2^32.
    if (pairs->brought > PAIRS_WAIT_MORE) pairs->brought = PAIRS_WAIT_MORE + 1U;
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
static bool pairs_has_some(
    bk_bracket_pairs *pairs, const bk_bracket_path *path, uint32_t key_first, uint32_t key_end) {
    BK_ASSERT(key_first > 0);
    BK_ASSERT(key_first <= key_end);
    if (key_first == key_end) return false;
    pairs_scan scan = {.pairs = pairs, .path = *path, .path_end = key_end, .is_comparing = true};
    uint32_t key = 0;
    return pairs_path_kind(&scan, &key) != BK_BRACKET_NONE;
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
    pairs_brought(pairs, end_new > start ? end_new - start - 1U : 0U);
    pairs_pending_room(pairs);
    const bk_stretch changed = {.start = start, .end = end_old + 1U};
    bk_stretches_change(&pairs->pending, changed, end_new + 1U - start);
    if (start >= pairs->lines_known) return;
    if (end_old >= pairs->lines_known) {
        // The known lines end inside the change.
        pairs->lines_known = start;
        pairs_forget(pairs, reader, start);
        return;
    }
    pairs->lines_known = pairs->lines_known - end_old + end_new;
    const uint32_t key_first = change->start.of[BK_SUM_BYTES] + 1U;
    const uint32_t key_end = change->end_old.of[BK_SUM_BYTES] + 1U;
    bk_bracket_edit edit = bk_bracket_tree_begin(&pairs->tree, key_first, key_end);
    if (pairs_has_some(pairs, &edit.path, key_first, key_end)) pairs->version += 1;
    const bool has_room = bk_bracket_tree_end(&edit, change->end_new.of[BK_SUM_BYTES] + 1U);
    pairs_pending_add(pairs, (bk_stretch){.start = start, .end = end_new + 1U});
    pairs_check_room(pairs, reader, has_room, start);
    // The lines that an insertion takes out of the room of the colours are plain from now on.
    if (pairs->tokens->source != BK_TOKENS_COLOURS || end_new <= end_old) return;
    const uint32_t coloured = pairs->tokens->colours->limits.lines_max - 1U;
    uint32_t last = coloured + (end_new - end_old);
    if (last > pairs->lines_known) last = pairs->lines_known;
    if (coloured < last) {
        pairs_pending_add(pairs, (bk_stretch){.start = coloured, .end = last});
    }
}

// The colours are right up to a line: it does not wait any more, nor the ones before it. Those were
// told too, or they waited only because they are between two that changed.
static void pairs_told(bk_bracket_pairs *pairs, uint32_t line) {
    BK_ASSERT(line < pairs->lines);
    bk_stretches *pending = &pairs->pending;
    if (bk_stretches_count(pending) == 0) return;
    while (bk_stretches_count(pending) > 0) {
        bk_stretch lines = bk_stretches_at(pending, 0);
        if (lines.start > line) return;
        if (lines.end > line + 1U) lines.end = line + 1U;
        bk_stretches_first_from(pending, lines.end);
        // Without room, the last ones are not known any more.
        if (lines.end <= pairs->lines_known) pairs_forget_leads(pairs, lines);
    }
    pairs->pending_is_rough = false;
    pairs->brought = 0;
}

// The line colours found the tokens of a line.
static void pairs_coloured(void *context, uint32_t line, const bk_token *tokens, uint32_t count) {
    bk_bracket_pairs *pairs = context;
    BK_ASSERT(line < pairs->lines);
    BK_ASSERT(count > 0);
    if (pairs->language == BK_INDEX_NONE) return;
    if (line < pairs->lines_known) {
        if (!pairs_is_same(pairs, line, tokens, count)) {
            pairs_read(pairs, (bk_stretch){.start = line, .end = line + 1U}, tokens, count);
        }
        pairs_told(pairs, line);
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
    pairs->version_read = UINT64_MAX;
    pairs->lines = bk_line_count(&reader);
    pairs->lines_known = 0;
    pairs->is_full = false;
    pairs->version += 1;
    pairs->lead_tail = BK_BRACKET_LEAD_NONE;
    bk_stretches_clear(&pairs->pending, pairs->lines);
    pairs->pending_is_rough = false;
    pairs->brought = 0;
    pairs->is_showing = false;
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

void bk_bracket_pairs_given(bk_bracket_pairs *pairs, bk_stretch lines) {
    BK_ASSERT(pairs->tokens->source == BK_TOKENS_GIVEN);
    BK_ASSERT(lines.start <= lines.end);
    BK_ASSERT(lines.end <= pairs->lines);
    pairs->version_told = pairs->document->version;
    if (lines.end > pairs->lines_known) lines.end = pairs->lines_known;
    if (lines.start >= lines.end) return;
    pairs_brought(pairs, lines.end - lines.start - 1U);
    pairs_pending_add(pairs, lines);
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
    const bk_stretch lines = {.start = line, .end = line + 1U};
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

// Lines that wait, of which some did not change. The ones whose tokens nobody knows keep the
// brackets that they have: a plain reading would find the ones of their strings. If one of them did
// change, whoever finds its tokens tells it. Not with the tokens of the app for this text: a line
// that they do not have is plain, as any other reading says.
static void pairs_read_rough(bk_bracket_pairs *pairs, bk_stretch lines) {
    BK_ASSERT(lines.start < lines.end);
    BK_ASSERT(lines.end <= pairs->lines_known);
    pairs_forget_leads(pairs, lines);
    const bool is_given = pairs->tokens->source == BK_TOKENS_GIVEN && pairs_is_told(pairs);
    // If there is no room, the last ones are not known any more.
    for (uint32_t line = lines.start; line < lines.end && line < pairs->lines_known; line += 1) {
        uint32_t count = 0;
        const bk_token *tokens = is_given ? pairs_tokens(pairs, line, &count)
                                          : pairs_tokens_known(pairs, line, &count);
        if (tokens == NULL || pairs_is_same(pairs, line, tokens, count)) continue;
        pairs_read(pairs, (bk_stretch){.start = line, .end = line + 1U}, tokens, count);
    }
}

// When the edits brought many lines, as another text for the whole file, the ones that go over what
// a question reads are not known any more, nor the ones after them: they are read in steps, as when
// a document is opened. But if the lines that nobody changed are many more than the ones that wait,
// these are read at once and the others stay.
static void pairs_shorten(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->pending.total == pairs->lines);
    BK_ASSERT(pairs->brought <= PAIRS_WAIT_MORE + 1U);
    if (pairs->brought <= PAIRS_WAIT_LINES) return;
    const uint32_t count = bk_stretches_count(&pairs->pending);
    uint32_t left = PAIRS_WAIT_LINES;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_stretch lines = bk_stretches_at(&pairs->pending, index);
        const uint32_t size = lines.end - lines.start;
        const uint32_t more = size > 2U ? size - 2U : 0U; // Each edit has two that do not count.
        if (more > left) {
            const uint32_t first = lines.start + left + 2U;
            // The ones that wait are here too, so once more there are as many that do not.
            const bool is_little = pairs->brought <= PAIRS_WAIT_MORE;
            if (is_little && pairs->lines_known - first > 2U * pairs->brought) return;
            const bk_reader reader = pairs_reader(pairs);
            pairs_forget(pairs, &reader, first);
            return;
        }
        left -= more;
    }
}

// Reads up to `*lines` of the lines that wait, and takes them from `*lines`. Whether none is left
// to read. Without the tokens of this text, one reading says all that there is to know of it, and
// they go on waiting for them.
static bool pairs_read_pending(bk_bracket_pairs *pairs, uint32_t *lines) {
    const bool is_told = pairs_is_told(pairs);
    BK_ASSERT(pairs->pending.total == pairs->lines);
    if (is_told || pairs->version_read != pairs->document->version) {
        pairs->version_read = is_told ? UINT64_MAX : pairs->document->version;
        pairs->lines_unread = pairs->lines;
    }
    // From the last one: if there is no room, the lines after it are not known any more.
    for (uint32_t index = bk_stretches_count(&pairs->pending); index > 0; index -= 1) {
        if (index > bk_stretches_count(&pairs->pending)) continue;
        bk_stretch part = bk_stretches_at(&pairs->pending, index - 1U);
        if (part.end > pairs->lines_unread) part.end = pairs->lines_unread;
        if (part.start >= part.end) continue;
        const bool is_whole = part.end - part.start <= *lines;
        if (!is_whole) part.start = part.end - *lines;
        if (part.start == part.end) return false;
        *lines -= part.end - part.start;
        pairs->lines_unread = part.start;
        if (is_told) bk_stretches_cut(&pairs->pending, part.start);
        if (pairs->pending_is_rough) {
            pairs_read_rough(pairs, part);
        } else if (!pairs_are_same(pairs, part)) {
            pairs_read(pairs, part, NULL, 0);
        }
        if (!is_whole) return false;
    }
    if (is_told) {
        pairs->pending_is_rough = false;
        pairs->brought = 0;
    }
    pairs_freshen(pairs);
    return true;
}

void bk_bracket_pairs_ready(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->pending.total == pairs->lines);
    if (pairs->is_showing) return;
    if (pairs->language == BK_INDEX_NONE) {
        bk_stretches_clear(&pairs->pending, pairs->lines);
        pairs->brought = 0;
        return;
    }
    pairs_shorten(pairs);
    uint32_t lines = UINT32_MAX;
    (void)pairs_read_pending(pairs, &lines);
}

// Whether more than so many lines wait.
static bool pairs_wait_more(const bk_bracket_pairs *pairs, uint32_t lines) {
    BK_ASSERT(pairs->pending.total == pairs->lines);
    uint32_t left = lines;
    for (uint32_t index = bk_stretches_count(&pairs->pending); index > 0; index -= 1) {
        const bk_stretch one = bk_stretches_at(&pairs->pending, index - 1U);
        BK_ASSERT(one.start < one.end);
        if (one.end - one.start > left) return true;
        left -= one.end - one.start;
    }
    return false;
}

// Whether to read the lines that wait would colour too many of them. One whose state nobody knows
// is plain, and that takes nearly nothing.
static bool pairs_wait_for_colours(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->tokens->source == BK_TOKENS_COLOURS);
    BK_ASSERT(pairs->tokens->colours->document == pairs->document);
    uint32_t left = PAIRS_SHOW_LINES;
    for (uint32_t index = 0; index < bk_stretches_count(&pairs->pending); index += 1) {
        const bk_stretch lines = bk_stretches_at(&pairs->pending, index);
        for (uint32_t line = lines.start; line < lines.end; line += 1) {
            uint32_t state = BK_LEXER_NONE;
            (void)bk_colours_state(pairs->tokens->colours, line, &state);
            if (state == BK_LEXER_NONE) continue;
            if (left == 0) return true;
            left -= 1;
        }
    }
    return false;
}

// Some of the lines that wait, when they are too many to read all of them at once. Whether none is
// left to read. The colours go forward first, and they tell the brackets of each line: to read one
// before them would colour it twice.
static bool pairs_step(bk_bracket_pairs *pairs, uint32_t *lines) {
    BK_ASSERT(pairs->language != BK_INDEX_NONE);
    BK_ASSERT(pairs->document != NULL);
    if (pairs->tokens->source == BK_TOKENS_COLOURS && pairs_wait_for_colours(pairs)) {
        const bool is_complete = bk_colours_run(pairs->tokens->colours, lines);
        if (!is_complete && pairs_wait_for_colours(pairs)) return false;
    }
    return pairs_read_pending(pairs, lines);
}

bool bk_bracket_pairs_show(bk_bracket_pairs *pairs, uint32_t *lines) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(!pairs->is_showing);
    if (pairs->language == BK_INDEX_NONE) return false;
    pairs_shorten(pairs);
    if (pairs->tokens->source == BK_TOKENS_COLOURS && pairs_wait_for_colours(pairs)) {
        const uint32_t most = *lines > PAIRS_SHOW_LINES ? *lines : PAIRS_SHOW_LINES;
        uint32_t left = most;
        const bool is_complete = bk_colours_run(pairs->tokens->colours, &left);
        BK_ASSERT(left <= most);
        *lines -= most - left < *lines ? most - left : *lines;
        pairs->is_showing = !is_complete && pairs_wait_for_colours(pairs);
        if (pairs->is_showing) return true;
    }
    // The others take so little that thousands go in a frame, and nothing from `*lines`. If they
    // are fewer, they are read as in any question.
    uint32_t plain = PAIRS_WAIT_MORE;
    if (!pairs_wait_more(pairs, plain)) return false;
    pairs->is_showing = !pairs_read_pending(pairs, &plain);
    return pairs->is_showing;
}

void bk_bracket_pairs_shown(bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(!pairs->is_showing || pairs->language != BK_INDEX_NONE);
    pairs->is_showing = false;
}

bool bk_bracket_pairs_is_waiting(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->pending.total == pairs->lines);
    return bk_stretches_count(&pairs->pending) > 0 && pairs_is_told(pairs);
}

bool bk_bracket_pairs_is_complete(const bk_bracket_pairs *pairs) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pairs->lines_known <= pairs->lines);
    return pairs->lines_known == pairs->lines || pairs->language == BK_INDEX_NONE;
}

bool bk_bracket_pairs_run(bk_bracket_pairs *pairs, uint32_t *lines) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(lines != NULL);
    if (pairs->language == BK_INDEX_NONE) {
        bk_bracket_pairs_ready(pairs);
    } else {
        pairs_shorten(pairs);
        const bool is_read = pairs_wait_more(pairs, *lines) ? pairs_step(pairs, lines)
                                                            : pairs_read_pending(pairs, lines);
        if (!is_read) return false;
    }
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

bool bk_bracket_pairs_keep(bk_bracket_pairs *pairs, const bk_colours_cut *cuts, uint32_t count) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(count > 0);
    if (pairs->language == BK_INDEX_NONE || pairs->tokens->source != BK_TOKENS_COLOURS)
        return false;
    // With a word, as `end if`, the letters around the cut may be a bracket now.
    if (!pairs->languages->bracket_kinds.lists[pairs->language].are_signs) return false;
    // What waits already is not of this edit.
    if (bk_stretches_count(&pairs->pending) > 0 || !bk_bracket_pairs_is_complete(pairs))
        return false;
    return bk_colours_keeps(pairs->tokens->colours, cuts, count);
}

void bk_bracket_pairs_kept(bk_bracket_pairs *pairs, const bk_colours_cut *cuts, uint32_t count) {
    BK_ASSERT(pairs->tokens->source == BK_TOKENS_COLOURS);
    BK_ASSERT(count > 0);
    bk_colours_kept(pairs->tokens->colours, cuts, count);
    // The tree moved with the text, and it lost only what the edit took out. The indentation of the
    // line may be another one, and it is in the first item after its start.
    const bk_reader reader = pairs_reader(pairs);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t line = cuts[index].line;
        // Without room, the last ones are not known any more.
        if (line >= pairs->lines_known) continue;
        const uint32_t key = pairs_key(&reader, line, pairs->lines);
        if (key > pairs->tree.size) pairs->lead_tail = BK_BRACKET_LEAD_UNKNOWN;
        bk_bracket_tree_forget_leads(&pairs->tree, key, key);
    }
    bk_stretches_clear(&pairs->pending, pairs->lines);
    pairs->pending_is_rough = false;
    pairs->brought = 0;
}
