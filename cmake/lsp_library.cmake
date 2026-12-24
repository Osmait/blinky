# The module `blinky_lsp`: a client of language servers. docs/budgets/lsp.md has its design.
set(lsp_sources
  modules/lsp/answers.c
  modules/lsp/capabilities.c
  modules/lsp/client.c
  modules/lsp/documents.c
  modules/lsp/filter.c
  modules/lsp/frame.c
  modules/lsp/glance.c
  modules/lsp/glob.c
  modules/lsp/json.c
  modules/lsp/method.c
  modules/lsp/module.c
  modules/lsp/notebooks.c
  modules/lsp/objects.c
  modules/lsp/offers.c
  modules/lsp/pieces.c
  modules/lsp/proposals.c
  modules/lsp/question.c
  modules/lsp/selector.c
  modules/lsp/sync.c
  modules/lsp/write.c)
add_library(blinky_lsp STATIC ${lsp_sources})
add_library(blinky::blinky_lsp ALIAS blinky_lsp)
target_include_directories(blinky_lsp PRIVATE src modules)
target_compile_options(blinky_lsp PRIVATE -fno-common -fno-builtin-bcmp
  "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
target_link_libraries(blinky_lsp PUBLIC blinky PRIVATE $<BUILD_INTERFACE:blinky_warnings>)
