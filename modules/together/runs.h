// All the letters that somebody wrote, in the order of the text, also the ones that are hidden now.
// The ones in a row of one person, with numbers and keys in a row, are one run. `docs/budgets/
// together.md` says where a letter goes.
//
// Each run is in two balanced trees (AVL), by the text and by its name: who wrote it and its count.
// A run never goes away. An index is valid as long as the runs, also when they are copied to a
// larger block.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_RUN_NONE UINT32_MAX
/// Nobody is this person. As who wrote the letter before, it is the start of the text.
#define BK_PERSON_NONE UINT16_MAX

/// The two trees.
#define BK_RUNS_TEXT 0U
#define BK_RUNS_NAMES 1U

#define BK_RUN_OFF 1U            // Who wrote it undid it.
#define BK_RUN_KEPT 2U           // Its letters are in the ones that are kept.
#define BK_RUN_NEW 4U            // The ones that are not in the document are on their way to it.
#define BK_RUN_CHANGED 8U        // The document does not show what it should.
#define BK_RUN_CHANGED_BELOW 16U // Or it is so in one below, in the tree of the text.

typedef struct bk_run_links {
    uint32_t left;
    uint32_t right;
    uint32_t above;
} bk_run_links;

typedef struct bk_run {
    bk_run_links links[2];
    uint32_t shown_below; // Bytes in the document, of this one and of all below.
    uint32_t key_least;   // Of this one and of all below, with its person.
    uint32_t key;         // Of its first byte. The next ones have the next keys.
    uint32_t count;       // Of its first byte, in what its person did. The same.
    uint32_t size;        // In bytes.
    uint32_t shown;       // How many of them, from the first one, are in the document.
    uint32_t text;        // Where its first byte is, with BK_RUN_KEPT or BK_RUN_NEW.
    uint32_t hiders;      // How many deletions that are on hide it.
    uint16_t person_least;
    uint16_t person;
    uint8_t depth[2]; // How many levels there are from here down.
    uint8_t flags;    // BK_RUN_...
    uint8_t reserved;
} bk_run;

/// The place of a letter in the order of all of them.
typedef struct bk_rank {
    uint32_t key;
    uint16_t person;
} bk_rank;

typedef struct bk_runs {
    bk_run *all;
    const uint64_t *numbers; // Of each person, for two letters with the same key. Borrowed.
    uint32_t count;
    uint32_t count_max;
    uint32_t roots[2];
} bk_runs;

bk_runs bk_runs_create(bk_arena *arena, uint32_t count_max, const uint64_t *numbers);

/// The run that has a byte of a person, or BK_RUN_NONE.
uint32_t bk_runs_find(const bk_runs *runs, uint16_t person, uint32_t count);
/// The same, or the first one of that person after it.
uint32_t bk_runs_find_from(const bk_runs *runs, uint16_t person, uint32_t count);

/// The run that shows a byte of the document, and which of its bytes it is.
uint32_t bk_runs_holding(const bk_runs *runs, uint32_t byte, uint32_t *inside);
/// Where a run starts in the document, or where it would.
uint32_t bk_runs_place(const bk_runs *runs, uint32_t run);
/// How many bytes the document has.
uint32_t bk_runs_shown(const bk_runs *runs);

/// The next one in one of the trees, or BK_RUN_NONE. After BK_RUN_NONE, the first one.
uint32_t bk_runs_next(const bk_runs *runs, uint32_t tree, uint32_t run);
/// The one before, or BK_RUN_NONE. Before BK_RUN_NONE, the last one.
uint32_t bk_runs_before(const bk_runs *runs, uint32_t tree, uint32_t run);
/// The next one that has changed, in the order of the text.
uint32_t bk_runs_changed_next(const bk_runs *runs, uint32_t run);

/// Whether the letter `a` goes after `b` when both were written after the same one.
bool bk_rank_is_less(const bk_runs *runs, bk_rank a, bk_rank b);
/// The first run after one, or of all, that does not go before `rank`: a letter with that rank that
/// was written just after that run goes before the one that this answers. BK_RUN_NONE is the end.
uint32_t bk_runs_not_before(const bk_runs *runs, uint32_t run, bk_rank rank);

/// There is a place for each one that comes in.
uint32_t bk_runs_free(const bk_runs *runs);
/// Cuts a run in two, and answers the second one, which starts at its byte `at`.
uint32_t bk_runs_split(bk_runs *runs, uint32_t run, uint32_t at);
/// Puts a new one after another, or first with BK_RUN_NONE. Its links are not read.
uint32_t bk_runs_add(bk_runs *runs, uint32_t before, const bk_run *added);
/// After changing `size`, `shown` or `flags` of one.
void bk_runs_refresh(bk_runs *runs, uint32_t run);

/// Whether somebody should see it.
bool bk_run_is_seen(const bk_run *run);
