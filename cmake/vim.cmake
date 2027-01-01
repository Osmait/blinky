# The tests of the module `blinky_vim`.
if(BLK_SANITIZERS MATCHES "fuzzer")
  blinky_fuzzer(vim_fuzz BYTES 123 tests/vim/vim_fuzz.c tests/vim/vim_random.c tests/vim/vim_phrases.c tests/vim/vim_world.c
    tests/text/app.c)
  target_link_libraries(vim_fuzz PRIVATE blinky_vim blinky_grammars)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  function(blinky_vim_test name)
    blinky_test(${name} ${ARGN})
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_vim)
  endfunction()
  # The same for a slow one: PARTS runs of it at the same time, each one with some of its cases.
  function(blinky_vim_test_parts name parts)
    blinky_program(${name} ${ARGN} tests/test.c)
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_vim)
    math(EXPR last "${parts} - 1")
    foreach(part RANGE ${last})
      add_test(NAME ${name}_${part} COMMAND ${name})
      set_tests_properties(${name}_${part} PROPERTIES TIMEOUT 60
        ENVIRONMENT "BLINKY_TEST_CASES=${part}/${parts};${sanitizer_environment}")
    endforeach()
  endfunction()
  # And for one with cases that are slow alone: REPEATS runs of each part, where those cases do only
  # some of their work.
  function(blinky_vim_test_repeats name parts repeats)
    blinky_program(${name} ${ARGN} tests/test.c)
    target_include_directories(${name} PRIVATE modules)
    target_link_libraries(${name} PRIVATE blinky_vim)
    math(EXPR last "${parts} * ${repeats} - 1")
    foreach(one RANGE ${last})
      math(EXPR part "${one} % ${parts}")
      math(EXPR repeat "${one} / ${parts}")
      add_test(NAME ${name}_${one} COMMAND ${name})
      set_tests_properties(${name}_${one} PROPERTIES TIMEOUT 60 ENVIRONMENT
        "BLINKY_TEST_CASES=${part}/${parts};BLINKY_TEST_PART=${repeat}/${repeats};${sanitizer_environment}")
    endforeach()
  endfunction()
  blinky_vim_test_parts(vim_module_test 8 tests/vim/module_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test_parts(vim_commands_test 5 tests/vim/vim_commands_test.c tests/vim/vim_world.c
    tests/text/app.c)
  target_link_libraries(vim_commands_test PRIVATE blinky_grammars)
  # It is slow, so its parts run at the same time.
  blinky_program(vim_full_test tests/vim/vim_full_test.c tests/vim/vim_world.c tests/text/app.c
    tests/test.c)
  target_include_directories(vim_full_test PRIVATE modules)
  target_link_libraries(vim_full_test PRIVATE blinky_vim)
  foreach(part RANGE 3)
    add_test(NAME vim_full_test_${part} COMMAND vim_full_test ${part})
    set_tests_properties(vim_full_test_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()
  blinky_vim_test(vim_header_test tests/vim/vim_header_test.c tests/vim/vim_world.c
    tests/api/header_rows.c tests/api/header_names.c tests/text/app.c)
  blinky_vim_test(vim_indent_test tests/vim/vim_indent_test.c tests/vim/vim_world.c
    tests/text/app.c)
  target_link_libraries(vim_indent_test PRIVATE blinky_grammars)
  # One of each object of the headers, also of the other modules.
  blinky_vim_test(api_every_order_test tests/api/every_order_test.c tests/api/whole_world.c
    tests/api/view_world.c tests/text/app.c)
  target_link_libraries(api_every_order_test PRIVATE blinky_large blinky_lsp blinky_together
    blinky_grammars)
  blinky_test_split(api_every_order_test 8 REPEATS)
  blinky_vim_test_repeats(vim_pairs_test 4 3 tests/vim/vim_pairs_test.c tests/vim/vim_world.c
    tests/text/app.c)
  target_link_libraries(vim_pairs_test PRIVATE blinky_grammars)
  blinky_vim_test(vim_find_lines_test tests/vim/vim_find_lines_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test_parts(vim_insert_test 8 tests/vim/vim_insert_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_windows_test tests/vim/vim_windows_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_dot_test tests/vim/vim_dot_random.c tests/vim/vim_world.c tests/text/app.c)
  blinky_test_split(vim_dot_test 8 REPEATS)
  blinky_vim_test(vim_block_test tests/vim/vim_block_random.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_test_split(vim_block_test 4 REPEATS)
  blinky_vim_test(vim_side_test tests/vim/vim_side_random.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_test_split(vim_side_test 4 REPEATS)
  blinky_vim_test(vim_maps_test tests/vim/vim_maps_random.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_keys_test tests/vim/vim_keys_test.c tests/vim/vim_world.c tests/text/app.c)
  blinky_vim_test(vim_count_test tests/vim/vim_count_test.c tests/vim/vim_world.c tests/text/app.c)
  blinky_vim_test(vim_registers_test tests/vim/vim_registers_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test_repeats(vim_marks_test 2 3 tests/vim/vim_marks_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_read_only_test tests/vim/vim_read_only_test.c tests/vim/vim_writers.c
    tests/vim/vim_world.c tests/text/app.c)
  blinky_vim_test(vim_places_test tests/vim/vim_places_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_files_test tests/vim/vim_files_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_fold_test tests/vim/vim_fold_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_tags_test tests/vim/vim_tags_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_retab_test tests/vim/vim_retab_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_width_test tests/vim/vim_width_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_wrap_test tests/vim/vim_wrap_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_repeat_test tests/vim/vim_repeat_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_breaks_test tests/vim/vim_breaks_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_arrows_test tests/vim/vim_arrows_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_middle_test tests/vim/vim_middle_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_ends_test tests/vim/vim_ends_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_range_test tests/vim/vim_range_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_line_test tests/vim/vim_line_test.c tests/vim/vim_world.c tests/text/app.c)
  blinky_vim_test(vim_patterns_test tests/vim/vim_patterns_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_put_test tests/vim/vim_put_test.c tests/vim/vim_world.c tests/text/app.c)
  # Types what `docs/DIVERGENCES.md` says that is not there.
  blinky_program(vim_missing_test tests/vim/vim_missing_test.c tests/vim/vim_world.c
    tests/text/app.c tests/test.c)
  target_include_directories(vim_missing_test PRIVATE modules)
  target_link_libraries(vim_missing_test PRIVATE blinky_vim)
  add_test(NAME vim_missing_test COMMAND vim_missing_test
    "${PROJECT_SOURCE_DIR}/docs/DIVERGENCES.md")
  set_tests_properties(vim_missing_test PROPERTIES TIMEOUT 60
    ENVIRONMENT "${sanitizer_environment}")
  blinky_vim_test(vim_marks_letters_test tests/vim/vim_marks_letters_test.c tests/vim/vim_world.c
    tests/text/app.c tests/odd.c)
  blinky_vim_test(vim_near_test tests/vim/near_test.c tests/vim/vim_world.c tests/text/app.c)
  blinky_vim_test_parts(vim_screen_test 3 tests/vim/vim_screen_test.c tests/vim/vim_world.c
    tests/text/app.c)
  blinky_vim_test(vim_rows_random tests/vim/vim_rows_random.c tests/vim/vim_world.c
    tests/text/app.c tests/odd.c)
  blinky_program(vim_random_test tests/vim/vim_random_test.c tests/vim/vim_random.c tests/vim/vim_phrases.c
    tests/vim/vim_world.c tests/text/app.c tests/odd.c tests/test.c)
  target_include_directories(vim_random_test PRIVATE modules)
  target_link_libraries(vim_random_test PRIVATE blinky_vim blinky_grammars)
  foreach(part RANGE 16)
    add_test(NAME vim_random_test_${part} COMMAND vim_random_test ${part})
    set_tests_properties(vim_random_test_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()
  blinky_vim_test_repeats(vim_room_test 8 4 tests/vim/vim_room_test.c tests/vim/vim_writers.c
    tests/vim/vim_world.c tests/text/app.c)
  blinky_vim_test_parts(vim_cut_test 4 tests/vim/vim_cut_test.c tests/vim/vim_world.c
    tests/text/app.c)

  if(BLK_SANITIZERS MATCHES "address")
    blinky_program(sample_memory_vim_released tests/samples/memory_vim_released.c)
    target_include_directories(sample_memory_vim_released PRIVATE modules)
    target_link_libraries(sample_memory_vim_released PRIVATE blinky_vim)
    add_test(NAME sample_memory_vim_released COMMAND ${CMAKE_COMMAND}
      -D "EXPECTED=use-after-poison" -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" --
      $<TARGET_FILE:sample_memory_vim_released>)
  endif()

  # What Neovim did, in parts that run at the same time.
  # `build/check/vim_corpus_replay FILE KNOWN 0 1 GROUP KEYS` says all that is not the same.
  blinky_program(vim_corpus_replay tests/vim/corpus_replay.c tests/vim/vim_world.c
    tests/text/app.c tests/known.c tests/test.c)
  target_include_directories(vim_corpus_replay PRIVATE modules)
  target_link_libraries(vim_corpus_replay PRIVATE blinky_vim)
  set(parts 4)
  foreach(part RANGE 1 ${parts})
    math(EXPR part_index "${part} - 1")
    add_test(NAME vim_corpus_${part} COMMAND vim_corpus_replay
      "${parity_folder}/recorded/vim.tsv" "${PROJECT_SOURCE_DIR}/tests/known/vim.txt" ${part_index}
      ${parts})
    set_tests_properties(vim_corpus_${part} PROPERTIES TIMEOUT 240
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()

  # The cases of the tests of CodeMirror 5, with the answers of Neovim.
  add_test(NAME vim_corpus_codemirror COMMAND vim_corpus_replay
    "${parity_folder}/recorded/vim-codemirror.tsv"
    "${PROJECT_SOURCE_DIR}/tests/known/vim_codemirror.txt" 0 1)
  set_tests_properties(vim_corpus_codemirror PROPERTIES TIMEOUT 240
    ENVIRONMENT "${sanitizer_environment}")

  # Text objects in texts made by chance, with the answers of Neovim: `oracle/vim-objects.mjs`.
  foreach(part RANGE 3)
    add_test(NAME vim_corpus_objects_${part} COMMAND vim_corpus_replay
      "${parity_folder}/recorded/vim-objects.tsv" "${PROJECT_SOURCE_DIR}/tests/known/none.txt"
      ${part} 4)
    set_tests_properties(vim_corpus_objects_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()

  # The same with a build of the module that waits for room before every command.
  add_library(blinky_vim_waiting STATIC EXCLUDE_FROM_ALL ${vim_sources})
  target_include_directories(blinky_vim_waiting PRIVATE src modules)
  target_compile_definitions(blinky_vim_waiting PRIVATE
    blk_document_edit_room=waiting_edit_room blk_document_undo_room=waiting_undo_room)
  target_link_libraries(blinky_vim_waiting PUBLIC blinky PRIVATE blinky_warnings)
  blinky_program(vim_waiting_replay tests/vim/corpus_replay.c tests/vim/vim_world.c
    tests/vim/waiting.c tests/text/app.c tests/known.c tests/test.c)
  target_include_directories(vim_waiting_replay PRIVATE modules)
  target_link_libraries(vim_waiting_replay PRIVATE blinky_vim_waiting)
  foreach(part RANGE 1 ${parts})
    math(EXPR part_index "${part} - 1")
    add_test(NAME vim_waiting_${part} COMMAND vim_waiting_replay
      "${parity_folder}/recorded/vim.tsv" "${PROJECT_SOURCE_DIR}/tests/known/vim.txt" ${part_index}
      ${parts})
    set_tests_properties(vim_waiting_${part} PROPERTIES TIMEOUT 240
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()

  # The rows of the tests that only type keys, with that build too: what Vim does is the same if
  # each command waits. Those that read the events by themselves cannot. Name, in how many parts,
  # and in how many repeats.
  foreach(one arrows|1 breaks|1 commands|5 count|1 ends|1 insert|8 keys|1 line|1 marks|2|3 patterns|1
      range|1 tags|1 width|1)
    string(REPLACE "|" ";" one "${one}")
    list(GET one 0 file)
    list(GET one 1 parts)
    set(name vim_waiting_${file}_test)
    blinky_program(${name} tests/vim/vim_${file}_test.c tests/vim/vim_world.c tests/vim/waiting.c
      tests/text/app.c tests/odd.c tests/test.c)
    target_include_directories(${name} PRIVATE modules)
    target_compile_definitions(${name} PRIVATE VIM_WORLD_WAITS)
    target_link_libraries(${name} PRIVATE blinky_vim_waiting blinky_grammars)
    list(APPEND one 1)
    list(GET one 2 repeats)
    math(EXPR last "${parts} * ${repeats} - 1")
    foreach(number RANGE ${last})
      math(EXPR part "${number} % ${parts}")
      math(EXPR repeat "${number} / ${parts}")
      add_test(NAME ${name}_${number} COMMAND ${name})
      set_tests_properties(${name}_${number} PROPERTIES TIMEOUT 60 ENVIRONMENT
        "BLINKY_TEST_CASES=${part}/${parts};BLINKY_TEST_PART=${repeat}/${repeats};${sanitizer_environment}")
    endforeach()
  endforeach()

  # The random keys with that build: what a command that waited leaves is what it leaves at once.
  blinky_program(vim_waiting_random_test tests/vim/vim_random_test.c tests/vim/vim_random.c
    tests/vim/vim_phrases.c tests/vim/vim_world.c tests/vim/waiting.c tests/text/app.c tests/odd.c
    tests/test.c)
  target_include_directories(vim_waiting_random_test PRIVATE modules)
  target_compile_definitions(vim_waiting_random_test PRIVATE VIM_WORLD_WAITS)
  target_link_libraries(vim_waiting_random_test PRIVATE blinky_vim_waiting blinky_grammars)
  foreach(part RANGE 15)
    add_test(NAME vim_waiting_random_test_${part} COMMAND vim_waiting_random_test ${part})
    set_tests_properties(vim_waiting_random_test_${part} PROPERTIES TIMEOUT 60
      ENVIRONMENT "${sanitizer_environment}")
  endforeach()

  # With the sanitizers the library has names of theirs.
  if(NOT BLK_SANITIZERS)
    add_test(NAME vim_symbols COMMAND ${CMAKE_COMMAND} -D "NM=${CMAKE_NM}"
      -P "${PROJECT_SOURCE_DIR}/cmake/check_module.cmake" -- $<TARGET_FILE:blinky_vim>)
  endif()
endif()
