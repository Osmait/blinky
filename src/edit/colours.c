#include "edit/colours.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/stretches.h"
#include "base/units.h"
#include "base/utf8.h"
#include "blinky.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_cut.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_colours bk_colours_create(
    bk_arena *arena, const bk_languages *languages, const bk_colours_limits *limits) {
    BK_ASSERT(limits->lines_max >= 2U);
    BK_ASSERT(limits->tokens_max > 0);
    bk_lexer_limits lexer_limits = bk_lexer_limits_usual();
    if (limits->stacks_max > 0) {
        lexer_limits.stacks_max = limits->stacks_max;
        lexer_limits.lines_max = limits->stacks_max;
    }
    const uint64_t tokens_max = limits->tokens_max;
    const uint32_t kept_max = limits->kept_max > 0 ? limits->kept_max : BK_COLOURS_KEPT_USUAL;
    bk_colours colours = {
        .lexer = bk_lexer_create(arena, languages, &lexer_limits),
        .listener = NULL,
        .limits = *limits,
        .document = NULL,
        .language = BK_INDEX_NONE,
        .states = bk_colours_states_create(arena, limits->lines_max),
        .kept = bk_stretches_create(arena, kept_max),
        .line = bk_arena_take(arena, BK_LINE_BYTES_MAX, 1),
        .raw = bk_arena_take(arena, tokens_max * sizeof(blk_token), alignof(blk_token)),
        .tokens = bk_arena_take(arena, tokens_max * sizeof(bk_token), alignof(bk_token)),
        .seen_line = BK_INDEX_NONE,
        .places_line = BK_INDEX_NONE,
        .marks = bk_arena_take(arena, sizeof(bk_lexer_marks), alignof(bk_lexer_marks)),
        .cut_line = BK_INDEX_NONE,
        .short_first = BK_INDEX_NONE,
    };
    return colours;
}

uint32_t *bk_colours_states_create(bk_arena *arena, uint32_t lines_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(lines_max >= 2U);
    return bk_arena_take(arena, (uint64_t)lines_max * sizeof(uint32_t), alignof(uint32_t));
}

bk_colours_limits bk_colours_limits_usual(uint64_t text_bytes) {
    const uint64_t lines = (text_bytes / 8U) + 1000U;
    BK_ASSERT(lines >= 1000U);
    BK_ASSERT(BK_COLOURS_TOKENS_USUAL > 0);
    return (bk_colours_limits){
        .lines_max = lines > UINT32_MAX / 2U ? UINT32_MAX / 2U : (uint32_t)lines,
        .tokens_max = BK_COLOURS_TOKENS_USUAL,
        .command_lines = BK_COLOURS_COMMAND_LINES_USUAL,
        .kept_max = BK_COLOURS_KEPT_USUAL,
    };
}

// The states that the text has: one for each line and the one after it, as far as there is room.
static uint32_t colours_states(const bk_colours *colours, uint32_t lines_count) {
    BK_ASSERT(lines_count > 0);
    BK_ASSERT(colours->limits.lines_max >= 2U);
    const uint64_t wanted = (uint64_t)lines_count + 1U;
    const uint64_t max = colours->limits.lines_max;
    return (uint32_t)(wanted < max ? wanted : max);
}

// The state before a line, wherever it is now.
static uint32_t *colours_state(const bk_colours *colours, uint32_t line) {
    const uint32_t before = colours->states_before;
    const uint32_t max = colours->limits.lines_max;
    BK_ASSERT(line < before + colours->states_after);
    BK_ASSERT(colours->states_after <= max - before);
    return &colours->states[line < before ? line : max - colours->states_after + (line - before)];
}

// The hole goes after so many states.
static void states_seek(bk_colours *colours, uint32_t before) {
    BK_ASSERT(before <= colours->states_before + colours->states_after);
    BK_ASSERT(colours->states_after <= colours->limits.lines_max - colours->states_before);
    uint32_t *states = colours->states;
    const uint32_t max = colours->limits.lines_max;
    while (colours->states_before > before) {
        colours->states_before -= 1U;
        colours->states_after += 1U;
        states[max - colours->states_after] = states[colours->states_before];
    }
    while (colours->states_before < before) {
        states[colours->states_before] = states[max - colours->states_after];
        colours->states_before += 1U;
        colours->states_after -= 1U;
    }
}

