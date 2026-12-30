# A commit that solves an issue says why nobody saw it before, and what sees its kind from now on.
# `AGENTS.md` says how. Without the two lines a correction is of one case, and the next one of the
# same kind is reported by a person again.
#
# If all that it leaves is cases that a person wrote, it says why too, in `No generator because:`.
# Of the first 297 corrections, 114 were so, and the next error was one step away from their cases.
#
# Usage: cmake -P cmake/check_fixes.cmake
#        cmake -D MESSAGE=file [-D "FILES=a;b"] -P cmake/check_fixes.cmake
cmake_minimum_required(VERSION 3.25)
cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH root)

# What tries more than the cases that somebody thought of, or sees a mistake wherever it is written.
set(generators "_(fuzz|model|random|phrases)\\.[ch]$|/monkey_test\\.zig$|^tests/(simulator|growth)/|^tests/together/(editors|steps|network|any_message)\\.c$|^tests/odd|^oracle/"
  "|^tests/api/(any_command|every_command_test|every_order_test|room_each_test)\\.c$|^tools/tidy/|^cmake/check_"
  "|^src/base/seen\\.h$|^cmake/warnings\\.cmake$|^\\.clang-tidy$")
list(JOIN generators "" generators)

function(check_kind name message files)
  if(NOT message MATCHES "(^|\n)Now caught by:" OR
      message MATCHES "(^|\n)No generator because: *[^ \n]")
    return()
  endif()
  foreach(file IN LISTS files)
    if(file MATCHES "${generators}")
      return()
    endif()
  endforeach()
  message(FATAL_ERROR "${name} corrects something, and only leaves cases that a person wrote. Teach "
    "the situation to a model, to the simulator, to `tests/odd_texts.h` or to an oracle, or say why "
    "not in a line `No generator because: ...`")
endfunction()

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
  if(DEFINED FILES)
    check_kind("${MESSAGE}" "${message}" "${FILES}")
  endif()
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
# The second rule came later.
git(second log --reverse --format=%ct "-SNo generator because" -- cmake/check_fixes.cmake)
if(second STREQUAL "")
  return()
endif()
string(REGEX REPLACE "\n.*" "" second "${second}")
git(commits log --no-merges --since=${second} --format=%h)
string(REPLACE "\n" ";" commits "${commits}")
foreach(commit IN LISTS commits)
  git(message log -1 --format=%B ${commit})
  git(files show --format= --name-only ${commit})
  string(REPLACE "\n" ";" files "${files}")
  check_kind("${commit}" "${message}" "${files}")
endforeach()
