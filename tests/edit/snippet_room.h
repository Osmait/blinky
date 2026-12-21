// A room for snippets of any size, for the tests.
#pragma once

#include "edit/snippet.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// The only one, empty, with the limits that somebody asks and everything undefined inside.
bk_snippet_room *snippet_room_open(bk_snippet_limits limits);

/// A text of C.
bk_name snippet_name(const char *text);

/// Whether what a marker writes is a text.
bool snippet_is(const bk_snippet_room *room, uint32_t marker, const char *text);

/// Whether the template of a tree is a text.
bool snippet_template_is(const bk_snippet_room *room, uint32_t root, const char *text);

/// The marker of a kind that comes in some place, from zero.
uint32_t snippet_marker(
    const bk_snippet_room *room, uint32_t root, bk_marker_kind kind, uint32_t place);

/// Every marker knows its parent and its place, and the counts are right.
void snippet_check(const bk_snippet_room *room, uint32_t root);
