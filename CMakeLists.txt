cmake_minimum_required(VERSION 3.25)
project(editor_core VERSION 0.0.0 LANGUAGES C)

option(ED_WARNINGS_AS_ERRORS "Stop at any warning. Only for the compilers of our CI" OFF)
option(ED_DEVELOPER "Build the tests and the tools" ${PROJECT_IS_TOP_LEVEL})
option(ED_LINT "Run clang-tidy on every file, and check the format and the rules" OFF)
set(ED_SANITIZERS "" CACHE STRING "For example, address,undefined")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/warnings.cmake)
if(ED_SANITIZERS)
  add_compile_options(-fsanitize=${ED_SANITIZERS} -fno-sanitize-recover=all
    -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${ED_SANITIZERS})
endif()

# Each file is written here by hand, so that a forgotten one is noticed.
set(editor_core_sources
  src/base/arena.c
  src/base/assert.c
  src/base/bytes.c
  src/base/grapheme.c
  src/base/pool.c
  src/base/tree.c
  src/base/tree_nodes.c
  src/base/utf8.c
  src/text/anchors.c
  src/text/append.c
  src/text/blocks.c
  src/text/document.c
  src/text/edit.c
  src/text/graphemes.c
  src/text/history.c
  src/text/letters.c
  src/text/positions.c
  src/text/reader.c
  src/text/recovery.c
  src/text/room.c
  src/text/search.c
  src/text/snapshot.c
  src/text/source.c)

add_library(editor_core STATIC ${editor_core_sources})
target_include_directories(editor_core PRIVATE src)
target_link_libraries(editor_core PRIVATE $<BUILD_INTERFACE:editor_warnings>)
target_compile_options(editor_core PRIVATE
  -fno-common
  # Assertions show the path from the root, and not the folders of whoever compiled it.
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")

if(ED_DEVELOPER)
  enable_testing()
  include(cmake/developer.cmake)
endif()
