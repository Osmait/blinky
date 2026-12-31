# The fuzzers, for the preset `fuzz`. The ones of a module are in its own file.

# Ten seconds in each change, so that a broken fuzzer is noticed. The night runs them for longer.
set(BLK_FUZZ_SECONDS 10 CACHE STRING "How long each fuzzer runs")
math(EXPR fuzz_timeout "2 * ${BLK_FUZZ_SECONDS} + 120")
# Some of bytes at random too, which go where libFuzzer does not: `tests/fuzz_random.c`.
math(EXPR random_seconds "(${BLK_FUZZ_SECONDS} + 3) / 4")
# An input that does not end is written to `timeout-...` before `ctest` stops the program.
set(fuzz_input_seconds 60)
# One byte chooses one of many actions, so short inputs always give something new, and libFuzzer
# stays with them: in ten seconds it did not get to a second key of Vim. With `-len_control=0` it
# tries long ones from the start, up to BYTES, which is some thousands at most. With IS_TEXT the input is a text and not a list of
# actions, and the usual options reach more. A run starts from the inputs of the last one, which
# stay in the folder of the build. What is too much to find letter by letter, as a pattern inside
# of a template, starts from the inputs of the folder FIRST, which it only reads.
function(blinky_fuzzer name)
  cmake_parse_arguments(PARSE_ARGV 1 fuzzer "IS_TEXT" "BYTES;FIRST" "")
  blinky_program(${name} ${fuzzer_UNPARSED_ARGUMENTS} tests/odd.c tests/test.c
    tests/fuzz_random.c)
  if(NOT fuzzer_BYTES)
    set(fuzzer_BYTES 512)
  endif()
  set(length -len_control=0 -max_len=${fuzzer_BYTES})
  if(fuzzer_IS_TEXT)
    set(length)
  endif()
  set(corpus "${PROJECT_BINARY_DIR}/corpus/${name}")
  file(MAKE_DIRECTORY "${corpus}")
  set(first)
  if(fuzzer_FIRST)
    set(first "${PROJECT_SOURCE_DIR}/${fuzzer_FIRST}")
    file(GLOB inputs "${first}/*")
    if(NOT inputs)
      message(FATAL_ERROR "There are no first inputs for ${name} in ${first}")
    endif()
  endif()
  add_test(NAME ${name} COMMAND ${name} -max_total_time=${BLK_FUZZ_SECONDS}
    -timeout=${fuzz_input_seconds} -rss_limit_mb=1024 -print_final_stats=1 ${length} "${corpus}"
    ${first})
  set_tests_properties(${name} PROPERTIES TIMEOUT ${fuzz_timeout})
  if(NOT fuzzer_IS_TEXT)
    set_tests_properties(${name} PROPERTIES
      ENVIRONMENT "BLINKY_FUZZ_RANDOM=${random_seconds}/${fuzzer_BYTES}")
  endif()
endfunction()
blinky_fuzzer(api_fuzz tests/api/api_fuzz.c tests/text/app.c)
blinky_fuzzer(editor_fuzz tests/api/editor_fuzz.c tests/api/any_command.c tests/api/lexer_app.c
  tests/text/app.c)
