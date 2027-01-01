cmake_minimum_required(VERSION 3.25)
include(cmake/version.cmake)
blinky_version_read("${CMAKE_CURRENT_SOURCE_DIR}/include/blinky.h" blinky_version)
project(blinky VERSION ${blinky_version} LANGUAGES C)

# An app that has this as a folder of its own keeps its own.
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

option(BLK_WARNINGS_AS_ERRORS "Stop at any warning. Only for the compilers of our CI" OFF)
option(BLK_DEVELOPER "Build the tests and the tools" ${PROJECT_IS_TOP_LEVEL})
option(BLK_LINT "Run clang-tidy on every file, and check the format and the rules" OFF)
set(BLK_SANITIZERS "" CACHE STRING "For example, address,undefined")
option(BLK_TREE_SITTER "Build the module of tree-sitter and its grammars" OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/warnings.cmake)
if(BLK_TREE_SITTER)
  include(cmake/treesitter_sources.cmake)
endif()
if(BLK_SANITIZERS)
  add_compile_options(-fsanitize=${BLK_SANITIZERS} -fno-sanitize-recover=all
    -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${BLK_SANITIZERS})
  if(BLK_SANITIZERS MATCHES "address" AND NOT BLK_SANITIZERS MATCHES "fuzzer")
    # The marks of `src/base/seen.h`, which are nothing in any other build.
    add_compile_definitions(BLK_SEEN)
  endif()
endif()

