// The strange situations that something that tries by chance has to get to: a model, the simulator,
// or the keys of Vim. Six of each ten errors that people found were in one that nobody had tried.
//
// `BK_SEEN(NAME)` goes where the code already knows that it is in one. It is nothing but in the
// builds with AddressSanitizer, where the test `seen` fails if no generator got to it. So a new
// situation is written here first, and that test says whether the generators have to learn it.
// `docs/STYLE.md` says more, and `tests/known/unseen.txt` has the ones that wait.
#pragma once

#ifdef BLK_SEEN
#include <stdatomic.h>
#endif
#include <stdbool.h>

// clang-format off
#define BK_SITUATIONS(EACH) \
    EACH(CURSORS_JOINED) /* two cursors that become one */ \
    EACH(COMPOSE_MOVES) /* a composition that moves the cursors */ \
    EACH(COMPOSE_SURROUNDS) /* a composed letter that goes around a selection */ \
    EACH(COMPOSE_GOES_OVER) /* a composed letter over the one that closes a pair */ \
    EACH(COMPOSE_READ_ONLY) /* a composition in an editor that is read-only by now */ \
    EACH(LINK_WRITTEN) /* a name that changes in all of its places */ \
    EACH(LINK_CHANGED_BY_OTHERS) /* a change in one of those places that was not typed there */ \
    EACH(PAIR_LONG) /* a pair whose open text is longer than a letter */ \
    EACH(AUTHOR_FULL) /* an edit that an author has no room to tell */ \
    EACH(UNDO_FULL) /* more edits than what undo may keep */ \
    EACH(UNDO_FORGETS_REDO) /* an undo without room for its redo */ \
    EACH(FOLDS_DROPPED) /* more folds to follow than what an edit may look at */ \
    EACH(ACCEPT_WITH_OTHERS) /* what another person wrote where a proposal goes in */ \
    EACH(PROPOSALS_MOVED) /* another person moved the word of the proposals */ \
    EACH(PROPOSALS_OF_OTHERS) /* or changed its letters, and it is as long as before */ \
    EACH(OTHER_WITHOUT_LETTERS) /* undo of a proposal that does not bring all of its letters */ \
    EACH(ACCEPT_BACK_WITH_OTHERS) /* a refused one, and the text has another number after it */ \
    EACH(ACCEPT_READ_ONLY) /* a proposal accepted in an editor that is read-only by now */ \
    EACH(ACCEPT_UNDONE) /* what comes after a proposal, back after an undo */ \
    EACH(SCOPES_TOUCH) /* two places to find in that became one */ \
    EACH(REPLACE_UNDONE) /* a replacement of all that goes back in the middle */ \
    EACH(NEXT_EDIT_MOVED) /* an edit before the place that an offer shows */ \
    EACH(PATTERN_FULL) /* a pattern that tried too many ways */ \
    EACH(SNIPPET_LINES) /* a variable with several lines inside of a snippet */ \
    EACH(VIM_LINES_LOST) /* a text that changed twice while a `:g` waited */ \
    EACH(VIM_LINES_FOLLOW) /* a text that changed while a `:g` waited */ \
    EACH(VIM_KEY_HELD) /* a text that changed while an operator waited */ \
    EACH(VIM_ROWS_FILL) /* a line that is too short for the text of a block */ \
    EACH(VIM_PLACES)    /* a key that the editor writes in the places of a snippet */ \
    EACH(VIM_PLACES_STEP) /* another step of undo in them, after an arrow or a click */ \
    EACH(VIM_READ_ONLY) /* a key that would write in an editor that is read-only */ \
    EACH(VIM_INSERT_LOST) /* the last insert is asked for, and it did not fit */ \
    EACH(VIM_ROWS_MOVE) /* an arrow before the first letter of a block takes all its rows */ \
    EACH(VIM_ROWS_CUT)  /* a tab of another line that the text of a block cuts */ \
    EACH(VIM_ROWS_GROW) /* a block insert that another command cuts in the middle */ \
    EACH(VIM_MATCH_COMMENT) /* a `%` that goes over a bracket in a comment */ \
    EACH(VIM_MACRO_IN_INSERT) /* a macro after CTRL-O */ \
    EACH(VIM_NORMAL_IN_INSERT) /* a `:normal` after CTRL-O */ \
    EACH(VIM_PASTE_AGAIN) /* a paste of the terminal that `.` or a macro types again */ \
    EACH(VIM_MARK_ELSEWHERE) /* a mark of another file that is open */ \
    EACH(VIM_LINE_LONG) /* `U` over a line that is too long */ \
    EACH(VIM_SOFT_BACK) /* Backspace with a soft tab */ \
    EACH(VIM_PUT_NOTHING) /* a put of a register that has nothing */ \
    EACH(VIM_SENTENCES) /* a sentence with a count from the middle of blanks */ \
    EACH(VIM_TAG_CUT) /* a tag that starts before what is read of a long text */ \
    EACH(VIM_RANGE_FINDS) /* a range with a pattern */ \
    EACH(VIM_OCTAL) /* a number that starts with a zero */ \
    EACH(VIM_COMMENT_JUMP) /* `]*` in a comment of several lines */ \
    EACH(VIM_REGISTER_WHOLE) /* a register that is put whole while typing */ \
    EACH(VIM_CLICK_WHILE_WAITING) /* a click while an insert waits for a register */
// clang-format on

typedef enum bk_situation {
#define BK_SITUATION(name) BK_SITUATION_##name,
    BK_SITUATIONS(BK_SITUATION)
#undef BK_SITUATION
        BK_SITUATIONS_COUNT,
} bk_situation;

#ifdef BLK_SEEN
extern atomic_bool bk_seen[BK_SITUATIONS_COUNT];
#define BK_SEEN(name)                                                                              \
    atomic_store_explicit(&bk_seen[BK_SITUATION_##name], true, memory_order_relaxed)
#else
#define BK_SEEN(name) ((void)0)
#endif
