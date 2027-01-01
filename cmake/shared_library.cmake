# One shared library with the core, the grammars and the modules, for a language that loads it while
# it runs, as Python with ctypes. It asks `blk_layout_json` for the structs of `blinky.h`. That
# function does not know the ones of the modules: whoever calls the functions of `blinky_large.h`,
# `blinky_lsp.h`, `blinky_together.h` or `blinky_vim.h` has to read their structs in the header.
# An app in C links the static ones, which show nothing to whoever uses the app.
get_property(has_shared GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS)
if(NOT has_shared)
  return()
endif()
# The extension for Python has the same objects inside (`cmake/python.cmake`).
add_library(blinky_shared_objects OBJECT EXCLUDE_FROM_ALL ${blinky_sources} ${grammars}
  ${large_sources} ${lsp_sources} ${together_sources} ${vim_sources})
target_include_directories(blinky_shared_objects PRIVATE include grammars src modules)
target_compile_options(blinky_shared_objects PRIVATE -fno-common -fno-builtin-bcmp
  -Wno-overlength-strings "-fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=")
# Here the linker says what is seen, and not the compiler.
set_target_properties(blinky_shared_objects PROPERTIES C_VISIBILITY_PRESET default
  POSITION_INDEPENDENT_CODE ON)
add_library(blinky_shared SHARED EXCLUDE_FROM_ALL $<TARGET_OBJECTS:blinky_shared_objects>)
add_library(blinky::blinky_shared ALIAS blinky_shared)
target_include_directories(blinky_shared PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/grammars>)
set_target_properties(blinky_shared PROPERTIES OUTPUT_NAME blinky LINKER_LANGUAGE C)
if(APPLE)
  target_link_options(blinky_shared PRIVATE "LINKER:-exported_symbol,_blk_*")
else()
  target_link_options(blinky_shared PRIVATE
    "LINKER:--version-script=${PROJECT_SOURCE_DIR}/cmake/shared.map" "LINKER:--no-undefined")
  set_target_properties(blinky_shared PROPERTIES
    LINK_DEPENDS "${PROJECT_SOURCE_DIR}/cmake/shared.map")
endif()
