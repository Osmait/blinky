# The version is the same in every place that has it, and each release left its header in `data/api/`:
# without it nobody checks that what was new in it stays.
#
# Usage: cmake -D ROOT=folder -D PACKAGE=file.zon -D CHANGES=file.md
#   -D CRATES=Cargo.toml -P cmake/check_version.cmake
cmake_minimum_required(VERSION 3.25)
include("${ROOT}/cmake/version.cmake")
blinky_version_read("${ROOT}/include/blinky.h" version)
file(READ "${PACKAGE}" package)
if(NOT package MATCHES "\\.version = \"([^\"]*)\"" OR NOT CMAKE_MATCH_1 STREQUAL version)
  message(FATAL_ERROR "${PACKAGE} has the version ${CMAKE_MATCH_1}, and blinky.h has ${version}")
endif()
file(READ "${CRATES}" crates)
if(NOT crates MATCHES "\nversion = \"([^\"]*)\"" OR NOT CMAKE_MATCH_1 STREQUAL version)
  message(FATAL_ERROR "${CRATES} has the version ${CMAKE_MATCH_1}, and the header has ${version}")
endif()
# And one crate asks for the other one with it.
file(READ "${ROOT}/rust/blinky/Cargo.toml" crate)
if(NOT crate MATCHES "blinky-sys = { version = \"([^\"]*)\"" OR NOT CMAKE_MATCH_1 STREQUAL version)
  message(FATAL_ERROR "blinky asks for blinky-sys ${CMAKE_MATCH_1}, and the header has ${version}")
endif()
# The changes have a title for each version, as `## 0.8: language servers`.
file(STRINGS "${CHANGES}" titles REGEX "^## [0-9]+\\.[0-9]+")
string(REGEX REPLACE "\\.[0-9]+$" "" now "${version}")
set(is_told FALSE)
foreach(title IN LISTS titles)
  string(REGEX MATCH "[0-9]+\\.[0-9]+" release "${title}")
  if(release VERSION_EQUAL now)
    set(is_told TRUE)
  endif()
  # The ones before had no stable part.
  file(GLOB header "${ROOT}/data/api/blinky-${release}.*.h")
  if(release VERSION_GREATER_EQUAL 0.8 AND NOT header)
    message(FATAL_ERROR "The header of ${release} is not in data/api/")
  endif()
endforeach()
if(NOT is_told)
  message(FATAL_ERROR "blinky.h has the version ${version}, and ${CHANGES} has no title for ${now}")
endif()
