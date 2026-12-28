# The tests of the module `blinky_lsp`.
if(BLK_SANITIZERS MATCHES "fuzzer")
  blinky_fuzzer(lsp_client_fuzz tests/lsp/client_fuzz.c tests/text/app.c)
  target_link_libraries(lsp_client_fuzz PRIVATE blinky_lsp)
  blinky_fuzzer(lsp_notebooks_fuzz tests/lsp/notebooks_fuzz.c tests/lsp/notebook_model.c
    tests/lsp/server.c tests/text/app.c)
  target_include_directories(lsp_notebooks_fuzz PRIVATE modules)
  target_link_libraries(lsp_notebooks_fuzz PRIVATE blinky_lsp)
  blinky_fuzzer(lsp_offers_fuzz tests/lsp/offers_fuzz.c tests/lsp/offers_model.c)
  target_include_directories(lsp_offers_fuzz PRIVATE modules)
  target_link_libraries(lsp_offers_fuzz PRIVATE blinky_lsp)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  function(blinky_lsp_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_lsp)
  endfunction()
  blinky_lsp_test(lsp_answers_test tests/lsp/answers_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_capabilities_test tests/lsp/capabilities_test.c tests/lsp/server.c
    tests/text/app.c)
  blinky_lsp_test(lsp_frame_test tests/lsp/frame_test.c)
  blinky_lsp_test(lsp_glance_test tests/lsp/glance_test.c)
  blinky_lsp_test(lsp_glob_replay tests/lsp/glob_replay.c)
  blinky_lsp_test(lsp_glob_test tests/lsp/glob_test.c)
  blinky_lsp_test(lsp_header_test tests/lsp/header_test.c tests/lsp/server.c
    tests/api/header_rows.c tests/api/header_names.c tests/text/app.c)
  blinky_lsp_test(lsp_json_test tests/lsp/json_test.c)
  blinky_lsp_test(lsp_module_test tests/lsp/module_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_notebooks_test tests/lsp/notebooks_test.c tests/lsp/notebook_model.c
    tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_offers_test tests/lsp/offers_test.c tests/lsp/offers_model.c)
  blinky_lsp_test(lsp_proposals_test tests/lsp/proposals_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_protocol_test tests/lsp/protocol_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_question_test tests/lsp/question_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_selector_test tests/lsp/selector_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_sync_test tests/lsp/sync_test.c tests/lsp/server.c tests/text/app.c)
  blinky_lsp_test(lsp_write_test tests/lsp/write_test.c)

  # Speaks with the real servers that this computer has. They take a while, and what they answer is
  # theirs, so they run only when somebody asks for them.
  blinky_program(lsp_real tests/lsp/real.c tests/text/app.c tests/test.c)
  target_include_directories(lsp_real PRIVATE modules)
  target_link_libraries(lsp_real PRIVATE blinky_lsp)

  # `cmake --build build/check --target lsp_servers`: each server gets a copy of its project, where
  # it may write. The one of clangd is tests/lsp/projects/c/main.c.
  foreach(file c/main.c c/main.h zig/main.zig rust/Cargo.toml rust/src/main.rs go/go.mod go/main.go)
    configure_file("${PROJECT_SOURCE_DIR}/tests/lsp/projects/${file}"
      "${PROJECT_BINARY_DIR}/projects/${file}" COPYONLY)
  endforeach()
  add_custom_target(lsp_servers)
  function(blinky_lsp_server server language file name)
    find_program(BLK_SERVER_${language} ${server}
      HINTS "$ENV{HOME}/.local/bin" "$ENV{HOME}/.cargo/bin" "$ENV{HOME}/.local/share/nvim/mason/bin")
    if(NOT BLK_SERVER_${language})
      return()
    endif()
    add_custom_target(lsp_server_${language}
      COMMAND lsp_real "${PROJECT_BINARY_DIR}/projects/${language}" ${file} ${language} ${name}
        "${BLK_SERVER_${language}}"
      USES_TERMINAL VERBATIM)
    add_dependencies(lsp_servers lsp_server_${language})
  endfunction()
  blinky_lsp_server(clangd c main.c point_sum)
  blinky_lsp_server(gopls go main.go pointSum)
  blinky_lsp_server(rust-analyzer rust src/main.rs point_sum)
  blinky_lsp_server(zls zig main.zig point_sum)

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME lsp_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_lsp>)
  endif()
endif()
