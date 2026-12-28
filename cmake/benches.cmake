# The programs that measure, and the data that Monaco is measured with.

# Only run by hand: a time is not a test. Here it is only seen that it still works.
blinky_program(text_bench bench/text.c bench/corpus.c bench/report.c bench/session.c tests/test.c)
add_test(NAME text_bench COMMAND text_bench cjk 1)
blinky_program(colour_bench bench/colour.c bench/report.c ${colours} tests/test.c)
target_link_libraries(colour_bench PRIVATE blinky_grammars)
add_test(NAME colour_bench COMMAND colour_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c")
blinky_program(limits_bench bench/limits.c bench/report.c tests/text/app.c tests/test.c)
target_link_libraries(limits_bench PRIVATE blinky_grammars)
add_test(NAME limits_bench COMMAND limits_bench 4000 200)
blinky_program(cursors_bench bench/cursors.c bench/report.c tests/text/app.c tests/test.c)
target_link_libraries(cursors_bench PRIVATE blinky_grammars)
add_test(NAME cursors_bench COMMAND cursors_bench 200 40)
blinky_program(find_bench bench/find.c bench/report.c tests/rules/workshop.c tests/text/app.c
  tests/test.c)
add_test(NAME find_bench COMMAND find_bench "${PROJECT_SOURCE_DIR}/bench/find.c" 1)
blinky_program(folds_bench bench/folds.c bench/report.c tests/text/app.c tests/test.c)
target_link_libraries(folds_bench PRIVATE blinky_grammars)
add_test(NAME folds_bench COMMAND folds_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c" 1)
blinky_program(edit_bench bench/edit.c bench/report.c tests/text/app.c tests/test.c)
target_link_libraries(edit_bench PRIVATE blinky_grammars)
add_test(NAME edit_bench COMMAND edit_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c" 1)
blinky_program(brackets_bench bench/brackets.c bench/report.c ${colours} tests/test.c)
target_link_libraries(brackets_bench PRIVATE blinky_grammars)
add_test(NAME brackets_bench COMMAND brackets_bench c 1 "${PROJECT_SOURCE_DIR}/bench/colour.c" 1)
set_tests_properties(brackets_bench PROPERTIES TIMEOUT 60 ENVIRONMENT "${sanitizer_environment}")
blinky_program(completion_bench bench/completion.c bench/report.c tests/features/completion_world.c
  tests/text/app.c tests/test.c)
add_test(NAME completion_bench COMMAND completion_bench 1000 1)
# What Monaco is measured with, for `oracle/speed`.
blinky_program(monaco_data bench/monaco.c bench/data.c bench/corpus.c bench/session.c tests/test.c)
add_test(NAME monaco_data COMMAND monaco_data crlf 65536 0 edited marks)
blinky_program(scenarios bench/scenarios.c bench/data.c bench/corpus.c bench/session.c
  bench/report.c tests/test.c)
target_link_libraries(scenarios PRIVATE blinky_grammars)
add_test(NAME scenarios COMMAND scenarios code 300l new on 1)
add_test(NAME scenarios_edited COMMAND scenarios crlf 1m edited off 1)
blinky_program(view_bench bench/view.c bench/corpus.c bench/report.c tests/text/app.c tests/test.c)
add_test(NAME view_bench COMMAND view_bench full mixed 1 app 1)
add_test(NAME view_bench_line COMMAND view_bench whole han_line 1 plain 1)
set_tests_properties(text_bench colour_bench limits_bench edit_bench folds_bench completion_bench monaco_data
  scenarios scenarios_edited view_bench view_bench_line
  PROPERTIES TIMEOUT 60
  ENVIRONMENT "${sanitizer_environment}")
