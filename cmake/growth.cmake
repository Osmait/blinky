# What each operation costs when its input grows, counted and not timed. The library is built once
# more, so that the compiler calls a function in each piece of code without a jump.
add_library(blinky_counted STATIC EXCLUDE_FROM_ALL ${blinky_sources} ${vim_sources})
target_include_directories(blinky_counted PRIVATE include src modules)
target_compile_options(blinky_counted PRIVATE -O1 -fsanitize-coverage=trace-pc)

add_executable(growth_test tests/growth/growth_test.c tests/growth/growth_rows.c
  tests/growth/growth_work.c tests/growth/growth_world.c tests/text/app.c tests/test.c)
target_include_directories(growth_test PRIVATE include src tests grammars)
target_compile_definitions(growth_test PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(growth_test PRIVATE blinky_counted $<TARGET_FILE:blinky_grammars>
  blinky_warnings)
target_link_options(growth_test PRIVATE
  "LINKER:--wrap=memcpy,--wrap=memmove,--wrap=memset,--wrap=memcmp")
add_dependencies(growth_test blinky_grammars)
set(growth_parts 12)
math(EXPR growth_last "${growth_parts} - 1")
foreach(part RANGE ${growth_last})
  add_test(NAME growth_test_${part} COMMAND growth_test ${part} ${growth_parts})
  set_tests_properties(growth_test_${part} PROPERTIES TIMEOUT 120)
endforeach()
add_test(NAME sample_growth COMMAND growth_test --wrong)
set_tests_properties(sample_growth PROPERTIES TIMEOUT 120)
