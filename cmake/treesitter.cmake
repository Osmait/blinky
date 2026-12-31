# The module `blinky_treesitter`. `treesitter_sources.cmake` left in `tree_sitter_folder` one folder
# for each grammar, with its `src`, and `exact`, which is tree-sitter 0.27.0 with
# `modules/treesitter/private.patch`.
set(module "${PROJECT_SOURCE_DIR}/modules/treesitter")
set(runtime "${tree_sitter_folder}/exact/lib")

# Code of others: without our warnings, and with the names and the memory that `config.h` gives.
function(blinky_foreign_library name)
  add_library(${name} STATIC ${ARGN})
  target_compile_options(${name} PRIVATE -w -fno-common -include "${module}/config.h")
  # The scanners say `create()` and are called as `create(void)`, which C11 takes as the same type.
  target_compile_options(${name} PRIVATE $<$<C_COMPILER_ID:Clang>:-fno-sanitize=function>)
  target_compile_definitions(${name} PRIVATE BLK_TS_NAMES _DEFAULT_SOURCE)
  target_include_directories(${name} PRIVATE "${module}")
endfunction()

blinky_foreign_library(blinky_tree_sitter "${runtime}/src/lib.c")
# Its header is only for the module, because an app may have its own tree-sitter, of another version.
target_include_directories(blinky_tree_sitter SYSTEM PRIVATE "${runtime}/src" "${runtime}/include")

set(treesitter_sources
  modules/treesitter/block.c
  modules/treesitter/colours.c
  modules/treesitter/conditions.c
  modules/treesitter/edits.c
  modules/treesitter/letters.c
  modules/treesitter/module.c
  modules/treesitter/paint.c
  modules/treesitter/parse.c)
