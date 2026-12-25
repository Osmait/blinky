#include "features/far_place.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIDTH_MIN 250U
#define WIDTH_FREE_MAX 425U // Where there is no text.
#define WIDTH_OVER_MAX 375U
#define AFTER_LINE 20U
#define AFTER_HINT_LINE 40U
#define OVER_LINES 2U // Under the line of the hint.
#define OVER_PIXELS 10U
#define LINES_MIN 3U
#define BORDERS (2U * BK_FAR_MARGIN)
// How the width is shared: some space at the left, the window, and some space at the right.
#define SPACE_LEFT 10U
#define SPACE_RIGHT 10U
#define SHARE_MIN 50U
#define SHARE_FIRST 150U // Up to here the window goes before the space at the left.

// The room at the right of a line.
static uint32_t room_of(const bk_far_question *question, uint32_t index) {
    BK_ASSERT(index < question->count);
    const bk_far_line *line = &question->lines[index];
    const uint32_t after = line->line == question->line ? AFTER_HINT_LINE : AFTER_LINE;
    const uint64_t used = (uint64_t)line->width + after;
    BK_ASSERT(used >= after);
    return used < question->width ? question->width - (uint32_t)used : 0;
}

static uint32_t height_of(const bk_far_question *question) {
    BK_ASSERT(question->preview_height > 0);
    BK_ASSERT(question->preview_height < UINT32_MAX - 64U);
    return question->preview_height + BK_FAR_EXTRA_HEIGHT + BORDERS + BK_FAR_BAR_HEIGHT;
}

// The lines `first` to before `end` go one after another, with nothing between them.
typedef struct far_group {
    uint32_t first;
    uint32_t end;
} far_group;

static far_group group_from(const bk_far_question *question, uint32_t first) {
    BK_ASSERT(first < question->count);
    uint32_t end = first + 1U;
    for (; end < question->count; end += 1U) {
        const bk_far_line *before = &question->lines[end - 1U];
        const bk_far_line *line = &question->lines[end];
        if (line->line != before->line + 1U) break;
        if (line->top != before->top + before->height) break;
    }
    BK_ASSERT(end <= question->count);
    return (far_group){.first = first, .end = end};
}

// `getMaxTowerHeightInAvailableArea`: how wide a window may be that starts at a line. Zero if it
// goes out of the lines of the group.
static uint32_t width_at(const bk_far_question *question, far_group group, uint32_t index) {
    BK_ASSERT(index >= group.first);
    BK_ASSERT(index < group.end);
    const uint64_t origin = question->lines[group.first].top;
    // From the start of the first line, and with a margin more, so that nothing is below zero.
    const uint64_t start = question->lines[index].top - origin;
    const uint64_t end = start + height_of(question);
    const bk_far_line *last = &question->lines[group.end - 1U];
    if (end > last->top + last->height - origin + BK_FAR_MARGIN) return 0;
    uint32_t width = UINT32_MAX;
    for (uint32_t at = group.first; at < group.end; at += 1) {
        const uint64_t top = question->lines[at].top - origin + BK_FAR_MARGIN;
        const uint64_t bottom = top + question->lines[at].height;
        if (bottom <= start || top >= end || top == bottom) continue;
        const uint32_t room = room_of(question, at);
        if (room < width) width = room;
    }
    BK_ASSERT(width < UINT32_MAX);
    return width;
}

typedef struct far_found {
    uint32_t index;
    uint32_t width; // Zero if there is none.
} far_found;

// The closest line to the one of the hint where it fits, first the ones under it. Going up, Monaco
// stops before the first line of the group.
static far_found group_find(const bk_far_question *question, far_group group) {
    far_found found = {.index = group.first};
    BK_ASSERT(group.first < group.end);
    BK_ASSERT(group.end <= question->count);
    if (group.end - group.first < LINES_MIN) return found;
    uint32_t distance = UINT32_MAX;
    for (uint32_t index = group.first; index < group.end; index += 1) {
        const uint32_t line = question->lines[index].line;
        const bool is_under = line >= question->line;
        if (!is_under && index == group.first) continue;
        const uint32_t away = is_under ? line - question->line : question->line - line;
        if (away > distance || (away == distance && !is_under)) continue;
        const uint32_t width = width_at(question, group, index);
        if (width < WIDTH_MIN) continue;
        found = (far_found){.index = index, .width = width};
        distance = away;
    }
    return found;
}

// `distributeFlexBoxLayout`.
static bool place_share(bk_far_place *place, uint32_t width, uint32_t width_max) {
    BK_ASSERT(width_max >= WIDTH_MIN);
    BK_ASSERT(width_max <= WIDTH_FREE_MAX);
    if (width < SHARE_MIN + SPACE_RIGHT) return false;
    const uint32_t rest = width - SPACE_RIGHT;
    uint32_t before = 0;
    place->width = rest;
    if (rest > SHARE_FIRST) {
        const uint32_t half = (rest - SHARE_FIRST) / 2U;
        before = half < SPACE_LEFT ? half : SPACE_LEFT;
        const uint32_t most = rest - before;
        place->width = most < width_max ? most : width_max;
    }
    place->left += before;
    BK_ASSERT(before + place->width <= rest);
    return true;
}

// Under the line of the hint, over the text that there is.
static uint64_t top_over(const bk_far_question *question) {
    uint32_t index = 0;
    BK_ASSERT(question->count > 0);
    while (index < question->count && question->lines[index].line < question->line + OVER_LINES) {
        index += 1U;
    }
    const bk_far_line *last = &question->lines[question->count - 1U];
    BK_ASSERT(index <= question->count);
    const uint64_t top = index < question->count ? question->lines[index].top
                                                 : last->top + last->height;
    return top + OVER_PIXELS;
}

bool bk_far_place_of(const bk_far_question *question, bk_far_place *place) {
    BK_ASSERT(question->count > 0);
    BK_ASSERT(question->count <= BK_FAR_LINES_MAX);
    BK_ASSERT(question->width <= question->width_all);
    far_found found = {.index = 0};
    for (uint32_t first = 0; first < question->count && found.width == 0;) {
        const far_group group = group_from(question, first);
        found = group_find(question, group);
        first = group.end;
    }
    const bool is_over = found.width == 0;
    const uint32_t over = question->width_all < WIDTH_OVER_MAX ? question->width_all
                                                               : WIDTH_OVER_MAX;
    const uint32_t width = is_over ? over : found.width;
    const uint64_t top = is_over ? top_over(question) : question->lines[found.index].top;
    *place = (bk_far_place){.top = top > BK_FAR_MARGIN ? top - BK_FAR_MARGIN : 0,
        .left = question->width > width ? question->width - width : 0,
        .height = height_of(question),
        .is_over = is_over};
    const uint32_t most = is_over ? WIDTH_OVER_MAX : WIDTH_FREE_MAX;
    // The margin and the space of the window at one side, as Monaco counts them.
    const uint64_t wanted = (uint64_t)question->preview_width + BK_FAR_MARGIN - 1U;
    const uint32_t least = wanted > WIDTH_MIN ? (uint32_t)(wanted < most ? wanted : most)
                                              : WIDTH_MIN;
    return place_share(place, width, least);
}

uint32_t bk_far_reveal(uint32_t scrolled, uint32_t width, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(scrolled <= UINT32_MAX - width);
    if (start >= scrolled && end <= scrolled + width) return scrolled;
    if (end - start > width || start < scrolled) return start;
    BK_ASSERT(end >= width);
    return end - width;
}