// The hole goes to the end, where there is a place for so many states. What the new ones say is not
// known.
static void states_close(bk_colours *colours, uint32_t count) {
    states_seek(colours, colours->states_before + colours->states_after);
    BK_ASSERT(colours->states_after == 0);
    BK_ASSERT(count <= colours->limits.lines_max);
    colours->states_before = count;
}

// Lines `start` to `end_old` became `start` to `end_new`: the state before `start` stays, and the
// ones that nobody knows are left as they are. The last ones go if there is no room.
static void states_change(bk_colours *colours, uint32_t start, uint32_t end_old, uint32_t end_new) {
    const uint32_t count = colours->states_before + colours->states_after;
    const uint32_t max = colours->limits.lines_max;
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    if (end_old == end_new) return; // Most keys do not change how many lines there are.
    if (start + 1U >= count) return;
    states_seek(colours, end_old + 1U < count ? end_old + 1U : count);
    const uint32_t before = end_new + 1U < max ? end_new + 1U : max;
    const uint32_t room = max - before;
    if (colours->states_after > room) {
        uint32_t *to = &colours->states[before];
        const uint32_t *from = &colours->states[max - colours->states_after];
        for (uint32_t left = room; left > 0; left -= 1) to[left - 1U] = from[left - 1U];
        colours->states_after = room;
    }
    colours->states_before = before;
}

void bk_colours_open(bk_colours *colours, const bk_document *document, uint32_t language) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(language == BK_INDEX_NONE || language < colours->lexer.languages->count);
    bk_lexer_clear(&colours->lexer);
    const bk_reader reader = bk_document_reader(document);
    colours->document = document;
    colours->version = document->version;
    colours->language = language;
    colours->lines_count = bk_line_count(&reader);
    colours->known = 0;
    colours->states_before = colours_states(colours, colours->lines_count);
    colours->states_after = 0;
    bk_stretches_clear(&colours->kept, colours->lines_count + 1U);
    colours->room_wait = 0;
    colours->short_first = BK_INDEX_NONE;
    colours->epoch += 1; // Also without a language: what was seen had other colours.
    colours->seen_line = BK_INDEX_NONE;
    colours->places_line = BK_INDEX_NONE;
    colours->cut_line = BK_INDEX_NONE;
    if (language == BK_INDEX_NONE) return;
    const uint32_t start = bk_lexer_start(&colours->lexer, language);
    BK_ASSERT(start != BK_LEXER_NONE); // A lexer that was cleared has room for it.
    *colours_state(colours, 0) = start;
    colours->known = 1;
}

void bk_colours_listen(bk_colours *colours, const bk_colours_listener *listener) {
    BK_ASSERT(listener == NULL || listener->line != NULL);
    BK_ASSERT(listener == NULL || listener->context != NULL);
    colours->listener = listener;
}

// Following the document
// ---------------------------------------------------------------------------

void bk_colours_grow(bk_colours *colours, uint32_t *states, uint32_t lines_max) {
    BK_ASSERT(states != NULL);
    BK_ASSERT(lines_max > colours->limits.lines_max);
    // Of the text that it followed last, which may be older than the one of now.
    const uint32_t before = colours->states_before;
    const uint32_t after = colours->states_after;
    const uint32_t *last = &colours->states[colours->limits.lines_max - after];
    bk_memory_copy(states, colours->states, (uint64_t)before * sizeof(uint32_t));
    bk_memory_copy(&states[lines_max - after], last, (uint64_t)after * sizeof(uint32_t));
    colours->states = states;
    colours->limits.lines_max = lines_max;
    const uint32_t count = colours_states(colours, colours->lines_count);
    if (count != before + after) states_close(colours, count);
    colours->epoch += 1; // The lines that had no room were plain.
}

