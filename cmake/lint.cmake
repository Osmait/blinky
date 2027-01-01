# The format, the lint, and a sample that breaks each rule of the compiler, of `clang-tidy` and of
# the sanitizers.

if(NOT BLK_LINT)
  return()
endif()

find_program(CLANG_TIDY clang-tidy REQUIRED)
find_program(CLANG_FORMAT clang-format REQUIRED)
file(GLOB_RECURSE formatted CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/*.[ch]"
  "${PROJECT_SOURCE_DIR}/include/*.h" "${PROJECT_SOURCE_DIR}/modules/*.[ch]"
  "${PROJECT_SOURCE_DIR}/tests/*.[ch]" "${PROJECT_SOURCE_DIR}/tools/*.[ch]"
  "${PROJECT_SOURCE_DIR}/examples/*.[ch]" "${PROJECT_SOURCE_DIR}/web/*.[ch]"
  "${PROJECT_SOURCE_DIR}/bridge/*.[ch]" "${PROJECT_SOURCE_DIR}/swift/*.[ch]"
  "${PROJECT_SOURCE_DIR}/go/*.[ch]" "${PROJECT_SOURCE_DIR}/python/*.[ch]"
  "${PROJECT_SOURCE_DIR}/kotlin/native/*.[ch]"
  "${PROJECT_SOURCE_DIR}/docs/guide/*.h"
  "${PROJECT_SOURCE_DIR}/bench/*.[ch]")
# The packages that Zig leaves in an example are of others.
list(FILTER formatted EXCLUDE REGEX "/examples/[^/]+/(zig-pkg|\\.zig-cache)/")
list(REMOVE_ITEM formatted "${PROJECT_SOURCE_DIR}/tests/samples/format.c")
add_custom_target(format COMMAND ${CLANG_FORMAT} -i ${formatted} VERBATIM)
add_test(NAME format COMMAND ${CLANG_FORMAT} --dry-run --Werror ${formatted})

set(lint_flags -std=c11 "-I${PROJECT_SOURCE_DIR}/include" "-I${PROJECT_SOURCE_DIR}/src"
  "-I${PROJECT_SOURCE_DIR}/grammars" "-I${PROJECT_SOURCE_DIR}/tests"
  "-I${PROJECT_SOURCE_DIR}/tools/tidy" "-I${PROJECT_SOURCE_DIR}/tools/promise"
  "-I${PROJECT_SOURCE_DIR}/tools/bindings" "-I${PROJECT_SOURCE_DIR}/tools/json" -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE
  "-DTEST_UNICODE_FOLDER=\"${unicode_folder}\"" "-DTEST_PARITY_FOLDER=\"${parity_folder}\""
  "-DTEST_SOURCE_FOLDER=\"${PROJECT_SOURCE_DIR}\"" "-DTEST_UNICODE_TESTS=\"${unicode_tests_folder}\"")
if(APPLE)
  list(APPEND lint_flags -D_DARWIN_C_SOURCE) # As the programs have it.
endif()
# These include the sources of tree-sitter, so they are only read if its module is built.
set(module_flags -DBLK_TS_NAMES "-I${PROJECT_SOURCE_DIR}/modules" -include
  "${PROJECT_SOURCE_DIR}/modules/treesitter/names.h" "-DBLK_TS_LANGUAGE=c"
  "-DTEST_QUERIES_FOLDER=\"${PROJECT_SOURCE_DIR}/modules/treesitter/queries\""
  -isystem "${tree_sitter_folder}/exact/lib/include"
  -isystem "${tree_sitter_folder}/exact/lib/src")
# A file is read again only if it changed, or something that it includes, so all of them are looked at
# each time and only the first one is slow.
function(blinky_lint path)
  string(MAKE_C_IDENTIFIER "${path}" name)
  set(stamp "${PROJECT_BINARY_DIR}/lint/${name}")
  set(file "${PROJECT_SOURCE_DIR}/${path}")
  add_custom_command(OUTPUT "${stamp}"
    COMMAND ${CMAKE_C_COMPILER} ${ARGN} -MM -MT "${stamp}" -MF "${stamp}.d" "${file}"
    COMMAND ${CLANG_TIDY} --quiet "${file}" -- ${ARGN}
    COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
    DEPENDS "${file}" "${PROJECT_SOURCE_DIR}/.clang-tidy" DEPFILE "${stamp}.d"
    COMMENT "Lint ${path}" VERBATIM)
  set_property(GLOBAL APPEND PROPERTY BLINKY_LINTED "${stamp}")
endfunction()
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/lint")
blinky_python_find()
blinky_java_find()
set(java_flags "-I${PROJECT_SOURCE_DIR}" -isystem "${java_home}/include"
  -isystem "${java_home}/include/linux")
foreach(file IN LISTS formatted)
  file(RELATIVE_PATH path "${PROJECT_SOURCE_DIR}" "${file}")
  if(path MATCHES "^((modules|tests)/treesitter/.*|bench/treesitter)\\.c$")
    if(BLK_TREE_SITTER)
      blinky_lint("${path}" ${lint_flags} ${module_flags})
    endif()
    continue()
  endif()
  if(path MATCHES "^(modules|tests)/(growth|large|lsp|simulator|together|vim)/.*\\.c$")
    blinky_lint("${path}" ${lint_flags} "-I${PROJECT_SOURCE_DIR}/modules")
    continue()
  endif()
  if(path MATCHES "^web/(bytes|memory)\\.c$")
    # What only a module has.
    blinky_lint("${path}" ${lint_flags}
      "-I${PROJECT_SOURCE_DIR}" --target=wasm32-unknown-unknown -ffreestanding -mbulk-memory)
    continue()
  endif()
  if(path MATCHES "^python/.*\\.c$")
    # The headers of Python are of others. Without them nobody reads these.
    if(python_headers)
      blinky_lint("${path}" ${lint_flags} "-I${PROJECT_SOURCE_DIR}" -isystem "${python_headers}")
    endif()
    continue()
  endif()
  if(path MATCHES "^kotlin/.*\\.c$")
    # Nor `jni.h` is ours.
    if(java_home)
      blinky_lint("${path}" ${lint_flags} ${java_flags})
    endif()
    continue()
  endif()
  # Its files are linted where they are.
  if(path MATCHES "^(swift/CBlinky/exact|go/blinky/(bridge|core|[a-z0-9_]+_grammar))\\.c$")
    continue()
  endif()
  if(path MATCHES "^(bridge|go|web|tests/bridge|tests/web)/.*\\.c$")
    blinky_lint("${path}" ${lint_flags}
      "-I${PROJECT_SOURCE_DIR}")
    continue()
  endif()
  if(path MATCHES "\\.c$" AND NOT path MATCHES "^tests/(samples|outside)/")
    blinky_lint("${path}" ${lint_flags})
  endif()
endforeach()
get_property(linted GLOBAL PROPERTY BLINKY_LINTED)
add_custom_target(lint DEPENDS ${linted})
# It has the computer for itself, as `ninja` does not know of the other tests.
cmake_host_system_information(RESULT lint_jobs QUERY NUMBER_OF_LOGICAL_CORES)
add_test(NAME lint COMMAND ${CMAKE_COMMAND} --build "${PROJECT_BINARY_DIR}" --target lint
  -j ${lint_jobs} -- -k 0)
set_tests_properties(lint PROPERTIES PROCESSORS ${lint_jobs} TIMEOUT 3600 RESOURCE_LOCK build)

# Recursion between two files is only seen when they are one.
set(joined "${PROJECT_BINARY_DIR}/joined.c")
set(text "")
foreach(source IN LISTS blinky_sources)
  string(APPEND text "#include \"${PROJECT_SOURCE_DIR}/${source}\"\n")
endforeach()
file(WRITE "${joined}" "${text}")
add_test(NAME recursion COMMAND ${CLANG_TIDY} --quiet "--checks=-*,misc-no-recursion"
  "--header-filter=.*" "${joined}" -- ${lint_flags})
# The plain builds are of gcc, and the ones of clang have sanitizers, so nobody else looks at what an
# optimizing clang needs from the outside: it writes some calls of C as others.
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  get_target_property(library_options blinky COMPILE_OPTIONS)
  add_test(NAME symbols_optimized_build COMMAND ${CMAKE_C_COMPILER} -std=c11 -O2 -w
    -fvisibility=hidden ${library_options} -fno-sanitize=all
    "-I${PROJECT_SOURCE_DIR}/include" "-I${PROJECT_SOURCE_DIR}/src"
    -c "${joined}" -o "${PROJECT_BINARY_DIR}/joined.o")
  set_tests_properties(symbols_optimized_build PROPERTIES FIXTURES_SETUP symbols_optimized
    TIMEOUT 120)
  add_test(NAME symbols_optimized COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
    -D "LIBRARY=${PROJECT_BINARY_DIR}/joined.o"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_symbols.cmake")
  set_tests_properties(symbols_optimized PROPERTIES FIXTURES_REQUIRED symbols_optimized)
endif()
# A module goes with the core, so its names cannot be the ones of the core either.
foreach(module IN ITEMS large lsp together vim)
  file(GLOB module_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/modules/${module}/*.c")
  set(module_text "${text}")
  foreach(file IN LISTS module_files)
    string(APPEND module_text "#include \"${file}\"\n")
  endforeach()
  file(WRITE "${PROJECT_BINARY_DIR}/joined_${module}.c" "${module_text}")
  add_test(NAME recursion_${module} COMMAND ${CLANG_TIDY} --quiet
    "--checks=-*,misc-no-recursion" "--header-filter=.*" "${PROJECT_BINARY_DIR}/joined_${module}.c"
    -- ${lint_flags} "-I${PROJECT_SOURCE_DIR}/modules")
endforeach()

# Each rule of the compiler and of clang-tidy, against a file that breaks it.
function(blinky_sample name expected)
  add_test(NAME sample_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${ARGN})
endfunction()
function(blinky_sample_lint name expected)
  blinky_sample(${name} ${expected} ${CLANG_TIDY} --quiet
    "${PROJECT_SOURCE_DIR}/tests/samples/${name}.c" -- ${lint_flags})
endfunction()
blinky_sample_lint(function_size readability-function-size)
blinky_sample_lint(memory_compared bugprone-suspicious-memory-comparison)
blinky_sample_lint(naming readability-identifier-naming)
blinky_sample_lint(recursion misc-no-recursion)
blinky_sample_lint(result_ignored bugprone-unused-return-value)
blinky_sample_lint(include_missing misc-include-cleaner)
blinky_sample(array_variable -Wvla ${CMAKE_C_COMPILER} -std=c11 -Weverything -Werror -c
  "${PROJECT_SOURCE_DIR}/tests/samples/array_variable.c" -o "${PROJECT_BINARY_DIR}/sample.o")
blinky_sample(lines_as_bytes incompatible-pointer-types ${CMAKE_C_COMPILER} -std=c11 -Werror
  "-I${PROJECT_SOURCE_DIR}/include" -c "${PROJECT_SOURCE_DIR}/tests/samples/lines_as_bytes.c"
  -o "${PROJECT_BINARY_DIR}/sample_lines.o")
blinky_sample(format clang-format-violations ${CLANG_FORMAT} --dry-run --Werror
  "${PROJECT_SOURCE_DIR}/tests/samples/format.c")

# The errors of memory that an arena or a list of free places could hide from AddressSanitizer.
if(BLK_SANITIZERS MATCHES "address")
  foreach(name IN ITEMS anchor_released mark_released past_end)
    blinky_program(sample_memory_${name} tests/samples/memory_${name}.c)
    blinky_sample(memory_${name} use-after-poison $<TARGET_FILE:sample_memory_${name}>)
  endforeach()
  target_sources(sample_memory_anchor_released PRIVATE tests/text/app.c tests/test.c)
  blinky_program(sample_memory_free_place tests/samples/memory_free_place.c tests/text/app.c
    tests/test.c)
  foreach(structure IN ITEMS names tokens lines brackets snakes)
    blinky_sample(memory_free_${structure} use-after-poison
      $<TARGET_FILE:sample_memory_free_place> ${structure})
  endforeach()
  blinky_program(sample_memory_large_released tests/samples/memory_large_released.c
    tests/text/app.c tests/test.c)
  target_include_directories(sample_memory_large_released PRIVATE modules)
  target_link_libraries(sample_memory_large_released PRIVATE blinky_large)
  foreach(mistake IN ITEMS released past_text)
    blinky_sample(memory_large_${mistake} use-after-poison
      $<TARGET_FILE:sample_memory_large_released> ${mistake})
  endforeach()
endif()
