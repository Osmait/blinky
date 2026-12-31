# What each operation costs when its input grows, counted and not timed. The library is built once
# more, so that the compiler calls a function in each piece of code without a jump.

# The linker sends the functions that move memory to the ones that count it. The one of macOS cannot,
# and there `growth_work.c` has them with their own names.
set(growth_wrap "")
if(NOT APPLE)
  set(growth_wrap "LINKER:--wrap=memcpy,--wrap=memmove,--wrap=memset,--wrap=memcmp")
endif()

add_library(blinky_counted STATIC EXCLUDE_FROM_ALL ${blinky_sources} ${large_sources}
  ${vim_sources} ${together_sources})
target_include_directories(blinky_counted PRIVATE include src modules)
target_compile_options(blinky_counted PRIVATE -O1 -fsanitize-coverage=trace-pc)

add_executable(growth_test tests/growth/growth_test.c tests/growth/growth_large.c
  tests/growth/growth_rows.c tests/growth/growth_work.c tests/growth/growth_world.c
  tests/text/app.c tests/test.c)
target_include_directories(growth_test PRIVATE include src modules tests grammars)
target_compile_definitions(growth_test PRIVATE _POSIX_C_SOURCE=200809L
  $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>)
target_link_libraries(growth_test PRIVATE blinky_counted $<TARGET_FILE:blinky_grammars>
  blinky_warnings)
target_link_options(growth_test PRIVATE ${growth_wrap})
add_dependencies(growth_test blinky_grammars)
set(growth_parts 12)
math(EXPR growth_last "${growth_parts} - 1")
foreach(part RANGE ${growth_last})
  add_test(NAME growth_test_${part} COMMAND growth_test ${part} ${growth_parts})
  set_tests_properties(growth_test_${part} PROPERTIES TIMEOUT 120)
endforeach()
add_test(NAME sample_growth COMMAND growth_test --wrong)
set_tests_properties(sample_growth PROPERTIES TIMEOUT 120)

# Every command in every text with every way to put many cursors. It takes some 20 minutes of
# processor, so `cmake/night.cmake` runs it, and a change only sees that it refuses its sample.
add_executable(growth_sweep tests/growth/sweep.c tests/growth/sweep_commands.c
  tests/growth/growth_work.c tests/growth/growth_world.c tests/known.c tests/text/app.c
  tests/test.c)
target_include_directories(growth_sweep PRIVATE include src modules tests grammars)
target_compile_definitions(growth_sweep PRIVATE _POSIX_C_SOURCE=200809L
  $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>)
target_link_libraries(growth_sweep PRIVATE blinky_counted $<TARGET_FILE:blinky_grammars>
  blinky_warnings)
target_link_options(growth_sweep PRIVATE ${growth_wrap})
add_dependencies(growth_sweep blinky_grammars)
add_test(NAME sample_growth_sweep COMMAND ${CMAKE_COMMAND} -D "EXPECTED=it is wrong, and no list has it"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:growth_sweep> --wrong)

# The same of the client of language servers.
add_library(blinky_lsp_counted STATIC EXCLUDE_FROM_ALL ${lsp_sources})
target_include_directories(blinky_lsp_counted PRIVATE include src modules)
target_compile_options(blinky_lsp_counted PRIVATE -O1 -fsanitize-coverage=trace-pc)
add_executable(lsp_growth_test tests/growth/lsp_test.c tests/growth/growth_work.c tests/text/app.c
  tests/test.c)
target_include_directories(lsp_growth_test PRIVATE include src tests)
target_link_libraries(lsp_growth_test PRIVATE blinky_lsp_counted blinky_counted blinky_warnings)
target_link_options(lsp_growth_test PRIVATE ${growth_wrap})
add_test(NAME lsp_growth_test COMMAND lsp_growth_test)
set_tests_properties(lsp_growth_test PROPERTIES TIMEOUT 120)
