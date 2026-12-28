// A pattern of JavaScript, compiled. `docs/budgets/patterns.md` says how it works.
//
// It never changes after it is made, so many threads may use it. What it points to belongs to
// whoever compiled it.
#pragma once

#include "base/bytes.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_PATTERN_GROUPS_MAX 24U // With the whole match, which is the first one.
#define BK_PATTERN_LOOPS_MAX 24U
#define BK_PATTERN_NO_LIMIT UINT16_MAX
#define BK_PATTERN_POINT_MAX 0x10FFFFU

typedef enum bk_pattern_kind {
    BK_OP_BYTE,
    BK_OP_SET,
    BK_OP_RUN,      // A set again and again, as much as it can. Then it goes back.
    BK_OP_RUN_LAZY, // As little as it can.
    BK_OP_RUN_ALL,  // As a run, but what comes next cannot be any of its letters. It never goes
                    // back.
    BK_OP_SPLIT,    // First what follows, and then `to`.
    BK_OP_SPLIT_LATER,
    BK_OP_BRANCH, // As a split, but only if the next letter is in a set. If not, `to`.
    BK_OP_JUMP,
    BK_OP_SAVE,  // The place, in a group.
    BK_OP_CLEAR, // Some groups, when a repetition starts again.
    BK_OP_TEXT_START,
    BK_OP_TEXT_END,
    BK_OP_LINE_START, // With a value, the line breaks are all the ones of JavaScript.
    BK_OP_LINE_END,
    BK_OP_EDGE, // Of a word. With a value, `ſ` and the Kelvin sign are letters of one.
    BK_OP_NOT_EDGE,
    BK_OP_WORD_START, // Where the kind of the letters changes, for who gave the kinds.
    BK_OP_WORD_END,
    BK_OP_LOOK, // What follows, up to its end, has to match here. It goes on at `to`.
    BK_OP_LOOK_NOT,
    BK_OP_LOOK_END,
    BK_OP_GROUP, // The same text that a group had. If `to` is one, in any case.
    BK_OP_LOOP_IN,
    BK_OP_LOOP_OUT, // A turn that took nothing does not count.
    BK_OP_END,
} bk_pattern_kind;

typedef struct bk_pattern_op {
    uint8_t kind;
    bool is_back;   // It reads towards the start.
    uint16_t value; // The byte, the set, the group, or the loop. In a look, how far back it goes.
    uint32_t to;    // Where it goes. In a run, the least and the most. In a clear, how many.
} bk_pattern_op;

/// Letters. The ones of ASCII are bits, and the others are ranges in order.
typedef struct bk_pattern_set {
    uint64_t ascii[2];
    uint32_t ranges_first;
    uint16_t ranges_count;
    bool takes_marks; // With each letter, all that a person sees as one with it.
    uint8_t unused;
} bk_pattern_set;

typedef struct bk_pattern_range {
    uint32_t first;
    uint32_t last;
} bk_pattern_range;

/// Two letters are the same in another case.
#define BK_PATTERN_IGNORES_CASE 1U
/// With `u`: emoji are one letter, and what makes no sense is an error.
#define BK_PATTERN_UNICODE 2U
/// `^` and `$` also in each line.
#define BK_PATTERN_LINES 4U
/// `.` is also a line break.
#define BK_PATTERN_DOT_ALL 8U
/// Each line of the text is a text apart: nothing matches a `\n`, and `^` and `$` are the ends of
/// the line. It is not with `BK_PATTERN_LINES`.
#define BK_PATTERN_LINE_BY_LINE 16U

/// As Vim reads a text: a class, a dot and the ones like them take a letter with its marks, as `e`
/// and U+0301, but do not start in the middle of one. A letter of the pattern is only itself, and
/// no match ends before a mark.
#define BK_PATTERN_WHOLE_LETTERS 32U

/// `\<` and `\>` are where a word starts and ends. Whoever runs it puts the kinds in `words`.
#define BK_PATTERN_WORDS 64U

/// As Vim looks behind: not farther than the line before. `(?<3=a)` and `(?<3!a)` look there only
/// at what starts less than a letter more than 3 bytes back, and in the line before they are
/// counted from its end. Zero is as without a number.
#define BK_PATTERN_LOOK_LIMITS 128U
/// The limit of a look that has only the one of the lines.
#define BK_PATTERN_LOOK_FAR UINT16_MAX

/// Of which kind of word a letter is, or zero if it is of none.
typedef uint32_t (*bk_pattern_letter_kind)(void *context, uint32_t letter);

typedef struct bk_pattern_words {
    bk_pattern_letter_kind kind;
    void *context;
} bk_pattern_words;

#define BK_PATTERN_NO_OP UINT32_MAX

/// Two bytes that every match has, to skip where there are none. `docs/budgets/find.md`.
typedef struct bk_pattern_hint {
    bk_byte_pair pair; // Without ways, there is no pair.
    uint32_t offset;   // Of the first byte in the match.
    bool is_fixed;     // If not, the offset may be any.
    uint32_t run;      // The op of a first repetition that no other start can do better, or none.
} bk_pattern_hint;

typedef struct bk_pattern {
    const bk_pattern_op *ops;
    const bk_pattern_set *sets;
    const bk_pattern_range *ranges;
    // The bytes where a match may start. None is inside of a letter, and if it may be empty there
    // are all the others.
    uint64_t first[4];
    uint32_t ops_count;
    uint32_t flags;
    uint32_t groups; // With the whole match.
    uint32_t loops;
    bool may_be_empty; // Then it may also start at the end.
    bool has_references;
    bool has_hint; // Only if somebody asked for it.
    bk_pattern_hint hint;
    bk_pattern_words words; // Only with `BK_PATTERN_WORDS`.
} bk_pattern;
