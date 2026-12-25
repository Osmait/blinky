# The module `blinky_large`: files larger than memory. docs/budgets/large.md has its design.
set(large_sources
  modules/large/compare.c
  modules/large/copy.c
  modules/large/count.c
  modules/large/erase.c
  modules/large/file.c
  modules/large/find.c
  modules/large/find_module.c
  modules/large/follow.c
  modules/large/gone.c
  modules/large/history.c
  modules/large/module.c
  modules/large/open.c
  modules/large/pages.c
  modules/large/parts.c
  modules/large/places.c
  modules/large/source.c
  modules/large/store.c
  modules/large/undo.c
  modules/large/window.c)
add_library(blinky_large STATIC ${large_sources})
add_library(blinky::blinky_large ALIAS blinky_large)
target_include_directories(blinky_large PRIVATE src modules)
target_compile_options(blinky_large PRIVATE -fno-common -fno-builtin-bcmp
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
target_link_libraries(blinky_large PUBLIC blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)
