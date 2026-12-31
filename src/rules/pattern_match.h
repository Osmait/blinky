// Runs a pattern over a text, which may be in one place or in the pieces of a document.
#pragma once

#include "base/arena.h"
#include "rules/pattern.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// A group that did not take part.
#define BK_PLACE_NONE UINT32_MAX

/// A way that was left open, or something to put back as it was.
typedef struct bk_pattern_way {
    uint32_t op; // With its kind in the high bits.
    uint32_t at;
    uint32_t more;
} bk_pattern_way;

#define BK_RUN_SHIFT_USUAL 3U
#define BK_RUN_SHIFT_CLOSE 1U

#define BK_PATTERN_KNOWN_MAX 8U // By the number of the op. Two in one place only do more work.

/// What is known of the longest place where a repetition of one set was. Its places are how many
/// bytes there are from them to the end of the text.
typedef struct bk_pattern_known {
    const bk_pattern_op *op; // NULL for none.
    uint32_t start;          // From here on, up to `end`, the set has every letter.
    uint32_t end;
    uint32_t tried; // Giving letters back up to here did not match, or is being tried.
    bool has_tried;
} bk_pattern_known;

/// Where a pattern works. One thread at a time.
typedef struct bk_pattern_room {
    bk_pattern_way *ways;
    uint64_t *marks;
    uint32_t ways_max;
    uint32_t marks_words;
    uint64_t steps_left; // Whoever asks sets it, for one match or for many.
    // The letters of a repetition of one set for each step, as a power of two. The usual is 8. With
    // 2 the steps are closer to the time, for whoever has a limit against a hostile text.
    uint64_t run_shift;
    bk_pattern_known known[BK_PATTERN_KNOWN_MAX];
    bool has_known;
    // The last letter that the last match looked at, or the end of the text if it looked whether it
    // was there: what comes after that letter does not change the answer.
    uint32_t reach;
    // Of the run that has the room: the start of its text, which goes before the pieces.
    bk_chunk before;
    // The marks of a pattern that did not match in the rest of a text, for its next start there.
    const bk_pattern_op *kept; // Of that pattern. NULL for none.
    uint32_t kept_size;
    uint32_t kept_left;        // Bytes from their first place to the end of the text.
    const bk_pattern_op *slow; // The pattern that has the marks from its first step: the slowest.
    uint64_t slow_steps;
} bk_pattern_room;

bk_pattern_room bk_pattern_room_create(bk_arena *arena, uint32_t ways_max, uint32_t marks_words);

/// Another text starts, for the matches that say `is_rest`.
void bk_pattern_room_forget(bk_pattern_room *room);

typedef enum bk_match_result {
    BK_MATCH_NONE,
    BK_MATCH_FOUND,
    BK_MATCH_GAVE_UP, // There were no steps left, or no room.
    BK_MATCH_MORE,    // Only of a run: it did its steps, and nothing is decided yet.
} bk_match_result;

typedef struct bk_pattern_text {
    const uint8_t *text; // Valid UTF-8. NULL if it is in `pieces`.
    // Then the text goes from `pieces_start` on. It does not change while it is used.
    const bk_reader *pieces;
    uint32_t pieces_start;
    // With `pieces`: letters that go before them, and are of the text as the others. The places are
    // counted from their start, and `size_bytes` has them too. Not for a pattern line by line.
    bk_chunk before;
    uint32_t size_bytes;
    uint32_t from;    // Between two letters. What is before can be looked at.
    bool is_anchored; // It starts there, or there is no match.
    // It is what is left of the text that `bk_pattern_room_forget` started, up to the same end. So
    // what a pattern found out from one start is there for the next one, and a pattern that fails
    // at each letter does not go over all the others each time. Only for `bk_pattern_match`, with
    // `text`, from its start and anchored, and for patterns that live as long as that text.
    bool is_rest;
} bk_pattern_text;

/// The first match. `places` gets the start and the end of each group, and the first one is the
/// whole match.
bk_match_result bk_pattern_match(const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t places[2U * BK_PATTERN_GROUPS_MAX]);

/// The same in parts, so that a pattern that takes long does not stop the app. It is only for
/// `bk_pattern_run_open` and `bk_pattern_run_go`, and everything that it points to has to last.
typedef struct bk_pattern_run {
    const bk_pattern *pattern;
    bk_pattern_room *room;
    const bk_reader *pieces;
    uint32_t *places;
    const uint8_t *window; // The part of the text that it has now.
    uint32_t window_first;
    uint32_t window_bytes;
    uint32_t pieces_start; // Where the text would start in them. With `before` it may wrap around.
    uint32_t size;
    uint32_t start; // Where it tries to match.
    uint32_t op;
    uint32_t at;
    uint32_t ways_count;
    uint32_t ways_open;   // Up to the last way where it can go on. After it, only what to put back.
    uint32_t look;        // The way of the lookahead where it is, or `BK_PLACE_NONE`.
    uint32_t needle_at;   // The pair of the hint, or up to where there is none.
    uint32_t first_end;   // Of the first repetition, or where it tries to match.
    uint32_t marks_start; // The marks are for the places from here on, so many. It may wrap around.
    uint32_t marks_size;
    uint32_t turn_at; // A repetition of one set that is not complete.
    uint32_t turn_least_at;
    uint32_t turn_count;
    bool is_anchored;
    bool is_rest;
    bool has_tried; // It left something in `tried` of what is known.
    bool is_trying;
    bool is_failing; // It has to go back.
    bool is_in_turn;
    bool is_needle;    // There is one at `needle_at`.
    bool has_compared; // Something with a group, so what happens depends on the start.
    bool is_marking;
    bool can_mark;
    bool is_full; // There was no room for one more way.
    uint64_t steps;
    uint64_t steps_max;
    uint64_t steps_slow; // From here on, the marks are worth it.
    uint32_t loops[BK_PATTERN_LOOPS_MAX];
} bk_pattern_run;

/// The room is only for this run until it ends, and `steps_left` does not count.
void bk_pattern_run_open(bk_pattern_run *run, const bk_pattern *pattern, bk_pattern_room *room,
    const bk_pattern_text *text, uint32_t places[2U * BK_PATTERN_GROUPS_MAX]);

/// Looks for the next match in the same text, from a place that is not before the last one.
void bk_pattern_run_again(bk_pattern_run *run, uint32_t from);

/// The same text is in another place, and `pieces` already says where: nothing that was read of it
/// may be read again.
void bk_pattern_run_moved(bk_pattern_run *run);

/// Goes on for so many steps more or less, at least one. After any answer but `BK_MATCH_MORE` it
/// has ended. How many steps a match takes, and where it stops with a limit, do not depend on how
/// many each call had.
bk_match_result bk_pattern_run_go(bk_pattern_run *run, uint64_t steps);

/// Whether a set has a letter.
bool bk_pattern_set_has(const bk_pattern *pattern, uint32_t set, uint32_t letter);
