#include "language/bracket_match.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The byte of the text of a spot, which is one of it.
static uint32_t match_byte(const bk_document *document, bk_spot spot) {
    const bk_reader reader = bk_document_reader(document);
    BK_ASSERT(spot.line.at < bk_line_count(&reader));
    return (uint32_t)bk_spot_byte(&reader, spot);
}

static bk_spot match_spot(const bk_document *document, uint32_t byte) {
    const bk_reader reader = bk_document_reader(document);
    const bk_spot spot = bk_spot_at(&reader, byte);
    BK_ASSERT(spot.column <= byte);
    BK_ASSERT(spot.line.at < bk_line_count(&reader));
    return spot;
}

static bool bracket_is_on(bk_bracket_at at, uint32_t place) {
    BK_ASSERT(at.start < at.end);
    BK_ASSERT(place < UINT32_MAX);
    return at.start <= place && place <= at.end;
}

// Where a cursor jumps to.
static uint32_t match_jump(bk_bracket_pairs *pairs, uint32_t place) {
    BK_ASSERT(pairs->document != NULL);
    bk_bracket_pair pair;
    if (bk_bracket_find_match(pairs, place, &pair)) {
        BK_ASSERT(bracket_is_on(pair.open, place) || bracket_is_on(pair.close, place));
        return bracket_is_on(pair.close, place) ? pair.open.start : pair.close.start;
    }
    if (bk_bracket_find_enclosing(pairs, place, &pair)) return pair.close.start;
    bk_bracket_at next;
    return bk_bracket_find_next(pairs, place, &next) ? next.start : place;
}

// The pair that a cursor selects. False if there is none.
static bool match_pair(
    bk_bracket_pairs *pairs, uint32_t place, bool looks_ahead, bk_bracket_pair *pair) {
    BK_ASSERT(pairs->document != NULL);
    BK_ASSERT(pair != NULL);
    if (bk_bracket_find_match(pairs, place, pair)) return true;
    if (bk_bracket_find_enclosing(pairs, place, pair)) return true;
    bk_bracket_at next;
    if (!looks_ahead || !bk_bracket_find_next(pairs, place, &next)) return false;
    return bk_bracket_find_match(pairs, next.start, pair);
}

static bool match_select(
    bk_bracket_pairs *pairs, uint32_t place, bool has_brackets, bk_selection *selection) {
    bk_bracket_pair pair;
    if (!match_pair(pairs, place, true, &pair)) return false;
    BK_ASSERT(pair.is_closed);
    BK_ASSERT(pair.open.end <= pair.close.start);
    const uint32_t from = has_brackets ? pair.open.start : pair.open.end;
    const uint32_t to = has_brackets ? pair.close.end : pair.close.start;
    // From the closing bracket, it selects backwards.
    const bool is_back = bracket_is_on(pair.close, place);
    selection->anchor = match_spot(pairs->document, is_back ? to : from);
    selection->place = match_spot(pairs->document, is_back ? from : to);
    return true;
}

// The lines that change colour after an edit have their brackets again. Monaco would look with the
// old tokens in their new places, which are not kept here.
static void match_colour(bk_bracket_pairs *pairs, uint32_t *lines) {
    BK_ASSERT(pairs->tokens != NULL);
    BK_ASSERT(lines != NULL);
    if (pairs->tokens->source != BK_TOKENS_COLOURS || pairs->language == BK_INDEX_NONE) return;
    (void)bk_colours_run(pairs->tokens->colours, lines);
}

// Whether undo has room for the selections before this pair and before each one that may come after
// it. The ones of an older pair are written over before the command ends.
static bool match_is_kept(const bk_editor *editor, uint32_t left) {
    BK_ASSERT(left > 0);
    BK_ASSERT(editor->cursors.count > 0);
    return left <= editor->undo.selections_max / editor->cursors.count;
}

