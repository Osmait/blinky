# Each fuzzer for much longer than in a change, in this computer: GitHub runs none. What a run finds
# new is where the next one starts, and an input that fails stays in build/fuzz/.
#
# Usage: cmake [-D SECONDS=480] -P cmake/night.cmake
cmake_minimum_required(VERSION 3.25)
if(NOT DEFINED SECONDS)
  set(SECONDS 480)
endif()
if(NOT SECONDS MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "SECONDS is how long each fuzzer runs, and not '${SECONDS}'")
endif()
set(root "${CMAKE_CURRENT_LIST_DIR}/..")

function(run_step)
  execute_process(COMMAND ${ARGV} WORKING_DIRECTORY "${root}" RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    list(JOIN ARGV " " command)
    message(FATAL_ERROR "This failed: ${command}")
  endif()
endfunction()

run_step("${CMAKE_COMMAND}" --preset fuzz -D BLK_FUZZ_SECONDS=${SECONDS})
run_step("${CMAKE_COMMAND}" --build --preset fuzz)
get_filename_component(folder "${CMAKE_COMMAND}" DIRECTORY)
execute_process(COMMAND "${folder}/ctest" --preset fuzz WORKING_DIRECTORY "${root}"
  RESULT_VARIABLE result)
# The preset goes back to the ten seconds of a change.
run_step("${CMAKE_COMMAND}" --preset fuzz -D BLK_FUZZ_SECONDS=10)
if(NOT result EQUAL 0)
  file(GLOB found "${root}/build/fuzz/crash-*" "${root}/build/fuzz/timeout-*"
    "${root}/build/fuzz/oom-*" "${root}/build/fuzz/leak-*")
  list(JOIN found "\n  " found)
  message(FATAL_ERROR "A fuzzer failed. Give one of these to it, to see it again:\n  ${found}")
endif()
message(STATUS "No fuzzer failed")
