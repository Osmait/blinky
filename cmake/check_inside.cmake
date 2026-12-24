# Builds an app in C++ that has the source of Blinky as a folder of its own.
#
# Usage: cmake -D BUILD=folder -D SOURCE=folder -D COMPILER=cc -D COMPILER_CXX=c++ -D FLAGS=
#   -P cmake/check_inside.cmake
cmake_minimum_required(VERSION 3.25)
set(work "${BUILD}/inside")
file(REMOVE_RECURSE "${work}")
execute_process(COMMAND ${CMAKE_COMMAND} -G Ninja -S "${SOURCE}/tests/outside/inside" -B "${work}"
  "-DBLINKY=${SOURCE}" "-DCMAKE_C_COMPILER=${COMPILER}" "-DCMAKE_CXX_COMPILER=${COMPILER_CXX}"
  "-DCMAKE_C_FLAGS=${FLAGS}" "-DCMAKE_CXX_FLAGS=${FLAGS}" -DCMAKE_BUILD_TYPE= COMMAND_ERROR_IS_FATAL ANY
  OUTPUT_QUIET)
execute_process(COMMAND ${CMAKE_COMMAND} --build "${work}" --target inside
  COMMAND_ERROR_IS_FATAL ANY OUTPUT_QUIET)
execute_process(COMMAND "${work}/inside" OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY)
if(NOT output STREQUAL "1\n")
  message(FATAL_ERROR "The app said: ${output}")
endif()
