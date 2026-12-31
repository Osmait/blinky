# The package for the web. ADR 0015 and `docs/budgets/web.md`.
#
# With the presets `wasm` and `wasm-fast` it makes `web/` in the folder of the build, which is the
# package, and `page/`, which is `examples/web` with the package inside. In any other build it is a
# library, so that the layer has the same tests as the rest.
set(web_sources web/heap.c web/module.c web/document.c web/text.c web/editor.c web/drawing.c)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  if(BLK_SANITIZERS MATCHES "fuzzer")
    blinky_fuzzer(web_heap_fuzz tests/web/heap_fuzz.c tests/web/heap_model.c)
    target_sources(web_heap_fuzz PRIVATE web/heap.c)
    target_include_directories(web_heap_fuzz PRIVATE "${PROJECT_SOURCE_DIR}")
    return()
  endif()
  add_library(blinky_web STATIC EXCLUDE_FROM_ALL ${web_sources})
  target_include_directories(blinky_web PUBLIC "${PROJECT_SOURCE_DIR}")
  target_link_libraries(blinky_web PUBLIC blinky_grammars PRIVATE blinky_warnings)
  blinky_test(web_heap_test tests/web/heap_test.c tests/web/heap_model.c)
  target_link_libraries(web_heap_test PRIVATE blinky_web)
  blinky_test(web_layer_test tests/web/layer_test.c)
  target_link_libraries(web_layer_test PRIVATE blinky_web)
  if(BLK_SANITIZERS MATCHES "address")
    blinky_program(sample_memory_web_released tests/samples/memory_web_released.c)
    target_link_libraries(sample_memory_web_released PRIVATE blinky_web)
    foreach(mistake IN ITEMS editor end)
      add_test(NAME sample_memory_web_${mistake} COMMAND ${CMAKE_COMMAND}
        -D "EXPECTED=use-after-poison" -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" --
        $<TARGET_FILE:sample_memory_web_released> ${mistake})
    endforeach()
  endif()
  return()
endif()

# All the languages are two thirds of the module, so an app that knows its files says which ones.
set(BLK_WEB_LANGUAGES "" CACHE STRING
  "The languages of the module, as in `grammars/`: c;cpp;json. Empty is all of them")

function(blinky_web_module name folder)
  add_executable(${name} ${web_sources} web/memory.c web/bytes.c)
  target_link_libraries(${name} PRIVATE blinky_grammars blinky_warnings)
  # Assertions show the path from the root, as the ones of the core.
  target_compile_options(${name} PRIVATE "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
  set_target_properties(${name} PROPERTIES OUTPUT_NAME blinky SUFFIX .wasm
    RUNTIME_OUTPUT_DIRECTORY "${folder}")
  # With the stack first, going over it leaves the memory, which stops the module: it never writes
  # over something else.
  target_link_options(${name} PRIVATE -Wl,--no-entry,--gc-sections,--strip-all,--stack-first
    -Wl,-z,stack-size=1048576)
  if(ARGN)
    foreach(language IN LISTS ARGN)
      if(NOT EXISTS "${PROJECT_SOURCE_DIR}/grammars/${language}.c")
        message(FATAL_ERROR "BLK_WEB_LANGUAGES: there is no grammars/${language}.c")
      endif()
    endforeach()
    list(TRANSFORM ARGN PREPEND blk_grammar_)
    list(JOIN ARGN "," grammars)
    target_compile_definitions(${name} PRIVATE "WEB_GRAMMARS=${grammars}")
  endif()
endfunction()

# Or the loop of a `memcpy` would be a call to `memcpy`.
set_source_files_properties(web/bytes.c PROPERTIES COMPILE_OPTIONS -fno-builtin)
set(web_folder "${PROJECT_BINARY_DIR}/web")
blinky_web_module(blinky_web "${web_folder}" ${BLK_WEB_LANGUAGES})

configure_file(web/package.json.in "${web_folder}/package.json" @ONLY)
foreach(file blinky.js blinky.d.ts memory.js)
  configure_file("web/${file}" "${web_folder}/${file}" COPYONLY)
endforeach()
# Who copies the folder has to carry them.
foreach(file LICENSE THIRD_PARTY_NOTICES.md)
  configure_file("${file}" "${web_folder}/${file}" COPYONLY)
endforeach()
set(page_folder "${PROJECT_BINARY_DIR}/page")
foreach(file index.html page.js)
  configure_file("examples/web/${file}" "${page_folder}/${file}" COPYONLY)
endforeach()
add_custom_target(blinky_page ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${web_folder}" "${page_folder}/blinky"
  DEPENDS blinky_web VERBATIM)

if(NOT BLK_DEVELOPER)
  return()
endif()

# Without node, or without a browser that `CHROMIUM` names, the test is skipped and says so. That is
# for the computer of a person. Nobody reads it in CI, so there it is an error.
find_program(BLK_NODE node)
if(NOT BLK_NODE AND DEFINED ENV{CI})
  message(FATAL_ERROR "There is no node here")
endif()
function(blinky_web_test name)
  if(BLK_NODE)
    add_test(NAME ${name} COMMAND ${BLK_NODE} ${ARGN})
  else()
    add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -E echo "SKIPPED: there is no node")
  endif()
  set_tests_properties(${name} PROPERTIES TIMEOUT 120 SKIP_REGULAR_EXPRESSION "^SKIPPED:")
