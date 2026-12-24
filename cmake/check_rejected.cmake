# Runs a command that must fail and must say why. A check that never fails checks nothing.
#
# Usage: cmake -D EXPECTED=text -P cmake/check_rejected.cmake -- command arguments...
cmake_minimum_required(VERSION 3.25)
set(separator FALSE)
foreach(index RANGE ${CMAKE_ARGC})
  if(separator AND index LESS CMAKE_ARGC)
    list(APPEND command "${CMAKE_ARGV${index}}")
  elseif("${CMAKE_ARGV${index}}" STREQUAL "--")
    set(separator TRUE)
  endif()
endforeach()

execute_process(COMMAND ${command} OUTPUT_VARIABLE output ERROR_VARIABLE output_error
  RESULT_VARIABLE result)
string(FIND "${output}${output_error}" "${EXPECTED}" position)
if(result EQUAL 0)
  message(FATAL_ERROR "This had to fail, and it passed:\n${command}")
elseif(position EQUAL -1)
  message(FATAL_ERROR "It failed without saying '${EXPECTED}':\n${output}${output_error}")
endif()
