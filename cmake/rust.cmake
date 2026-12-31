# The crates of `rust/`. The raw declarations are written by a tool from the headers, and the test says whether
# somebody forgot to run it.
if(CMAKE_SYSTEM_NAME STREQUAL "Generic" OR BLK_SANITIZERS MATCHES "fuzzer")
  return()
endif()

blinky_program(rust_declarations tools/rust/header.c tools/rust/main.c tools/rust/types.c)
target_include_directories(rust_declarations PRIVATE tools/rust)
add_custom_target(rust_raw
  COMMAND rust_declarations "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/rust" VERBATIM)
add_test(NAME rust_declarations
  COMMAND rust_declarations --check "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/rust")
foreach(sample IN ITEMS "old:it is not what the headers say" "unknown:a type that is not known")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  add_test(NAME sample_rust_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:rust_declarations> --check
    "${PROJECT_SOURCE_DIR}/tests/samples/rust/${name}" "${PROJECT_SOURCE_DIR}/rust")
endforeach()

# One build is enough: the one that is as an app has it.
if(BLK_SANITIZERS OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin)$")
  return()
endif()
# In the computer of a person, without cargo the tests are skipped and say so. In CI it is an error.
find_program(BLK_CARGO cargo)
if(NOT BLK_CARGO AND DEFINED ENV{CI})
  message(FATAL_ERROR "There is no cargo here")
endif()
foreach(part IN ITEMS test lint doc package guide)
  if(BLK_CARGO)
    add_test(NAME rust_${part} COMMAND ${CMAKE_COMMAND} -D "DO=${part}" -D "CARGO=${BLK_CARGO}"
      -D "ROOT=${PROJECT_SOURCE_DIR}" -D "FOLDER=${PROJECT_BINARY_DIR}/rust"
      -D "GUIDE=$<TARGET_FILE:guide>" -P "${PROJECT_SOURCE_DIR}/cmake/check_rust.cmake")
  else()
    add_test(NAME rust_${part} COMMAND ${CMAKE_COMMAND} -E echo "SKIPPED: there is no cargo")
  endif()
  # They share what they compile, and each one takes several processors by itself.
  set_tests_properties(rust_${part} PROPERTIES TIMEOUT 900 RESOURCE_LOCK cargo PROCESSORS 4
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
endforeach()
