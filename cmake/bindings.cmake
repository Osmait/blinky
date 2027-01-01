# What the packages of other languages have from the headers is written by a tool. The target
# `bindings_write` writes it, and the test says whether somebody forgot to build it.
# A tool, as the ones of `cmake/tools.cmake`, which WebAssembly does not have.
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  return()
endif()
blinky_program(bindings tools/bindings/main.c tools/bindings/kotlin.c tools/bindings/lists.c
  tools/bindings/python.c tools/bindings/read.c)
target_include_directories(bindings PRIVATE tools/bindings)
set(bindings_folders "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}")
add_custom_target(bindings_write COMMAND bindings ${bindings_folders} VERBATIM)
add_test(NAME bindings COMMAND bindings --check ${bindings_folders})
# A package without the files is as one with old ones.
add_test(NAME sample_bindings_old COMMAND ${CMAKE_COMMAND} -D "EXPECTED=it is not what the headers"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:bindings> --check
  "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/samples")
foreach(sample IN ITEMS "type:a type that is not known" "declaration:a declaration that")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  add_test(NAME sample_bindings_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:bindings> --check
    ${bindings_folders} "tests/samples/bindings_${name}.h")
  set_tests_properties(sample_bindings_${name} PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endforeach()
