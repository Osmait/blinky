# Every check, in order, stopping at the first failure. GitHub runs this without the fuzzers.
#
# Usage: cmake [-D WITHOUT=fuzz] -P cmake/ci.cmake
cmake_minimum_required(VERSION 3.25)
set(presets check gcc gcc32 msan tsan fuzz wasm wasm-fast)
if(DEFINED WITHOUT)
  if(NOT WITHOUT IN_LIST presets)
    message(FATAL_ERROR "There is no preset '${WITHOUT}' to leave out")
  endif()
  list(REMOVE_ITEM presets ${WITHOUT})
endif()
foreach(preset IN LISTS presets)
  message(STATUS "---------- ${preset}")
  execute_process(COMMAND "${CMAKE_COMMAND}" --workflow --preset ${preset}
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.." RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${preset} failed. To repeat only this one: cmake --workflow --preset ${preset}")
  endif()
endforeach()
message(STATUS "Everything passes")
