# The package for Swift, with its own tools: its tests, its example, the code of its page of the guide,
# and what the compiler has to refuse. Needs a Swift of 6.2 or later.
#
# Usage: cmake -D ROOT=folder -D FOLDER=folder -D GUIDE=guide -D EXACT=a,b [-D SANITIZED=ON]
#   [-D ONLY_LISTS=ON] -P cmake/check_swift.cmake
cmake_minimum_required(VERSION 3.25)
string(REPLACE "," ";" exact_files "${EXACT}")
file(READ "${ROOT}/Package.swift" package)
file(READ "${ROOT}/swift/CBlinky/exact.c" exact)
foreach(file IN LISTS exact_files)
  string(REGEX REPLACE "^src/" "" name "${file}")
  if(NOT package MATCHES "\"${name}\"" OR NOT exact MATCHES "\"\\.\\./\\.\\./${file}\"")
    message(FATAL_ERROR "${file} rounds once, and is not in Package.swift and in exact.c")
  endif()
endforeach()
if(ONLY_LISTS)
  return()
endif()
function(skipped reason)
  if(DEFINED ENV{CI})
    message(FATAL_ERROR "${reason}")
  endif()
  message("SKIPPED: ${reason}")
endfunction()
find_program(SWIFT swift)
if(NOT SWIFT)
  skipped("there is no Swift here")
  return()
endif()
execute_process(COMMAND "${SWIFT}" --version OUTPUT_VARIABLE version ERROR_QUIET
  COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "Swift version ([0-9]+\\.[0-9]+)" version "${version}")
if(CMAKE_MATCH_1 VERSION_LESS 6.2)
  skipped("this Swift is ${CMAKE_MATCH_1}, and the tests need 6.2")
  return()
endif()
cmake_host_system_information(RESULT system QUERY OS_NAME)

# The sanitizer only looks at the C, which is what has pointers. In Linux the driver of Swift looks for
# its library where some packages of it do not leave it, so it is said where it is. It has to be the
# first one of the program.
set(flags "")
set(run "")
if(SANITIZED AND system STREQUAL "Linux")
  file(REAL_PATH "${SWIFT}" program)
  get_filename_component(swift_folder "${program}" DIRECTORY)
  file(GLOB_RECURSE runtimes "${swift_folder}/../lib/clang/*/libclang_rt.asan-x86_64.so"
    "${swift_folder}/../lib/clang/*/libclang_rt.asan-aarch64.so"
    "${swift_folder}/../lib/clang/*/libclang_rt.asan.so")
  if(NOT runtimes)
    skipped("this Swift has no address sanitizer")
    return()
  endif()
  list(GET runtimes 0 runtime)
  get_filename_component(runtime_folder "${runtime}" DIRECTORY)
  set(flags -Xcc -fsanitize=address -Xlinker "${runtime}" -Xlinker -rpath -Xlinker
    "${runtime_folder}")
  set(run ${CMAKE_COMMAND} -E env "LD_PRELOAD=${runtime}" ASAN_OPTIONS=detect_leaks=1)
elseif(SANITIZED)
  set(flags --sanitize=address)
endif()
set(package --package-path "${ROOT}" --scratch-path "${FOLDER}/build" --cache-path
  "${FOLDER}/cache" --jobs 2 ${flags})

# Other tests leave links to the sources in `build/`, as `rust_package`. SwiftPM may go there before it
# goes to `src/`, as the disk gives the folders in any order, and then the library is empty. So this
# looks at what each target leaves out, and not at whether it went well today.
if(EXISTS "${ROOT}/build")
  execute_process(COMMAND "${SWIFT}" package --package-path "${ROOT}" --scratch-path
    "${FOLDER}/build" --cache-path "${FOLDER}/cache" dump-package OUTPUT_VARIABLE manifest
    COMMAND_ERROR_IS_FATAL ANY)
  string(JSON count LENGTH "${manifest}" targets)
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON name GET "${manifest}" targets ${index} name)
    string(JSON path ERROR_VARIABLE none GET "${manifest}" targets ${index} path)
    string(JSON left_out GET "${manifest}" targets ${index} exclude)
    if(path STREQUAL "." AND NOT left_out MATCHES "\"build\"")
      message(FATAL_ERROR "The target ${name} of Package.swift does not leave out `build/`")
    endif()
  endforeach()
