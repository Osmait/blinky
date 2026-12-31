# The terminal example, and its tests.

# The terminal example, as an app that uses only the headers of `include/`.
add_executable(blinky_terminal examples/terminal.c examples/terminal_file.c
  examples/terminal_mode.c examples/terminal_server.c)
target_link_libraries(blinky_terminal PRIVATE blinky_grammars blinky_lsp blinky_vim
  blinky_warnings)
# `madvise` is not of POSIX, and `SIGWINCH` was not until 2024. macOS hides what is not.
target_compile_definitions(blinky_terminal PRIVATE _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE
  $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>)
add_executable(pretend_server tests/lsp/pretend_server.c)
target_link_libraries(pretend_server PRIVATE blinky_warnings)
# The parts are the ones that the script has, so none of them is left without running.
set(terminal_checks "${PROJECT_SOURCE_DIR}/cmake/check_terminal.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${terminal_checks}")
file(STRINGS "${terminal_checks}" terminal_parts REGEX "if\\(PART STREQUAL \"[a-z]+\"\\)")
if(terminal_parts STREQUAL "")
  message(FATAL_ERROR "There are no parts in ${terminal_checks}")
endif()
foreach(line IN LISTS terminal_parts)
  string(REGEX REPLACE ".*\"([a-z]+)\".*" "\\1" part "${line}")
  add_test(NAME example_terminal_${part} COMMAND ${CMAKE_COMMAND}
    -D "PROGRAM=$<TARGET_FILE:blinky_terminal>" -D "SERVER=$<TARGET_FILE:pretend_server>"
    -D "FOLDER=${saved_files}"
    -D "PART=${part}" -P "${terminal_checks}")
endforeach()
# And in a terminal of its own, for the size of the screen and for how it ends.
blinky_program(terminal_test tests/examples/terminal_test.c tests/examples/small_disk.c tests/examples/terminal.c
  tests/test.c)
# Most of it waits, so its parts go at the same time, each one with its own file.
foreach(part RANGE 3)
  add_test(NAME example_terminal_screen_${part} COMMAND terminal_test
    $<TARGET_FILE:blinky_terminal> "${saved_files}-screen-${part}.txt"
    $<TARGET_FILE:pretend_server>)
  set_tests_properties(example_terminal_screen_${part} PROPERTIES TIMEOUT 120
    ENVIRONMENT "BLINKY_TEST_CASES=${part}/4;${sanitizer_environment}")
endforeach()
# The same with keys made at random, in a folder of its own.
blinky_program(terminal_random_test tests/examples/terminal_random.c tests/examples/terminal.c tests/test.c)
add_test(NAME example_terminal_random COMMAND terminal_random_test
  $<TARGET_FILE:blinky_terminal> "${saved_files}-random")
set_tests_properties(example_terminal_random PROPERTIES TIMEOUT 120
  ENVIRONMENT "${sanitizer_environment}")
