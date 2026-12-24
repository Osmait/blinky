# An app in C++ that has the source of Blinky as a folder of its own. It keeps its own build type and
# its own warnings.
cmake_minimum_required(VERSION 3.25)
project(inside LANGUAGES C CXX)
add_subdirectory("${BLINKY}" blinky)
if(CMAKE_BUILD_TYPE)
  message(FATAL_ERROR "The app has no build type, and it is ${CMAKE_BUILD_TYPE} now")
endif()
add_executable(inside main.cpp)
target_compile_options(inside PRIVATE -Wall -Werror)
target_link_libraries(inside PRIVATE blinky::blinky_grammars blinky::blinky_lsp)