# Each file is written here by hand, so that a forgotten one is noticed.
set(blinky_sources
  src/api/code_tokens.c
  src/api/command_next.c
  src/api/colours.c
  src/api/convert.c
  src/api/decorations.c
  src/api/given.c
  src/api/pieces.c
  src/api/server_tokens.c
  src/api/signatures.c
  src/api/actions.c
  src/api/formatting.c
  src/api/next_edit.c
  src/api/next_edit_go.c
  src/api/next_edit_show.c
  src/api/hinting.c
  src/api/outline.c
  src/api/pairs.c
  src/api/pattern.c
  src/api/smaller.c
  src/api/suggestions.c
  src/api/document.c
  src/api/brackets.c
  src/api/completion.c
  src/api/document_colours.c
  src/api/growth.c
  src/api/editor.c
  src/api/finding.c
  src/api/layout.c
  src/api/text.c
  src/api/picks.c
  src/api/version.c
  src/api/view.c
  src/api/view_brackets.c
  src/api/view_frame.c
  src/api/view_guides.c
  src/api/view_order.c
  src/api/folds.c
  src/api/indents.c
  src/api/view_items.c
  src/api/diff.c
  src/api/echoes.c
  src/api/headings.c
  src/api/growing.c
  src/api/scan.c
  src/api/sticky.c
  src/base/app_memory.c
  src/base/app_struct.c
  src/base/users.c
  src/base/arena.c
  src/base/assert.c
  src/base/bytes.c
  src/base/bidi.c
  src/base/direction.c
  src/base/fold.c
  src/base/letter_case.c
  src/base/grapheme.c
  src/base/divide.c
  src/base/pieces.c
  src/base/seen.c
  src/base/sort.c
  src/base/stretches.c
  src/base/tree.c
  src/base/tree_nodes.c
  src/base/utf8.c
  src/edit/brackets.c
  src/edit/brackets_kept.c
  src/edit/closing.c
  src/edit/colours.c
  src/edit/columns.c
  src/edit/compose.c
  src/edit/counted.c
  src/edit/cursor.c
  src/edit/cursor_lines.c
  src/edit/cursors.c
  src/edit/editor.c
  src/edit/edits.c
  src/edit/spots.c
  src/edit/tokens.c
  src/edit/executor.c
  src/edit/indentation.c
  src/edit/occurrences.c
  src/edit/indent.c
  src/edit/moves.c
  src/edit/pair_at.c
  src/edit/paste.c
  src/edit/path_name.c
  src/edit/reveals.c
  src/edit/shift.c
  src/edit/typing.c
  src/edit/undo.c
  src/edit/case_text.c
  src/edit/cases.c
  src/edit/snippet.c
  src/edit/snippet_change.c
  src/edit/snippet_insert.c
  src/edit/snippet_parse.c
  src/edit/snippet_session.c
  src/edit/snippet_variables.c
  src/edit/snippets.c
  src/edit/comments.c
  src/edit/cursor_undo.c
  src/edit/trim.c
  src/edit/drop.c
  src/edit/links.c
  src/edit/mark.c
  src/edit/next_value.c
  src/edit/value.c
  src/edit/lines.c
  src/edit/word_at.c
  src/edit/hint_place.c
  src/edit/words.c
  src/language/bracket_tree.c
  src/language/bracket_rest.c
  src/language/bracket_state.c
  src/language/bracket_walk.c
  src/language/bracket_lead.c
  src/language/bracket_pairs.c
  src/language/bracket_typing.c
  src/language/bracket_find.c
  src/language/bracket_guides.c
  src/language/bracket_match.c
  src/language/block_at.c
  src/features/completion.c
  src/features/completion_accept.c
  src/features/completion_list.c
  src/features/completion_model.c
  src/features/completion_near.c
  src/features/completion_order.c
  src/features/completion_picks.c
  src/features/completion_place.c
  src/features/completion_session.c
  src/features/completion_text.c
  src/features/completion_typed.c
  src/features/diff.c
  src/features/echoes.c
  src/features/far_boxes.c
  src/features/far_place.c
  src/features/find.c
  src/features/finding.c
  src/features/finding_seed.c
  src/features/ghost_text.c
  src/features/headings.c
  src/features/outline.c
  src/features/actions.c
  src/features/formatting.c
  src/features/hint_labels.c
  src/features/edit_boxes.c
  src/features/edit_colours.c
  src/features/edit_life.c
  src/features/edit_lines.c
  src/features/edit_look.c
  src/features/edit_measure.c
  src/features/edit_piece.c
  src/features/next_edit.c
  src/features/rename_guess.c
  src/features/trigger_letters.c
  src/features/problems.c
  src/features/references.c
  src/features/letter_diff.c
  src/features/matches.c
  src/features/query.c
  src/features/replace.c
  src/features/signatures.c
  src/features/smaller_edits.c
  src/features/suggestion_accept.c
  src/features/suggestions.c
  src/features/diff_align.c
  src/features/diff_join.c
  src/features/diff_lines.c
  src/features/diff_moves.c
  src/features/diff_refine.c
  src/features/diff_shift.c
  src/features/diff_side.c
  src/features/diff_slice.c
  src/features/diff_table.c
  src/features/diff_walk.c
  src/features/diff_words.c
  src/language/fold_commands.c
  src/language/fold_given.c
  src/language/fold_ranges.c
  src/language/fold_scan.c
  src/language/folds.c
  src/language/guides.c
  src/language/given_tokens.c
  src/language/grow.c
  src/language/grow_ranges.c
  src/language/addresses.c
  src/language/lookalikes.c
  src/language/server_tokens.c
  src/language/tint_forms.c
  src/language/tints.c
  src/language/tint_write.c
  src/language/indents.c
  src/view/folding.c
  src/features/fuzzy.c
  src/features/fuzzy_text.c
  src/view/escapes.c
  src/view/heights.c
  src/view/hints.c
  src/view/cursor_rows.c
  src/view/lanes.c
  src/view/bracket_looks.c
  src/view/layers.c
  src/view/line_rows.c
  src/view/line_walk.c
  src/view/long_lines.c
  src/view/projection.c
  src/view/scroll.c
  src/view/decorations.c
  src/view/row_order.c
  src/view/row_pieces.c
  src/view/row_guides.c
  src/view/row_marks.c
  src/view/row_text.c
  src/view/ruler.c
  src/view/frame.c
  src/view/reader_page.c
  src/view/near.c
  src/view/showing.c
  src/view/spans.c
  src/view/sticky.c
  src/view/vertical.c
  src/view/widths.c
  src/view/wrap_column.c
  src/view/wrapping.c
  src/rules/bracket_kinds.c
  src/rules/grammar.c
  src/rules/grammar_data.c
  src/rules/language.c
  src/rules/lexer.c
  src/rules/lexer_cut.c
  src/rules/lexer_line.c
  src/rules/lexer_text.c
  src/rules/names.c
  src/rules/pattern_build.c
  src/rules/pattern_hint.c
  src/rules/pattern_match.c
  src/rules/pattern_parse.c
  src/rules/pattern_set.c
  src/text/anchors.c
  src/text/append.c
  src/text/author.c
  src/text/blocks.c
  src/text/breaks.c
  src/text/guess.c
  src/text/document.c
  src/text/edit.c
  src/text/followers.c
  src/text/graphemes.c
  src/text/growers.c
  src/text/history.c
  src/text/letters.c
  src/text/marks.c
  src/text/positions.c
  src/text/reader.c
  src/text/recovery.c
  src/text/room.c
  src/text/saving.c
  src/text/search.c
  src/text/search_repeat.c
  src/text/snapshot.c
  src/text/source.c)

