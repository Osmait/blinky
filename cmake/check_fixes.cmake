# A commit that solves an issue says why nobody saw it before, and what sees its kind from now on.
# `AGENTS.md` says how. Without the two lines a correction is of one case, and the next one of the
# same kind is reported by a person again.
#
# Usage: cmake -P cmake/check_fixes.cmake
#        cmake -D MESSAGE=file -P cmake/check_fixes.cmake
cmake_minimum_required(VERSION 3.25)
cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH root)

function(check_message name message)
  if(NOT message MATCHES "(^|\n)Fixes #[0-9]+")
    return()
  endif()
  foreach(line IN ITEMS "Missed because" "Now caught by")
    if(NOT message MATCHES "(^|\n)${line}: *[^ \n]")
      message(FATAL_ERROR "${name} solves an issue and has no line `${line}: ...`. "
        "`AGENTS.md` says what goes there")
    endif()
  endforeach()
endfunction()

if(DEFINED MESSAGE)
  file(READ "${MESSAGE}" message)
  check_message("${MESSAGE}" "${message}")
  return()
endif()

function(git result)
  execute_process(COMMAND git ${ARGN} WORKING_DIRECTORY "${root}" OUTPUT_VARIABLE output
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  set(${result} "${output}" PARENT_SCOPE)
endfunction()

if(NOT EXISTS "${root}/.git")
  message(STATUS "SKIPPED: these files did not come from git")
  return()
endif()
git(is_cut rev-parse --is-shallow-repository)
if(is_cut STREQUAL "true")
  message(FATAL_ERROR "This clone has only its last commits, so the others would not be looked at. "
    "`git fetch --unshallow` brings them")
endif()
# The ones from before this file was here did not know it, also if they were joined later.
git(first log --diff-filter=A --format=%ct -1 -- cmake/check_fixes.cmake)
if(first STREQUAL "")
  message(STATUS "SKIPPED: this check is in no commit yet")
  return()
endif()
git(commits log --no-merges --since=${first} --format=%h)
string(REPLACE "\n" ";" commits "${commits}")
foreach(commit IN LISTS commits)
  git(message log -1 --format=%B ${commit})
  check_message("${commit}" "${message}")
endforeach()
