# Runs the command of `README.md` that builds an app with nothing but a compiler, as it is written
# there, and looks at what the app prints.
#
# Usage: cmake -D COMPILER=cc -D FLAGS= -D GUIDE=guide -D ROOT=folder -D PAGE=README.md
#   -D FOLDER=dir -P cmake/check_readme.cmake
cmake_minimum_required(VERSION 3.25)
file(STRINGS "${PAGE}" commands REGEX "^cc ")
list(LENGTH commands count)
if(NOT count EQUAL 1)
  message(FATAL_ERROR "${PAGE} has ${count} commands that start with `cc`, and not one")
endif()

# A folder as the one of a person: the program, and the repository beside it as `blinky`.
file(REMOVE_RECURSE "${FOLDER}")
file(MAKE_DIRECTORY "${FOLDER}")
file(CREATE_LINK "${ROOT}" "${FOLDER}/blinky" SYMBOLIC)
execute_process(COMMAND "${GUIDE}" c "${PAGE}" "${FOLDER}/app.c" COMMAND_ERROR_IS_FATAL ANY)

# The words of the command, with the names that a shell would put for each `*`.
separate_arguments(words UNIX_COMMAND "${commands}")
list(POP_FRONT words)
separate_arguments(command UNIX_COMMAND "${FLAGS}")
list(PREPEND command "${COMPILER}")
foreach(word IN LISTS words)
  if(word MATCHES "[*]")
    file(GLOB word RELATIVE "${FOLDER}" "${FOLDER}/${word}")
  endif()
  list(APPEND command ${word})
endforeach()
execute_process(COMMAND ${command} WORKING_DIRECTORY "${FOLDER}" RESULT_VARIABLE result
  OUTPUT_VARIABLE output ERROR_VARIABLE output)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The command of ${PAGE} fails:\n${commands}\n${output}")
endif()
execute_process(COMMAND ${CMAKE_COMMAND} -D "PROGRAM=${FOLDER}/app" -D "GUIDE=${GUIDE}"
  -D "PAGE=${PAGE}" -D "FOLDER=${FOLDER}" -P "${ROOT}/cmake/check_guide.cmake"
  COMMAND_ERROR_IS_FATAL ANY)
