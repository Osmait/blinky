# The tests of the module `blinky_together`.
if(BLK_SANITIZERS MATCHES "fuzzer")
  blinky_fuzzer(together_network_fuzz BYTES 2048 tests/together/network_fuzz.c
    tests/together/network.c tests/together/letters_model.c tests/text/app.c)
  target_include_directories(together_network_fuzz PRIVATE modules)
  target_link_libraries(together_network_fuzz PRIVATE blinky_together)
  blinky_fuzzer(together_message_fuzz BYTES 2048 tests/together/message_fuzz.c tests/text/app.c)
  target_link_libraries(together_message_fuzz PRIVATE blinky_together)
  blinky_fuzzer(together_any_message_fuzz BYTES 1024 tests/together/any_message_fuzz.c
    tests/together/any_message.c tests/text/app.c)
  target_include_directories(together_any_message_fuzz PRIVATE modules)
  target_link_libraries(together_any_message_fuzz PRIVATE blinky_together)
  blinky_fuzzer(together_editors_fuzz BYTES 1024 tests/together/editors_fuzz.c
    tests/together/editors.c tests/together/steps.c tests/together/desk.c tests/text/app.c)
  target_link_libraries(together_editors_fuzz PRIVATE blinky_together blinky_grammars)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  function(blinky_together_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_together)
  endfunction()
  blinky_together_test(together_runs_test tests/together/runs_test.c)
  blinky_together_test(together_wire_test tests/together/wire_test.c)
  blinky_together_test(together_any_message_test tests/together/any_message_test.c
    tests/together/any_message.c tests/text/app.c)
  blinky_test_split(together_any_message_test 4 REPEATS)
  blinky_together_test(together_network_test tests/together/network_test.c
    tests/together/network.c tests/together/letters_model.c tests/text/app.c)
  blinky_test_split(together_network_test 3)
  blinky_together_test(together_editing_test tests/together/editing_test.c tests/together/desk.c
    tests/text/app.c)
  blinky_together_test(together_editors_test tests/together/editors_test.c
    tests/together/editors.c tests/together/steps.c tests/together/desk.c tests/text/app.c)
  target_link_libraries(together_editors_test PRIVATE blinky_grammars)
  blinky_test_split(together_editors_test 2)
  blinky_together_test(together_accepting_test tests/together/accepting_test.c
    tests/together/steps.c tests/together/desk.c tests/text/app.c)
  target_link_libraries(together_accepting_test PRIVATE blinky_grammars)
  blinky_together_test(together_header_test tests/together/header_test.c
    tests/api/header_rows.c tests/api/header_names.c tests/text/app.c)
  blinky_together_test(together_module_test tests/together/module_test.c tests/text/app.c)
  blinky_together_test(together_vim_test tests/together/vim_test.c tests/vim/vim_world.c
    tests/text/app.c)
  target_link_libraries(together_vim_test PRIVATE blinky_vim)

  # The example, as an app that uses only the headers of `include/`. It fails if the texts differ.
  add_executable(blinky_together_example examples/together.c)
  target_link_libraries(blinky_together_example PRIVATE blinky_together blinky_warnings)
  add_test(NAME example_together COMMAND blinky_together_example)
  set_tests_properties(example_together PROPERTIES TIMEOUT 60 ENVIRONMENT "${sanitizer_environment}"
    PASS_REGULAR_EXPRESSION "\nBoth have the same text\\.\n")

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME together_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_together>)
  endif()
endif()
