# What is too long for a change, in this computer: GitHub runs none of it.
#
# - Each fuzzer for much longer. What a run finds new is where the next one starts, and an input
#   that fails stays in build/fuzz/.
# - Cases that nobody has seen, compared with Monaco and Neovim: `compare.cmake`.
# - Every pair of actions of the simulator, with other seeds.
# - The rules of every command, over other texts and cursors.
# - What each command costs with four times as much of everything: `growth_sweep`.
# - The tests of the example of the window, which no preset builds: `window.cmake`.
#
# Usage: cmake [-D SECONDS=480] [-D SEED=20261227] -P cmake/night.cmake
#
# SEED is the date if it is not given. What fails, and what could not be tried, is said at the end,
# and the rest goes on.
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
if(NOT DEFINED SEED)
  string(TIMESTAMP SEED "%Y%m%d")
endif()
set(failed "")
set(skipped "")

# These go one after another, before the fuzzers, which take every thread.
function(run_long name)
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${root}" RESULT_VARIABLE long_result
    OUTPUT_VARIABLE output ERROR_VARIABLE errors ECHO_OUTPUT_VARIABLE ECHO_ERROR_VARIABLE)
  if(NOT long_result EQUAL 0)
    set(failed "${failed}\n  ${name}" PARENT_SCOPE)
  endif()
  string(REGEX MATCHALL "[^\n]*SKIPPED" found "${output}${errors}")
  list(LENGTH found count)
  if(count GREATER 0)
    set(skipped "${skipped}\n  ${name}: ${count}" PARENT_SCOPE)
  endif()
endfunction()
run_step("${CMAKE_COMMAND}" --preset gcc)
run_step("${CMAKE_COMMAND}" --build --preset gcc)
run_long("what Monaco and Neovim do" "${CMAKE_COMMAND}" -D SEED=${SEED} -P cmake/compare.cmake)
run_long("the pairs of actions" build/gcc/simulator --pairs 40 --failures 12 ${SEED})
run_long("the rules of every command" build/gcc/every_command_test
  tests/known/commands.txt 0 1 20000 ${SEED})
run_long("what each command costs" build/gcc/growth_sweep
  tests/known/costs.txt 0 1)
run_long("the example of the window" "${CMAKE_COMMAND}" -P cmake/window.cmake)

execute_process(COMMAND "${folder}/ctest" --preset fuzz WORKING_DIRECTORY "${root}"
  RESULT_VARIABLE result)
# The preset goes back to the ten seconds of a change.
run_step("${CMAKE_COMMAND}" --preset fuzz -D BLK_FUZZ_SECONDS=10)
if(NOT result EQUAL 0)
  file(GLOB found "${root}/build/fuzz/crash-*" "${root}/build/fuzz/timeout-*"
    "${root}/build/fuzz/oom-*" "${root}/build/fuzz/leak-*")
  list(JOIN found "\n    " found)
  string(APPEND failed "\n  a fuzzer. Give one of these to it, to see it again:\n    ${found}")
endif()
# A night that did not look is not one that found nothing.
if(skipped)
  message(NOTICE "These were skipped, and each one says why above:${skipped}")
endif()
if(failed)
  message(FATAL_ERROR "The night of ${SEED} found something in:${failed}")
endif()
message(STATUS "The night of ${SEED} found nothing")
