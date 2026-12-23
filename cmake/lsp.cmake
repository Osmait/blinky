# The module `blinky_lsp`: a client of language servers. docs/budgets/lsp.md has its design.
set(lsp_sources
  modules/lsp/capabilities.c
  modules/lsp/client.c
  modules/lsp/documents.c
  modules/lsp/frame.c
  modules/lsp/glance.c
  modules/lsp/json.c
  modules/lsp/method.c
  modules/lsp/module.c
  modules/lsp/objects.c
  modules/lsp/offers.c
  modules/lsp/pieces.c
  modules/lsp/question.c
  modules/lsp/sync.c
  modules/lsp/write.c)
add_library(blinky_lsp STATIC ${lsp_sources})
add_library(blinky::blinky_lsp ALIAS blinky_lsp)
target_include_directories(blinky_lsp PRIVATE src modules)
target_compile_options(blinky_lsp PRIVATE -fno-common "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
target_link_libraries(blinky_lsp PUBLIC blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)

if(BLK_DEVELOPER AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic" AND NOT BLK_SANITIZERS MATCHES "fuzzer")
  function(blinky_lsp_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_lsp)
  endfunction()
  blinky_lsp_test(lsp_frame_test tests/lsp/frame_test.c)
  blinky_lsp_test(lsp_glance_test tests/lsp/glance_test.c)
  blinky_lsp_test(lsp_json_test tests/lsp/json_test.c)
  blinky_lsp_test(lsp_module_test tests/lsp/module_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_offers_test tests/lsp/offers_test.c)
  blinky_lsp_test(lsp_pieces_test tests/lsp/pieces_test.c)
  blinky_lsp_test(lsp_question_test tests/lsp/question_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_sync_test tests/lsp/sync_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_write_test tests/lsp/write_test.c)

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME lsp_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_lsp>)
  endif()
endif()