// Room for one stretch more. Without it the last lines lose their states, and wait for all the ones
// before them.
static void colours_kept_room(bk_colours *colours) {
    BK_ASSERT(colours->kept.count_max > 0);
    if (bk_stretches_is_full(&colours->kept)) (void)bk_stretches_take_last(&colours->kept);
    BK_ASSERT(!bk_stretches_is_full(&colours->kept));
}

// Some states before the first line without room went. So from that one on, which is `line` now, no
// line is right or was: they are coloured again, as when the text is opened.
static void colours_short_again(bk_colours *colours, uint32_t line) {
    BK_ASSERT(line < colours->lines_count);
    BK_ASSERT(colours->known <= line + 1U);
    bk_stretches_cut(&colours->kept, line + 1U);
    colours->short_first = BK_INDEX_NONE;
}

// The same change, for the first line without room.
static void colours_short_change(
    bk_colours *colours, uint32_t start, uint32_t end_old, uint32_t end_new) {
    const uint32_t line = colours->short_first;
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    if (line == BK_INDEX_NONE || start > line) return;
    if (line <= end_old) {
        colours_short_again(colours, start);
        return;
    }
    const uint32_t moved = line - end_old + end_new;
    colours->short_first = moved;
    // With only more lines, no state goes unless the line that changed ends in another one.
    if (start < end_old) colours_short_again(colours, moved);
}

// One change: lines `start` to `end_old` became `start` to `end_new`. The state before `start`
// stays as it was, and the ones after the change move.
static void colours_change(
    bk_colours *colours, uint32_t start, uint32_t end_old, uint32_t end_new) {
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    BK_ASSERT(end_old < colours->lines_count);
    const uint32_t lines = colours->lines_count - (end_old - start) + (end_new - start);
    const uint32_t new_states = colours_states(colours, lines);
    const bk_stretch gone = {.start = start + 1U, .end = end_old + 1U};
    if (colours->known > gone.start) {
        colours_kept_room(colours);
        const bk_stretch after = {.start = gone.start, .end = colours->known};
        bk_stretches_add(&colours->kept, after);
        colours->known = gone.start;
    }
    colours_kept_room(colours);
    bk_stretches_change(&colours->kept, gone, end_new - start);
    bk_stretches_cut(&colours->kept, new_states);
    if (colours->known > new_states) colours->known = new_states;
    colours->lines_count = lines;
    colours_short_change(colours, start, end_old, end_new);
    // Where the room ends some states went, or come back without anybody knowing them.
    if (colours->states_before + colours->states_after != new_states) {
        states_close(colours, new_states);
    }
    BK_ASSERT(colours->kept.total == lines + 1U);
}

void bk_colours_follow(bk_colours *colours) {
    const bk_document *document = colours->document;
    BK_ASSERT(document != NULL);
    BK_ASSERT(colours->version <= document->version);
    if (colours->version == document->version) return;
    colours->room_wait = 0; // The lines that went may have had states of their own.
    const bk_reader reader = bk_document_reader(document);
    const bool is_next = document->version == colours->version + 1U;
    if (is_next) {
        for (uint32_t index = document->changes_first; index < document->changes_count;
            index += 1) {
            const bk_change *change = &document->changes[index];
            const uint32_t start = change->start.of[BK_SUM_BREAKS];
            const uint32_t end_old = change->end_old.of[BK_SUM_BREAKS];
            const uint32_t end_new = change->end_new.of[BK_SUM_BREAKS];
            states_change(colours, start, end_old, end_new);
            colours_change(colours, start, end_old, end_new);
        }
    } else {
        colours->known = colours->known < 1U ? colours->known : 1U;
        colours->short_first = BK_INDEX_NONE;
        const uint32_t lines = bk_line_count(&reader);
        bk_stretches_clear(&colours->kept, lines + 1U);
        states_close(colours, colours_states(colours, lines));
    }
    BK_ASSERT(colours->lines_count == bk_line_count(&reader) || !is_next);
    colours->lines_count = bk_line_count(&reader);
    colours->version = document->version;
    BK_ASSERT(colours->known <= colours_states(colours, colours->lines_count));
}

