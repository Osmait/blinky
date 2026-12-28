# Tests, tools and checks. Nobody who only uses the library reads this file.

# Every program of ours is stopped before it takes the memory of the machine. Plain builds limit
# themselves in `tests/test.c`.
set(sanitizer_environment
  "ASAN_OPTIONS=hard_rss_limit_mb=1024:detect_stack_use_after_return=1:strict_string_checks=1"
  "MSAN_OPTIONS=hard_rss_limit_mb=1024"
  "TSAN_OPTIONS=memory_limit_mb=1024:halt_on_error=1"
  "UBSAN_OPTIONS=print_stacktrace=1")

set(unicode_folder "${PROJECT_SOURCE_DIR}/data/unicode")
set(parity_folder "${PROJECT_SOURCE_DIR}/parity")

add_custom_target(libraries DEPENDS blinky blinky_grammars blinky_large blinky_lsp blinky_together
  blinky_vim)

# ---------------------------------------------------------------------------------------- Programs

function(blinky_program name)
  add_executable(${name} ${ARGN})
  target_include_directories(${name} PRIVATE src tests)
  # Without the second one, macOS hides MAP_ANONYMOUS and others.
  target_compile_definitions(${name} PRIVATE _POSIX_C_SOURCE=200809L
    $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>
    "TEST_UNICODE_FOLDER=\"${unicode_folder}\"" "TEST_PARITY_FOLDER=\"${parity_folder}\""
    "TEST_SOURCE_FOLDER=\"${PROJECT_SOURCE_DIR}\"")
  if(BLK_SANITIZERS)
    target_compile_definitions(${name} PRIVATE TEST_SANITIZED)
  endif()
  target_link_libraries(${name} PRIVATE blinky blinky_warnings)
  if(ARGN MATCHES "^tests/([a-z]+)/")
    set_property(GLOBAL APPEND PROPERTY BLINKY_AREAS ${CMAKE_MATCH_1})
    set_property(GLOBAL APPEND PROPERTY BLINKY_AREA_${CMAKE_MATCH_1} ${name})
  endif()
  if(ARGN MATCHES "_model\\.c")
    set_property(GLOBAL APPEND PROPERTY BLINKY_GENERATORS ${name})
  endif()
endfunction()

# The programs of each folder of `tests/`, for `cmake/quick.cmake`: it only builds with sanitizers
# the ones of what changed.
function(blinky_areas_write)
  get_property(areas GLOBAL PROPERTY BLINKY_AREAS)
  list(REMOVE_DUPLICATES areas)
  set(text "")
  foreach(area IN LISTS areas)
    get_property(programs GLOBAL PROPERTY BLINKY_AREA_${area})
    list(FILTER programs INCLUDE REGEX "_test$")
    string(APPEND text "set(area_${area} ${programs})\n")
  endforeach()
  file(WRITE "${PROJECT_BINARY_DIR}/areas.cmake" "${text}")
endfunction()
cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL blinky_areas_write)

function(blinky_test name)
  blinky_program(${name} ${ARGN} tests/odd.c tests/test.c)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "${sanitizer_environment}")
endfunction()

# The cases of a slow test go in parts that run at the same time. The first one keeps the name.
function(blinky_test_split name parts)
  set_tests_properties(${name} PROPERTIES
    ENVIRONMENT "BLINKY_TEST_CASES=0/${parts};${sanitizer_environment}")
  math(EXPR last "${parts} - 1")
  foreach(part RANGE 1 ${last})
    add_test(NAME ${name}_${part} COMMAND ${name})
    set_tests_properties(${name}_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "BLINKY_TEST_CASES=${part}/${parts};${sanitizer_environment}")
  endforeach()
