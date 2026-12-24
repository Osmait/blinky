# Installs the library in a folder of the build, builds `tests/outside` with it as if it were the
# project of somebody else, and looks at what it prints. Then the same with the headers in another
# folder, as some distributions have them, and whoever wants two versions.
#
# Usage: cmake -D BUILD=folder -D SOURCE=folder -D COMPILER=cc -D FLAGS= -P cmake/check_outside.cmake
cmake_minimum_required(VERSION 3.25)
file(REMOVE_RECURSE "${BUILD}/outside")
function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output
    ERROR_VARIABLE output_error)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${ARGN}\n${output}${output_error}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()

function(check_installed from name)
  set(prefix "${BUILD}/outside/${name}_prefix")
  set(work "${BUILD}/outside/${name}_build")
  run(${CMAKE_COMMAND} --install "${from}" --prefix "${prefix}")
  run(${CMAKE_COMMAND} -G Ninja -S "${SOURCE}/tests/outside" -B "${work}"
    "-DCMAKE_PREFIX_PATH=${prefix}" "-DCMAKE_C_COMPILER=${COMPILER}" "-DCMAKE_C_FLAGS=${FLAGS}"
    -DCMAKE_BUILD_TYPE=Release)
  run(${CMAKE_COMMAND} --build "${work}")
  file(WRITE "${work}/file.txt" "a\tb\r\n\tc\r\n")
  # CMake takes out each `\r` of what a program prints, so the files are compared.
  file(WRITE "${work}/expected.txt" "2 tabs\na    b\r\n    c\r\na\tb\r\n\tc\r\n")
  execute_process(COMMAND "${work}/outside" "${work}/file.txt" OUTPUT_FILE "${work}/printed.txt"
    COMMAND_ERROR_IS_FATAL ANY)
  run(${CMAKE_COMMAND} -E compare_files "${work}/expected.txt" "${work}/printed.txt")
  run("${work}/outside_server")
  if(NOT output STREQUAL "Content-Length:")
    message(FATAL_ERROR "The client of language servers said: ${output}")
  endif()
endfunction()

check_installed("${BUILD}" usual)
# The libraries are the same ones, so they are not compiled again.
set(other "${BUILD}/outside/other")
run(${CMAKE_COMMAND} -G Ninja -S "${SOURCE}" -B "${other}" "-DCMAKE_C_COMPILER=${COMPILER}"
  "-DCMAKE_C_FLAGS=${FLAGS}" -DCMAKE_INSTALL_INCLUDEDIR=include/blinky-other)
file(GLOB libraries "${BUILD}/libblinky*.a")
file(COPY ${libraries} DESTINATION "${other}")
check_installed("${other}" other)
if(NOT EXISTS "${BUILD}/outside/other_prefix/include/blinky-other/blinky.h")
  message(FATAL_ERROR "The headers are not in the folder that was asked for")
endif()