// Colouring --------------------------------------------------------------------------------------

// What a line of the limits is: a longer one counts as many of them.
#define SHORT_LINE_BYTES 256U
#define ROOM_STACKS_PER_LINE 64U  // To look at so many states of the lexer costs about as one line,
#define ROOM_LINES_PER_LINE 1024U // and to look at the states of so many lines too.

// The states that lines still use, so that the lexer may forget the others. If they are nearly all
// of them, the next line finds no room again: so it does not look again until the lines coloured
// since then cost as much as looking. With more room than that, filling it costs as much.
static void colours_room(bk_colours *colours) {
    BK_ASSERT(colours->known <= colours->limits.lines_max);
    BK_ASSERT(colours->kept.total == colours->lines_count + 1U);
    colours->epoch += 1;
    bk_lexer_keep_open(&colours->lexer);
    for (uint32_t line = 0; line < colours->known; line += 1) {
        bk_lexer_keep_state(&colours->lexer, *colours_state(colours, line));
    }
    uint32_t looked = colours->known;
    const uint32_t kept = bk_stretches_count(&colours->kept);
    for (uint32_t index = 0; index < kept; index += 1) {
        const bk_stretch each = bk_stretches_at(&colours->kept, index);
        for (uint32_t line = each.start; line < each.end; line += 1) {
            bk_lexer_keep_state(&colours->lexer, *colours_state(colours, line));
        }
        looked += each.end - each.start;
    }
    bk_lexer_keep_close(&colours->lexer);
    const uint32_t cost = (colours->lexer.limits.stacks_max / ROOM_STACKS_PER_LINE) +
                          (looked / ROOM_LINES_PER_LINE);
    colours->room_wait = bk_lexer_room(&colours->lexer) < cost ? cost : 0;
    colours->room_has_old = kept > 0;
}

// A text from a state: the state after it, and its tokens in `raw`. With no room for a new state,
// once the lexer forgot what no line uses, it has no colours and the state goes over it.
static bk_line_colours colours_text(bk_colours *colours, uint32_t state, bk_line_text text) {
    bk_lexer *lexer = &colours->lexer;
    BK_ASSERT(state < lexer->lines_table.count_top);
    const uint32_t language = lexer->stacks[lexer->lines[state].stack].language;
    bk_line_colours made = {.tokens = colours->raw, .tokens_max = colours->limits.tokens_max};
    bk_lexer_colour(lexer, language, state, &text, &made);
    if (colours->room_wait > 0) {
        colours->room_wait -= 1;
        // Who paints has to know that a line had no room.
        if (made.outcome == BK_LINE_FULL) colours->epoch += 1;
    } else if (made.outcome == BK_LINE_FULL) {
        colours_room(colours);
        bk_lexer_colour(lexer, language, state, &text, &made);
    }
    BK_ASSERT(made.tokens_count <= colours->limits.tokens_max);
    return made;
}

// A line of the text, from the state before it. `*bytes` is how many were looked at.
static bk_line_colours colours_of(bk_colours *colours, uint32_t line, uint32_t *bytes) {
    BK_ASSERT(line < colours->known || bk_stretches_has(&colours->kept, line));
    BK_ASSERT(line < colours->lines_count);
    const bk_reader reader = bk_document_reader(colours->document);
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    colours->cut_line = BK_INDEX_NONE; // Its text goes.
    bk_line_text text = {.text = colours->line, .size_bytes = BK_LINE_BYTES_MAX + 1U};
    text.has_newline = true;
    if (end - start <= BK_LINE_BYTES_MAX) {
        text.size_bytes = end - start;
        const uint64_t copied = bk_reader_copy(
            &reader, (bk_byte){start}, colours->line, end - start);
        BK_ASSERT(copied == end - start);
    }
    *bytes = end - start <= BK_LINE_BYTES_MAX ? end - start : 0;
    return colours_text(colours, *colours_state(colours, line), text);
}

