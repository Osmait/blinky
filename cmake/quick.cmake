# What changed, checked while working: some two minutes, and not the half hour of `cmake/ci.cmake`,
# which is still run at the end.
#
# - gcc, optimized and with assertions: everything is built, and every test runs but the ones that
#   build the package again.
# - gcc in 32 bits: the library and its modules are built, for the warnings of a small `size_t`.
# - clang with sanitizers: the tests of the folders that changed, and the lint of the files that
#   changed. Building all of it takes minutes, and that is what `ci.cmake` is for.
# - The package for the web, and the web site, if something of them changed.
#
# With AREA it is only the sanitizers over the tests of those folders, changed or not, and the lint:
# what is asked after every change.
#
# Usage: cmake [-D SINCE=origin/main] [-D AREA=vim,edit] [-D JOBS=8] -P cmake/quick.cmake
cmake_minimum_required(VERSION 3.25)
cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH root)
cmake_path(GET CMAKE_COMMAND PARENT_PATH programs)
if(NOT DEFINED SINCE)
  set(SINCE origin/main)
endif()
if(NOT DEFINED JOBS)
  # The computer is still good for something else.
  cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
  math(EXPR JOBS "(${cores} * 2 + 2) / 3")
endif()

function(git result)
  execute_process(COMMAND git ${ARGN} WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE output
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  string(REPLACE "\n" ";" output "${output}")
  set(${result} "${output}" PARENT_SCOPE)
endfunction()

# One step. Its output is only shown if it fails, and then nothing else runs.
function(step name)
  string(TIMESTAMP start "%s")
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${root}" RESULT_VARIABLE result
    OUTPUT_VARIABLE output ERROR_VARIABLE output)
  string(TIMESTAMP end "%s")
  math(EXPR seconds "${end} - ${start}")
  if(NOT result EQUAL 0)
    message("${output}")
    list(JOIN ARGN " " command)
    message(FATAL_ERROR "${name} failed. To repeat it: ${command}")
  endif()
  message(STATUS "${name}: ${seconds} s")
  # What was skipped was not checked, so it is said.
  string(REGEX MATCHALL "[A-Za-z0-9_]+ \\(Skipped\\)" skipped "${output}")
  foreach(test IN LISTS skipped)
    message(STATUS "  ${test}")
  endforeach()
endfunction()

function(configure preset)
  step("${preset}, configure" "${CMAKE_COMMAND}" --preset ${preset})
endfunction()

git(base merge-base HEAD "${SINCE}")
git(changed diff --name-only --diff-filter=d ${base})
git(new ls-files --others --exclude-standard)
list(APPEND changed ${new})
if(NOT changed AND NOT DEFINED AREA)
  message(STATUS "Nothing changed since ${SINCE}")
  return()
endif()
set(areas "")
set(linted "")
set(has_web FALSE)
foreach(file IN LISTS changed)
  if(file MATCHES "^(src|modules|tests)/([a-z]+)/")
    list(APPEND areas ${CMAKE_MATCH_2})
  endif()
  if(file MATCHES "^(web|examples/web|tests/web|site)/" OR file STREQUAL "docs/guide/web.md")
    set(has_web TRUE)
  endif()
  if(file MATCHES "\\.c$")
    string(MAKE_C_IDENTIFIER "${file}" name)
    list(APPEND linted "${name}")
  endif()
endforeach()
list(REMOVE_DUPLICATES areas)
list(LENGTH changed count)
message(STATUS "${count} files changed since ${SINCE}")

if(DEFINED AREA)
  string(REPLACE "," ";" areas "${AREA}")
else()
  configure(gcc)
  step("gcc, build" "${CMAKE_COMMAND}" --build build/gcc -j ${JOBS} -- -k 0)
  step("gcc, every test" "${programs}/ctest" --test-dir build/gcc -j ${JOBS} --output-on-failure
    -LE packaging)

  configure(gcc32)
  step("gcc32, build the library" "${CMAKE_COMMAND}" --build build/gcc32 -j ${JOBS}
    --target libraries -- -k 0)
endif()

configure(check)
include("${root}/build/check/areas.cmake")
set(tests "")
foreach(area IN LISTS areas)
  if(DEFINED AREA AND NOT DEFINED area_${area})
    message(FATAL_ERROR "No test is of the area '${area}'")
  endif()
  list(APPEND tests ${area_${area}})
endforeach()
if(tests)
  step("check, build the tests of ${areas}" "${CMAKE_COMMAND}" --build build/check -j ${JOBS}
    --target ${tests})
endif()
list(JOIN tests "|" pattern)
step("check, the tests of ${areas}" "${programs}/ctest" --test-dir build/check -j ${JOBS}
  --output-on-failure -R "^(format|fixes|uncalled|called|recursion.*|(${pattern})(_[0-9]+)?)$")
step("check, build tidy" "${CMAKE_COMMAND}" --build build/check --target tidy)
step("check, tidy" "${programs}/ctest" --test-dir build/check --output-on-failure -R "^tidy$")
# The files that no lint reads, such as the samples, have no target.
execute_process(COMMAND "${CMAKE_COMMAND}" --build build/check --target help
  WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE known)
set(targets "")
foreach(name IN LISTS linted)
  if(EXISTS "${root}/build/check/lint" AND known MATCHES "lint/${name}:")
    list(APPEND targets "lint/${name}")
  endif()
endforeach()
if(targets)
  step("check, lint" "${CMAKE_COMMAND}" --build build/check -j ${JOBS} --target ${targets}
    -- -k 0)
endif()

if(has_web)
  step("wasm" "${CMAKE_COMMAND}" --workflow --preset wasm)
endif()
foreach(build IN ITEMS gcc check)
  if(NOT DEFINED AREA OR build STREQUAL "check")
    execute_process(COMMAND "${CMAKE_COMMAND}" -D "BUILD=${root}/build/${build}"
      -P "${root}/cmake/times.cmake")
  endif()
endforeach()
message(STATUS "What changed passes. At the end: cmake -P cmake/ci.cmake")
