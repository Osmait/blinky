# Looks inside the library that was built. No name in the source can hide from this:
#
# - everything that it shows to the outside starts with `blk_` and is in `blinky.h`, or with `bk_`;
# - everything that it needs from the outside is in a short list, so there is no libc and no malloc;
# - it has no state that can change, except the one on the list.
#
# Usage: cmake -D NM=nm -D LIBRARY=libblinky.a -P cmake/check_symbols.cmake
cmake_minimum_required(VERSION 3.25)
set(needed_allowed
  memcmp memcpy memmove memset # D1 of PLAN.md: copying and comparing use the platform.
  __stack_chk_fail _GLOBAL_OFFSET_TABLE_ # What a compiler adds by itself.
  bzero __stack_chk_guard # How clang writes a `memset` with zeros, and that same check, in macOS.
  __chkstk_darwin # And how it asks for the pages of a large frame there.
  __stack_chk_fail_local # The same check of the stack, with the name that gcc gives it in 32 bits.
  __stack_pointer __linear_memory __indirect_function_table)
set(state_allowed assert_state)

# In WebAssembly `nm` says the same of a constant and of a variable. The build with gcc looks at it.
if(NOT DEFINED CONSTANTS_APART)
  set(CONSTANTS_APART TRUE)
endif()

execute_process(COMMAND "${NM}" -P "${LIBRARY}" OUTPUT_VARIABLE output
  RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "${NM}: ${error}")
endif()

file(READ "${CMAKE_CURRENT_LIST_DIR}/../include/blinky.h" header)
string(REGEX MATCHALL "[^\n]+" lines "${output}")
foreach(line IN LISTS lines)
  if(NOT line MATCHES "^([^ ]+) ([A-Za-z])( |$)")
    continue()
  endif()
  set(name "${CMAKE_MATCH_1}")
  set(type "${CMAKE_MATCH_2}")
  # In macOS every name of C starts with one more `_`, and the others are labels of the assembler.
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    if(NOT name MATCHES "^_")
      continue()
    endif()
    string(SUBSTRING "${name}" 1 -1 name)
  endif()
  if(type STREQUAL "U")
    list(APPEND needed "${name}")
    continue()
  endif()
  # gcc adds these in 32 bits, and hides them when it links.
  if(type MATCHES "[A-Z]" AND NOT name MATCHES "^__x86\\.get_pc_thunk\\.")
    list(APPEND shown "${name}")
    if(NOT name MATCHES "^(blk|bk)_")
      list(APPEND problems "'${name}' is visible and does not start with blk_ or bk_")
    elseif(name MATCHES "^blk_" AND NOT header MATCHES "[ *]${name}\\(")
      list(APPEND problems "'${name}' is not in blinky.h")
    endif()
  endif()
  # Compilers add a suffix to static names, as in `state.0` or `state.llvm.12`.
  string(REGEX REPLACE "\\..*$" "" name_plain "${name}")
  if(CONSTANTS_APART AND type MATCHES "[bBdDC]" AND NOT name_plain IN_LIST state_allowed)
    list(APPEND problems "'${name}' is state shared by the whole process")
  endif()
endforeach()

if(NOT shown)
  message(FATAL_ERROR "${LIBRARY} shows no function: is it the right file?")
endif()
list(REMOVE_DUPLICATES needed)
foreach(name IN LISTS needed)
  if(NOT name IN_LIST shown AND NOT name IN_LIST needed_allowed)
    list(APPEND problems "'${name}' comes from outside the library")
  endif()
endforeach()
if(problems)
  list(REMOVE_DUPLICATES problems)
  list(JOIN problems "\n  " text)
  message(FATAL_ERROR "${LIBRARY}:\n  ${text}")
endif()