// The tokens of the lexer as a command reads them: at least one. Monarch gives every token the bit
// of balanced brackets.
static uint32_t colours_tokens(bk_colours *colours, const bk_line_colours *made) {
    BK_ASSERT(made->tokens == colours->raw);
    BK_ASSERT(made->tokens_count <= colours->limits.tokens_max);
    colours->seen_line = BK_INDEX_NONE;
    const uint32_t count = made->tokens_count;
    const uint32_t languages = colours->lexer.languages->count;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_token *raw = &colours->raw[index];
        colours->tokens[index] = (bk_token){
            .start = index == 0 ? 0 : raw->start,
            .language = raw->language < languages ? raw->language : BLK_LANGUAGE_UNKNOWN,
            .kind = bk_code_kind_of(bk_lexer_name(&colours->lexer, raw->type)),
            .type = raw->type,
            .has_brackets = true,
        };
    }
    if (count > 0) return count;
    colours->tokens[0] = (bk_token){.start = 0,
        .language = colours->language,
        .kind = BK_CODE_PLAIN,
        .type = BK_INDEX_NONE,
        .has_brackets = true};
    return 1;
}

// Old states are only there to colour fewer lines: when they take the room of the first line that
// has none, they go, and all the lines below are coloured again.
static void colours_forget_old(bk_colours *colours) {
    BK_ASSERT(colours->room_has_old);
    BK_ASSERT(colours->known > 0);
    bk_stretches_clear(&colours->kept, colours->lines_count + 1U);
    colours->short_first = BK_INDEX_NONE;
    colours_room(colours);
    BK_ASSERT(!colours->room_has_old);
}

// Colours the line after the right states: a stretch of old states that starts with the same state
// is right again, as in Monaco. Takes from `*lines`, which is not zero, as many short lines as it
// is worth: what somebody waits for is the letters.
static void colours_next(bk_colours *colours, uint32_t *lines) {
    const uint32_t known = colours->known;
    BK_ASSERT(known > 0);
    BK_ASSERT(known < colours_states(colours, colours->lines_count));
    BK_ASSERT(*lines > 0);
    const uint32_t line = known - 1U;
    uint32_t bytes = 0;
    if (colours->short_first == line) colours->short_first = BK_INDEX_NONE;
    bk_line_colours made = colours_of(colours, line, &bytes);
    bool is_short = made.outcome == BK_LINE_FULL && line < colours->short_first;
    if (is_short && colours->room_has_old) {
        colours_forget_old(colours);
        made = colours_of(colours, line, &bytes);
        is_short = made.outcome == BK_LINE_FULL;
    }
    if (is_short) colours->short_first = line;
    const uint32_t worth = 1U + (bytes / SHORT_LINE_BYTES);
    *lines -= worth < *lines ? worth : *lines;
    const uint32_t after = made.state;
    if (colours->listener != NULL) {
        const uint32_t count = colours_tokens(colours, &made);
        colours->listener->line(colours->listener->context, line, colours->tokens, count);
    }
    bk_stretch kept = {.start = 0, .end = 0};
    if (bk_stretches_count(&colours->kept) > 0) kept = bk_stretches_at(&colours->kept, 0);
    BK_ASSERT(kept.end == 0 || kept.start >= known);
    const bool is_kept = kept.start == known;
    const bool is_right = is_kept && *colours_state(colours, known) == after;
    const uint32_t first = colours->short_first;
    if (is_kept && !is_right && first != BK_INDEX_NONE && line < first) {
        colours_short_again(colours, first); // The state that was there went.
    }
    *colours_state(colours, known) = after;
    colours->known = is_right ? kept.end : known + 1U;
    if (is_kept) bk_stretches_first_from(&colours->kept, colours->known);
}

bool bk_colours_is_complete(const bk_colours *colours) {
    BK_ASSERT(colours->document != NULL);
    BK_ASSERT(colours->version == colours->document->version);
    if (colours->language == BK_INDEX_NONE) return true;
    return colours->known == colours_states(colours, colours->lines_count);
}

