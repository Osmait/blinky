# What was recorded from Monaco, played here.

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
blinky_program(cursor_replay tests/parity/cursor_replay.c tests/parity/cursor_play.c
  tests/parity/cursor_commands.c tests/parity/cursor_models.c tests/parity/cursor_editors.c
  tests/parity/cursor_steps.c tests/parity/cursor_features.c tests/parity/replay_view.c
  tests/parity/grammar_record.c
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
