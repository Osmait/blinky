# The library of tomorrow with the apps of today. Every struct with `size` of the headers has one
# field more at its end, and the tests that were built with the headers as they are run over that
# library. What an app does not know has to stay as it was before, and nothing is read nor written
# after the end of its structs.
set(grown_folder "${PROJECT_BINARY_DIR}/grown")
foreach(header blinky.h blinky_large.h blinky_lsp.h blinky_together.h blinky_vim.h)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/include/${header}")
  file(READ "${PROJECT_SOURCE_DIR}/include/${header}" text)
  # Each `;` would cut the text in two for the functions of CMake that count, and a comment may have
  # a `}`: one letter that is nowhere else says where a struct ends.
  string(REPLACE ";" "@END@" text "${text}")
  string(ASCII 1 close)
  string(REPLACE "\n}" "${close}" text "${text}")
  string(REGEX MATCHALL "\n    uint32_t size@END@ " sizes "${text}")
  list(LENGTH sizes sizes_count)
  string(REGEX REPLACE "(\n    uint32_t size@END@ [^${close}]*)${close}"
    "\\1\n    uint64_t grown@END@${close}@GROWN@" text "${text}")
  string(REGEX MATCHALL "@GROWN@" grown "${text}")
  list(LENGTH grown grown_count)
  if(sizes_count EQUAL 0 OR NOT sizes_count EQUAL grown_count)
    message(FATAL_ERROR "${header}: ${grown_count} structs grow, and ${sizes_count} have `size`")
  endif()
  string(REPLACE "@GROWN@" "" text "${text}")
  string(REPLACE "@END@" ";" text "${text}")
  string(REPLACE "${close}" "\n}" text "${text}")
  # The same text leaves the file as it was, and nothing is built again.
  file(CONFIGURE OUTPUT "${grown_folder}/${header}" CONTENT "${text}" @ONLY)
endforeach()

function(blinky_grown_library name)
  add_library(${name} STATIC EXCLUDE_FROM_ALL ${ARGN})
  target_include_directories(${name} PRIVATE "${grown_folder}" src modules)
  target_compile_definitions(${name} PRIVATE BK_APP_ALL_HAVE_MORE=1)
  target_compile_options(${name} PRIVATE -fno-common)
  target_link_libraries(${name} PRIVATE blinky_warnings)
endfunction()
blinky_grown_library(blinky_grown ${blinky_sources})
blinky_grown_library(blinky_large_grown ${large_sources})
blinky_grown_library(blinky_lsp_grown ${lsp_sources})
blinky_grown_library(blinky_together_grown ${together_sources})
blinky_grown_library(blinky_vim_grown ${vim_sources})

# `name` as it was compiled for its own test, over the other library.
function(blinky_grown_program name)
  add_executable(grown_${name} $<TARGET_OBJECTS:${name}>)
  target_link_libraries(grown_${name} PRIVATE $<TARGET_FILE:blinky_grammars> blinky_large_grown
    blinky_lsp_grown blinky_together_grown blinky_vim_grown blinky_grown)
  add_dependencies(grown_${name} blinky_grammars)
endfunction()
function(blinky_grown_test name)
  blinky_grown_program(${name})
  add_test(NAME grown_${name} COMMAND grown_${name})
  set_tests_properties(grown_${name} PROPERTIES TIMEOUT 120
    ENVIRONMENT "${sanitizer_environment}")
endfunction()
foreach(part IN ITEMS actions answer brackets colours completion decorations diff document
    document_colours echoes editor finding folds formatting given growing headings hinting indents
    many_cursors next_edit next_edit_go next_edit_show pattern picks reader scan server_tokens
    settings signatures smaller sticky suggestions text view view_brackets view_frame view_guides
    view_items view_order waiting versions)
  blinky_grown_test(api_${part}_test)
endforeach()
# In parts, as the test that it comes from.
blinky_grown_program(api_code_tokens_test)
foreach(part RANGE 3)
  add_test(NAME grown_api_code_tokens_test_${part} COMMAND grown_api_code_tokens_test)
  set_tests_properties(grown_api_code_tokens_test_${part} PROPERTIES TIMEOUT 120
    ENVIRONMENT "BLINKY_TEST_PART=${part}/4;${sanitizer_environment}")
endforeach()
blinky_grown_test(large_module_test)
foreach(part IN ITEMS answers module notebooks proposals question sync)
  blinky_grown_test(lsp_${part}_test)
endforeach()
blinky_grown_test(together_module_test)
blinky_grown_test(together_editing_test)
# These two are slow. They run in parts too.
blinky_grown_program(vim_full_test)
blinky_grown_program(vim_module_test)
foreach(part RANGE 3)
  add_test(NAME grown_vim_full_test_${part} COMMAND grown_vim_full_test ${part})
  add_test(NAME grown_vim_module_test_${part} COMMAND grown_vim_module_test)
  set_tests_properties(grown_vim_full_test_${part} PROPERTIES TIMEOUT 120
    ENVIRONMENT "${sanitizer_environment}")
  set_tests_properties(grown_vim_module_test_${part} PROPERTIES TIMEOUT 120
    ENVIRONMENT "BLINKY_TEST_CASES=${part}/4;${sanitizer_environment}")
endforeach()
