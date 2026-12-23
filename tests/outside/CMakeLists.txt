# Somebody else's project. It only knows what `cmake --install` left.
cmake_minimum_required(VERSION 3.25)
project(outside LANGUAGES C)
find_package(blinky 0.3 REQUIRED CONFIG)
add_executable(outside main.c)
target_link_libraries(outside PRIVATE blinky::blinky)
add_executable(outside_server server.c)
target_link_libraries(outside_server PRIVATE blinky::blinky_lsp)
