# The tests of examples/window. It is a project of its own, in Zig and with gpuzi, so no preset
# builds it, and a change of the public API could leave it broken without anybody knowing.
#
# It needs `zig` and the copy of gpuzi that examples/window/README.md says, in build/gpuzi. Without
# one of them it says so and that nothing was tested. Its caches are in build/zig, and it downloads
# nothing.
#
# Usage: cmake [-D JOBS=4] -P cmake/window.cmake
cmake_minimum_required(VERSION 3.25)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT DEFINED JOBS)
  set(JOBS 4)
endif()
if(NOT JOBS MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "JOBS is how many programs run at once, and not '${JOBS}'")
endif()
find_program(zig zig)
if(NOT zig)
  message(NOTICE "SKIPPED: the window example was not tested, as there is no zig")
  return()
endif()
if(NOT EXISTS "${root}/build/gpuzi/build.zig")
  message(NOTICE "SKIPPED: the window example was not tested, as gpuzi is not in build/gpuzi. "
    "examples/window/README.md says which one it needs")
  return()
endif()
# A proxy that is not there, so that nothing is downloaded.
set(nowhere http://127.0.0.1:9)
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env "ZIG_GLOBAL_CACHE_DIR=${root}/build/zig/global"
    "ZIG_LOCAL_CACHE_DIR=${root}/build/zig/local" http_proxy=${nowhere} https_proxy=${nowhere}
    "${zig}" build test -j${JOBS}
  WORKING_DIRECTORY "${root}/examples/window" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The tests of the window example fail")
endif()
message(STATUS "The tests of the window example pass")
