# A whole app over the public API, driven by one seed: `docs/budgets/simulator.md`.
set(simulator_files tests/simulator/actions.c tests/simulator/answers.c tests/simulator/check.c
  tests/simulator/do_app.c tests/simulator/do_editor.c tests/simulator/do_features.c
  tests/simulator/do_options.c tests/simulator/do_view.c tests/simulator/do_vim.c
  tests/simulator/frame.c tests/simulator/later.c tests/simulator/model.c tests/simulator/run.c
  tests/simulator/server.c
  tests/simulator/words.c tests/simulator/world.c tests/lsp/server.c tests/text/app.c
  tests/vim/vim_phrases.c)
function(blinky_simulator name)
  target_include_directories(${name} PRIVATE modules)
  target_link_libraries(${name} PRIVATE blinky_vim blinky_lsp blinky_grammars)
endfunction()
if(BLK_SANITIZERS MATCHES "fuzzer")
  # Six bytes for each action.
  blinky_fuzzer(simulator_fuzz BYTES 1024 tests/simulator/simulator_fuzz.c ${simulator_files})
  blinky_simulator(simulator_fuzz)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  blinky_program(simulator tests/simulator/main.c tests/simulator/shrink.c ${simulator_files}
    tests/odd.c tests/test.c)
  blinky_simulator(simulator)
  blinky_test(simulator_test tests/simulator/simulator_test.c tests/simulator/shrink.c
    ${simulator_files})
  blinky_simulator(simulator_test)
  # Each part has some seeds, and they run at the same time.
  blinky_test_split(simulator_test 4)
  # Each action after each other one. `cmake/night.cmake` does it with other seeds.
  foreach(part RANGE 3)
    add_test(NAME simulator_pairs_${part}
      COMMAND simulator --pairs 1 --part ${part} --parts 4 1)
  endforeach()
endif()
