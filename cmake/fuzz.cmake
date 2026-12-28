# Looks for errors by chance for a while: the fuzzers, and the simulator with seeds that nobody used.
# After changing something that they reach, as the ten seconds of the preset `fuzz` are only enough to
# see that a fuzzer still works. `night.cmake` does it for much longer.
#
# Usage: cmake [-D SECONDS=60] [-D ONLY=vim_fuzz|simulator] [-D SEED=…] [-D JOBS=8] -P cmake/fuzz.cmake
#
# ONLY is a pattern with whole names. What a run finds new is where the next one starts, and an input
# that fails stays in build/fuzz/. SEED is the time if it is not given: the simulator says the seed
# of what fails, and how to repeat it.
cmake_minimum_required(VERSION 3.25)
cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH root)
cmake_path(GET CMAKE_COMMAND PARENT_PATH programs)
foreach(number IN ITEMS "SECONDS:60" "JOBS:")
  string(REGEX REPLACE ":.*" "" name "${number}")
  string(REGEX REPLACE ".*:" "" usual "${number}")
  if(NOT DEFINED ${name})
    set(${name} "${usual}")
  elseif(NOT ${name} MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "${name} is a number, and not '${${name}}'")
  endif()
endforeach()
if(NOT JOBS)
  cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
  math(EXPR JOBS "(${cores} * 2 + 2) / 3")
endif()
if(NOT DEFINED ONLY)
  set(ONLY ".*")
endif()
if(NOT DEFINED SEED)
  string(TIMESTAMP SEED "%s")
endif()

function(run_step)
  execute_process(COMMAND ${ARGV} WORKING_DIRECTORY "${root}" RESULT_VARIABLE result
    OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    list(JOIN ARGV " " command)
    message(FATAL_ERROR "${output}\nThis failed: ${command}")
  endif()
endfunction()

set(failed "")
set(tried 0)
# What failed another day is not of this one.
file(GLOB before "${root}/build/fuzz/crash-*" "${root}/build/fuzz/timeout-*"
  "${root}/build/fuzz/oom-*" "${root}/build/fuzz/leak-*")

if("simulator" MATCHES "^(${ONLY})$")
  run_step("${CMAKE_COMMAND}" --preset check)
  run_step("${CMAKE_COMMAND}" --build build/check -j ${JOBS} --target simulator)
  message(STATUS "simulator: ${SECONDS} s from the seed ${SEED}")
  execute_process(COMMAND build/check/simulator --seconds ${SECONDS} --count 1000000 ${SEED}
    WORKING_DIRECTORY "${root}" RESULT_VARIABLE result)
  math(EXPR tried "${tried} + 1")
  if(NOT result EQUAL 0)
    string(APPEND failed "\n  simulator, from the seed ${SEED}")
  endif()
endif()

run_step("${CMAKE_COMMAND}" --preset fuzz -D BLK_FUZZ_SECONDS=${SECONDS})
execute_process(COMMAND "${programs}/ctest" --preset fuzz -N -R "^(${ONLY})$"
  WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE listed)
string(REGEX MATCHALL "Test +#[0-9]+: [a-z0-9_]+" fuzzers "${listed}")
list(TRANSFORM fuzzers REPLACE "^.*: " "")
if(fuzzers)
  list(LENGTH fuzzers count)
  math(EXPR tried "${tried} + ${count}")
  run_step("${CMAKE_COMMAND}" --build build/fuzz -j ${JOBS} --target ${fuzzers})
  message(STATUS "${count} fuzzers, ${SECONDS} s each")
  execute_process(COMMAND "${programs}/ctest" --test-dir build/fuzz -j ${JOBS} --output-on-failure
    -R "^(${ONLY})$" WORKING_DIRECTORY "${root}" RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    file(GLOB found "${root}/build/fuzz/crash-*" "${root}/build/fuzz/timeout-*"
      "${root}/build/fuzz/oom-*" "${root}/build/fuzz/leak-*")
    list(REMOVE_ITEM found ${before})
    list(JOIN found "\n    " found)
    string(APPEND failed "\n  a fuzzer. Give one of these to it, to see it again:\n    ${found}")
  endif()
endif()
# The preset goes back to the ten seconds of a change.
run_step("${CMAKE_COMMAND}" --preset fuzz -D BLK_FUZZ_SECONDS=10)
if(tried EQUAL 0)
  message(FATAL_ERROR "There is neither a fuzzer nor a simulator with the name '${ONLY}'")
endif()
if(failed)
  message(FATAL_ERROR "Something was found by:${failed}")
endif()
message(STATUS "Nothing was found")
