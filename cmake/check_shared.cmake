# The shared library shows each function of the headers, and nothing else.
#
# Usage: cmake -D NM=nm -D LIBRARY=libblinky.so -P cmake/check_shared.cmake
cmake_minimum_required(VERSION 3.25)
# The `nm` of Xcode has no `-D`: what a library of macOS shows is what is not of one file.
set(options -D --defined-only)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  set(options -gU)
endif()
execute_process(COMMAND "${NM}" ${options} "${LIBRARY}" OUTPUT_VARIABLE output
  COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[^ \n]+\n" lines "${output}")
foreach(line IN LISTS lines)
  string(STRIP "${line}" name)
  # In macOS every name of C starts with one more `_`.
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    string(REGEX REPLACE "^_" "" name "${name}")
  endif()
  if(NOT name MATCHES "^blk_")
    message(FATAL_ERROR "'${name}' is seen from outside")
  endif()
  list(APPEND shown "${name}")
endforeach()
foreach(header IN ITEMS include/blinky.h include/blinky_large.h include/blinky_lsp.h
    include/blinky_together.h include/blinky_vim.h
    grammars/blinky_grammars.h)
  file(READ "${CMAKE_CURRENT_LIST_DIR}/../${header}" text)
  string(REGEX MATCHALL "\n[a-z][a-z0-9_ ]*[ *]blk_[a-z0-9_]+\\(" functions "${text}")
  if(NOT functions)
    message(FATAL_ERROR "No function was found in ${header}")
  endif()
  foreach(function IN LISTS functions)
    string(REGEX MATCH "blk_[a-z0-9_]+\\($" name "${function}")
    string(REPLACE "(" "" name "${name}")
    if(NOT name IN_LIST shown)
      message(FATAL_ERROR "${name} of ${header} is not seen from outside")
    endif()
  endforeach()
endforeach()
