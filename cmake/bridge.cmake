# What the packages of other languages share: `bridge/`, over the core and all its languages. ADR
# 0025 says why, and each package compiles these same files with its own tools.
# It is for who has libc, and a module of WebAssembly has none.
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  return()
endif()
set(bridge_sources bridge/document.c bridge/editor.c bridge/find.c bridge/languages.c
  bridge/memory.c bridge/text.c bridge/view.c)
add_library(blinky_bridge STATIC EXCLUDE_FROM_ALL ${bridge_sources})
target_include_directories(blinky_bridge PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(blinky_bridge PUBLIC blinky_grammars PRIVATE blinky_warnings)
set_target_properties(blinky_bridge PROPERTIES POSITION_INDEPENDENT_CODE ON)
foreach(test IN ITEMS tests/bridge/any_order_test.c tests/bridge/document_test.c
    tests/bridge/editor_test.c tests/bridge/text_test.c tests/bridge/view_test.c)
  cmake_path(GET test STEM name)
  blinky_test(bridge_${name} ${test} tests/bridge/help.c)
  target_compile_options(bridge_${name} PRIVATE -pthread)
  target_link_options(bridge_${name} PRIVATE -pthread)
  target_link_libraries(bridge_${name} PRIVATE blinky_bridge)
endforeach()