bool bk_colours_run(bk_colours *colours, uint32_t *lines) {
    BK_ASSERT(colours->document != NULL);
    BK_ASSERT(lines != NULL);
    bk_colours_follow(colours);
    while (!bk_colours_is_complete(colours) && *lines > 0) {
        colours_next(colours, lines);
    }
    return bk_colours_is_complete(colours);
}

// Up to the state before a line, with `*lines` short lines at most. False if they are not enough.
static bool colours_up_to(bk_colours *colours, uint32_t line, uint32_t *lines) {
    BK_ASSERT(line < colours->lines_count);
    BK_ASSERT(line + 1U < colours->limits.lines_max);
    while (colours->known <= line) {
        if (*lines == 0) return false;
        colours_next(colours, lines);
    }
    return true;
}

// A line that is not coloured: one plain token, as Monaco's default tokens.
static const bk_token colours_plain = {.start = 0,
    .language = BK_INDEX_NONE,
    .kind = BK_CODE_PLAIN,
    .type = BK_INDEX_NONE,
    .has_brackets = true};

static bool colours_is_plain(const bk_colours *colours, uint32_t line) {
    BK_ASSERT(colours->document != NULL);
    BK_ASSERT(line < colours->lines_count);
    return colours->language == BK_INDEX_NONE || line + 1U >= colours->limits.lines_max;
}

bk_colours_sure bk_colours_state(bk_colours *colours, uint32_t line, uint32_t *state) {
    BK_ASSERT(state != NULL);
    bk_colours_follow(colours);
    // These lines are plain, and always the same. No line with colours has that state.
    *state = BK_LEXER_NONE;
    if (colours_is_plain(colours, line)) return BK_COLOURS_RIGHT;
    if (line >= colours->known && !bk_stretches_has(&colours->kept, line)) {
        return BK_COLOURS_UNKNOWN;
    }
    *state = *colours_state(colours, line);
    return line < colours->known ? BK_COLOURS_RIGHT : BK_COLOURS_OLD;
}

// Whether `tokens` has the ones of a line, with the state that is before it now.
static bool colours_has_seen(const bk_colours *colours, uint32_t line) {
    BK_ASSERT(line < colours->lines_count);
    BK_ASSERT(colours->version == colours->document->version);
    return colours->seen_line == line && colours->seen_version == colours->version &&
           colours->seen_epoch == colours->epoch &&
           colours->seen_state == *colours_state(colours, line);
}

// The tokens of a line whose state is known, right or old. How many there are in `tokens`.
static uint32_t colours_see(bk_colours *colours, uint32_t line) {
    BK_ASSERT(line < colours->known || bk_stretches_has(&colours->kept, line));
    BK_ASSERT(colours->tokens != NULL);
    if (colours_has_seen(colours, line)) {
        colours->lexer.was_full = colours->seen_was_full;
        return colours->seen_count;
    }
    // If there is no room for the state of the line, `epoch` goes up, and next time it is tried
    // again.
    const uint64_t epoch = colours->epoch;
    const uint32_t state = *colours_state(colours, line);
    uint32_t bytes = 0;
    const bk_line_colours made = colours_of(colours, line, &bytes);
    colours->seen_count = colours_tokens(colours, &made);
    colours->seen_line = line;
    colours->seen_state = state;
    colours->seen_was_full = colours->lexer.was_full;
    colours->seen_version = colours->version;
    colours->seen_epoch = epoch;
    return colours->seen_count;
}

bool bk_colours_line(
    bk_colours *colours, uint32_t line, uint32_t *lines, const bk_token **first, uint32_t *count) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(count != NULL);
    BK_ASSERT(lines != NULL);
    bk_colours_follow(colours);
    if (colours_is_plain(colours, line)) {
        *first = &colours_plain;
        *count = 1;
        return true;
    }
    if (!colours_up_to(colours, line, lines)) return false;
    *first = colours->tokens;
    *count = colours_see(colours, line);
    return true;
}

bool bk_colours_show(
    bk_colours *colours, uint32_t line, uint32_t *lines, const bk_token **first, uint32_t *count) {
    if (bk_colours_line(colours, line, lines, first, count)) return true;
    uint32_t state = 0;
    BK_ASSERT(*lines == 0);
    if (bk_colours_state(colours, line, &state) == BK_COLOURS_UNKNOWN) return false;
    *count = colours_see(colours, line);
    *first = colours->tokens;
    BK_ASSERT(*count > 0);
    return true;
}

