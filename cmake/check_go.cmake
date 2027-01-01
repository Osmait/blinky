# The package for Go, with its own tools: its tests, its examples, and the code of its page of the guide
# in a module of somebody else. Needs a Go of 1.24 or later.
#
# Usage: cmake -D ROOT=folder -D SOURCES=a,b -D GRAMMARS=a,b [-D WRITES=ON | -D ONLY_LISTS=ON]
#   [-D FOLDER=folder -D GUIDE=guide -D KIND=plain|pointers|asan|race] -P cmake/check_go.cmake
cmake_minimum_required(VERSION 3.25)
string(REPLACE "," ";" sources "${SOURCES}")
list(SORT sources)
string(REPLACE "," ";" grammars "${GRAMMARS}")
set(package "${ROOT}/go/blinky")

# cgo only compiles what is beside its Go, so there is a file there for the core, and one for each file
# of `grammars/`, as all of those have the same private names. Go takes `_mips.c` as only for that
# computer, so no name ends with the one of a language.
function(same_file path text)
  if(WRITES)
    file(WRITE "${path}" "${text}")
    return()
  endif()
  set(there "")
  if(EXISTS "${path}")
    file(READ "${path}" there)
  endif()
  if(NOT there STREQUAL text)
    message(FATAL_ERROR "${path} is not what CMakeLists.txt says, build the target `go_written`")
  endif()
endfunction()
set(core "// Written by `cmake/check_go.cmake`. Do not edit it.
//
// The core as one file: cgo only compiles what is beside its Go, and the sources stay where they
// are. Some of them add numbers with a point, and have to round once in each operation. cgo refuses
// `-ffp-contract=off`: gcc does it with `-std=c11`, and clang with this.
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

")
foreach(file IN LISTS sources)
  string(APPEND core "#include \"../../${file}\"\n")
endforeach()
same_file("${package}/core.c" "${core}")
set(bridge "// Written by `cmake/check_go.cmake`. `core.c` says why.\n\n")
file(GLOB parts RELATIVE "${ROOT}" "${ROOT}/bridge/*.c")
list(SORT parts)
foreach(file IN LISTS parts)
  string(APPEND bridge "#include \"../../${file}\"\n")
endforeach()
same_file("${package}/bridge.c" "${bridge}")
set(wanted "bridge.c;core.c;measure.c")
foreach(file IN LISTS grammars)
  get_filename_component(name "${file}" NAME_WE)
  list(APPEND wanted "${name}_grammar.c")
  same_file("${package}/${name}_grammar.c"
    "// Written by `cmake/check_go.cmake`. `core.c` says why.\n\n#include \"../../${file}\"\n")
endforeach()
file(GLOB there RELATIVE "${package}" "${package}/*.c")
list(SORT there)
list(SORT wanted)
if(NOT there STREQUAL wanted)
  message(FATAL_ERROR "go/blinky has these files of C:\n${there}\nand not these:\n${wanted}")
endif()
if(WRITES OR ONLY_LISTS)
  return()
endif()

function(skipped reason)
  if(DEFINED ENV{CI})
    message(FATAL_ERROR "${reason}")
  endif()
  message("SKIPPED: ${reason}")
endfunction()
find_program(GO go)
find_program(GOFMT gofmt)
if(NOT GO OR NOT GOFMT)
  skipped("there is no Go here")
  return()
endif()
execute_process(COMMAND ${CMAKE_COMMAND} -E env GOTOOLCHAIN=local "${GO}" env GOVERSION
  OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "[0-9]+\\.[0-9]+" version "${version}")
if(version VERSION_LESS 1.24)
  skipped("Go is ${version}, and the package needs 1.24")
  return()
endif()

# It downloads nothing, and what it compiles stays in the folder.
set(environment "GOCACHE=${FOLDER}/cache" "GOMODCACHE=${FOLDER}/modules" GOTOOLCHAIN=local
  GOPROXY=off GOSUMDB=off GOWORK=off GOFLAGS= CGO_ENABLED=1)
function(go folder)
  execute_process(COMMAND ${CMAKE_COMMAND} -E env ${environment} "${GO}" ${ARGN}
    WORKING_DIRECTORY "${folder}" RESULT_VARIABLE result OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "go ${ARGN}:\n${output}")
  endif()
  set(output "${output}" PARENT_SCOPE)
endfunction()

set(flags "")
if(KIND STREQUAL "pointers")
  list(APPEND environment GOEXPERIMENT=cgocheck2 GODEBUG=cgocheck=1)
elseif(KIND STREQUAL "asan")
  # It also tells what nobody gave back when the program ends.
  set(flags -asan)
elseif(KIND STREQUAL "race")
  set(flags -race)
endif()
go("${ROOT}" test -count=1 -p 2 ${flags} ./go/blinky)
if(NOT KIND STREQUAL "plain")
  return()
endif()

execute_process(COMMAND "${GOFMT}" -l sources.go go examples/go WORKING_DIRECTORY "${ROOT}"
  OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY)
if(output)
  message(FATAL_ERROR "gofmt writes these in another way:\n${output}")
endif()
go("${ROOT}" vet . ./go/... ./examples/go/...)
go("${ROOT}" run ./examples/go)
string(ASCII 27 escape)
if(NOT output MATCHES "${escape}\\[35mfunc" OR NOT output MATCHES "After one undo:")
  message(FATAL_ERROR "The example prints this:\n${output}")
endif()
go("${ROOT}" run ./examples/go/raw)
if(NOT output STREQUAL "8 bytes, 2 line breaks\n")
  message(FATAL_ERROR "The example of the raw functions prints this:\n${output}")
endif()

# The page, in a module of an app that has all in its `vendor`, where Go leaves only what it finds.
set(page "${ROOT}/docs/guide/go.md")
set(app "${FOLDER}/app")
file(MAKE_DIRECTORY "${app}")
file(WRITE "${app}/go.mod" "module hello\n\ngo 1.24\n
require github.com/Osmait/blinky v0.0.0\n\nreplace github.com/Osmait/blinky => ${ROOT}\n")
execute_process(COMMAND "${GUIDE}" go "${page}" "${app}/main.go" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GUIDE}" output "${page}" "${FOLDER}/wanted" COMMAND_ERROR_IS_FATAL ANY)
go("${app}" mod vendor)
go("${app}" vet .)
go("${app}" run -p 2 .)
file(READ "${FOLDER}/wanted" wanted)
if(NOT output STREQUAL wanted)
  message(FATAL_ERROR "${page} says that its code prints this:\n${wanted}\nAnd it prints:\n${output}")
endif()