add_library(blinky_treesitter STATIC ${treesitter_sources})
add_library(blinky::blinky_treesitter ALIAS blinky_treesitter)
target_include_directories(blinky_treesitter PRIVATE src modules)
target_include_directories(blinky_treesitter SYSTEM PRIVATE "${runtime}/include")
# What it calls of tree-sitter has the prefix too.
target_compile_options(blinky_treesitter PRIVATE -include "${module}/names.h"
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
target_link_libraries(blinky_treesitter PUBLIC blinky
  PRIVATE $<LINK_ONLY:blinky_tree_sitter> $<BUILD_INTERFACE:blinky_warnings>)
# tree-sitter calls the module back for its memory and its letters.
target_link_libraries(blinky_tree_sitter INTERFACE $<LINK_ONLY:blinky_treesitter>)

# Each grammar is a library, so that an app only has the ones that it uses.
foreach(language IN ITEMS c cpp go javascript json python rust tsx typescript zig)
  set(folder "${tree_sitter_folder}/${language}")
  if(language MATCHES "^(tsx|typescript)$")
    set(folder "${tree_sitter_folder}/typescript/${language}")
  endif()
  set(sources "${folder}/src/parser.c")
  if(EXISTS "${folder}/src/scanner.c")
    list(APPEND sources "${folder}/src/scanner.c")
  endif()
  blinky_foreign_library(blinky_ts_${language} ${sources})
  target_include_directories(blinky_ts_${language} SYSTEM PRIVATE "${folder}/src")
  # Its tables have tens of thousands of lines, and there is nothing to make faster in them.
  set_source_files_properties("${folder}/src/parser.c" PROPERTIES COMPILE_OPTIONS "-O1")
  target_sources(blinky_ts_${language} PRIVATE modules/treesitter/grammar.c)
  target_compile_definitions(blinky_ts_${language} PRIVATE BLK_TS_LANGUAGE=${language})
  target_include_directories(blinky_ts_${language} PRIVATE include)
  target_link_libraries(blinky_ts_${language} PUBLIC blinky_treesitter)
endforeach()

if(BLK_SANITIZERS MATCHES "fuzzer")
  blinky_fuzzer(ts_module_fuzz IS_TEXT tests/treesitter/module_fuzz.c tests/text/app.c)
  target_compile_definitions(ts_module_fuzz PRIVATE "TEST_QUERIES_FOLDER=\"${module}/queries\"")
  target_link_libraries(ts_module_fuzz PRIVATE blinky_treesitter blinky_ts_c blinky_ts_cpp
    blinky_ts_go blinky_ts_javascript blinky_ts_json blinky_ts_python blinky_ts_rust blinky_ts_tsx
    blinky_ts_typescript blinky_ts_zig)
  # It looks at the trees, so it has the header of tree-sitter as the tests of the module.
  blinky_fuzzer(ts_parse_fuzz BYTES 64 tests/treesitter/parse_fuzz.c tests/treesitter/parts_model.c
    tests/text/app.c)
  target_include_directories(ts_parse_fuzz PRIVATE modules)
  target_include_directories(ts_parse_fuzz SYSTEM PRIVATE "${runtime}/include")
  target_compile_options(ts_parse_fuzz PRIVATE -include "${module}/names.h")
  target_link_libraries(ts_parse_fuzz PRIVATE blinky_treesitter blinky_ts_c blinky_ts_cpp
    blinky_ts_go blinky_ts_javascript blinky_ts_json blinky_ts_python blinky_ts_rust blinky_ts_tsx
    blinky_ts_typescript blinky_ts_zig)
endif()

if(BLK_DEVELOPER AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic" AND NOT BLK_SANITIZERS MATCHES "fuzzer")
  function(blinky_treesitter_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_include_directories(${name} SYSTEM PRIVATE "${runtime}/include")
    target_compile_options(${name} PRIVATE -include "${module}/names.h")
    target_compile_definitions(${name} PRIVATE "TEST_QUERIES_FOLDER=\"${module}/queries\"")
    target_link_libraries(${name} PRIVATE blinky_treesitter blinky_ts_c blinky_ts_json)
  endfunction()
  blinky_treesitter_test(ts_block_test tests/treesitter/block_test.c tests/treesitter/block_check.c)
  blinky_treesitter_test(ts_edits_test tests/treesitter/edits_test.c tests/text/app.c)
  blinky_treesitter_test(ts_paint_test tests/treesitter/paint_test.c)
  blinky_treesitter_test(ts_parse_test tests/treesitter/parse_test.c tests/treesitter/block_check.c
    tests/treesitter/parts_model.c tests/text/app.c)
  target_link_libraries(ts_parse_test PRIVATE blinky_ts_cpp)
  blinky_treesitter_test(ts_header_test tests/treesitter/header_test.c
    tests/api/header_rows.c tests/api/header_names.c tests/text/app.c)
  blinky_treesitter_test(ts_module_test tests/treesitter/module_test.c tests/text/app.c)
  target_link_libraries(ts_module_test PRIVATE blinky_ts_cpp blinky_ts_go blinky_ts_javascript
    blinky_ts_python blinky_ts_rust blinky_ts_tsx blinky_ts_typescript blinky_ts_zig)
  blinky_test_split(ts_module_test 4)

  # An app whose own tree-sitter is a folder of the system, named after the one of Blinky.
  add_library(own_tree_sitter INTERFACE IMPORTED)
  target_include_directories(own_tree_sitter INTERFACE
    "${PROJECT_SOURCE_DIR}/tests/outside/treesitter/own")
  add_executable(ts_outside_test tests/outside/treesitter/main.c)
  target_link_libraries(ts_outside_test PRIVATE blinky_ts_json own_tree_sitter)
  add_test(NAME ts_outside_test COMMAND ts_outside_test)

  blinky_program(treesitter_bench bench/treesitter.c bench/report.c tests/text/app.c tests/test.c)
  target_include_directories(treesitter_bench PRIVATE modules)
  target_compile_definitions(treesitter_bench PRIVATE
    "TEST_QUERIES_FOLDER=\"${module}/queries\"")
  target_link_libraries(treesitter_bench PRIVATE blinky_treesitter blinky_grammars blinky_ts_c
    blinky_ts_cpp blinky_ts_go blinky_ts_javascript blinky_ts_json blinky_ts_python blinky_ts_rust
    blinky_ts_tsx blinky_ts_typescript blinky_ts_zig)
  add_test(NAME treesitter_bench COMMAND treesitter_bench c 0 "${PROJECT_SOURCE_DIR}/bench/colour.c" 0)

  # What it costs, with the module and the core built so that their work is counted: `growth.cmake`.
  # The runtime is the usual one, so what it does alone is not, nor the memory that it moves: it copies
  # all the nodes of a match for each one that repeats. `ts_growth_deep_test` counts what it does.
  if(TARGET blinky_counted)
    add_library(blinky_treesitter_counted STATIC EXCLUDE_FROM_ALL ${treesitter_sources})
    target_include_directories(blinky_treesitter_counted PRIVATE include src modules
      "${runtime}/include")
    target_compile_options(blinky_treesitter_counted PRIVATE -O1 -fsanitize-coverage=trace-pc
      -include "${module}/names.h")
    blinky_foreign_library(blinky_tree_sitter_counted EXCLUDE_FROM_ALL "${runtime}/src/lib.c")
    target_include_directories(blinky_tree_sitter_counted SYSTEM PRIVATE "${runtime}/src"
      "${runtime}/include")
    target_compile_options(blinky_tree_sitter_counted PRIVATE -O1 -fsanitize-coverage=trace-pc)
    foreach(name IN ITEMS ts_growth_test ts_growth_deep_test)
      set(runtime_library "$<TARGET_FILE:blinky_tree_sitter>")
      set(which "")
      if(name STREQUAL "ts_growth_deep_test")
        set(runtime_library blinky_tree_sitter_counted)
        set(which deep)
      endif()
      add_executable(${name} tests/growth/treesitter_test.c tests/growth/growth_work.c
        tests/text/app.c tests/test.c)
      target_include_directories(${name} PRIVATE include src tests)
      target_link_libraries(${name} PRIVATE blinky_treesitter_counted blinky_counted
        $<TARGET_FILE:blinky_ts_c> ${runtime_library} blinky_treesitter_counted
        blinky_counted blinky_warnings)
      if(APPLE)
        target_compile_definitions(${name} PRIVATE GROWTH_ONLY_JUMPS) # As if they were not there.
      else()
        target_link_options(${name} PRIVATE
          "LINKER:--defsym=__real_memcpy=memcpy,--defsym=__real_memmove=memmove"
          "LINKER:--defsym=__real_memset=memset,--defsym=__real_memcmp=memcmp")
      endif()
      add_dependencies(${name} blinky_ts_c blinky_tree_sitter)
      add_test(NAME ${name} COMMAND ${name} ${which})
      set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    endforeach()
  endif()

  # With the sanitizers the libraries have names of theirs.
  if(NOT BLK_SANITIZERS)
    set(files "")
    foreach(library IN ITEMS blinky_treesitter blinky_tree_sitter blinky_ts_c blinky_ts_cpp
        blinky_ts_go blinky_ts_javascript blinky_ts_json blinky_ts_python blinky_ts_rust
        blinky_ts_tsx blinky_ts_typescript blinky_ts_zig)
      list(APPEND files "$<TARGET_FILE:${library}>")
    endforeach()
    add_test(NAME ts_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- ${files})
    # One of them calls malloc, and the other one shows a name without a prefix.
    foreach(sample IN ITEMS "memory:asks the system" "name:is visible")
      string(REGEX REPLACE ":.*" "" name "${sample}")
      string(REGEX REPLACE ".*:" "" expected "${sample}")
      add_library(sample_module_${name} STATIC "${PROJECT_SOURCE_DIR}/tests/samples/module_${name}.c")
      add_test(NAME sample_module_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
        -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
        -D "NM=${CMAKE_NM}" -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" --
        $<TARGET_FILE:sample_module_${name}>)
    endforeach()
  endif()
endif()
