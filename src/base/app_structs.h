// How large each struct with `size` of `blinky.h` was in its first version, in one place. That is
// the first release after 0.8.0 for all that there were then.
//
// A field is added at the end of its struct in the header, and nothing changes here. A new struct
// gets a row, with its last field and its size in 64 bits. `layout_test.c` looks for the ones that
// are missing, and for holes: an app that is older has anything in a hole at the end, and a new
// field there would read it. In wasm32, `blk_editor_settings`, `blk_find`, `blk_given_answer`,
// `blk_diff_options` and `blk_actions_filter` have 4 bytes of hole at the end, so what is added to
// them starts with a field of 8 bytes.
//
// Three options have their settings inside, which grow on their own: they end where the settings
// of the first version did. Nothing can come after those settings.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "base/app_struct.h"
#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// STRUCT(name, last field, bytes in 64 bits) for each of them.
#define BK_APP_STRUCTS(STRUCT)                                                                     \
    STRUCT(document_options, reserved, 72)                                                         \
    STRUCT(document_info, reserved_bytes, 32)                                                      \
    STRUCT(command, tag, 24)                                                                       \
    STRUCT(answer, is_almost_full, 24)                                                             \
    STRUCT(save, byte, 24)                                                                         \
    STRUCT(search_options, end, 56)                                                                \
    STRUCT(grammar, text_bytes, 32)                                                                \
    STRUCT(line_colours, is_cut, 48)                                                               \
    STRUCT(editor_settings, compare_context, 96)                                                   \
    STRUCT(editor_options, settings.compare_context, 192)                                          \
    STRUCT(find, is_matching_case, 40)                                                             \
    STRUCT(editor_answer, reserved, 48)                                                            \
    STRUCT(editor_command, texts, 88)                                                              \
    STRUCT(snippet, timezone, 168)                                                                 \
    STRUCT(snippet_state, choice_end, 40)                                                          \
    STRUCT(document_colours_options, document, 56)                                                 \
    STRUCT(document_colours_info, is_full, 16)                                                     \
    STRUCT(document_brackets_options, reserved, 64)                                                \
    STRUCT(document_brackets_info, reserved, 24)                                                   \
    STRUCT(code_tokens, inserted_count, 48)                                                        \
    STRUCT(code_need, letter, 16)                                                                  \
    STRUCT(given_answer, tokens, 40)                                                               \
    STRUCT(server_tokens, context, 40)                                                             \
    STRUCT(server_change, reserved, 32)                                                            \
    STRUCT(decoration_options, decoration, 40)                                                     \
    STRUCT(view_settings, break_after, 136)                                                        \
    STRUCT(view_options, settings.break_after, 232)                                                \
    STRUCT(bracket_looks, is_by_kind, 44)                                                          \
    STRUCT(view_info, reserved, 56)                                                                \
    STRUCT(guides, is_guess, 40)                                                                   \
    STRUCT(hint, text, 56)                                                                         \
    STRUCT(zone, look, 32)                                                                         \
    STRUCT(view_hit, zone, 48)                                                                     \
    STRUCT(view_box, row, 24)                                                                      \
    STRUCT(reader_page, reserved, 64)                                                              \
    STRUCT(frame, cursors, 120)                                                                    \
    STRUCT(finding_options, looks, 120)                                                            \
    STRUCT(finding_asked, replacement, 40)                                                         \
    STRUCT(finding_state, reserved, 48)                                                            \
    STRUCT(document_indents_options, reserved, 64)                                                 \
    STRUCT(folds_options, editor, 56)                                                              \
    STRUCT(folds_command, lines, 24)                                                               \
    STRUCT(folds_press, is_recursive, 20)                                                          \
    STRUCT(folds_info, version, 40)                                                                \
    STRUCT(picks_options, reserved, 48)                                                            \
    STRUCT(completion_settings, reserved, 40)                                                      \
    STRUCT(completion_options, settings.reserved, 112)                                             \
    STRUCT(completion_state, sources, 72)                                                          \
    STRUCT(completion_answer, reserved, 40)                                                        \
    STRUCT(completion_accept, values, 32)                                                          \
    STRUCT(completion_accepted, is_almost_full, 32)                                                \
    STRUCT(hint_place, end, 24)                                                                    \
    STRUCT(formatting_options, editor, 40)                                                         \
    STRUCT(formatting_state, end, 32)                                                              \
    STRUCT(signatures_options, editor, 40)                                                         \
    STRUCT(signatures_state, unit, 48)                                                             \
    STRUCT(suggestions_options, reserved, 64)                                                      \
    STRUCT(suggestions_state, parts, 32)                                                           \
    STRUCT(next_edit_options, reserved_more, 56)                                                   \
    STRUCT(next_edit_state, is_typed, 24)                                                          \
    STRUCT(rename_guess, reserved, 72)                                                             \
    STRUCT(echoes_options, looks, 88)                                                              \
    STRUCT(diff_options, allocator, 40)                                                            \
    STRUCT(diff_question, steps_max, 32)                                                           \
    STRUCT(diff_info, lacks_moves, 24)                                                             \
    STRUCT(smaller_options, reserved, 48)                                                          \
    STRUCT(smaller_question, steps_max, 32)                                                        \
    STRUCT(smaller_answer, reserved, 24)                                                           \
    STRUCT(actions_filter, reserved, 40)                                                           \
    STRUCT(headings_options, pattern, 48)                                                          \
    STRUCT(lookalike_options, allowed, 24)                                                         \
    STRUCT(scan, inside, 40)                                                                       \
    STRUCT(sticky_options, view, 40)

// NOLINTNEXTLINE(bugprone-sizeof-expression): the last field of some is a pointer.
BK_APP_STRUCTS(BK_APP_STRUCT)
