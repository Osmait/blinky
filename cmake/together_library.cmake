# The module `blinky_together`: several people in one document. docs/budgets/together.md has its
# design.
set(together_sources
  modules/together/cursors.c
  modules/together/edits.c
  modules/together/inbox.c
  modules/together/join.c
  modules/together/letters.c
  modules/together/module.c
  modules/together/own.c
  modules/together/people.c
  modules/together/runs.c
  modules/together/saved.c
  modules/together/send.c
  modules/together/show.c
  modules/together/step.c
  modules/together/turn.c
  modules/together/wire.c)
add_library(blinky_together STATIC ${together_sources})
add_library(blinky::blinky_together ALIAS blinky_together)
target_include_directories(blinky_together PRIVATE src modules)
target_compile_options(blinky_together PRIVATE -fno-common -fno-builtin-bcmp
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
target_link_libraries(blinky_together PUBLIC blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)
