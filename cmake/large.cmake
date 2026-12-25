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
  blinky_large_test(large_module_test tests/large/module_test.c tests/text/app.c)
  blinky_large_test(large_pages_test tests/large/pages_test.c)
  blinky_large_test(large_window_test tests/large/window_test.c tests/large/model.c
    tests/large/world.c tests/text/app.c)
  blinky_test_split(large_window_test 4)

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME large_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_large>)
  endif()
endif()