endfunction()

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # There is no system to run a test on. What is checked is the library itself.
elseif(BLK_SANITIZERS MATCHES "fuzzer")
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
else()
  blinky_test(api_brackets_test tests/api/brackets_test.c tests/api/brackets_world.c
    tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_brackets_test PRIVATE blinky_grammars)
  blinky_test(api_growth_test tests/api/growth_test.c tests/text/app.c)
  blinky_test(api_parts_test tests/api/parts_test.c tests/api/parts_model.c tests/text/app.c)
  target_link_libraries(api_parts_test PRIVATE blinky_grammars)
  blinky_test(api_document_colours_test tests/api/document_colours_test.c tests/api/brackets_world.c
    tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_document_colours_test PRIVATE blinky_grammars)
  blinky_test(api_view_brackets_test tests/api/view_brackets_test.c tests/api/brackets_world.c
    tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_view_brackets_test PRIVATE blinky_grammars)
  blinky_test(api_indents_test tests/api/indents_test.c tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_indents_test PRIVATE blinky_grammars)
  blinky_test(api_folds_test tests/api/folds_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_view_guides_test tests/api/view_guides_test.c tests/api/brackets_world.c
    tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_view_guides_test PRIVATE blinky_grammars)
  blinky_test(api_colours_test tests/api/colours_test.c tests/text/app.c)
  target_link_libraries(api_colours_test PRIVATE blinky_grammars)
  blinky_test(api_grammars_test tests/api/grammars_test.c tests/text/app.c)
  target_link_libraries(api_grammars_test PRIVATE blinky_grammars)
  blinky_test(api_mends_test tests/api/mends_test.c tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_mends_test PRIVATE blinky_grammars)
  blinky_test(api_completion_test tests/api/completion_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_signatures_test tests/api/signatures_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_refused_test tests/api/refused_test.c tests/text/app.c)
  blinky_test(api_pattern_test tests/api/pattern_test.c tests/text/app.c)
  blinky_test(api_picks_test tests/api/picks_test.c tests/text/app.c)
  blinky_program(api_code_tokens_test tests/api/code_tokens_test.c tests/api/lexer_app.c
    tests/text/app.c tests/test.c)
  target_link_libraries(api_code_tokens_test PRIVATE blinky_grammars)
  # Its random sessions take long, so each one runs a fourth of them.
  foreach(part RANGE 3)
    add_test(NAME api_code_tokens_test_${part} COMMAND api_code_tokens_test)
    set_tests_properties(api_code_tokens_test_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "BLINKY_TEST_PART=${part}/4;${sanitizer_environment}")
  endforeach()
  blinky_test(api_convert_test tests/api/convert_test.c)
  blinky_test(api_pieces_test tests/api/pieces_test.c)
  blinky_test(api_decorations_test tests/api/decorations_test.c tests/api/view_world.c
    tests/text/app.c)
  blinky_test(api_document_test tests/api/document_test.c tests/text/app.c)
  blinky_test(api_authors_test tests/api/authors_test.c tests/text/app.c)
  blinky_test(api_versions_test tests/api/versions_test.c tests/text/app.c)
  blinky_test(api_editor_test tests/api/editor_test.c tests/text/app.c)
  target_link_libraries(api_editor_test PRIVATE blinky_grammars)
  blinky_test(api_given_test tests/api/given_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_finding_test tests/api/finding_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_finding_room_test tests/api/finding_room_test.c tests/text/app.c)
  blinky_test(api_finding_parts_test tests/api/finding_parts_test.c tests/api/view_world.c
    tests/text/app.c)
  blinky_test(api_finding_rounds_test tests/api/finding_rounds_test.c tests/api/view_world.c
    tests/text/app.c)
  blinky_test_split(api_finding_rounds_test 3)
  blinky_test(api_letters_moved_test tests/api/letters_moved_test.c tests/text/app.c)
  blinky_test(api_diff_test tests/api/diff_test.c tests/text/app.c)
  blinky_test(api_suggestions_test tests/api/suggestions_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test_split(api_suggestions_test 8)
  target_link_libraries(api_suggestions_test PRIVATE blinky_grammars)
  blinky_test(api_version_test tests/api/version_test.c)
  blinky_test(api_smaller_test tests/api/smaller_test.c tests/text/app.c)
  blinky_test(api_outline_test tests/api/outline_test.c)
  blinky_test(api_pairs_test tests/api/pairs_test.c tests/text/app.c)
  target_link_libraries(api_pairs_test PRIVATE blinky_grammars)
  blinky_test(api_hinting_test tests/api/hinting_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_formatting_test tests/api/formatting_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_next_edit_test tests/api/next_edit_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_next_edit_show_test tests/api/next_edit_show_test.c tests/api/view_world.c
    tests/text/app.c)
  target_link_libraries(api_next_edit_show_test PRIVATE blinky_grammars)
  blinky_test(api_next_edit_order_test tests/api/next_edit_order_test.c
    tests/api/next_edit_order_model.c tests/api/view_world.c tests/text/app.c)
  blinky_test_split(api_next_edit_order_test 4)
  blinky_test(api_next_edit_go_test tests/api/next_edit_go_test.c tests/api/view_world.c
    tests/text/app.c)
  blinky_test(api_actions_test tests/api/actions_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_headings_test tests/api/headings_test.c tests/text/app.c)
  target_link_libraries(api_headings_test PRIVATE blinky_grammars)
  blinky_test(api_echoes_test tests/api/echoes_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_growing_test tests/api/growing_test.c tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_growing_test PRIVATE blinky_grammars)
  blinky_test(api_sticky_test tests/api/sticky_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_scan_test tests/api/scan_test.c tests/text/app.c)
  blinky_test(api_answer_test tests/api/answer_test.c tests/text/app.c)
  blinky_test(api_any_command_test tests/api/any_command_test.c tests/api/any_command.c)
  blinky_test(api_command_next_test tests/api/command_next_test.c tests/api/command_next_model.c
    tests/text/app.c)
  target_link_libraries(api_command_next_test PRIVATE blinky_grammars)
  blinky_test(api_editor_edit_test tests/api/editor_edit_test.c tests/api/editor_edit_model.c
    tests/text/app.c)
  blinky_test(api_limits_test tests/api/limits_test.c tests/api/limits_model.c tests/text/app.c)
  blinky_test(api_room_each_test tests/api/room_each_test.c tests/api/command_world.c
    tests/growth/sweep_commands.c tests/text/app.c)
  target_link_libraries(api_room_each_test PRIVATE blinky_grammars)
  blinky_test(known_test tests/known_test.c tests/known.c)
  blinky_program(every_command_test tests/api/every_command_test.c tests/api/command_world.c
    tests/growth/sweep_commands.c tests/known.c tests/odd.c tests/test.c tests/text/app.c)
  target_link_libraries(every_command_test PRIVATE blinky_grammars)
  foreach(part RANGE 7)
    add_test(NAME every_command_test_${part}
      COMMAND every_command_test "${PROJECT_SOURCE_DIR}/tests/known/commands.txt" ${part} 8)
    set_tests_properties(every_command_test_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()
  blinky_test_split(api_room_each_test 9)
  blinky_test(api_settings_test tests/api/settings_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_view_test tests/api/view_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_view_order_test tests/api/view_order_test.c tests/api/view_world.c
    tests/text/app.c)
  target_link_libraries(api_view_order_test PRIVATE blinky_grammars)
  blinky_test(api_view_frame_test tests/api/view_frame_test.c tests/api/view_world.c
    tests/text/app.c)
  target_link_libraries(api_view_frame_test PRIVATE blinky_grammars)
  blinky_test(api_reader_test tests/api/reader_test.c tests/api/view_world.c tests/text/app.c)
  blinky_test(api_server_tokens_test tests/api/server_tokens_test.c tests/api/view_world.c
    tests/text/app.c)
  blinky_test(api_view_items_test tests/api/view_items_test.c tests/api/view_world.c
    tests/text/app.c)
  blinky_test(api_order_test tests/api/order_test.c tests/text/app.c)
  target_link_libraries(api_order_test PRIVATE blinky_grammars)
  blinky_test(api_waiting_test tests/api/waiting_test.c tests/text/app.c)
  blinky_test_split(api_waiting_test 2)
  target_link_libraries(api_waiting_test PRIVATE blinky_grammars)
  # The terminal example, as an app that uses only the headers of `include/`.
  add_executable(blinky_terminal examples/terminal.c examples/terminal_file.c
    examples/terminal_mode.c examples/terminal_server.c)
  target_link_libraries(blinky_terminal PRIVATE blinky_grammars blinky_lsp blinky_vim
    blinky_warnings)
  # `madvise` is not of POSIX, and `SIGWINCH` was not until 2024. macOS hides what is not.
  target_compile_definitions(blinky_terminal PRIVATE _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE
    $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>)
  add_executable(pretend_server tests/lsp/pretend_server.c)
  target_link_libraries(pretend_server PRIVATE blinky_warnings)
  # The parts are the ones that the script has, so none of them is left without running.
  set(terminal_checks "${PROJECT_SOURCE_DIR}/cmake/check_terminal.cmake")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${terminal_checks}")
  file(STRINGS "${terminal_checks}" terminal_parts REGEX "if\\(PART STREQUAL \"[a-z]+\"\\)")
  if(terminal_parts STREQUAL "")
    message(FATAL_ERROR "There are no parts in ${terminal_checks}")
  endif()
  foreach(line IN LISTS terminal_parts)
    string(REGEX REPLACE ".*\"([a-z]+)\".*" "\\1" part "${line}")
    add_test(NAME example_terminal_${part} COMMAND ${CMAKE_COMMAND}
      -D "PROGRAM=$<TARGET_FILE:blinky_terminal>" -D "SERVER=$<TARGET_FILE:pretend_server>"
      -D "FOLDER=${PROJECT_BINARY_DIR}/example_terminal"
      -D "PART=${part}" -P "${terminal_checks}")
  endforeach()
  blinky_test(api_many_cursors_test tests/api/many_cursors_test.c tests/text/app.c)
  target_link_libraries(api_many_cursors_test PRIVATE blinky_grammars)
  blinky_test_split(api_many_cursors_test 5)
  # And in a terminal of its own, for the size of the screen and for how it ends.
  blinky_program(terminal_test tests/examples/terminal_test.c tests/examples/small_disk.c tests/examples/terminal.c
    tests/test.c)
  # Most of it waits, so its parts go at the same time, each one with its own file.
  foreach(part RANGE 3)
    add_test(NAME example_terminal_screen_${part} COMMAND terminal_test
      $<TARGET_FILE:blinky_terminal> "${PROJECT_BINARY_DIR}/example_terminal_screen_${part}.txt"
      $<TARGET_FILE:pretend_server>)
    set_tests_properties(example_terminal_screen_${part} PROPERTIES TIMEOUT 120
      ENVIRONMENT "BLINKY_TEST_CASES=${part}/4;${sanitizer_environment}")
  endforeach()
  blinky_test(api_layout_test tests/api/layout_test.c tools/json/json.c)
  target_include_directories(api_layout_test PRIVATE tools/json)
  blinky_test(api_text_test tests/api/text_test.c tests/text/app.c)
  blinky_test(app_memory_test tests/base/app_memory_test.c)
  blinky_test(app_struct_test tests/base/app_struct_test.c)
  blinky_test(users_test tests/base/users_test.c)
  blinky_test(arena_test tests/base/arena_test.c)
  blinky_test(assert_test tests/base/assert_test.c)
  blinky_test(bytes_test tests/base/bytes_test.c)
  blinky_test(bidi_test tests/base/bidi_test.c tests/base/bidi_model.c)
  include(cmake/unicode_tests.cmake)
  blinky_test(bidi_unicode_test tests/base/bidi_unicode_test.c)
  target_compile_definitions(bidi_unicode_test PRIVATE
    "TEST_UNICODE_TESTS=\"${unicode_tests_folder}\"")
  blinky_test_split(bidi_unicode_test 5)
  blinky_test(direction_test tests/base/direction_test.c)
  blinky_test(fold_test tests/base/fold_test.c)
  blinky_test(letter_case_test tests/base/letter_case_test.c)
  set(colours tests/rules/colours.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(grammar_data_test tests/rules/grammar_data_test.c ${colours})
  blinky_test(grammar_test tests/rules/grammar_test.c ${colours})
  blinky_test(grapheme_test tests/base/grapheme_test.c)
  blinky_test(divide_test tests/base/divide_test.c)
  blinky_test(pieces_test tests/base/pieces_test.c)
  blinky_test(seen_test tests/base/seen_test.c)
  blinky_test(sort_test tests/base/sort_test.c)
  blinky_test(stretches_test tests/base/stretches_test.c tests/base/stretches_model.c)
  blinky_test(tree_nodes_test tests/base/tree_nodes_test.c)
  blinky_test(tree_test tests/base/tree_test.c tests/base/tree_model.c tests/base/tree_check.c)
  blinky_test(utf8_test tests/base/utf8_test.c)
  blinky_test(columns_test tests/edit/columns_test.c tests/text/spelled.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c
    tools/json/json.c)
  target_include_directories(columns_test PRIVATE tools/json)
  blinky_test(counted_test tests/edit/counted_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(cursor_test tests/edit/cursor_test.c)
  blinky_test(cursors_test tests/edit/cursors_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(editor_test tests/edit/editor_test.c tests/text/app.c tests/text/document_check.c
    tests/text/keeper.c tests/base/tree_check.c)
  blinky_test(edits_test tests/edit/edits_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(tokens_test tests/edit/tokens_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(colours_test tests/edit/colours_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(executor_test tests/edit/executor_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(spots_test tests/edit/spots_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(moves_test tests/edit/moves_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(indent_test tests/edit/indent_test.c tests/parity/grammar_record.c tools/json/json.c
    tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
  target_include_directories(indent_test PRIVATE tools/json)
  set(folds tests/language/heads.c tests/text/app.c)
  blinky_test(fold_commands_test tests/language/fold_commands_test.c
    tests/language/folds_world.c ${folds})
  target_link_libraries(fold_commands_test PRIVATE blinky_grammars)
  blinky_test(fold_given_test tests/language/fold_given_test.c)
  blinky_test(fold_monaco_test tests/language/fold_monaco_test.c tests/language/folds_world.c
    ${folds})
  target_link_libraries(fold_monaco_test PRIVATE blinky_grammars)
  blinky_test(fold_ranges_test tests/language/fold_ranges_test.c tests/language/folds_model.c
    tests/text/line_edits.c
    tests/text/marker.c ${folds})
  target_link_libraries(fold_ranges_test PRIVATE blinky_grammars)
  blinky_test(fold_scan_test tests/language/fold_scan_test.c tests/language/folds_world.c ${folds})
  target_link_libraries(fold_scan_test PRIVATE blinky_grammars)
  blinky_test(folds_test tests/language/folds_test.c tests/language/folds_model.c
    tests/text/line_edits.c
    tests/language/folds_world.c tests/text/marker.c ${folds})
  target_link_libraries(folds_test PRIVATE blinky_grammars)
  blinky_test(server_tokens_test tests/language/server_tokens_test.c tests/text/app.c)
  blinky_test(given_tokens_test tests/language/given_tokens_test.c tests/language/given_model.c
    tests/text/app.c)
  blinky_test(guides_test tests/language/guides_test.c ${folds})
  target_link_libraries(guides_test PRIVATE blinky_grammars)
  blinky_test(guides_monaco_test tests/language/guides_monaco_test.c tests/language/folds_world.c
    ${folds})
  target_link_libraries(guides_monaco_test PRIVATE blinky_grammars)
  blinky_test(indents_test tests/language/indents_test.c tests/language/indents_model.c
    tests/text/line_edits.c
    tests/base/tree_check.c ${folds})
  target_link_libraries(indents_test PRIVATE blinky_grammars)
  blinky_test(typing_test tests/edit/typing_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(brackets_test tests/edit/brackets_test.c tests/edit/brackets_model.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(brackets_kept_test tests/edit/brackets_kept_test.c tests/edit/brackets_model.c
    tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
  set(bracket_items tests/language/bracket_items.c tests/text/app.c)
  blinky_test(bracket_tree_test tests/language/bracket_tree_test.c ${bracket_items})
  target_link_libraries(bracket_tree_test PRIVATE blinky_grammars)
  blinky_test(bracket_rest_test tests/language/bracket_rest_test.c ${bracket_items})
  target_link_libraries(bracket_rest_test PRIVATE blinky_grammars)
  blinky_test(bracket_state_test tests/language/bracket_state_test.c ${bracket_items})
  target_link_libraries(bracket_state_test PRIVATE blinky_grammars)
  blinky_test(bracket_walk_test tests/language/bracket_walk_test.c ${bracket_items})
  target_link_libraries(bracket_walk_test PRIVATE blinky_grammars)
  # Small cases, over an editor.
  set(bracket_world tests/language/bracket_world.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(bracket_lead_test tests/language/bracket_lead_test.c ${bracket_world})
  target_link_libraries(bracket_lead_test PRIVATE blinky_grammars)
  blinky_test(bracket_pairs_test tests/language/bracket_pairs_test.c ${bracket_world})
  target_link_libraries(bracket_pairs_test PRIVATE blinky_grammars)
  blinky_test(bracket_typing_test tests/language/bracket_typing_test.c ${bracket_world})
  target_link_libraries(bracket_typing_test PRIVATE blinky_grammars)
  blinky_test(bracket_guides_test tests/language/bracket_guides_test.c ${bracket_world})
  target_link_libraries(bracket_guides_test PRIVATE blinky_grammars)
  blinky_test(bracket_match_test tests/language/bracket_match_test.c ${bracket_world})
  target_link_libraries(bracket_match_test PRIVATE blinky_grammars)
  blinky_test_split(bracket_match_test 8)
  blinky_test(block_at_test tests/language/block_at_test.c ${bracket_world})
  target_link_libraries(block_at_test PRIVATE blinky_grammars)
  blinky_test(grow_ranges_test tests/language/grow_ranges_test.c ${bracket_world})
  target_link_libraries(grow_ranges_test PRIVATE blinky_grammars)
  blinky_test(grow_test tests/language/grow_test.c ${bracket_world})
  target_link_libraries(grow_test PRIVATE blinky_grammars)
  blinky_test(bracket_find_test tests/language/bracket_find_test.c tests/language/bracket_model.c
    tests/text/line_edits.c
    tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
  target_link_libraries(bracket_find_test PRIVATE blinky_grammars)
  blinky_test(bracket_kinds_test tests/rules/bracket_kinds_test.c tests/text/app.c)
  target_link_libraries(bracket_kinds_test PRIVATE blinky_grammars)
  blinky_test(closing_test tests/edit/closing_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(pair_at_test tests/edit/pair_at_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  target_link_libraries(pair_at_test PRIVATE blinky_grammars)
  blinky_test(paste_test tests/edit/paste_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(cases_test tests/edit/cases_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(comments_test tests/edit/comments_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(trim_test tests/edit/trim_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(breaks_test tests/text/breaks_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(guess_test tests/text/guess_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c
    tools/json/json.c)
  target_include_directories(guess_test PRIVATE tools/json)
  blinky_test(drop_test tests/edit/drop_test.c tests/edit/editor_world.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(links_test tests/edit/links_test.c tests/edit/editor_world.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(mark_test tests/edit/mark_test.c tests/edit/editor_world.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(reveals_test tests/edit/reveals_test.c tests/edit/editor_world.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(cursor_lines_test tests/edit/cursor_lines_test.c tests/edit/editor_world.c
    tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(value_test tests/edit/value_test.c tests/edit/editor_world.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(next_value_test tests/edit/next_value_test.c)
  blinky_test(indentation_test tests/edit/indentation_test.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(lines_test tests/edit/lines_test.c tests/text/app.c tests/text/document_check.c
    tests/text/end_of_line.c tests/base/tree_check.c)
  blinky_test(climbs_test tests/edit/climbs_test.c tests/text/app.c)
  blinky_test(shift_test tests/edit/shift_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(compose_test tests/edit/compose_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  set(diffs tests/features/diff_check.c tests/text/app.c)
  blinky_test(find_test tests/features/find_test.c tests/features/find_model.c
    tests/rules/workshop.c tests/rules/pieces.c tests/text/app.c)
  blinky_test(outline_test tests/features/outline_test.c)
  blinky_test(problems_test tests/features/problems_test.c)
  blinky_test(references_test tests/features/references_test.c)
  blinky_test(formatting_test tests/features/formatting_test.c)
  blinky_test(hint_labels_test tests/features/hint_labels_test.c)
  blinky_test(edit_piece_test tests/features/edit_piece_test.c tests/text/app.c)
  blinky_test(edit_boxes_test tests/features/edit_boxes_test.c tests/features/edit_boxes_model.c
    tests/features/edit_scene.c tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c
    tests/base/tree_check.c)
  blinky_test(edit_colours_test tests/features/edit_colours_test.c tests/text/app.c)
  target_link_libraries(edit_colours_test PRIVATE blinky_grammars)
  blinky_test(edit_measure_test tests/features/edit_measure_test.c tests/features/edit_scene.c
    tests/text/app.c)
  blinky_test(far_boxes_test tests/features/far_boxes_test.c tests/features/edit_scene.c
    tests/text/app.c)
  blinky_test(edit_life_test tests/features/edit_life_test.c)
  blinky_test(far_place_test tests/features/far_place_test.c)
  blinky_test(places_replay tests/parity/places_replay.c tools/json/json.c)
  target_include_directories(places_replay PRIVATE tools/json)
  blinky_test(edit_lines_test tests/features/edit_lines_test.c tests/features/edit_lines_model.c
    tests/text/app.c)
  blinky_test(edit_look_test tests/features/edit_look_test.c tests/text/app.c)
  blinky_test(looks_replay tests/parity/looks_replay.c tools/json/json.c tests/text/app.c)
  target_include_directories(looks_replay PRIVATE tools/json)
  blinky_test(next_edit_test tests/features/next_edit_test.c tests/text/app.c)
  blinky_test(rename_guess_test tests/features/rename_guess_test.c tests/edit/snippet_world.c
    tests/text/app.c)
  blinky_test(trigger_letters_test tests/features/trigger_letters_test.c)
  blinky_test(actions_test tests/features/actions_test.c tests/text/app.c)
  blinky_test(headings_test tests/features/headings_test.c tests/rules/workshop.c
    tests/text/app.c)
  blinky_test(ghost_text_test tests/features/ghost_text_test.c tests/text/app.c)
  blinky_test(letter_diff_test tests/features/letter_diff_test.c tests/features/letters_model.c)
  blinky_test(smaller_edits_test tests/features/smaller_edits_test.c tests/text/app.c)
  blinky_test(matches_test tests/features/matches_test.c tests/features/matches_model.c
    tests/text/app.c)
  blinky_test(finding_test tests/features/finding_test.c tests/edit/editor_world.c
    tests/text/app.c)
  blinky_test(echoes_test tests/features/echoes_test.c tests/edit/editor_world.c tests/text/app.c)
  blinky_test(finding_seed_test tests/features/finding_seed_test.c tests/edit/editor_world.c
    tests/text/app.c)
  blinky_test(query_test tests/features/query_test.c tests/rules/workshop.c tests/rules/pieces.c
    tests/text/app.c)
  blinky_test(replace_test tests/features/replace_test.c tests/rules/pieces.c tests/text/app.c)
  blinky_test(diff_test tests/features/diff_test.c tests/features/diff_model.c ${diffs})
  blinky_test(diff_long_test tests/features/diff_long_test.c ${diffs})
  blinky_test(diff_moves_test tests/features/diff_moves_test.c ${diffs})
  set(world tests/features/diff_world.c tests/text/app.c)
  blinky_test(diff_side_test tests/features/diff_side_test.c ${world})
  blinky_test(diff_lines_test tests/features/diff_lines_test.c ${world})
  blinky_test(diff_slice_test tests/features/diff_slice_test.c ${world})
  blinky_test(diff_table_test tests/features/diff_table_test.c ${world})
  blinky_test(diff_walk_test tests/features/diff_walk_test.c tests/features/walk_model.c ${world})
  blinky_test(diff_align_test tests/features/diff_align_test.c ${world})
  blinky_test(diff_shift_test tests/features/diff_shift_test.c ${world})
  blinky_test(diff_join_test tests/features/diff_join_test.c ${world})
  blinky_test(diff_words_test tests/features/diff_words_test.c ${world})
  blinky_test(diff_refine_test tests/features/diff_refine_test.c ${world})
  target_link_libraries(diff_join_test PRIVATE m) # Its formula is compared with `pow`.
  blinky_test(completion_text_test tests/features/completion_text_test.c)
  blinky_test(completion_list_test tests/features/completion_list_test.c)
  blinky_test(completion_order_test tests/features/completion_order_test.c)
  blinky_test(completion_model_test tests/features/completion_model_test.c
    tests/features/completion_model_slow.c)
  blinky_test(completion_picks_test tests/features/completion_picks_test.c)
  blinky_test(completion_near_test tests/features/completion_near_test.c tests/text/app.c)
  blinky_test(completion_place_test tests/features/completion_place_test.c
    tests/features/completion_world.c tests/text/app.c)
  blinky_test(completion_typed_test tests/features/completion_typed_test.c
    tests/features/completion_world.c tests/text/app.c)
  blinky_test(signatures_test tests/features/signatures_test.c)
  blinky_test(completion_session_test tests/features/completion_session_test.c
    tests/features/completion_world.c tests/text/app.c)
  blinky_test(completion_accept_test tests/features/completion_accept_test.c
    tests/features/completion_world.c tests/text/app.c)
  blinky_test(completion_test tests/features/completion_test.c tests/features/completion_slow.c
    tests/features/completion_world.c tests/text/app.c)
  blinky_test(fuzzy_test tests/features/fuzzy_test.c)
  blinky_test(fuzzy_text_test tests/features/fuzzy_text_test.c)
  blinky_test(vertical_test tests/view/vertical_test.c tests/view/zone_place.c tools/json/json.c
    tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  target_include_directories(vertical_test PRIVATE tools/json)
  blinky_test(addresses_test tests/language/addresses_test.c tests/text/app.c)
  blinky_test(lookalikes_test tests/language/lookalikes_test.c tests/text/app.c)
  blinky_test(tints_test tests/language/tints_test.c tests/text/app.c)
  blinky_test(tint_forms_test tests/language/tint_forms_test.c)
  blinky_test(tint_write_test tests/language/tint_write_test.c)
  blinky_test(sticky_test tests/view/sticky_test.c tests/text/app.c)
  blinky_test(scroll_test tests/view/scroll_test.c tools/json/json.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  target_include_directories(scroll_test PRIVATE tools/json)
  blinky_test(decorations_test tests/view/decorations_test.c tools/json/json.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  target_include_directories(decorations_test PRIVATE tools/json)
  blinky_test(lanes_test tests/view/lanes_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(layers_test tests/view/layers_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(ruler_test tests/view/ruler_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(row_pieces_test tests/view/row_pieces_test.c tools/json/json.c)
  target_include_directories(row_pieces_test PRIVATE tools/json)
  blinky_test(folding_test tests/view/folding_test.c tests/language/folds_world.c ${folds})
  target_link_libraries(folding_test PRIVATE blinky_grammars)
  blinky_test(row_guides_test tests/view/row_guides_test.c tests/language/folds_world.c ${folds})
  target_link_libraries(row_guides_test PRIVATE blinky_grammars)
  blinky_test(escapes_test tests/view/escapes_test.c tests/text/app.c)
  blinky_test(heights_test tests/view/heights_test.c)
  blinky_test(hints_test tests/view/hints_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(line_walk_test tests/view/line_walk_test.c tests/view/line_opening.c tools/json/json.c
    tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  target_include_directories(line_walk_test PRIVATE tools/json)
  blinky_test(long_lines_test tests/view/long_lines_test.c tests/view/line_opening.c
    tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_program(projection_test tests/view/projection_test.c tests/view/projection_model.c
    tests/text/line_edits.c
    tests/view/row_places.c tests/view/line_opening.c tests/view/zone_place.c
    tests/view/model_counts.c tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c tests/odd.c tests/test.c)
  # Its random sessions take long, so each one runs a ninth of them.
  foreach(part RANGE 8)
    add_test(NAME projection_test_${part} COMMAND projection_test)
    set_tests_properties(projection_test_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "BLINKY_TEST_PART=${part}/9;${sanitizer_environment}")
  endforeach()
  set(recorded tests/view/recorded_rows.c tools/json/json.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(row_text_test tests/view/row_text_test.c ${recorded})
  target_include_directories(row_text_test PRIVATE tools/json)
  blinky_test(row_marks_test tests/view/row_marks_test.c ${recorded})
  target_include_directories(row_marks_test PRIVATE tools/json)
  blinky_test(bracket_looks_test tests/view/bracket_looks_test.c tests/text/app.c)
  target_link_libraries(bracket_looks_test PRIVATE blinky_grammars)
  blinky_test(frame_test tests/view/frame_test.c tests/view/frame_found.c tests/view/frame_model.c
    tests/text/line_edits.c
    tests/view/zone_place.c
    tests/view/model_counts.c tests/view/model_fonts.c tests/view/spans_check.c ${recorded})
  target_include_directories(frame_test PRIVATE tools/json)
  target_link_libraries(frame_test PRIVATE blinky_grammars)
  blinky_test_split(frame_test 2)
  blinky_test(spans_test tests/view/spans_test.c tests/view/spans_model.c tests/view/spans_check.c
    tests/base/tree_check.c)
  blinky_test(widths_test tests/view/widths_test.c)
  blinky_test(wrap_column_test tests/view/wrap_column_test.c)
  blinky_test(near_test tests/view/near_test.c tests/text/app.c)
  blinky_test(reader_page_test tests/view/reader_page_test.c tools/json/json.c tests/text/app.c)
  target_include_directories(reader_page_test PRIVATE tools/json)
  blinky_test(row_order_test tests/view/row_order_test.c tests/view/row_order_model.c
    tests/base/bidi_model.c tests/text/app.c)
  blinky_test_split(row_order_test 4)
  blinky_test(showing_test tests/view/showing_test.c tests/text/app.c)
  blinky_test(wrapping_test tests/view/wrapping_test.c tools/json/json.c)
  target_include_directories(wrapping_test PRIVATE tools/json)
  blinky_test(cursor_rows_test tests/view/cursor_rows_test.c tests/view/cursor_rows_model.c
    tests/view/model_counts.c tools/json/json.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  target_include_directories(cursor_rows_test PRIVATE tools/json)
  blinky_test_split(cursor_rows_test 2)
  # Nobody runs it here: the 10 million steps of G3.2 take many minutes. Its first lines say how.
  blinky_program(view_steps tests/view/view_steps.c tests/view/projection_model.c
    tests/text/line_edits.c
    tests/view/row_places.c tests/view/line_opening.c tests/view/zone_place.c
    tests/view/cursor_rows_model.c tests/view/frame_model.c tests/view/zone_place.c
    tests/view/model_counts.c
    tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c tests/odd.c tests/test.c)
  target_link_libraries(view_steps PRIVATE blinky_grammars)
  blinky_test(line_rows_test tests/view/line_rows_test.c tests/view/row_places.c tools/json/json.c)
  target_include_directories(line_rows_test PRIVATE tools/json)
  blinky_test(words_test tests/edit/words_test.c tests/text/app.c tests/text/document_check.c
    tests/base/tree_check.c)
  blinky_test(occurrences_test tests/edit/occurrences_test.c tests/text/app.c
    tests/text/document_check.c tests/base/tree_check.c)
  target_link_libraries(brackets_test PRIVATE blinky_grammars)
  target_link_libraries(brackets_kept_test PRIVATE blinky_grammars)
  target_link_libraries(closing_test PRIVATE blinky_grammars)
  target_link_libraries(tokens_test PRIVATE blinky_grammars)
  target_link_libraries(colours_test PRIVATE blinky_grammars)
  target_link_libraries(indentation_test PRIVATE blinky_grammars)
  target_link_libraries(climbs_test PRIVATE blinky_grammars)
  target_link_libraries(comments_test PRIVATE blinky_grammars)
  blinky_test(case_text_test tests/edit/case_text_test.c)
  blinky_test(snippet_test tests/edit/snippet_test.c tests/edit/snippet_room.c
    tests/edit/snippet_template.c)
  blinky_test(snippet_change_test tests/edit/snippet_change_test.c tests/edit/snippet_room.c
    tests/edit/snippet_template.c)
  blinky_test(snippet_parse_test tests/edit/snippet_parse_test.c tests/edit/snippet_room.c
    tests/edit/snippet_template.c)
  blinky_test(snippet_template_test tests/edit/snippet_template_test.c tests/edit/snippet_room.c
    tests/edit/snippet_template.c)
  blinky_test(path_name_test tests/edit/path_name_test.c)
  set(snippets tests/edit/snippet_room.c tests/edit/snippet_template.c tests/edit/snippet_world.c
    tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(snippet_variables_test tests/edit/snippet_variables_test.c ${snippets})
  blinky_test(snippet_insert_test tests/edit/snippet_insert_test.c ${snippets})
  blinky_test(snippet_session_test tests/edit/snippet_session_test.c ${snippets})
  blinky_test(snippets_test tests/edit/snippets_test.c ${snippets})
  blinky_test(word_at_test tests/edit/word_at_test.c ${snippets})
  blinky_test(hint_place_test tests/edit/hint_place_test.c ${snippets})
  foreach(test snippet_variables_test snippet_insert_test snippet_session_test snippets_test
          word_at_test hint_place_test)
    target_link_libraries(${test} PRIVATE blinky_grammars)
  endforeach()
  blinky_test(undo_test tests/edit/undo_test.c)
  blinky_test(cursor_undo_test tests/edit/cursor_undo_test.c)
  set(app tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
  blinky_test(anchors_test tests/text/anchors_test.c tests/text/marker.c ${app})
  blinky_test(append_test tests/text/append_test.c ${app})
  blinky_test(author_test tests/text/author_test.c tests/text/keeper.c tests/text/line_edits.c
    ${app})
  blinky_test(blocks_test tests/text/blocks_test.c)
  blinky_test(document_test tests/text/document_test.c ${app})
  blinky_test(edit_test tests/text/edit_test.c tests/text/document_model.c
    tests/text/document_found.c tests/text/end_of_line.c ${app})
  blinky_test(followers_test tests/text/followers_test.c ${app})
  blinky_test(growers_test tests/text/growers_test.c tests/text/app.c)
  blinky_test(graphemes_test tests/text/graphemes_test.c tests/text/spelled.c ${app})
  blinky_test(history_test tests/text/history_test.c)
  blinky_test(language_test tests/rules/language_test.c tests/parity/grammar_record.c tools/json/json.c
    ${colours})
  target_include_directories(language_test PRIVATE tools/json)
  blinky_test(lexer_test tests/rules/lexer_test.c ${colours})
  blinky_test(lexer_cut_test tests/rules/lexer_cut_test.c ${colours})
  blinky_test(lexer_line_test tests/rules/lexer_line_test.c tools/json/json.c ${colours})
  target_include_directories(lexer_line_test PRIVATE tools/json)
  blinky_test(lexer_text_test tests/rules/lexer_text_test.c ${colours})
  blinky_test(hostile_test tests/rules/hostile_test.c ${colours})
  foreach(name IN ITEMS grammar_test grammar_data_test language_test lexer_test lexer_cut_test
          lexer_line_test lexer_text_test
          hostile_test)
    target_link_libraries(${name} PRIVATE blinky_grammars)
  endforeach()
  blinky_test(keys_test tests/text/keys_test.c ${app})
  blinky_test(letters_test tests/text/letters_test.c tests/text/spelled.c ${app})
  blinky_test(marks_test tests/text/marks_test.c tests/text/marks_model.c tests/text/marker.c
    tools/json/json.c ${app})
  target_include_directories(marks_test PRIVATE tools/json)
  blinky_test(names_test tests/rules/names_test.c)
  blinky_test(pattern_build_test tests/rules/pattern_build_test.c tests/rules/workshop.c)
  blinky_test(pattern_hint_test tests/rules/pattern_hint_test.c tests/rules/workshop.c)
  blinky_test(pattern_match_test tests/rules/pattern_match_test.c tests/rules/workshop.c
    tests/rules/pieces.c tools/json/json.c ${app})
  target_include_directories(pattern_match_test PRIVATE tools/json)
  blinky_test(pattern_parse_test tests/rules/pattern_parse_test.c tests/rules/workshop.c)
  blinky_test(pattern_set_test tests/rules/pattern_set_test.c)
  blinky_test(positions_test tests/text/positions_test.c ${app})
  blinky_test(reader_test tests/text/reader_test.c ${app})
  blinky_test(recovery_test tests/text/recovery_test.c ${app})
  blinky_test(room_test tests/text/room_test.c ${app})
  blinky_test(room_undo_test tests/text/room_undo_test.c ${app})
  blinky_test(saving_test tests/text/saving_test.c ${app})
  blinky_test(search_repeat_test tests/text/search_repeat_test.c ${app})
  blinky_test(search_test tests/text/search_test.c ${app})
  blinky_test(snapshot_test tests/text/snapshot_test.c ${app})
  blinky_test(source_test tests/text/source_test.c)

  blinky_test(json_test tests/tools/json_test.c tools/json/json.c)
  target_include_directories(json_test PRIVATE tools/json)

  # What the tests of Monaco did, in documents of ours.
  blinky_test(monarch_replay tests/parity/monarch_replay.c tests/parity/grammar_record.c
    tools/json/json.c ${colours})
  target_include_directories(monarch_replay PRIVATE tools/json)
  target_link_libraries(monarch_replay PRIVATE blinky_grammars)
  blinky_test(brackets_replay tests/parity/brackets_replay.c tests/parity/grammar_record.c
    tools/json/json.c ${app})
  target_include_directories(brackets_replay PRIVATE tools/json)
  blinky_test(guides_replay tests/parity/guides_replay.c tests/parity/grammar_record.c
    tests/api/view_world.c tools/json/json.c tests/text/app.c)
  target_include_directories(guides_replay PRIVATE tools/json)
  blinky_program(cursor_replay tests/parity/cursor_replay.c tests/parity/replay_view.c tests/parity/grammar_record.c
    tools/json/json.c tests/text/end_of_line.c tests/known.c ${app} tests/test.c)
  target_include_directories(cursor_replay PRIVATE tools/json)
  # They are the slowest tests, so each one plays an eighth of the file. The ones with `waiting` give
  # each line of tokens only when a command asks for it.
  foreach(part RANGE 7)
    add_test(NAME cursor_replay_${part} COMMAND cursor_replay)
    set_tests_properties(cursor_replay_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "BLINKY_REPLAY_PART=${part}/8;${sanitizer_environment}")
    add_test(NAME cursor_replay_waiting_${part} COMMAND cursor_replay)
    set_tests_properties(cursor_replay_waiting_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "BLINKY_REPLAY_PART=${part}/8;BLINKY_REPLAY_WAITING=1;${sanitizer_environment}")
  endforeach()
  blinky_test(snippet_replay tests/parity/snippet_replay.c tests/edit/snippet_room.c
    tests/edit/snippet_template.c
    tools/json/json.c)
  target_include_directories(snippet_replay PRIVATE tools/json)
  blinky_test(snippet_variables_replay tests/parity/snippet_variables_replay.c tools/json/json.c ${snippets})
  target_include_directories(snippet_variables_replay PRIVATE tools/json)
  blinky_test(text_replay tests/parity/text_replay.c tests/parity/search_replay.c
    tests/parity/session_replay.c tests/parity/replay.c tests/rules/workshop.c tools/json/json.c
    tests/text/end_of_line.c ${app})
  target_include_directories(text_replay PRIVATE tools/json)

  blinky_program(diff_replay tests/parity/diff_replay.c tools/json/json.c ${diffs} tests/test.c)
  target_include_directories(diff_replay PRIVATE tools/json)
  foreach(part RANGE 3)
    add_test(NAME diff_replay_${part} COMMAND diff_replay)
    set_tests_properties(diff_replay_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "BLINKY_REPLAY_PART=${part}/4;${sanitizer_environment}")
  endforeach()

  blinky_test(find_replay tests/parity/find_replay.c tests/rules/workshop.c tests/rules/pieces.c
    tools/json/json.c ${app})
  target_include_directories(find_replay PRIVATE tools/json)
  blinky_test(folds_replay tests/parity/folds_replay.c tests/language/folds_world.c
    tools/json/json.c ${folds})
  target_include_directories(folds_replay PRIVATE tools/json)
  target_link_libraries(folds_replay PRIVATE blinky_grammars)
  blinky_test(given_replay tests/parity/given_replay.c tools/json/json.c tests/text/app.c)
  target_include_directories(given_replay PRIVATE tools/json)
  blinky_test(written_replay tests/parity/written_replay.c tools/json/json.c tests/text/app.c)
  target_include_directories(written_replay PRIVATE tools/json)
  blinky_test(headings_replay tests/parity/headings_replay.c tests/rules/workshop.c
    tools/json/json.c tests/text/app.c)
  target_include_directories(headings_replay PRIVATE tools/json)
  blinky_test(suggestion_accept_test tests/features/suggestion_accept_test.c tests/text/app.c)
  blinky_test(suggestions_test tests/features/suggestions_test.c tests/text/app.c)
  blinky_test(suggestions_replay tests/parity/suggestions_replay.c tools/json/json.c tests/text/app.c)
  target_include_directories(suggestions_replay PRIVATE tools/json)
  blinky_test(ghosts_replay tests/parity/ghosts_replay.c tools/json/json.c tests/text/app.c)
  target_include_directories(ghosts_replay PRIVATE tools/json)
  blinky_test(letters_replay tests/parity/letters_replay.c tools/json/json.c)
  target_include_directories(letters_replay PRIVATE tools/json)
  blinky_test(smaller_replay tests/parity/smaller_replay.c tools/json/json.c tests/text/app.c)
  target_include_directories(smaller_replay PRIVATE tools/json)
  blinky_test(replace_replay tests/parity/replace_replay.c tests/rules/pieces.c
    tools/json/json.c ${app})
  target_include_directories(replace_replay PRIVATE tools/json)
  blinky_test(finding_replay tests/parity/finding_replay.c tools/json/json.c ${app})
  target_include_directories(finding_replay PRIVATE tools/json)
  blinky_test(completion_near_replay tests/parity/completion_near_replay.c tests/text/app.c
    tools/json/json.c)
  target_include_directories(completion_near_replay PRIVATE tools/json)
  blinky_test(completion_session_replay tests/parity/completion_session_replay.c
    tests/features/completion_world.c tests/text/app.c tests/text/end_of_line.c
    tools/json/json.c)
  target_include_directories(completion_session_replay PRIVATE tools/json)
  blinky_test(completion_replay tests/parity/completion_replay.c tools/json/json.c)
  target_include_directories(completion_replay PRIVATE tools/json)
  blinky_test(fuzzy_replay tests/parity/fuzzy_replay.c tools/json/json.c)
  target_include_directories(fuzzy_replay PRIVATE tools/json)

  # What is done of Monaco, and a file that breaks each rule about it.
  blinky_program(ledger tools/ledger/main.c tools/json/json.c)
  target_include_directories(ledger PRIVATE tools/json)
  add_test(NAME ledger COMMAND ledger "${PROJECT_SOURCE_DIR}" "${parity_folder}/ledger.json")
  foreach(sample IN ITEMS "pending:pending in a closed phase" "reason:it does not say why"
      "place:it does not say where it is" "approval:nobody approved it"
      "skip:it does not say why")
    string(REGEX REPLACE ":.*" "" name "${sample}")
    string(REGEX REPLACE ".*:" "" expected "${sample}")
    add_test(NAME sample_ledger_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:ledger>
      "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/samples/ledger_${name}.json")
  endforeach()

  # Only run by hand: a time is not a test. Here it is only seen that it still works.
  blinky_program(text_bench bench/text.c bench/corpus.c bench/report.c bench/session.c tests/test.c)
  add_test(NAME text_bench COMMAND text_bench cjk 1)
  blinky_program(colour_bench bench/colour.c bench/report.c ${colours} tests/test.c)
  target_link_libraries(colour_bench PRIVATE blinky_grammars)
  add_test(NAME colour_bench COMMAND colour_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c")
  blinky_program(limits_bench bench/limits.c bench/report.c tests/text/app.c tests/test.c)
  target_link_libraries(limits_bench PRIVATE blinky_grammars)
  add_test(NAME limits_bench COMMAND limits_bench 4000 200)
  blinky_program(cursors_bench bench/cursors.c bench/report.c tests/text/app.c tests/test.c)
  target_link_libraries(cursors_bench PRIVATE blinky_grammars)
  add_test(NAME cursors_bench COMMAND cursors_bench 200 40)
  blinky_program(find_bench bench/find.c bench/report.c tests/rules/workshop.c tests/text/app.c
    tests/test.c)
  add_test(NAME find_bench COMMAND find_bench "${PROJECT_SOURCE_DIR}/bench/find.c" 1)
  blinky_program(folds_bench bench/folds.c bench/report.c tests/text/app.c tests/test.c)
  target_link_libraries(folds_bench PRIVATE blinky_grammars)
  add_test(NAME folds_bench COMMAND folds_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c" 1)
  blinky_program(edit_bench bench/edit.c bench/report.c tests/text/app.c tests/test.c)
  target_link_libraries(edit_bench PRIVATE blinky_grammars)
  add_test(NAME edit_bench COMMAND edit_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c" 1)
  blinky_program(brackets_bench bench/brackets.c bench/report.c ${colours} tests/test.c)
  target_link_libraries(brackets_bench PRIVATE blinky_grammars)
  add_test(NAME brackets_bench COMMAND brackets_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c" 1)
  set_tests_properties(brackets_bench PROPERTIES TIMEOUT 60 ENVIRONMENT "${sanitizer_environment}")
  blinky_program(completion_bench bench/completion.c bench/report.c tests/features/completion_world.c
    tests/text/app.c tests/test.c)
  add_test(NAME completion_bench COMMAND completion_bench 1000 1)
  # What Monaco is measured with, for `oracle/speed`.
  blinky_program(monaco_data bench/monaco.c bench/data.c bench/corpus.c bench/session.c tests/test.c)
  add_test(NAME monaco_data COMMAND monaco_data crlf 65536 0 edited marks)
  blinky_program(scenarios bench/scenarios.c bench/data.c bench/corpus.c bench/session.c
    bench/report.c tests/test.c)
  target_link_libraries(scenarios PRIVATE blinky_grammars)
  add_test(NAME scenarios COMMAND scenarios code 300l new on 1)
  add_test(NAME scenarios_edited COMMAND scenarios crlf 1m edited off 1)
  blinky_program(view_bench bench/view.c bench/corpus.c bench/report.c tests/text/app.c tests/test.c)
  add_test(NAME view_bench COMMAND view_bench full mixed 1 app 1)
  add_test(NAME view_bench_line COMMAND view_bench whole han_line 1 plain 1)
  set_tests_properties(text_bench colour_bench limits_bench edit_bench folds_bench completion_bench monaco_data
    scenarios scenarios_edited view_bench view_bench_line
    PROPERTIES TIMEOUT 60
    ENVIRONMENT "${sanitizer_environment}")

  blinky_program(tidy tools/tidy/main.c tools/tidy/rules.c tools/tidy/samples.c tools/tidy/scan.c)
  target_include_directories(tidy PRIVATE tools/tidy)
  add_test(NAME tidy COMMAND tidy "${PROJECT_SOURCE_DIR}")
  add_test(NAME tidy_samples COMMAND tidy --samples)
  set(version_check -P "${PROJECT_SOURCE_DIR}/cmake/check_version.cmake")
  add_test(NAME version COMMAND ${CMAKE_COMMAND} -D "ROOT=${PROJECT_SOURCE_DIR}"
    -D "PACKAGE=${PROJECT_SOURCE_DIR}/build.zig.zon"
    -D "CHANGES=${PROJECT_SOURCE_DIR}/CHANGELOG.md" ${version_check})
  foreach(sample IN ITEMS "package:and blinky.h has" "release:is not in data/api"
      "title:has no title for")
    string(REGEX REPLACE ":.*" "" name "${sample}")
    string(REGEX REPLACE ".*:" "" expected "${sample}")
    set(package "${PROJECT_SOURCE_DIR}/build.zig.zon")
    if(name STREQUAL "package")
      set(package "${PROJECT_SOURCE_DIR}/tests/samples/version_package.zon")
    endif()
    set(changes "${PROJECT_SOURCE_DIR}/tests/samples/version_${name}.md")
    add_test(NAME sample_version_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
      -D "ROOT=${PROJECT_SOURCE_DIR}" -D "PACKAGE=${package}" -D "CHANGES=${changes}"
      ${version_check})
  endforeach()
  blinky_program(promise tools/promise/main.c tools/promise/promise.c tools/promise/samples.c)
  target_include_directories(promise PRIVATE tools/promise)
  add_test(NAME promise_samples COMMAND promise --samples)
  # What the last release has in its stable part has to be here, as it was.
  file(GLOB released CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/api/blinky-*.h")
  if(NOT released)
    message(FATAL_ERROR "The header of the last release is not in data/api")
  endif()
  foreach(header IN LISTS released)
    cmake_path(GET header STEM LAST_ONLY release)
    add_test(NAME promise_${release} COMMAND promise "${header}" "${PROJECT_SOURCE_DIR}/include/blinky.h")
  endforeach()

  # The target writes the table. The test says whether somebody forgot to run it.
  set(unicode_table "${PROJECT_SOURCE_DIR}/src/base/unicode_tables.h"
    "${PROJECT_SOURCE_DIR}/src/base/unicode_folds.h"
    "${PROJECT_SOURCE_DIR}/src/rules/unicode_properties.h"
    "${PROJECT_SOURCE_DIR}/src/base/unicode_cases.h"
    "${PROJECT_SOURCE_DIR}/modules/vim/emoji_ranges.h"
    "${PROJECT_SOURCE_DIR}/src/base/unicode_bidi.h")
  blinky_program(unicode tools/unicode/main.c tools/unicode/files.c tools/unicode/properties.c
    tools/unicode/bidi.c)
  target_include_directories(unicode PRIVATE tools/unicode)
  add_custom_target(unicode_tables COMMAND unicode "${unicode_folder}" ${unicode_table} VERBATIM)
  add_test(NAME unicode COMMAND unicode --check "${unicode_folder}" ${unicode_table})
  add_test(NAME sample_unicode COMMAND ${CMAKE_COMMAND} -D "EXPECTED=it is not what the files"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:unicode> --check
    "${unicode_folder}" "${PROJECT_SOURCE_DIR}/src/base/grapheme.h"
    "${PROJECT_SOURCE_DIR}/src/base/grapheme.h" "${PROJECT_SOURCE_DIR}/src/base/grapheme.h"
    "${PROJECT_SOURCE_DIR}/src/base/grapheme.h" "${PROJECT_SOURCE_DIR}/src/base/grapheme.h"
    "${PROJECT_SOURCE_DIR}/src/base/grapheme.h")
endif()

# ------------------------------------------------------------------------- What the library contains

# An app that is not here: it installs the library in a folder of its own and builds with that.
if(NOT BLK_SANITIZERS AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  add_test(NAME outside COMMAND ${CMAKE_COMMAND} -D "BUILD=${PROJECT_BINARY_DIR}"
    -D "SOURCE=${PROJECT_SOURCE_DIR}" -D "COMPILER=${CMAKE_C_COMPILER}"
    -D "FLAGS=-O1 ${CMAKE_C_FLAGS}" -P "${PROJECT_SOURCE_DIR}/cmake/check_outside.cmake")
  set_tests_properties(outside PROPERTIES TIMEOUT 60 RESOURCE_LOCK build)
  # The source inside of an app in C++, that has other warnings.
  get_filename_component(compiler_folder "${CMAKE_C_COMPILER}" DIRECTORY)
  # The one of `gcc-16` is `g++-16`, and there may be another version with the plain name.
  get_filename_component(compiler_name "${CMAKE_C_COMPILER}" NAME)
  set(compiler_cxx "${compiler_folder}/g++")
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(compiler_cxx "${compiler_folder}/clang++")
  elseif(compiler_name MATCHES "gcc")
    string(REGEX REPLACE "gcc" "g++" compiler_name "${compiler_name}")
    set(compiler_cxx "${compiler_folder}/${compiler_name}")
  endif()
  add_test(NAME inside COMMAND ${CMAKE_COMMAND} -D "BUILD=${PROJECT_BINARY_DIR}"
    -D "SOURCE=${PROJECT_SOURCE_DIR}" -D "COMPILER=${CMAKE_C_COMPILER}"
    -D "COMPILER_CXX=${compiler_cxx}" -D "FLAGS=-O1 ${CMAKE_C_FLAGS}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_inside.cmake")
  set_tests_properties(inside PROPERTIES TIMEOUT 120)
  # A program that loads the library while it runs.
  add_executable(outside_load EXCLUDE_FROM_ALL tests/outside/load.c)
  target_link_libraries(outside_load PRIVATE ${CMAKE_DL_LIBS})
  add_test(NAME shared_build COMMAND ${CMAKE_COMMAND} --build "${PROJECT_BINARY_DIR}"
    --target blinky_shared outside_load)
  set_tests_properties(shared_build PROPERTIES FIXTURES_SETUP shared RESOURCE_LOCK build TIMEOUT 120)
  add_test(NAME shared_load COMMAND outside_load "$<TARGET_FILE:blinky_shared>")
  set_tests_properties(shared_load PROPERTIES FIXTURES_REQUIRED shared
    PASS_REGULAR_EXPRESSION "{\"structs\"")
  add_test(NAME shared_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
    -D "LIBRARY=$<TARGET_FILE:blinky_shared>" -P "${PROJECT_SOURCE_DIR}/cmake/check_shared.cmake")
  set_tests_properties(shared_symbols PROPERTIES FIXTURES_REQUIRED shared)
  # The same library from Zig. One build is enough.
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    list(JOIN blinky_sources "," sources_joined)
    add_test(NAME zig COMMAND ${CMAKE_COMMAND} -D "SOURCES=${sources_joined}"
      -D "ROOT=${PROJECT_SOURCE_DIR}" -D "BUILD=${PROJECT_BINARY_DIR}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_zig.cmake")
    set_tests_properties(zig PROPERTIES TIMEOUT 300 LABELS packaging)
  endif()
  # They build the library again, and what they look at hardly ever changes: `quick.cmake` leaves
  # them for `ci.cmake`.
  set_tests_properties(outside inside shared_build shared_load shared_symbols PROPERTIES
    LABELS packaging)
  # The headers are also for C++, for a C that does not know anything after 1999, and for the C of
  # 2023, where `bool` and others are words of the language. gcc 13 calls that one `c2x`.
  foreach(language IN ITEMS c99 c17 c2x c++11 c++20)
    string(REGEX MATCH "^c(\\+\\+)?" kind "${language}")
    set(header_check ${CMAKE_C_COMPILER} -x ${kind} -std=${language} -Wall -Wextra -Wpedantic
      -Werror -fsyntax-only "-I${PROJECT_SOURCE_DIR}/include")
    add_test(NAME header_${language} COMMAND ${header_check}
      "${PROJECT_SOURCE_DIR}/include/blinky.h")
    # And the part that may still change, which the others need: every header that there is.
    file(GLOB headers CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/include/*.h")
    foreach(header IN LISTS headers ITEMS "${PROJECT_SOURCE_DIR}/grammars/blinky_grammars.h")
      get_filename_component(name "${header}" NAME_WE)
      string(REGEX REPLACE "^blinky_?" "" name "${name}")
      if(name STREQUAL "")
        set(name unstable)
      endif()
      add_test(NAME header_${name}_${language} COMMAND ${header_check} -DBLK_UNSTABLE
        "${header}")
    endforeach()
  endforeach()
endif()

add_test(NAME called COMMAND ${CMAKE_COMMAND} -D "ROOT=${PROJECT_SOURCE_DIR}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_called.cmake")
add_test(NAME uncalled COMMAND ${CMAKE_COMMAND} -D "ROOT=${PROJECT_SOURCE_DIR}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_uncalled.cmake")
foreach(uncalled bk_lines_last bk_vim_block_last)
  add_test(NAME sample_uncalled_${uncalled} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${uncalled} of"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
    -D "ROOT=${PROJECT_SOURCE_DIR}/tests/samples/uncalled"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_uncalled.cmake")
endforeach()
add_test(NAME untried COMMAND ${CMAKE_COMMAND} -D "ROOT=${PROJECT_SOURCE_DIR}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_untried.cmake")
foreach(sample IN ITEMS "new:is in no test that acts by chance" "tried:is tried now")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  add_test(NAME sample_untried_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
    -D "ROOT=${PROJECT_SOURCE_DIR}/tests/samples/untried/${name}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_untried.cmake")
endforeach()

include(cmake/seen.cmake)

# What a commit says when it solves an issue.
add_test(NAME fixes COMMAND ${CMAKE_COMMAND} -P "${PROJECT_SOURCE_DIR}/cmake/check_fixes.cmake")
set_tests_properties(fixes PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
foreach(sample IN ITEMS "silent:Missed because" "empty:Now caught by")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  add_test(NAME sample_fixes_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=`${expected}: ...`"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
    -D "MESSAGE=${PROJECT_SOURCE_DIR}/tests/samples/fixes_${name}.txt"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_fixes.cmake")
endforeach()
add_test(NAME sample_fixes_cases COMMAND ${CMAKE_COMMAND} -D "EXPECTED=No generator because"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
  -D "MESSAGE=${PROJECT_SOURCE_DIR}/tests/samples/fixes_cases.txt"
  -D "FILES=src/text/edit.c$<SEMICOLON>tests/text/edit_test.c"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_fixes.cmake")

# Sanitizers add names of their own, so this looks only at plain builds.
if(NOT BLK_SANITIZERS)
  set(constants_apart TRUE)
  if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    set(constants_apart FALSE)
  endif()
  add_test(NAME symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
    -D CONSTANTS_APART=${constants_apart}
    -D "LIBRARY=$<TARGET_FILE:blinky>" -P "${PROJECT_SOURCE_DIR}/cmake/check_symbols.cmake")
  foreach(sample IN ITEMS "state:is state shared" "outside:comes from outside" "name:is visible")
    string(REGEX REPLACE ":.*" "" name "${sample}")
    string(REGEX REPLACE ".*:" "" expected "${sample}")
    if(name STREQUAL "state" AND CMAKE_SYSTEM_NAME STREQUAL "Generic")
      continue()
    endif()
    add_library(sample_symbols_${name} STATIC EXCLUDE_FROM_ALL tests/samples/symbols_${name}.c)
    add_test(NAME sample_symbols_${name}_build
      COMMAND ${CMAKE_COMMAND} --build "${PROJECT_BINARY_DIR}" --target sample_symbols_${name})
    set_tests_properties(sample_symbols_${name}_build PROPERTIES FIXTURES_SETUP symbols_${name}
      RESOURCE_LOCK build)
    add_test(NAME sample_symbols_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
      -D "NM=${CMAKE_NM}" -D "LIBRARY=$<TARGET_FILE:sample_symbols_${name}>"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_symbols.cmake")
    set_tests_properties(sample_symbols_${name} PROPERTIES FIXTURES_REQUIRED symbols_${name})
  endforeach()
endif()

# Reading a piece of an arena that nobody wrote.
if(BLK_SANITIZERS STREQUAL "memory")
  blinky_program(sample_memory_undefined tests/samples/memory_undefined.c)
  add_test(NAME sample_memory_undefined COMMAND ${CMAKE_COMMAND}
    -D "EXPECTED=use-of-uninitialized-value" -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake"
    -- $<TARGET_FILE:sample_memory_undefined>)
endif()

# -------------------------------------------------------------------------------------------- Lint

if(NOT BLK_LINT)
  return()
endif()

find_program(CLANG_TIDY clang-tidy REQUIRED)
find_program(CLANG_FORMAT clang-format REQUIRED)
file(GLOB_RECURSE formatted CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/*.[ch]"
  "${PROJECT_SOURCE_DIR}/include/*.h" "${PROJECT_SOURCE_DIR}/modules/*.[ch]"
  "${PROJECT_SOURCE_DIR}/tests/*.[ch]" "${PROJECT_SOURCE_DIR}/tools/*.[ch]"
  "${PROJECT_SOURCE_DIR}/examples/*.[ch]" "${PROJECT_SOURCE_DIR}/web/*.[ch]"
  "${PROJECT_SOURCE_DIR}/docs/guide/*.h"
  "${PROJECT_SOURCE_DIR}/bench/*.[ch]")
# The packages that Zig leaves in an example are of others.
list(FILTER formatted EXCLUDE REGEX "/examples/[^/]+/(zig-pkg|\\.zig-cache)/")
list(REMOVE_ITEM formatted "${PROJECT_SOURCE_DIR}/tests/samples/format.c")
add_custom_target(format COMMAND ${CLANG_FORMAT} -i ${formatted} VERBATIM)
add_test(NAME format COMMAND ${CLANG_FORMAT} --dry-run --Werror ${formatted})

set(lint_flags -std=c11 "-I${PROJECT_SOURCE_DIR}/include" "-I${PROJECT_SOURCE_DIR}/src"
  "-I${PROJECT_SOURCE_DIR}/grammars" "-I${PROJECT_SOURCE_DIR}/tests"
  "-I${PROJECT_SOURCE_DIR}/tools/tidy" "-I${PROJECT_SOURCE_DIR}/tools/promise" "-I${PROJECT_SOURCE_DIR}/tools/json" -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE
  "-DTEST_UNICODE_FOLDER=\"${unicode_folder}\"" "-DTEST_PARITY_FOLDER=\"${parity_folder}\""
  "-DTEST_SOURCE_FOLDER=\"${PROJECT_SOURCE_DIR}\"" "-DTEST_UNICODE_TESTS=\"${unicode_tests_folder}\"")
if(APPLE)
  list(APPEND lint_flags -D_DARWIN_C_SOURCE) # As the programs have it.
endif()
# These include the sources of tree-sitter, so they are only read if its module is built.
set(module_flags -DBLK_TS_NAMES "-I${PROJECT_SOURCE_DIR}/modules" -include
  "${PROJECT_SOURCE_DIR}/modules/treesitter/names.h" "-DBLK_TS_LANGUAGE=c"
  "-DTEST_QUERIES_FOLDER=\"${PROJECT_SOURCE_DIR}/modules/treesitter/queries\""
  -isystem "${tree_sitter_folder}/exact/lib/include"
  -isystem "${tree_sitter_folder}/exact/lib/src")
# A file is read again only if it changed, or something that it includes, so all of them are looked at
# each time and only the first one is slow.
function(blinky_lint path)
  string(MAKE_C_IDENTIFIER "${path}" name)
  set(stamp "${PROJECT_BINARY_DIR}/lint/${name}")
  set(file "${PROJECT_SOURCE_DIR}/${path}")
  add_custom_command(OUTPUT "${stamp}"
    COMMAND ${CMAKE_C_COMPILER} ${ARGN} -MM -MT "${stamp}" -MF "${stamp}.d" "${file}"
    COMMAND ${CLANG_TIDY} --quiet "${file}" -- ${ARGN}
    COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
    DEPENDS "${file}" "${PROJECT_SOURCE_DIR}/.clang-tidy" DEPFILE "${stamp}.d"
    COMMENT "Lint ${path}" VERBATIM)
  set_property(GLOBAL APPEND PROPERTY BLINKY_LINTED "${stamp}")
endfunction()
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/lint")
foreach(file IN LISTS formatted)
  file(RELATIVE_PATH path "${PROJECT_SOURCE_DIR}" "${file}")
  if(path MATCHES "^((modules|tests)/treesitter/.*|bench/treesitter)\\.c$")
    if(BLK_TREE_SITTER)
      blinky_lint("${path}" ${lint_flags} ${module_flags})
    endif()
    continue()
  endif()
  if(path MATCHES "^(modules|tests)/(growth|large|lsp|simulator|together|vim)/.*\\.c$")
    blinky_lint("${path}" ${lint_flags} "-I${PROJECT_SOURCE_DIR}/modules")
    continue()
  endif()
  if(path MATCHES "^web/(bytes|memory)\\.c$")
    # What only a module has.
    blinky_lint("${path}" ${lint_flags}
      "-I${PROJECT_SOURCE_DIR}" --target=wasm32-unknown-unknown -ffreestanding -mbulk-memory)
    continue()
  endif()
  if(path MATCHES "^(web|tests/web)/.*\\.c$")
    blinky_lint("${path}" ${lint_flags}
      "-I${PROJECT_SOURCE_DIR}")
    continue()
  endif()
  if(path MATCHES "\\.c$" AND NOT path MATCHES "^tests/(samples|outside)/")
    blinky_lint("${path}" ${lint_flags})
  endif()
endforeach()
get_property(linted GLOBAL PROPERTY BLINKY_LINTED)
add_custom_target(lint DEPENDS ${linted})
# It has the computer for itself, as `ninja` does not know of the other tests.
cmake_host_system_information(RESULT lint_jobs QUERY NUMBER_OF_LOGICAL_CORES)
add_test(NAME lint COMMAND ${CMAKE_COMMAND} --build "${PROJECT_BINARY_DIR}" --target lint
  -j ${lint_jobs} -- -k 0)
set_tests_properties(lint PROPERTIES PROCESSORS ${lint_jobs} TIMEOUT 3600 RESOURCE_LOCK build)

# Recursion between two files is only seen when they are one.
set(joined "${PROJECT_BINARY_DIR}/joined.c")
set(text "")
foreach(source IN LISTS blinky_sources)
  string(APPEND text "#include \"${PROJECT_SOURCE_DIR}/${source}\"\n")
endforeach()
file(WRITE "${joined}" "${text}")
add_test(NAME recursion COMMAND ${CLANG_TIDY} --quiet "--checks=-*,misc-no-recursion"
  "--header-filter=.*" "${joined}" -- ${lint_flags})
# The plain builds are of gcc, and the ones of clang have sanitizers, so nobody else looks at what an
# optimizing clang needs from the outside: it writes some calls of C as others.
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  get_target_property(library_options blinky COMPILE_OPTIONS)
  add_test(NAME symbols_optimized_build COMMAND ${CMAKE_C_COMPILER} -std=c11 -O2 -w
    -fvisibility=hidden ${library_options} -fno-sanitize=all
    "-I${PROJECT_SOURCE_DIR}/include" "-I${PROJECT_SOURCE_DIR}/src"
    -c "${joined}" -o "${PROJECT_BINARY_DIR}/joined.o")
  set_tests_properties(symbols_optimized_build PROPERTIES FIXTURES_SETUP symbols_optimized
    TIMEOUT 120)
  add_test(NAME symbols_optimized COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
    -D "LIBRARY=${PROJECT_BINARY_DIR}/joined.o"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_symbols.cmake")
  set_tests_properties(symbols_optimized PROPERTIES FIXTURES_REQUIRED symbols_optimized)
endif()
# A module goes with the core, so its names cannot be the ones of the core either.
foreach(module IN ITEMS large lsp together vim)
  file(GLOB module_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/modules/${module}/*.c")
  set(module_text "${text}")
  foreach(file IN LISTS module_files)
    string(APPEND module_text "#include \"${file}\"\n")
  endforeach()
  file(WRITE "${PROJECT_BINARY_DIR}/joined_${module}.c" "${module_text}")
  add_test(NAME recursion_${module} COMMAND ${CLANG_TIDY} --quiet
    "--checks=-*,misc-no-recursion" "--header-filter=.*" "${PROJECT_BINARY_DIR}/joined_${module}.c"
    -- ${lint_flags} "-I${PROJECT_SOURCE_DIR}/modules")
endforeach()

# Each rule of the compiler and of clang-tidy, against a file that breaks it.
function(blinky_sample name expected)
  add_test(NAME sample_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${ARGN})
endfunction()
function(blinky_sample_lint name expected)
  blinky_sample(${name} ${expected} ${CLANG_TIDY} --quiet
    "${PROJECT_SOURCE_DIR}/tests/samples/${name}.c" -- ${lint_flags})
endfunction()
blinky_sample_lint(function_size readability-function-size)
blinky_sample_lint(memory_compared bugprone-suspicious-memory-comparison)
blinky_sample_lint(naming readability-identifier-naming)
blinky_sample_lint(recursion misc-no-recursion)
blinky_sample_lint(result_ignored bugprone-unused-return-value)
blinky_sample_lint(include_missing misc-include-cleaner)
blinky_sample(array_variable -Wvla ${CMAKE_C_COMPILER} -std=c11 -Weverything -Werror -c
  "${PROJECT_SOURCE_DIR}/tests/samples/array_variable.c" -o "${PROJECT_BINARY_DIR}/sample.o")
blinky_sample(lines_as_bytes incompatible-pointer-types ${CMAKE_C_COMPILER} -std=c11 -Werror
  "-I${PROJECT_SOURCE_DIR}/include" -c "${PROJECT_SOURCE_DIR}/tests/samples/lines_as_bytes.c"
  -o "${PROJECT_BINARY_DIR}/sample_lines.o")
blinky_sample(format clang-format-violations ${CLANG_FORMAT} --dry-run --Werror
  "${PROJECT_SOURCE_DIR}/tests/samples/format.c")

# The errors of memory that an arena or a list of free places could hide from AddressSanitizer.
if(BLK_SANITIZERS MATCHES "address")
  foreach(name IN ITEMS anchor_released mark_released past_end)
    blinky_program(sample_memory_${name} tests/samples/memory_${name}.c)
    blinky_sample(memory_${name} use-after-poison $<TARGET_FILE:sample_memory_${name}>)
  endforeach()
  target_sources(sample_memory_anchor_released PRIVATE tests/text/app.c tests/test.c)
  blinky_program(sample_memory_free_place tests/samples/memory_free_place.c tests/text/app.c
    tests/test.c)
  foreach(structure IN ITEMS names tokens lines brackets snakes)
    blinky_sample(memory_free_${structure} use-after-poison
      $<TARGET_FILE:sample_memory_free_place> ${structure})
  endforeach()
  blinky_program(sample_memory_large_released tests/samples/memory_large_released.c
    tests/text/app.c tests/test.c)
  target_include_directories(sample_memory_large_released PRIVATE modules)
  target_link_libraries(sample_memory_large_released PRIVATE blinky_large)
  foreach(mistake IN ITEMS released past_text)
    blinky_sample(memory_large_${mistake} use-after-poison
      $<TARGET_FILE:sample_memory_large_released> ${mistake})
  endforeach()
endif()