add_library(blinky STATIC ${blinky_sources})
add_library(blinky::blinky ALIAS blinky)
target_include_directories(blinky PRIVATE src PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
target_link_libraries(blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)
target_compile_options(blinky PRIVATE
  -fno-common
  # Or else clang asks for `bcmp` where only equal or not is asked, and not every platform has it.
  -fno-builtin-bcmp
  # Assertions show the path from the root, and not the folders of whoever compiled it.
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")

# The difference of two texts adds numbers with a point, and so do the colours that are written in a
# text. The last bit decides: each operation has to round once and to 64 bits, which the old unit of
# x86 of 32 bits does not do.
set(exact_numbers -ffp-contract=off)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i.86)$" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  list(APPEND exact_numbers -msse2 -mfpmath=sse)
endif()
set(exact_files src/features/diff_table.c src/features/diff_join.c
  src/language/tints.c src/language/tint_forms.c src/language/tint_write.c)
set_source_files_properties(${exact_files}
  PROPERTIES COMPILE_OPTIONS "${exact_numbers}")

# The grammars of Monaco, written by `oracle/grammars-write.mjs`. They are apart, because an app may
# want none, or only some.
file(GLOB grammars CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/grammars/*.c")
add_library(blinky_grammars STATIC ${grammars})
add_library(blinky::blinky_grammars ALIAS blinky_grammars)
target_include_directories(blinky_grammars PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/grammars>)
target_link_libraries(blinky_grammars PUBLIC blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)

# The texts of a grammar are one string, longer than what the standard promises. Every compiler that
# this project supports takes it.
target_compile_options(blinky_grammars PRIVATE -Wno-overlength-strings)

include(cmake/large_library.cmake)
include(cmake/lsp_library.cmake)
include(cmake/together_library.cmake)
include(cmake/vim_library.cmake)
include(cmake/shared_library.cmake)

# An app finds it with `find_package(blinky CONFIG)` and links `blinky::blinky`.
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)
  set(package "${CMAKE_INSTALL_LIBDIR}/cmake/blinky")
  # Before 1.0, each 0.x may break the one before.
  write_basic_package_version_file("${PROJECT_BINARY_DIR}/blinky-config-version.cmake"
    COMPATIBILITY SameMinorVersion)
  # The headers go to the same folder as below, which may be another one than `include`.
  install(TARGETS blinky blinky_grammars blinky_large blinky_lsp blinky_together blinky_vim
    EXPORT blinky-config
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  install(FILES include/blinky.h include/blinky_large.h include/blinky_lsp.h
    include/blinky_together.h include/blinky_vim.h
    grammars/blinky_grammars.h TYPE INCLUDE)
  install(FILES LICENSE THIRD_PARTY_NOTICES.md TYPE DOC)
  install(EXPORT blinky-config NAMESPACE blinky:: DESTINATION "${package}")
  install(FILES "${PROJECT_BINARY_DIR}/blinky-config-version.cmake" DESTINATION "${package}")
endif()

if(BLK_DEVELOPER)
  enable_testing()
  include(cmake/developer.cmake)
  include(cmake/large.cmake)
  include(cmake/lsp.cmake)
  include(cmake/guide.cmake)
  include(cmake/swift.cmake)
  include(cmake/go.cmake)
  include(cmake/together.cmake)
  include(cmake/vim.cmake)
  include(cmake/simulator.cmake)
  include(cmake/rust.cmake)
  include(cmake/bridge.cmake)
  include(cmake/bindings.cmake)
  include(cmake/python.cmake)
  include(cmake/kotlin.cmake)
  # One build is enough, and this is the one that sees who touches what it may not.
  if(BLK_SANITIZERS MATCHES "address" AND NOT BLK_SANITIZERS MATCHES "fuzzer")
    include(cmake/grown.cmake)
  endif()
  if(NOT BLK_SANITIZERS AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND
      CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin)$")
    include(cmake/growth.cmake)
  endif()
endif()

if(BLK_DEVELOPER OR CMAKE_SYSTEM_PROCESSOR STREQUAL "wasm32")
  include(cmake/web.cmake)
endif()

if(BLK_TREE_SITTER)
  include(cmake/treesitter.cmake)
endif()