static void colours_places(bk_colours *colours, uint32_t line, uint32_t size) {
    BK_ASSERT(line < colours->known);
    BK_ASSERT(colours->version == colours->document->version);
    const bool is_same = colours->places_line == line &&
                         colours->places_version == colours->version &&
                         colours->places_epoch == colours->epoch;
    if (is_same) return;
    bk_lexer_places_open(&colours->places, size);
    colours->places_line = line;
    colours->places_version = colours->version;
    colours->places_epoch = colours->epoch;
}

// The type of the letter inserted at the column of `need`. `BK_NAME_NONE` if it has no colour.
static uint32_t colours_type_at(
    bk_colours *colours, const bk_tokens_need *need, const bk_line_text *text, uint32_t size) {
    bk_lexer *lexer = &colours->lexer;
    const uint32_t state = *colours_state(colours, need->line);
    uint32_t type = BK_NAME_NONE;
    BK_ASSERT(need->column <= size);
    colours_places(colours, need->line, size);
    const bk_line_outcome outcome = bk_lexer_type_at(
        lexer, state, text, need->column, &colours->places, &type);
    if (colours->room_wait > 0) {
        colours->room_wait -= 1;
    } else if (outcome == BK_LINE_FULL) {
        colours_room(colours);
        colours_places(colours, need->line, size);
        (void)bk_lexer_type_at(lexer, state, text, need->column, &colours->places, &type);
    }
    return type;
}

bool bk_colours_inserting(
    bk_colours *colours, const bk_tokens_need *need, uint32_t *lines, uint32_t *kind) {
    BK_ASSERT(need->letter != 0);
    BK_ASSERT(kind != NULL);
    bk_colours_follow(colours);
    BK_ASSERT(need->line < colours->lines_count);
    *kind = BK_CODE_PLAIN;
    if (colours->language == BK_INDEX_NONE || need->line + 1U >= colours->limits.lines_max) {
        return true;
    }
    if (!colours_up_to(colours, need->line, lines)) return false;
    const bk_reader reader = bk_document_reader(colours->document);
    const uint32_t start = bk_line_start(&reader, (bk_line){need->line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){need->line}).of[BK_SUM_BYTES];
    BK_ASSERT(need->column <= end - start);
    // A line that is too long has no colours.
    if (end - start + 4U > BK_LINE_BYTES_MAX) return true;
    uint8_t *line = colours->line;
    colours->cut_line = BK_INDEX_NONE;
    const uint64_t before = bk_reader_copy(&reader, (bk_byte){start}, line, need->column);
    BK_ASSERT(before == need->column);
    const uint32_t letter = bk_utf8_write(need->letter, &line[need->column]);
    const uint64_t rest = end - start - need->column;
    const uint64_t after = bk_reader_copy(
        &reader, (bk_byte){start + need->column}, &line[need->column + letter], rest);
    BK_ASSERT(after == rest);
    const bk_line_text text = {
        .text = line, .size_bytes = (uint32_t)(end - start) + letter, .has_newline = true};
    // The tokens of the line without the letter stay for the next cursor.
    const uint32_t type = colours_type_at(colours, need, &text, end - start);
    if (type != BK_NAME_NONE) *kind = bk_code_kind_of(bk_lexer_name(&colours->lexer, type));
    return true;
}

