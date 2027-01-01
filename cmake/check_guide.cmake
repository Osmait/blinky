# Runs the program of a page of the guide, and compares what it prints with what the page says.
#
# Usage: cmake -D PROGRAM=guide_start -D GUIDE=guide -D PAGE=docs/guide/start.md -D FOLDER=dir
#   -P cmake/check_guide.cmake
#
# `-D INTERPRETER=python3 -D LANGUAGE=python` takes the code out of the page too, for a language that
# is not compiled.
cmake_minimum_required(VERSION 3.25)
file(MAKE_DIRECTORY "${FOLDER}")
get_filename_component(name "${PROGRAM}" NAME)
set(wanted_file "${FOLDER}/${name}.wanted")
execute_process(COMMAND "${GUIDE}" output "${PAGE}" "${wanted_file}" COMMAND_ERROR_IS_FATAL ANY)
if(DEFINED LANGUAGE)
  execute_process(COMMAND "${GUIDE}" ${LANGUAGE} "${PAGE}" "${PROGRAM}" COMMAND_ERROR_IS_FATAL ANY)
endif()
execute_process(COMMAND ${INTERPRETER} "${PROGRAM}" WORKING_DIRECTORY "${FOLDER}"
  OUTPUT_VARIABLE given ERROR_VARIABLE given_error RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The code of ${PAGE} failed: ${result}\n${given}${given_error}")
endif()
file(READ "${wanted_file}" wanted)
if(NOT given STREQUAL wanted)
  message(FATAL_ERROR "${PAGE} says that its code prints this:\n${wanted}\nAnd it prints:\n${given}")
endif()
