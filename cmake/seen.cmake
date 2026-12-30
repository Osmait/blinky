# Which strange situations the tests that try by chance get to: `src/base/seen.h`. A generator is a
# program with a model, or one of these. The test `seen` runs them if it runs alone.
function(blinky_seen)
  get_property(programs GLOBAL PROPERTY BLINKY_GENERATORS)
  list(APPEND programs simulator_test simulator_pairs vim_random_test every_command_test
    api_any_command_test api_room_each_test together_any_message_test together_editors_test)
  list(JOIN programs "|" pattern)
  set(folder "${PROJECT_BINARY_DIR}/seen")
  file(MAKE_DIRECTORY "${folder}")
  get_property(tests DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY TESTS)
  set(names "")
  foreach(test IN LISTS tests)
    if(test MATCHES "^(${pattern})(_[0-9]+)?$")
      set_property(TEST ${test} APPEND PROPERTY ENVIRONMENT "BLINKY_SEEN=${folder}/${test}.txt")
      set_property(TEST ${test} APPEND PROPERTY FIXTURES_SETUP generators)
      list(APPEND names ${test})
    endif()
  endforeach()
  # What a test that is no more got to does not count.
  file(GLOB files RELATIVE "${folder}" "${folder}/*.txt")
  foreach(file IN LISTS files)
    string(REGEX REPLACE "\\.txt$" "" name "${file}")
    if(NOT name IN_LIST names)
      file(REMOVE "${folder}/${file}")
    endif()
  endforeach()
  list(JOIN names "\n" names)
  file(WRITE "${folder}/generators" "${names}\n")
  add_test(NAME seen COMMAND ${CMAKE_COMMAND} -D "ROOT=${PROJECT_SOURCE_DIR}" -D "SEEN=${folder}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_seen.cmake")
  set_tests_properties(seen PROPERTIES FIXTURES_REQUIRED generators)
endfunction()
if(BLK_SANITIZERS MATCHES "address" AND NOT BLK_SANITIZERS MATCHES "fuzzer")
  cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL blinky_seen)
endif()
foreach(sample IN ITEMS "never:is reached by no generator" "now:is reached now" "twice:in 2 places")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  add_test(NAME sample_seen_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
    -D "ROOT=${PROJECT_SOURCE_DIR}/tests/samples/seen/${name}"
    -D "SEEN=${PROJECT_SOURCE_DIR}/tests/samples/seen/${name}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_seen.cmake")
endforeach()
