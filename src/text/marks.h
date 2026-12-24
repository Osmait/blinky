// Ranges that follow the text: errors, results of a search, folds, hints, links. The decorations of
// Monaco are these with a look. They are in a tree by where they start, so an edit does not go over
// the ones that it does not touch. `docs/budgets/marks.md` says how.
//
// An object of these follows one document (`bk_marks_attach`) from any thread that writes in it.
#pragma once

// The app has some of these types too.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "text/change.h"
#include "text/followers.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

#define BK_MARKS_MAX (1U << 24U)

// What a mark does when something is written just at its ends. Without these, both ends stay before
// it: the mark grows at its start.
#define BK_MARK_START_AFTER 1U // Its start goes after the new text.
#define BK_MARK_END_AFTER 2U   // Its end goes after it, so the mark grows.
// When all of it is replaced, it stays empty at the start of the new text.
#define BK_MARK_COLLAPSES 4U
#define BK_MARK_FLAGS 7U // The ones that an app may give.
// One of the few that `bk_marks_search_wide` looks for, without going over the others.
#define BK_MARK_IS_WIDE 8U

/// Two numbers that whoever adds it keeps. Using one that was removed stops the program.
typedef blk_mark bk_mark;

typedef struct bk_mark_range {
    uint32_t start; // Bytes of the text.
    uint32_t end;
} bk_mark_range;

/// Of a free node, only the age can be read. AddressSanitizer reports the rest.
typedef struct bk_mark_node {
    uint32_t age; // Odd if it is in use.
    // Without the shifts of the nodes above, which wait there. While an edit goes on, the ends that
    // it touches are units of UTF-16 from where it starts.
    uint32_t start;
    uint32_t end;
    uint32_t end_max; // Of this one and all below.
    uint32_t shift;   // What the ones below still have to move. It may wrap, to go back.
    uint32_t left;
    uint32_t right;
    uint32_t parent; // In the list of the free ones, or of the ones that an edit touches, the next.
    uint32_t value;
    uint32_t flags;
} bk_mark_node;

typedef struct bk_marks {
    bk_mark_node *nodes;
    uint32_t count_max;
    uint32_t count_top; // From this one on, nobody has used them.
    uint32_t count;
    uint32_t free_first;
    uint32_t root;
    uint32_t touched; // During an edit, the first one that it touches.
} bk_marks;

typedef struct bk_mark_options {
    bk_mark_range range; // Places of the text: nobody checks it here.
    uint32_t flags;      // BK_MARK_...
    uint32_t value;      // Whatever its owner wants.
} bk_mark_options;

typedef struct bk_mark_found {
    bk_mark mark;
    bk_mark_range range;
    uint32_t value;
} bk_mark_found;

/// Where a search is. The marks do not change until it ends.
typedef struct bk_marks_walk {
    bk_mark_range range;
    uint32_t node;
    uint32_t shift;     // Of all the nodes above.
    bool is_going_down; // Nobody has looked at what is to the left of the node.
    bool is_wide;       // Only the ones with `BK_MARK_IS_WIDE`.
} bk_marks_walk;

bk_marks bk_marks_create(bk_arena *arena, uint32_t count_max);

/// From now on they follow the edits of a document, which has to live as long as they do or until
/// `bk_marks_detach`. `BK_LIMIT_REACHED` if too many objects follow it.
bk_result bk_marks_attach(bk_marks *marks, bk_document *document);
void bk_marks_detach(bk_marks *marks, bk_document *document);
/// The same for marks that are a part of something that follows the document, which tells them each
/// change. They have none yet.
bk_follower bk_marks_follower(bk_marks *marks);

/// `BK_LIMIT_REACHED` if there are already `count_max`.
bk_result bk_marks_add(bk_marks *marks, const bk_mark_options *options, bk_mark *added);
void bk_marks_remove(bk_marks *marks, bk_mark mark);
/// Another range, and all the rest. It is still the same mark.
void bk_marks_change(bk_marks *marks, bk_mark mark, const bk_mark_options *options);
void bk_marks_clear(bk_marks *marks);

/// The one that has an index now, which is in use.
bk_mark bk_marks_at(const bk_marks *marks, uint32_t index);

/// Whether it was added and not removed.
bool bk_marks_is_used(const bk_marks *marks, bk_mark mark);

bk_mark_range bk_marks_range(const bk_marks *marks, bk_mark mark);
uint32_t bk_marks_value(const bk_marks *marks, bk_mark mark);
/// The ones that it was added with: `BK_MARK_FLAGS`.
uint32_t bk_marks_flags(const bk_marks *marks, bk_mark mark);

/// Goes over the ones that touch a range, also with an end, by where they start.
bk_marks_walk bk_marks_search(const bk_marks *marks, bk_mark_range range);
/// Only the ones with `BK_MARK_IS_WIDE`, in the time that they take alone.
bk_marks_walk bk_marks_search_wide(const bk_marks *marks, bk_mark_range range);
bool bk_marks_next(const bk_marks *marks, bk_marks_walk *walk, bk_mark_found *found);