uint32_t bk_colours_loose(
    bk_colours *colours, uint32_t *state, bk_name text, const bk_token **first) {
    bk_lexer *lexer = &colours->lexer;
    BK_ASSERT(first != NULL);
    BK_ASSERT(text.text != NULL || text.size == 0);
    // As in `bk_colours_state`, a line without that state is plain.
    *first = &colours_plain;
    if (*state == BK_LEXER_NONE || colours->language == BK_INDEX_NONE) return 1;
    BK_ASSERT(*state < lexer->lines_table.count_top);
    const bk_line_text line = {.text = text.text,
        .size_bytes = text.size <= BK_LINE_BYTES_MAX ? text.size : BK_LINE_BYTES_MAX + 1U,
        .has_newline = true};
    const uint32_t language = lexer->stacks[lexer->lines[*state].stack].language;
    bk_line_colours made = {.tokens = colours->raw, .tokens_max = colours->limits.tokens_max};
    bk_lexer_colour(lexer, language, *state, &line, &made);
    *state = made.state;
    // `tokens` has not the ones of a line of the text any more.
    const uint32_t count = colours_tokens(colours, &made);
    *first = colours->tokens;
    BK_ASSERT(count > 0);
    return count;
}

// Cuts -------------------------------------------------------------------------------------------

static bk_lexer_line_cut colours_cut(const bk_colours *colours, uint32_t line) {
    BK_ASSERT(line < colours->known);
    BK_ASSERT(colours->cut_size <= BK_LINE_BYTES_MAX);
    return (bk_lexer_line_cut){.text = colours->line,
        .size_bytes = colours->cut_size,
        .state = *colours_state(colours, line),
        .tokens = colours->raw,
        .tokens_max = colours->limits.tokens_max};
}

// Reads the line of a cut, if it is not the one of the last cut. False if it has no colours.
static bool colours_cut_open(bk_colours *colours, uint32_t line) {
    const bool is_same = colours->cut_line == line && colours->cut_version == colours->version;
    if (is_same && colours->cut_epoch == colours->epoch) return true;
    colours->cut_line = BK_INDEX_NONE;
    const bk_reader reader = bk_document_reader(colours->document);
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    if (end - start > BK_LINE_BYTES_MAX) return false;
    colours->cut_size = end - start;
    const uint64_t copied = bk_reader_copy(&reader, (bk_byte){start}, colours->line, end - start);
    BK_ASSERT(copied == end - start);
    const bk_lexer_line_cut cut = colours_cut(colours, line);
    if (!bk_lexer_marks_open(&colours->lexer, &cut, colours->marks)) return false;
    colours->cut_line = line;
    colours->cut_version = colours->version;
    colours->cut_epoch = colours->epoch;
    return true;
}

bool bk_colours_keeps(bk_colours *colours, const bk_colours_cut *cuts, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(cuts != NULL);
    bk_colours_follow(colours);
    if (colours->language == BK_INDEX_NONE || !bk_colours_is_complete(colours)) return false;
    // From the last one, so that the others are still in their places.
    for (uint32_t index = count; index > 0; index -= 1) {
        const bk_colours_cut *cut = &cuts[index - 1U];
        if (cut->line + 1U >= colours->limits.lines_max) return false;
        if (!colours_cut_open(colours, cut->line)) return false;
        BK_ASSERT(cut->start < cut->end);
        BK_ASSERT(cut->end <= colours->cut_size);
        // The text of the line has no cut that the document may never have.
        bk_lexer_line_cut line = colours_cut(colours, cut->line);
        colours->cut_line = BK_INDEX_NONE;
        if (!bk_lexer_line_keeps(&colours->lexer, &line, colours->marks, cut->start, cut->end))
            return false;
        colours->cut_size = line.size_bytes;
        if (index > 1U && cuts[index - 2U].line == cut->line) colours->cut_line = cut->line;
    }
    return true;
}

void bk_colours_kept(bk_colours *colours, const bk_colours_cut *cuts, uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(colours->language != BK_INDEX_NONE);
    bk_colours_follow(colours);
    for (uint32_t index = 0; index < count; index += 1) {
        // The state after the line is the one that waits there, so all of its stretch is right.
        if (colours->known != cuts[index].line + 1U) continue;
        if (bk_stretches_count(&colours->kept) == 0) break;
        const bk_stretch kept = bk_stretches_at(&colours->kept, 0);
        if (kept.start != colours->known) break;
        colours->known = kept.end;
        bk_stretches_first_from(&colours->kept, kept.end);
    }
    colours->cut_line = cuts[0].line;
    colours->cut_version = colours->version;
}
