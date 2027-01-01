# Tests, tools and checks. Nobody who only uses the library reads this file.

# Every program of ours is stopped before it takes the memory of the machine. Plain builds limit
# themselves in `tests/test.c`.
set(sanitizer_environment
  "ASAN_OPTIONS=hard_rss_limit_mb=1024:detect_stack_use_after_return=1:strict_string_checks=1"
  "MSAN_OPTIONS=hard_rss_limit_mb=1024"
  "TSAN_OPTIONS=memory_limit_mb=1024:halt_on_error=1"
  "UBSAN_OPTIONS=print_stacktrace=1")

set(unicode_folder "${PROJECT_SOURCE_DIR}/data/unicode")
set(parity_folder "${PROJECT_SOURCE_DIR}/parity")

add_custom_target(libraries DEPENDS blinky blinky_grammars blinky_large blinky_lsp blinky_together
  blinky_vim)

include(cmake/programs.cmake)

# The Python of the system, if it is 3.11 or later and has its headers: `python_headers` is empty if
# not.
function(blinky_python_find)
  find_program(BLK_PYTHON python3)
  set(headers "")
  if(BLK_PYTHON)
    execute_process(COMMAND "${BLK_PYTHON}" -I -c "import sys, sysconfig
if sys.version_info >= (3, 11): print(sysconfig.get_path('include'), end='')"
      OUTPUT_VARIABLE headers ERROR_QUIET)
    if(NOT EXISTS "${headers}/Python.h")
      set(headers "")
    endif()
  endif()
  set(python_headers "${headers}" PARENT_SCOPE)
endfunction()

# A JDK of 11 or later, for `kotlin/`: `java_home` is empty if there is none.
function(blinky_java_find)
  find_program(BLK_JAVAC javac HINTS ENV JAVA_HOME PATH_SUFFIXES bin)
  set(home "")
  if(BLK_JAVAC)
    file(REAL_PATH "${BLK_JAVAC}" home)
    cmake_path(GET home PARENT_PATH home)
    cmake_path(GET home PARENT_PATH home)
    set(version "")
    if(EXISTS "${home}/release" AND EXISTS "${home}/include/jni.h")
      file(STRINGS "${home}/release" version REGEX "^JAVA_VERSION=")
    endif()
    # Java 8 says `1.8`.
    string(REGEX MATCH "[0-9]+" version "${version}")
    if(NOT version OR version LESS 11)
      set(home "")
    endif()
  endif()
  set(java_home "${home}" PARENT_SCOPE)
endfunction()

# The library of the sanitizer for addresses, which has to be there before a program of others that
# loads ours.
function(blinky_sanitizer_runtime result)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(name "libclang_rt.asan-${CMAKE_SYSTEM_PROCESSOR}.so")
  else()
    set(name libasan.so)
  endif()
  execute_process(COMMAND ${CMAKE_C_COMPILER} "-print-file-name=${name}"
    OUTPUT_VARIABLE path OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "The library of the sanitizer is not at ${path}")
  endif()
  set(${result} "${path}" PARENT_SCOPE)
endfunction()

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # There is no system to run a test on. What is checked is the library itself.
elseif(BLK_SANITIZERS MATCHES "fuzzer")
  include(cmake/fuzzers.cmake)
else()
  include(cmake/tests_api.cmake)
  include(cmake/tests_terminal.cmake)
  include(cmake/tests_core.cmake)
  include(cmake/tests_parity.cmake)
  include(cmake/benches.cmake)
  include(cmake/tools.cmake)
endif()
include(cmake/contents.cmake)
include(cmake/lint.cmake)
