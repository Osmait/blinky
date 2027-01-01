# The package for Kotlin and Java: ADR 0026. Who uses it has Gradle, which calls
# `kotlin/native/CMakeLists.txt`. Here that same file is built with our warnings and sanitizers, and
# the Kotlin and its tests are compiled with the compiler alone, as Gradle needs the network.
#
# The one for threads and the one for memory would complain about the JVM: `bridge_*_test` are for
# them.
if(BLK_SANITIZERS MATCHES "fuzzer|memory|thread" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
    OR NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin)$")
  return()
endif()
blinky_java_find()
find_program(BLK_KOTLINC kotlinc HINTS /opt/android-studio/plugins/Kotlin/kotlinc/bin)
set(kotlinc_program "")
if(BLK_KOTLINC)
  # It may be a link, and its libraries are beside the program. They say its version.
  file(REAL_PATH "${BLK_KOTLINC}" kotlinc_program)
  cmake_path(GET kotlinc_program PARENT_PATH kotlinc_folder)
  set(kotlinc_version "")
  if(EXISTS "${kotlinc_folder}/../build.txt")
    file(READ "${kotlinc_folder}/../build.txt" kotlinc_version)
  endif()
  string(REGEX MATCH "^[0-9]+\\.[0-9]+" kotlinc_version "${kotlinc_version}")
  if(NOT kotlinc_version OR kotlinc_version VERSION_LESS 2.2)
    set(kotlinc_program "")
  endif()
endif()
# Debian and Ubuntu have both in `junit4`.
find_file(BLK_JUNIT junit4.jar HINTS /opt/android-studio/lib /usr/share/java)
# JUnit 4 needs a class of it. Android Studio has it inside of another one.
find_file(BLK_HAMCREST NAMES hamcrest-core-1.3.jar hamcrest-core.jar hamcrest.jar testFramework.jar
  HINTS /opt/android-studio/lib /usr/share/java)
if(NOT java_home OR NOT kotlinc_program OR NOT BLK_JUNIT OR NOT BLK_HAMCREST)
  # In the computer of a person the tests are skipped and say so. In CI it is an error.
  if(DEFINED ENV{CI})
    message(FATAL_ERROR "There is no JDK 11, no kotlinc 2.2 or no JUnit 4 here")
  endif()
  add_test(NAME kotlin COMMAND ${CMAKE_COMMAND} -E echo
    "SKIPPED: there is no JDK 11, no kotlinc 2.2 or no JUnit 4 (BLK_JUNIT and BLK_HAMCREST)")
  set_tests_properties(kotlin PROPERTIES SKIP_REGULAR_EXPRESSION "^SKIPPED:")
  return()
endif()

