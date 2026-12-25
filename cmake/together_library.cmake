# The module `blinky_together`: several people in one document. docs/budgets/together.md has its
# design.
set(together_sources
  modules/together/runs.c
  modules/together/wire.c)
add_library(blinky_together STATIC ${together_sources})
add_library(blinky::blinky_together ALIAS blinky_together)
target_include_directories(blinky_together PRIVATE src modules)
target_compile_options(blinky_together PRIVATE -fno-common -fno-builtin-bcmp
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
target_link_libraries(blinky_together PUBLIC blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)
