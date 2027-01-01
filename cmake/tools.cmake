# The tools of `tools/`, and what they check.

blinky_program(tidy tools/tidy/answers.c tools/tidy/links.c tools/tidy/main.c tools/tidy/rules.c
  tools/tidy/samples.c tools/tidy/scan.c tests/known.c tests/test.c)
target_include_directories(tidy PRIVATE tools/tidy)
add_test(NAME tidy COMMAND tidy "${PROJECT_SOURCE_DIR}")
add_test(NAME tidy_samples COMMAND tidy --samples)
set(languages_check -D "ROOT=${PROJECT_SOURCE_DIR}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_languages.cmake")
add_test(NAME languages_said COMMAND ${CMAKE_COMMAND} ${languages_check})
add_test(NAME sample_languages_said COMMAND ${CMAKE_COMMAND} -D "EXPECTED=says '86 languages', and there are"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
  -D PAGES=tests/samples/languages.md ${languages_check})
set(version_check -P "${PROJECT_SOURCE_DIR}/cmake/check_version.cmake")
add_test(NAME version COMMAND ${CMAKE_COMMAND} -D "ROOT=${PROJECT_SOURCE_DIR}"
  -D "PACKAGE=${PROJECT_SOURCE_DIR}/build.zig.zon"
  -D "CHANGES=${PROJECT_SOURCE_DIR}/CHANGELOG.md"
  -D "CRATES=${PROJECT_SOURCE_DIR}/rust/Cargo.toml" ${version_check})
foreach(sample IN ITEMS "package:and blinky.h has" "release:is not in data/api"
    "title:has no title for" "crates:and the header has")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  set(package "${PROJECT_SOURCE_DIR}/build.zig.zon")
  if(name STREQUAL "package")
    set(package "${PROJECT_SOURCE_DIR}/tests/samples/version_package.zon")
  endif()
  set(crates "${PROJECT_SOURCE_DIR}/rust/Cargo.toml")
  set(changes "${PROJECT_SOURCE_DIR}/tests/samples/version_${name}.md")
  if(name STREQUAL "crates")
    set(crates "${PROJECT_SOURCE_DIR}/tests/samples/version_crates.toml")
  endif()
  add_test(NAME sample_version_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
    -D "ROOT=${PROJECT_SOURCE_DIR}" -D "PACKAGE=${package}" -D "CHANGES=${changes}"
    -D "CRATES=${crates}"
    ${version_check})
endforeach()
blinky_program(promise tools/promise/main.c tools/promise/promise.c tools/promise/samples.c)
target_include_directories(promise PRIVATE tools/promise)
add_test(NAME promise_samples COMMAND promise --samples)
# What the last release has in its stable part has to be here, as it was.
file(GLOB released CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/api/blinky-*.h")
if(NOT released)
  message(FATAL_ERROR "The header of the last release is not in data/api")
endif()
foreach(header IN LISTS released)
  cmake_path(GET header STEM LAST_ONLY release)
  add_test(NAME promise_${release} COMMAND promise "${header}" "${PROJECT_SOURCE_DIR}/include/blinky.h")
endforeach()

# The target writes the table. The test says whether somebody forgot to run it.
set(unicode_table "${PROJECT_SOURCE_DIR}/src/base/unicode_tables.h"
  "${PROJECT_SOURCE_DIR}/src/base/unicode_folds.h"
  "${PROJECT_SOURCE_DIR}/src/rules/unicode_properties.h"
  "${PROJECT_SOURCE_DIR}/src/base/unicode_cases.h"
  "${PROJECT_SOURCE_DIR}/modules/vim/emoji_ranges.h"
  "${PROJECT_SOURCE_DIR}/src/base/unicode_bidi.h")
blinky_program(unicode tools/unicode/main.c tools/unicode/files.c tools/unicode/properties.c
  tools/unicode/bidi.c)
target_include_directories(unicode PRIVATE tools/unicode)
add_custom_target(unicode_tables COMMAND unicode "${unicode_folder}" ${unicode_table} VERBATIM)
add_test(NAME unicode COMMAND unicode --check "${unicode_folder}" ${unicode_table})
add_test(NAME sample_unicode COMMAND ${CMAKE_COMMAND} -D "EXPECTED=it is not what the files"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:unicode> --check
  "${unicode_folder}" "${PROJECT_SOURCE_DIR}/src/base/grapheme.h"
  "${PROJECT_SOURCE_DIR}/src/base/grapheme.h" "${PROJECT_SOURCE_DIR}/src/base/grapheme.h"
  "${PROJECT_SOURCE_DIR}/src/base/grapheme.h" "${PROJECT_SOURCE_DIR}/src/base/grapheme.h"
  "${PROJECT_SOURCE_DIR}/src/base/grapheme.h")

# The commands of an editor as Swift and Go name them.
blinky_program(names tools/names/main.c)
set(names_header "${PROJECT_SOURCE_DIR}/include/blinky.h")
set(names_swift swift "${names_header}" "${PROJECT_SOURCE_DIR}/swift/Blinky/Do.swift")
set(names_go go "${names_header}" "${PROJECT_SOURCE_DIR}/go/blinky/do.go")
add_custom_target(names_written COMMAND names ${names_swift} COMMAND names ${names_go} VERBATIM)
add_test(NAME names_swift COMMAND names --check ${names_swift})
add_test(NAME names_go COMMAND names --check ${names_go})
add_test(NAME sample_names COMMAND ${CMAKE_COMMAND} -D "EXPECTED=it is not what the header says"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:names> --check swift
  "${names_header}" "${PROJECT_SOURCE_DIR}/swift/Blinky/Command.swift")