set(BLINKY_JAVA_HOME "${java_home}")
add_subdirectory(kotlin/native)
set_target_properties(blinky_jni PROPERTIES EXCLUDE_FROM_ALL FALSE)
target_link_libraries(blinky_jni PRIVATE blinky_warnings)
if(BLK_SANITIZERS AND CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_link_options(blinky_jni PRIVATE -shared-libasan)
endif()

# The compiler takes some ten seconds, so it runs once for all: the package, and then its tests, the
# example and the code of the page.
set(kotlin_folder "${PROJECT_BINARY_DIR}/kotlin")
set(kotlin_page "${PROJECT_SOURCE_DIR}/docs/guide/kotlin.md")
file(GLOB_RECURSE kotlin_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/kotlin/src/main/*.kt")
file(GLOB_RECURSE kotlin_tests CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/kotlin/src/test/*.kt"
  "${PROJECT_SOURCE_DIR}/kotlin/src/test/*.java" "${PROJECT_SOURCE_DIR}/examples/kotlin/*.kt")
set(kotlinc "${CMAKE_COMMAND}" -E env "JAVA_HOME=${java_home}"
  "JAVA_OPTS=-Xmx1g -XX:ActiveProcessorCount=2"
  "${kotlinc_program}" -Werror -jvm-target 11 -Xjdk-release=11)
add_custom_command(OUTPUT "${kotlin_folder}/blinky.jar"
  COMMAND ${kotlinc} -Xexplicit-api=strict -language-version 2.2 -api-version 2.2
    -d "${kotlin_folder}/blinky.jar" "${PROJECT_SOURCE_DIR}/kotlin/src/main/kotlin"
  DEPENDS ${kotlin_sources} VERBATIM)
set(kotlin_libraries "${kotlin_folder}/blinky.jar" "${kotlinc_folder}/../lib/kotlin-stdlib.jar"
  "${kotlinc_folder}/../lib/kotlin-test.jar" "${kotlinc_folder}/../lib/kotlin-test-junit.jar"
  "${BLK_JUNIT}" "${BLK_HAMCREST}")
list(JOIN kotlin_libraries ":" kotlin_path)
# Kotlin reads the tests in Java, and then `javac` compiles them against the ones in Kotlin.
add_custom_command(OUTPUT "${kotlin_folder}/tests.stamp"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${kotlin_folder}/page"
  COMMAND "$<TARGET_FILE:guide>" kotlin "${kotlin_page}" "${kotlin_folder}/page/Page.kt"
  COMMAND "$<TARGET_FILE:guide>" java "${kotlin_page}" "${kotlin_folder}/page/App.java"
  COMMAND ${kotlinc} -cp "${kotlin_path}" -Xfriend-paths=${kotlin_folder}/blinky.jar
    -d "${kotlin_folder}/tests" ${kotlin_tests}
    "${kotlin_folder}/page/Page.kt" "${kotlin_folder}/page/App.java"
  COMMAND "${java_home}/bin/javac" --release 11 -Xlint:all -Werror
    -cp "${kotlin_path}:${kotlin_folder}/tests"
    -d "${kotlin_folder}/tests" "${PROJECT_SOURCE_DIR}/kotlin/src/test/java/JavaTest.java"
    "${kotlin_folder}/page/App.java"
  COMMAND "${CMAKE_COMMAND}" -E touch "${kotlin_folder}/tests.stamp"
  DEPENDS "${kotlin_folder}/blinky.jar" ${kotlin_tests} "${kotlin_page}" guide VERBATIM)
add_custom_target(kotlin_tests ALL DEPENDS "${kotlin_folder}/tests.stamp")

# `-Xcheck:jni` looks at each call of ours to the JVM, and stops if one is wrong.
set(java "${java_home}/bin/java" -Dstdout.encoding=UTF-8 -XX:ActiveProcessorCount=2 -Xmx1g
  "-Dblinky.library=$<TARGET_FILE:blinky_jni>" -cp "${kotlin_path}:${kotlin_folder}/tests")
set(kotlin_environment "BLINKY=1")
if(BLK_SANITIZERS MATCHES "address")
  blinky_sanitizer_runtime(runtime)
  # The JVM reads address zero on purpose, and forgets memory at its end.
  set(kotlin_environment "LD_PRELOAD=${runtime}"
    "ASAN_OPTIONS=handle_segv=0:detect_leaks=0:allow_user_segv_handler=1"
    "UBSAN_OPTIONS=print_stacktrace=1")
endif()
foreach(test IN ITEMS Document Editor View Safety Raw Java)
  string(TOLOWER "kotlin_${test}" name)
  add_test(NAME ${name} COMMAND ${java} -Xcheck:jni -ea org.junit.runner.JUnitCore ${test}Test)
  set_tests_properties(${name} PROPERTIES TIMEOUT 180 ENVIRONMENT "${kotlin_environment}"
    FAIL_REGULAR_EXPRESSION "WARNING in native method;WARNING: JNI;FATAL ERROR in native")
endforeach()
add_test(NAME kotlin_example COMMAND ${java} EditorKt)
set_tests_properties(kotlin_example PROPERTIES TIMEOUT 60 ENVIRONMENT "${kotlin_environment}"
  PASS_REGULAR_EXPRESSION "Zoë 🎈.*a cursor in row 4, after 31 letters.*a cursor in row 2, after 17")
add_test(NAME guide_kotlin COMMAND ${CMAKE_COMMAND}
  -D "INTERPRETER=${CMAKE_COMMAND};-E;env;${kotlin_environment};${java}" -D PROGRAM=page.Page
  -D "GUIDE=$<TARGET_FILE:guide>" -D "PAGE=${kotlin_page}" -D "FOLDER=${kotlin_folder}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_guide.cmake")
set_tests_properties(guide_kotlin PROPERTIES TIMEOUT 60)
