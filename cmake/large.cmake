# The tests of the module `blinky_large`.
if(BLK_SANITIZERS MATCHES "fuzzer")
  blinky_fuzzer(large_fuzz BYTES 2048 tests/large/model_fuzz.c tests/large/model.c
    tests/large/world.c tests/text/app.c)
  target_include_directories(large_fuzz PRIVATE modules)
  target_link_libraries(large_fuzz PRIVATE blinky_large)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  function(blinky_large_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_large)
  endfunction()
  blinky_large_test(large_count_test tests/large/count_test.c)
  blinky_large_test(large_edits_test tests/large/edits_test.c tests/large/world.c
    tests/text/app.c)
  blinky_large_test(large_erase_test tests/large/erase_test.c tests/large/world.c
    tests/text/app.c)
  blinky_large_test(large_file_test tests/large/file_test.c tests/large/world.c
    tests/text/app.c)
  blinky_large_test(large_find_test tests/large/find_test.c tests/large/world.c
    tests/text/app.c)
  blinky_large_test(large_header_test tests/large/header_test.c tests/api/header_rows.c tests/api/header_names.c
    tests/text/app.c)
  blinky_large_test(large_memory_test tests/large/memory_test.c tests/text/app.c)
  blinky_large_test(large_module_test tests/large/module_test.c tests/text/app.c)
  blinky_large_test(large_pages_test tests/large/pages_test.c)
  blinky_large_test(large_undo_test tests/large/undo_test.c tests/large/world.c
    tests/text/app.c)
  blinky_large_test(large_window_test tests/large/window_test.c tests/large/model.c
    tests/large/world.c tests/text/app.c)
  blinky_test_split(large_window_test 4)

  # The example, as an app that uses only the headers of `include/`.
  add_executable(blinky_large_example examples/large.c examples/terminal_file.c
    examples/terminal_mode.c)
  target_link_libraries(blinky_large_example PRIVATE blinky_large blinky_warnings)
  # The size of a terminal is not of POSIX, and macOS hides what is not. A file of more than 2 GB
  # needs places of 64 bits, also in a system of 32.
  target_compile_definitions(blinky_large_example PRIVATE _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE
    _FILE_OFFSET_BITS=64 $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>)
  add_test(NAME example_large COMMAND ${CMAKE_COMMAND}
    -D "PROGRAM=$<TARGET_FILE:blinky_large_example>" -D "FOLDER=${saved_files}-large"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_large.cmake")
  add_test(NAME example_large_paste COMMAND ${CMAKE_COMMAND} -D PART=paste
    -D "PROGRAM=$<TARGET_FILE:blinky_large_example>"
    -D "FOLDER=${saved_files}-large-paste"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_large.cmake")
  set_tests_properties(example_large example_large_paste PROPERTIES TIMEOUT 300
    ENVIRONMENT "${sanitizer_environment}")
  blinky_program(example_large_test tests/examples/large_test.c tests/examples/terminal.c
    tests/test.c)
  # It writes a file of more than 4 GB.
  target_compile_definitions(example_large_test PRIVATE _FILE_OFFSET_BITS=64)
  # In parts that run at the same time, each one with its own folder.
  foreach(part RANGE 3)
    add_test(NAME example_large_screen_${part} COMMAND example_large_test
      $<TARGET_FILE:blinky_large_example> "${saved_files}-large-screen-${part}")
    set_tests_properties(example_large_screen_${part} PROPERTIES TIMEOUT 120
      ENVIRONMENT "BLINKY_TEST_CASES=${part}/4;${sanitizer_environment}")
  endforeach()

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME large_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_large>)
  endif()
endif()