endfunction()
blinky_web_module(blinky_web_few "${PROJECT_BINARY_DIR}/web-few" html css json)
foreach(part RANGE 3)
  set(name web_module_${part})
  if(part EQUAL 0)
    set(name web_module)
  endif()
  blinky_web_test(${name} --test "${PROJECT_SOURCE_DIR}/tests/web/module.mjs")
  set(few "${PROJECT_BINARY_DIR}/web-few/blinky.wasm")
  set_tests_properties(${name} PROPERTIES ENVIRONMENT
    "BLINKY_TEST_CASES=${part}/4;BLINKY_WEB=${web_folder};BLINKY_WEB_FEW=${few}")
endforeach()
blinky_web_test(web_guide "${PROJECT_SOURCE_DIR}/tests/web/guide.mjs"
  "${PROJECT_SOURCE_DIR}/docs/guide/web.md" "${web_folder}")
blinky_web_test(web_page "${PROJECT_SOURCE_DIR}/tests/web/page.mjs" "${page_folder}")
# The web site, with the languages of the code that it has. `site/README.md` says how to see it.
if(CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
  set(site_package "${PROJECT_BINARY_DIR}/site-package")
  blinky_web_module(blinky_web_site "${site_package}"
    c cpp javascript typescript python rust go zig html css json markdown shell cmake)
  foreach(file blinky.js blinky.d.ts memory.js)
    configure_file("web/${file}" "${site_package}/${file}" COPYONLY)
  endforeach()
  foreach(file LICENSE THIRD_PARTY_NOTICES.md)
    configure_file("${file}" "${site_package}/${file}" COPYONLY)
  endforeach()
  set(site "${PROJECT_BINARY_DIR}/site")
  if(BLK_NODE)
    add_custom_target(blinky_site ALL
      COMMAND "${BLK_NODE}" "${PROJECT_SOURCE_DIR}/site/build.mjs" --package "${site_package}" --out "${site}"
      DEPENDS blinky_web_site VERBATIM)
  endif()
  blinky_web_test(site_files "${PROJECT_SOURCE_DIR}/site/tests/files.mjs" "${site}")
  foreach(part editor reading)
    blinky_web_test(site_${part} "${PROJECT_SOURCE_DIR}/site/tests/page.mjs" "${site}" ${part})
  endforeach()
endif()
foreach(file LICENSE THIRD_PARTY_NOTICES.md)
  add_test(NAME web_has_${file} COMMAND ${CMAKE_COMMAND} -E compare_files
    "${PROJECT_SOURCE_DIR}/${file}" "${page_folder}/blinky/${file}")
endforeach()
# The table of the guide has the two builds that are published, with every language.
if(CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
  set(build wasm)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
  set(build wasm-fast)
else()
  set(build "")
endif()
if(build AND NOT BLK_WEB_LANGUAGES)
  blinky_web_test(web_sizes "${PROJECT_SOURCE_DIR}/tests/web/sizes.mjs"
    "${PROJECT_SOURCE_DIR}/docs/guide/web.md" ${build} "${web_folder}/blinky.wasm" "All 95"
    "${few}" "HTML, CSS and JSON")
endif()