// Takes out a pair, in its own group of undo. If nobody keeps the selections before it, only the
// text changes: the editor follows it once, after all of those pairs, and not after each one.
static bk_done match_take(bk_editor *editor, const bk_bracket_pair *pair, bool is_kept) {
    BK_ASSERT(pair->is_closed);
    BK_ASSERT(pair->open.end <= pair->close.start);
    const blk_edit edits[2] = {{.start = pair->open.start, .end = pair->open.end},
        {.start = pair->close.start, .end = pair->close.end}};
    bk_done done = {.result = BK_OK};
    if (is_kept) {
        const bk_do command = {
            .kind = BK_DO_EDITS, .edits = edits, .edits_count = 2, .is_apart = true};
        done = bk_editor_do(editor, &command);
    } else {
        const bk_edit_batch batch = {.edits = edits, .count = 2, .forgets = true};
        done.result = bk_document_edit(editor->document, &batch, &done.answer);
        bk_tokens_follow(&editor->tokens);
    }
    if (done.result == BK_OK) bk_document_group_close(editor->document);
    return done;
}

// Takes out a pair, and the lines of its brackets are only read if the others may have changed.
static bk_done match_take_known(
    bk_bracket_pairs *pairs, bk_editor *editor, const bk_bracket_pair *pair, bool is_kept) {
    const bk_spot open = match_spot(editor->document, pair->open.start);
    const bk_spot close = match_spot(editor->document, pair->close.start);
    BK_ASSERT(pair->open.start < pair->open.end);
    BK_ASSERT(open.line.at <= close.line.at);
    const bk_colours_cut cuts[2] = {{.line = open.line.at,
                                        .start = open.column,
                                        .end = open.column + (pair->open.end - pair->open.start)},
        {.line = close.line.at,
            .start = close.column,
            .end = close.column + (pair->close.end - pair->close.start)}};
    const bool keeps = bk_bracket_pairs_keep(pairs, cuts, 2);
    const bk_done done = match_take(editor, pair, is_kept);
    if (keeps && done.result == BK_OK) bk_bracket_pairs_kept(pairs, cuts, 2);
    return done;
}

// Asks for the room of `count` pairs before the first one goes, as an app that gives more runs the
// command again, and the cursors would take out the pairs around the ones that went.
static bk_done match_room(bk_editor *editor, uint32_t count) {
    bk_document *document = editor->document;
    const uint32_t records_max = document->history.count_max - bk_room_kept(document);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= UINT32_MAX / 2U);
    if (editor->executor.operations_max < 2U) {
        return (bk_done){.result = BK_LIMIT_REACHED, .answer = {.limit = BK_LIMIT_EDITS}};
    }
    if (count == 1U) return (bk_done){.result = BK_OK};
    const uint32_t changes = 2U * count;
    const bk_room all = {.changes = changes,
        .more = count - 1U,
        // The undo of the last pairs may take the place of the one of the first pairs.
        .records = changes < records_max ? changes : records_max,
        .forgets = true};
    bk_answer answer = {.missing_bytes = 0};
    const bk_result result = bk_document_edits_room(document, &all, &answer);
    return (bk_done){.result = result, .answer = answer};
}

// Takes out the pair of each cursor, one after the other, each one in its own group of undo. As in
// Monaco, a cursor looks where it was before the first of them. What is refused changed nothing: if
// a pair is refused after others went, as somebody else who keeps the undo can do, it ends there.
static bk_done match_remove(
    const bk_bracket_match *match, bk_bracket_pairs *pairs, bk_editor *editor, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= match->count_max);
    bk_done done = {.result = BK_NOTHING_TO_DO};
    // The columns are units of UTF-16 here, because the lines may be others by then.
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_reader reader = bk_document_reader(editor->document);
        const bk_tree_sums place = bk_reader_place(
            &reader, (bk_byte){match_byte(editor->document, match->selections[index].place)});
        match->selections[index].place.column =
            bk_position_of(&reader, &place, BK_ENCODING_UTF16).column;
    }
    uint32_t lines = BK_COLOURS_COMMAND_LINES_USUAL;
    uint32_t forgotten = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        match_colour(pairs, &lines);
        const bk_spot spot = bk_editor_spot_of_units(editor, match->selections[index].place);
        bk_bracket_pair pair;
        if (!match_pair(pairs, match_byte(editor->document, spot), false, &pair)) continue;
        const bool is_first = done.result != BK_OK;
        bk_done one = {.result = BK_OK};
        if (is_first) one = match_room(editor, count - index);
        forgotten += one.answer.forgotten_records;
        if (one.result == BK_OK) {
            one = match_take_known(pairs, editor, &pair, match_is_kept(editor, count - index));
            forgotten += one.answer.forgotten_records;
        }
        if (one.result == BK_OK || is_first) done = one;
        if (one.result != BK_OK) break;
    }
    done.answer.forgotten_records = forgotten;
    bk_editor_follow(editor);
    return done;
}

