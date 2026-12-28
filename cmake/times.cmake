# Says which tests take more than half of the time that they may, by what CTest wrote of their last
# runs. One of those fails in a computer that is doing something else, and that looks like an error
# of the code. What it needs is more parts, as `blinky_test_split` does, and not a longer limit.
#
# It is not an error, as another computer has other times: `quick.cmake` and `ci.cmake` say it and go
# on. With STRICT it is one.
#
# Usage: cmake -D BUILD=build/check [-D STRICT=1] -P cmake/times.cmake
cmake_minimum_required(VERSION 3.25)
if(NOT EXISTS "${BUILD}/Testing/Temporary/CTestCostData.txt")
  message(STATUS "SKIPPED: no test has run in ${BUILD}")
  return()
endif()
file(STRINGS "${BUILD}/CTestTestfile.cmake" lines REGEX "^set_tests_properties.* TIMEOUT \"")
foreach(line IN LISTS lines)
  if(line MATCHES "^set_tests_properties\\(\"?([^ \"]+)\"? .* TIMEOUT \"([0-9]+)\"")
    set(limit_${CMAKE_MATCH_1} ${CMAKE_MATCH_2})
  endif()
endforeach()
file(STRINGS "${BUILD}/Testing/Temporary/CTestCostData.txt" lines REGEX "^[^ ]+ [0-9]+ [0-9.]+$")
if(NOT lines)
  message(FATAL_ERROR "${BUILD} has no times that can be read")
endif()
set(slow "")
foreach(line IN LISTS lines)
  string(REGEX MATCH "^([^ ]+) [0-9]+ ([0-9]+)" found "${line}")
  set(name "${CMAKE_MATCH_1}")
  set(seconds "${CMAKE_MATCH_2}")
  if(DEFINED limit_${name})
    math(EXPR twice "${seconds} * 2")
    if(twice GREATER limit_${name})
      string(APPEND slow "\n  ${name}: ${seconds} s of ${limit_${name}}")
    endif()
  endif()
endforeach()
if(slow)
  set(how NOTICE)
  if(STRICT)
    set(how FATAL_ERROR)
  endif()
  message(${how} "Close to their limit in ${BUILD}, so give them more parts:${slow}")
endif()
