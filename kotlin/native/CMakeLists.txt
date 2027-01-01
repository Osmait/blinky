# The library that `io.github.osmait:blinky` loads, for the JVM and for Android: the core, all its
# modules, `bridge/` and the layer of JNI. Gradle calls it, and also the tests of the repository
# (`cmake/kotlin.cmake`), so there is only one list of files.
#
# - BLINKY_JAVA_HOME: the JDK whose `jni.h` is used. Android has its own.
# - BLINKY_LANGUAGES: only those, as `kotlin,java,json`. Empty is all.
# - BLINKY_MODULES: only those of `large`, `lsp`, `together` and `vim`, for `Raw`. `none` is no one.
cmake_minimum_required(VERSION 3.25)
project(blinky_jni LANGUAGES C)
set(BLINKY_JAVA_HOME "$ENV{JAVA_HOME}" CACHE PATH "The JDK whose jni.h is used")
set(BLINKY_LANGUAGES "" CACHE STRING "The languages that are in it, with commas")
set(BLINKY_MODULES "large,lsp,together,vim" CACHE STRING "The modules that Raw has, with commas")
cmake_path(SET blinky_root NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../..")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
  endif()
  set(CMAKE_C_STANDARD 11)
  set(CMAKE_C_VISIBILITY_PRESET hidden)
  # What nobody calls goes out: the languages and modules that were not chosen.
  add_compile_options(-ffunction-sections -fdata-sections)
  add_subdirectory("${blinky_root}" blinky EXCLUDE_FROM_ALL)
endif()

add_library(blinky_jni SHARED
  "${blinky_root}/bridge/document.c"
  "${blinky_root}/bridge/editor.c"
  "${blinky_root}/bridge/find.c"
  "${blinky_root}/bridge/languages.c"
  "${blinky_root}/bridge/memory.c"
  "${blinky_root}/bridge/text.c"
  "${blinky_root}/bridge/view.c"
  "${blinky_root}/kotlin/native/convert.c"
  "${blinky_root}/kotlin/native/document.c"
  "${blinky_root}/kotlin/native/editor.c"
  "${blinky_root}/kotlin/native/frame.c"
  "${blinky_root}/kotlin/native/module.c"
  "${blinky_root}/kotlin/native/raw.c"
  "${blinky_root}/kotlin/native/text.c"
  "${blinky_root}/kotlin/native/view.c"
  $<TARGET_OBJECTS:blinky_shared_objects>)
target_include_directories(blinky_jni PRIVATE "${blinky_root}" "${blinky_root}/include"
  "${blinky_root}/grammars")
if(NOT ANDROID)
  if(NOT EXISTS "${BLINKY_JAVA_HOME}/include/jni.h")
    message(FATAL_ERROR "There is no JDK at BLINKY_JAVA_HOME: '${BLINKY_JAVA_HOME}'")
  endif()
  string(TOLOWER "${CMAKE_SYSTEM_NAME}" system)
  string(REPLACE "windows" "win32" system "${system}")
  target_include_directories(blinky_jni SYSTEM PRIVATE "${BLINKY_JAVA_HOME}/include"
    "${BLINKY_JAVA_HOME}/include/${system}")
endif()

if(BLINKY_LANGUAGES)
  string(REPLACE "," ";" names "${BLINKY_LANGUAGES}")
  file(READ "${blinky_root}/grammars/all.c" all)
  set(grammars "")
  foreach(name IN LISTS names)
    if(NOT all MATCHES " blk_grammar_${name},")
      message(FATAL_ERROR "BLINKY_LANGUAGES: no language is called '${name}'")
    endif()
    list(APPEND grammars "blk_grammar_${name}")
  endforeach()
  list(JOIN grammars "," grammars)
  target_compile_definitions(blinky_jni PRIVATE "BLK_BRIDGE_GRAMMARS=${grammars}")
endif()
string(REPLACE "," ";" modules "${BLINKY_MODULES}")
foreach(module IN LISTS modules)
  if(NOT module MATCHES "^(large|lsp|together|vim|none)$")
    message(FATAL_ERROR "BLINKY_MODULES: no module is called '${module}'")
  endif()
endforeach()
foreach(module IN ITEMS large lsp together vim)
  if(NOT module IN_LIST modules)
    string(TOUPPER "${module}" name)
    target_compile_definitions(blinky_jni PRIVATE "BLINKY_WITHOUT_${name}")
  endif()
endforeach()

if(APPLE)
  target_link_options(blinky_jni PRIVATE "LINKER:-exported_symbol,_JNI_OnLoad" "LINKER:-dead_strip")
else()
  target_link_options(blinky_jni PRIVATE "LINKER:--gc-sections"
    "LINKER:--version-script=${CMAKE_CURRENT_LIST_DIR}/visible.map")
  set_target_properties(blinky_jni PROPERTIES
    LINK_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/visible.map")
endif()
if(ANDROID)
  # The pages of new phones have 16 KB.
  target_link_options(blinky_jni PRIVATE "LINKER:-z,max-page-size=16384")
endif()
