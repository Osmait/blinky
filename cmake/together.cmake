# The tests of the module `blinky_together`.
if(BLK_SANITIZERS MATCHES "fuzzer")
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  function(blinky_together_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_together)
  endfunction()
  blinky_together_test(together_runs_test tests/together/runs_test.c)
  blinky_together_test(together_wire_test tests/together/wire_test.c)

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME together_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_together>)
  endif()
endif()