endif()

execute_process(COMMAND "${SWIFT}" build --build-tests ${package} RESULT_VARIABLE result
  OUTPUT_VARIABLE output ERROR_VARIABLE output)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "The package does not build:\n${output}")
endif()
# Something that is wrong in the C is told by its own checks. Here nothing is.
string(REGEX MATCHALL "[^\n]*(swift/Blinky|tests/swift|examples/swift|bridge)/[^\n]*warning:[^\n]*"
  warnings "${output}")
if(warnings)
  message(FATAL_ERROR "${warnings}")
endif()
execute_process(COMMAND "${SWIFT}" build --show-bin-path ${package} OUTPUT_VARIABLE products
  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)

# The program with the tests, or `swift test` where it has another name.
if(EXISTS "${products}/BlinkyTests-test-runner")
  set(tests ${run} "${products}/BlinkyTests-test-runner" --testing-library swift-testing)
else()
  set(tests "${SWIFT}" test --skip-build ${package})
endif()
execute_process(COMMAND ${tests} RESULT_VARIABLE result OUTPUT_VARIABLE output
  ERROR_VARIABLE output)
if(NOT result EQUAL 0 OR NOT output MATCHES "Test run with [0-9]+ tests [^\n]*passed")
  message(FATAL_ERROR "${output}")
endif()

execute_process(COMMAND ${run} "${products}/blinky-example" OUTPUT_VARIABLE output
  COMMAND_ERROR_IS_FATAL ANY)
string(ASCII 27 escape)
if(NOT output MATCHES "${escape}\\[35mfunc" OR NOT output MATCHES "After one undo:")
  message(FATAL_ERROR "The example prints this:\n${output}")
endif()

# An app that takes the products of the package as they are. SwiftPM would tell it where the C is.
file(WRITE "${FOLDER}/modules/module.modulemap" "module CBlinky {
  umbrella header \"${ROOT}/swift/CBlinky/include/blinky_swift.h\"
  export *
}
")
set(swiftc "${SWIFT}c" -swift-version 6 -I "${products}" -I "${products}/Modules"
  -I "${FOLDER}/modules" -Xcc "-I${ROOT}/swift/CBlinky/include" -module-cache-path
  "${FOLDER}/modules")
set(page "${ROOT}/docs/guide/swift.md")
execute_process(COMMAND "${GUIDE}" swift "${page}" "${FOLDER}/main.swift"
  COMMAND_ERROR_IS_FATAL ANY)
set(link ${flags})
list(REMOVE_ITEM link --sanitize=address)
if(SANITIZED AND NOT system STREQUAL "Linux")
  list(APPEND link -sanitize=address)
endif()
execute_process(COMMAND ${swiftc} "${FOLDER}/main.swift" -L "${products}" -lBlinky -lCBlinky
  ${link} -o "${FOLDER}/guide_swift" RESULT_VARIABLE result ERROR_VARIABLE output)
if(NOT result EQUAL 0 OR output MATCHES "warning:")
  message(FATAL_ERROR "The code of ${page}:\n${output}")
endif()
execute_process(COMMAND "${GUIDE}" output "${page}" "${FOLDER}/wanted" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${run} "${FOLDER}/guide_swift" OUTPUT_VARIABLE output
  COMMAND_ERROR_IS_FATAL ANY)
file(READ "${FOLDER}/wanted" wanted)
if(NOT output STREQUAL wanted)
  message(FATAL_ERROR "${page} says that its code prints this:\n${wanted}\nAnd it prints:\n${output}")
endif()

# And what it may not write. The checks of concurrency come after the ones of types.
foreach(sample IN ITEMS "another_task:data races" "shared:non-Sendable type 'View'")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  execute_process(COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${ROOT}/cmake/check_rejected.cmake" -- ${swiftc} -parse-as-library
    -emit-sil -o /dev/null "${ROOT}/tests/swift/samples/${name}.swift" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
