// Two small texts with all that the parts of the difference need, to try each part alone.
#pragma once

#include "base/arena.h"
#include "features/diff_align.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

#define WORLD_ITEMS_MAX 4096U

typedef struct diff_world {
    void *memory;
    bk_arena arena;
    app_memory *app;
    bk_document *documents[BK_DIFF_SIDES];
    bk_diff_lines lines;
    bk_diff_slice slices[BK_DIFF_SIDES];
    bk_diff_align align;
    bk_diff_steps steps;
    // Two lists, one for what a part reads and one for what it writes.
    bk_diff_list list;
    bk_diff_list made;
} diff_world;

/// Reads both texts, and opens a slice with all the letters of each one. The slices keep where the
/// texts of this object are, so it is not copied after this.
void world_open(diff_world *self, const char *original, const char *modified);
void world_close(diff_world *world);

/// Slices of other lines.
void world_slices(
    diff_world *world, bk_diff_slice_kind kind, const bk_diff_pair *lines, bool is_trimmed);

/// The letters of the slices.
void world_sides(const diff_world *world, bk_diff_side *sides);

/// Fills a list with changes that are written as `0-1:0-2 5-5:6-8`: the range of each side.
void list_read(bk_diff_list *list, const char *written);

/// Ends the test if a list is not the one that is written.
#define LIST_CHECK(list, written) list_check((list), (written), __FILE__, (uint32_t)__LINE__)
void list_check(const bk_diff_list *list, const char *written, const char *file, uint32_t line);
