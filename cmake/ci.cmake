# Every check, in order, stopping at the first failure. GitHub runs exactly this.
#
# Usage: cmake -P cmake/ci.cmake
cmake_minimum_required(VERSION 3.25)
foreach(preset IN ITEMS check gcc gcc32 msan tsan fuzz wasm wasm-fast)
  message(STATUS "---------- ${preset}")
  execute_process(COMMAND "${CMAKE_COMMAND}" --workflow --preset ${preset}
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.." RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${preset} failed. To repeat only this one: cmake --workflow --preset ${preset}")
  endif()
endforeach()
message(STATUS "Everything passes")
