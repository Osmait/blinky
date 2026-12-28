# What the library contains, and what no compiler looks at.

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
add_test(NAME sample_times COMMAND ${CMAKE_COMMAND}
  -D "EXPECTED=so give them more parts: slow_test: 41 s of 60 "
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND} -D STRICT=1
  -D "BUILD=${PROJECT_SOURCE_DIR}/tests/samples/times" -P "${PROJECT_SOURCE_DIR}/cmake/times.cmake")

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
