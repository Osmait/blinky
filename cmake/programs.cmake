# How a program of ours, a test and a test in parts are made.

# Where the tests of the examples save. An example waits until what it saves is in the disk, which
# takes seconds while something else fills it, as another build. The temporary folder is in memory in
# many computers. Each build has its own names there.
set(saved_files "/tmp")
if(IS_DIRECTORY "$ENV{TMPDIR}")
  set(saved_files "$ENV{TMPDIR}")
endif()
string(MD5 build_name "${PROJECT_BINARY_DIR}")
string(APPEND saved_files "/blinky-${build_name}")

function(blinky_program name)
  add_executable(${name} ${ARGN})
  target_include_directories(${name} PRIVATE src tests)
  # Without the second one, macOS hides MAP_ANONYMOUS and others.
  target_compile_definitions(${name} PRIVATE _POSIX_C_SOURCE=200809L
    $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>
    "TEST_UNICODE_FOLDER=\"${unicode_folder}\"" "TEST_PARITY_FOLDER=\"${parity_folder}\""
    "TEST_SOURCE_FOLDER=\"${PROJECT_SOURCE_DIR}\"")
  if(BLK_SANITIZERS)
    target_compile_definitions(${name} PRIVATE TEST_SANITIZED)
  endif()
  target_link_libraries(${name} PRIVATE blinky blinky_warnings)
  if(ARGN MATCHES "^tests/([a-z]+)/")
    set_property(GLOBAL APPEND PROPERTY BLINKY_AREAS ${CMAKE_MATCH_1})
    set_property(GLOBAL APPEND PROPERTY BLINKY_AREA_${CMAKE_MATCH_1} ${name})
  endif()
  if(ARGN MATCHES "_model\\.c")
    set_property(GLOBAL APPEND PROPERTY BLINKY_GENERATORS ${name})
  endif()
endfunction()

# The programs of each folder of `tests/`, for `cmake/quick.cmake`: it only builds with sanitizers
# the ones of what changed.
function(blinky_areas_write)
  get_property(areas GLOBAL PROPERTY BLINKY_AREAS)
  list(REMOVE_DUPLICATES areas)
  set(text "")
  foreach(area IN LISTS areas)
    get_property(programs GLOBAL PROPERTY BLINKY_AREA_${area})
    list(FILTER programs INCLUDE REGEX "_(test|replay)$")
    string(APPEND text "set(area_${area} ${programs})\n")
  endforeach()
  file(WRITE "${PROJECT_BINARY_DIR}/areas.cmake" "${text}")
endfunction()
cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL blinky_areas_write)

function(blinky_test name)
  blinky_program(${name} ${ARGN} tests/odd.c tests/test.c)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "${sanitizer_environment}")
endfunction()

# The cases of a slow test go in parts that run at the same time. The first one keeps the name. With
# REPEATS each part has all the cases, and what divides them is `test_part_asked`.
function(blinky_test_split name parts)
  set(what BLINKY_TEST_CASES)
  if("REPEATS" IN_LIST ARGN)
    set(what BLINKY_TEST_PART)
  endif()
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "${what}=0/${parts};${sanitizer_environment}")
  math(EXPR last "${parts} - 1")
  foreach(part RANGE 1 ${last})
    add_test(NAME ${name}_${part} COMMAND ${name})
    set_tests_properties(${name}_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "${what}=${part}/${parts};${sanitizer_environment}")
  endforeach()
endfunction()
