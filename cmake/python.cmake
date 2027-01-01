# The package for Python: ADR 0025. Who installs it does not use CMake: `python/backend/` compiles it.
# Here it is made again as the rest is, with our warnings and sanitizers, and it has its tests.
#
# Python itself has no sanitizers, so their library has to be there before it starts. The one for
# threads and the one for memory would complain about Python: `bridge_*_test` are for them.
if(BLK_SANITIZERS MATCHES "fuzzer|memory|thread" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
    OR NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin)$")
  return()
endif()
blinky_python_find()
if(NOT python_headers)
  # In the computer of a person the tests are skipped and say so. In CI it is an error.
  if(DEFINED ENV{CI})
    message(FATAL_ERROR "There is no Python 3.11 with its headers here")
  endif()
  add_test(NAME python COMMAND ${CMAKE_COMMAND} -E echo
    "SKIPPED: there is no Python 3.11 with its headers")
  set_tests_properties(python PROPERTIES SKIP_REGULAR_EXPRESSION "^SKIPPED:")
  return()
endif()

set(python_folder "${PROJECT_BINARY_DIR}/python")
set(python_sources python/native/document.c python/native/editor.c python/native/frame.c
  python/native/module.c python/native/snapshot.c python/native/text.c python/native/view.c)
add_library(python_native MODULE ${python_sources} ${bridge_sources}
  $<TARGET_OBJECTS:blinky_shared_objects>)
# Python takes the functions of a type in a table of `void *`, which only POSIX promises, and some of
# its functions are macros with the same name.
set_source_files_properties(${python_sources} PROPERTIES
  COMPILE_OPTIONS "-Wno-pedantic;-Wno-disabled-macro-expansion")
target_include_directories(python_native PRIVATE "${PROJECT_SOURCE_DIR}" include grammars)
target_include_directories(python_native SYSTEM PRIVATE "${python_headers}")
target_link_libraries(python_native PRIVATE blinky_warnings)
target_compile_options(python_native PRIVATE -pthread)
target_link_options(python_native PRIVATE -pthread)
set_target_properties(python_native PROPERTIES PREFIX "" OUTPUT_NAME "_native" SUFFIX ".abi3.so"
  LIBRARY_OUTPUT_DIRECTORY "${python_folder}/blinky")
if(APPLE)
  target_link_options(python_native PRIVATE "LINKER:-undefined,dynamic_lookup"
    "LINKER:-exported_symbol,_blk_*" "LINKER:-exported_symbol,_PyInit__native")
else()
  set(python_map "${PROJECT_SOURCE_DIR}/python/native/visible.map")
  target_link_options(python_native PRIVATE "LINKER:--version-script=${python_map}")
  set_target_properties(python_native PROPERTIES LINK_DEPENDS "${python_map}")
endif()
file(GLOB python_files CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}/python/src"
  "${PROJECT_SOURCE_DIR}/python/src/blinky/*.py")
foreach(file IN LISTS python_files)
  configure_file("python/src/${file}" "${python_folder}/${file}" COPYONLY)
endforeach()

set(python_environment "PYTHONPATH=${python_folder}" PYTHONDONTWRITEBYTECODE=1)
if(BLK_SANITIZERS MATCHES "address")
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_link_options(python_native PRIVATE -shared-libasan)
  endif()
  blinky_sanitizer_runtime(runtime)
  # Python forgets some memory at its end, and the tests count the one of the package.
  list(APPEND python_environment "LD_PRELOAD=${runtime}" PYTHONMALLOC=malloc
    "ASAN_OPTIONS=detect_leaks=0" "UBSAN_OPTIONS=print_stacktrace=1")
endif()
file(GLOB python_tests CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/python/tests/test_*.py")
foreach(test IN LISTS python_tests)
  cmake_path(GET test STEM name)
  string(REPLACE "test_" "python_" name "${name}")
  add_test(NAME ${name} COMMAND "${BLK_PYTHON}" -X dev -W error "${test}")
  set(environment "${python_environment}")
  if(name STREQUAL "python_build" AND NOT BLK_SANITIZERS)
    # It compiles the core by itself, as `pip` does. One build is enough.
    list(APPEND environment BLINKY_BUILD_TESTS=1)
  endif()
  set_tests_properties(${name} PROPERTIES TIMEOUT 120 ENVIRONMENT "${environment}")
endforeach()

# The page of the guide, and the examples.
set(python_page "${PROJECT_SOURCE_DIR}/docs/guide/python.md")
# Only Python has the environment, and not the tools that start it.
add_test(NAME guide_python COMMAND ${CMAKE_COMMAND}
  -D "INTERPRETER=${CMAKE_COMMAND};-E;env;${python_environment};${BLK_PYTHON}"
  -D LANGUAGE=python -D "PROGRAM=${guide_folder}/python.py" -D "GUIDE=$<TARGET_FILE:guide>"
  -D "PAGE=${python_page}" -D "FOLDER=${guide_folder}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_guide.cmake")
set_tests_properties(guide_python PROPERTIES TIMEOUT 60)