bk_done bk_bracket_match_do(
    bk_bracket_match *match, bk_bracket_pairs *pairs, bk_editor *editor, bk_bracket_do what) {
    BK_ASSERT(pairs->document == editor->document);
    BK_ASSERT(match->count_max > 0);
    BK_ASSERT(what <= BK_BRACKET_REMOVE);
    if (editor->is_in_sequence) return (bk_done){.result = BK_BUSY, .is_open = true};
    uint32_t lines = UINT32_MAX;
    (void)bk_bracket_pairs_run(pairs, &lines);
    const uint32_t count = bk_editor_selections(editor, match->selections, match->count_max);
    if (count > match->count_max) return (bk_done){.result = BK_LIMIT_REACHED};
    if (what == BK_BRACKET_REMOVE && editor->settings.is_read_only) {
        return (bk_done){.result = BK_NOTHING_TO_DO};
    }
    if (what == BK_BRACKET_REMOVE) return match_remove(match, pairs, editor, count);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_spot first = bk_selection_first(&match->selections[index]);
        const uint32_t place = match_byte(editor->document, first);
        bk_selection selection;
        if (what == BK_BRACKET_JUMP) {
            selection.place = match_spot(editor->document, match_jump(pairs, place));
            selection.anchor = selection.place;
        } else if (!match_select(pairs, place, what == BK_BRACKET_SELECT, &selection)) {
            continue;
        }
        match->selections[kept] = selection;
        kept += 1;
    }
    if (kept == 0) return (bk_done){.result = BK_NOTHING_TO_DO};
    const bk_selection revealed = match->selections[0];
    bk_done done = bk_editor_select(editor, match->selections, kept);
    done.reveal = (bk_reveal){.what = BK_REVEAL_RANGE, .range = revealed};
    return done;
}

uint32_t bk_bracket_match_show(bk_bracket_pairs *pairs, const bk_editor *editor,
    bk_bracket_show show, bk_bracket_shown *shown) {
    BK_ASSERT(pairs->document == editor->document);
    BK_ASSERT(shown != NULL);
    const bk_cursors *cursors = &editor->cursors;
    if (show == BK_BRACKET_SHOW_NEVER || cursors->count > BK_BRACKET_SHOWN_MAX) return 0;
    uint32_t places[BK_BRACKET_SHOWN_MAX];
    uint32_t count = 0;
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&cursors->cursors[index]);
        if (!bk_selection_is_empty(&selection)) continue;
        const uint32_t place = match_byte(editor->document, selection.place);
        uint32_t at = count;
        for (; at > 0 && places[at - 1U] > place; at -= 1) places[at] = places[at - 1U];
        places[at] = place;
        count += 1;
    }
    uint32_t found = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        bk_bracket_pair pair;
        const bool is_beside = bk_bracket_find_match(pairs, places[index], &pair);
        if (!is_beside) {
            if (show != BK_BRACKET_SHOW_ALWAYS) continue;
            if (!bk_bracket_find_enclosing(pairs, places[index], &pair)) continue;
        }
        shown[found] = (bk_bracket_shown){
            .open = pair.open, .close = pair.close, .has_ruler = is_beside};
        found += 1;
    }
    return found;
}
