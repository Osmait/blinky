// What a transform of a snippet writes: `${1/(.*)/${1:/upcase}/}`, as `Transform` and
// `FormatString` of Monaco.
#pragma once

#include "edit/snippet.h"
#include "rules/names.h"

#include <stdint.h>

/// The flags of the engine for the ones of a transform.
uint32_t bk_snippet_regex_flags(uint8_t flags);

/// `Transform.resolve`: the text of a placeholder or a variable, transformed.
///
/// Two things of JavaScript are not here, because nobody writes them on purpose. With a group that
/// has a name, the group after the last one is a number for Monaco, where the match was. And with
/// `y` and no `g`, Monaco goes on from the last match when a place is left again.
bk_slice bk_snippet_transform(bk_snippet_room *room, uint32_t transform, bk_slice value);

/// `FormatString.resolve` for a name such as `upcase`. Another name gives the same text.
bk_slice bk_snippet_shorthand(bk_snippet_room *room, bk_name name, bk_slice value);