target_link_libraries(editor_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(parts_fuzz tests/api/parts_fuzz.c tests/api/parts_model.c tests/text/app.c)
target_link_libraries(parts_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(command_next_fuzz tests/api/command_next_fuzz.c tests/api/command_next_model.c
  tests/text/app.c)
target_link_libraries(command_next_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(editor_edit_fuzz tests/api/editor_edit_fuzz.c tests/api/editor_edit_model.c
  tests/text/app.c)
blinky_fuzzer(limits_fuzz tests/api/limits_fuzz.c tests/api/limits_model.c tests/text/app.c)
blinky_fuzzer(view_fuzz tests/api/view_fuzz.c tests/api/any_command.c tests/text/app.c)
target_link_libraries(view_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(frame_before_fuzz tests/api/frame_before_fuzz.c tests/api/frame_before_model.c
  tests/api/frame_before_calls.c tests/api/any_command.c tests/api/view_world.c tests/text/app.c)
blinky_fuzzer(next_edit_order_fuzz tests/api/next_edit_order_fuzz.c
  tests/api/next_edit_order_model.c tests/api/view_world.c tests/text/app.c)
blinky_fuzzer(folds_api_fuzz tests/api/folds_fuzz.c tests/text/app.c)
blinky_fuzzer(edit_boxes_fuzz tests/features/edit_boxes_fuzz.c tests/features/edit_boxes_model.c
  tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c tests/base/tree_check.c)
blinky_fuzzer(edit_lines_fuzz tests/features/edit_lines_fuzz.c tests/features/edit_lines_model.c
  tests/text/app.c)
blinky_fuzzer(features_fuzz tests/api/features_fuzz.c tests/text/app.c)
target_link_libraries(features_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(lists_fuzz tests/api/lists_fuzz.c tests/text/app.c)
target_link_libraries(folds_api_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(lexer_fuzz IS_TEXT tests/rules/lexer_fuzz.c tests/rules/colours.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_link_libraries(lexer_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(marks_fuzz tests/text/marks_fuzz.c tests/text/marks_model.c tests/text/marker.c
  tests/text/app.c)
blinky_fuzzer(pattern_fuzz IS_TEXT tests/rules/pattern_fuzz.c tests/rules/workshop.c
  tests/rules/pieces.c tests/text/app.c)
blinky_fuzzer(bidi_fuzz tests/base/bidi_fuzz.c tests/base/bidi_model.c)
blinky_fuzzer(stretches_fuzz tests/base/stretches_fuzz.c tests/base/stretches_model.c)
blinky_fuzzer(snippet_fuzz IS_TEXT FIRST tests/edit/snippet_fuzz tests/edit/snippet_fuzz.c
  tests/edit/snippet_room.c tests/edit/snippet_template.c)
blinky_fuzzer(projection_fuzz tests/view/projection_fuzz.c tests/view/projection_model.c
  tests/text/line_edits.c
  tests/view/row_places.c tests/view/line_opening.c tests/view/zone_place.c
  tests/view/model_counts.c tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_fuzzer(cursor_rows_fuzz tests/view/cursor_rows_fuzz.c tests/view/cursor_rows_model.c
  tests/view/model_counts.c tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
blinky_fuzzer(row_order_fuzz tests/view/row_order_fuzz.c tests/view/row_order_model.c
  tests/base/bidi_model.c tests/text/app.c)
blinky_fuzzer(frame_fuzz tests/view/frame_fuzz.c tests/view/frame_model.c
  tests/text/line_edits.c tests/view/zone_place.c
  tests/view/model_counts.c tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_link_libraries(frame_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(folds_fuzz tests/language/folds_fuzz.c tests/language/folds_model.c
  tests/text/line_edits.c
  tests/language/heads.c tests/text/marker.c tests/text/app.c)
target_link_libraries(folds_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(given_fuzz tests/language/given_fuzz.c tests/language/given_model.c
  tests/text/app.c)
blinky_fuzzer(indents_fuzz tests/language/indents_fuzz.c tests/language/indents_model.c
  tests/text/line_edits.c
  tests/base/tree_check.c
  tests/language/heads.c tests/text/app.c)
target_link_libraries(indents_fuzz PRIVATE blinky_grammars)
blinky_fuzzer(proposals_fuzz tests/api/proposals_fuzz.c tests/api/any_command.c
  tests/text/app.c)
blinky_fuzzer(completion_fuzz tests/features/completion_fuzz.c
  tests/features/completion_slow.c tests/features/completion_world.c tests/text/app.c)
blinky_fuzzer(completion_model_fuzz tests/features/completion_model_fuzz.c
  tests/features/completion_model_slow.c)
blinky_fuzzer(diff_fuzz tests/features/diff_fuzz.c tests/features/diff_model.c
  tests/features/walk_model.c tests/features/diff_check.c tests/text/app.c)
blinky_fuzzer(find_fuzz tests/features/find_fuzz.c tests/features/find_model.c
  tests/rules/workshop.c tests/rules/pieces.c tests/text/app.c)
blinky_fuzzer(matches_fuzz tests/features/matches_fuzz.c tests/features/matches_model.c
  tests/text/app.c)
blinky_fuzzer(letters_fuzz tests/features/letters_fuzz.c tests/features/letters_model.c)
blinky_fuzzer(spans_fuzz tests/view/spans_fuzz.c tests/view/spans_model.c tests/view/spans_check.c
  tests/base/tree_check.c)
blinky_fuzzer(tree_fuzz tests/base/tree_fuzz.c tests/base/tree_model.c tests/base/tree_check.c)
blinky_fuzzer(document_fuzz tests/text/document_fuzz.c tests/text/document_model.c
  tests/text/document_check.c tests/text/end_of_line.c tests/base/tree_check.c)
blinky_fuzzer(brackets_fuzz tests/language/brackets_fuzz.c tests/language/bracket_model.c
  tests/text/line_edits.c
  tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
target_link_libraries(brackets_fuzz PRIVATE blinky_grammars)
