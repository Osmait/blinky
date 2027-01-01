# The package for Swift, which is `Package.swift` and `swift/`. ADR 0023. SwiftPM builds it by itself,
# with `swift/CBlinky/exact.c` in the place of the files that round once. Here it only runs, once
# as it is and once with the C under the sanitizer.
if(CMAKE_SYSTEM_NAME STREQUAL "Generic" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  return()
endif()
list(JOIN exact_files "," exact_joined)
set(swift_check "-DROOT=${PROJECT_SOURCE_DIR}" "-DEXACT=${exact_joined}"
  "-DFOLDER=${PROJECT_BINARY_DIR}/swift" "-DGUIDE=$<TARGET_FILE:guide>")
set(swift_script -P "${PROJECT_SOURCE_DIR}/cmake/check_swift.cmake")
if(BLK_SANITIZERS MATCHES "address")
  add_test(NAME swift_sanitized COMMAND ${CMAKE_COMMAND} ${swift_check} -DSANITIZED=ON
    ${swift_script})
  set_tests_properties(swift_sanitized PROPERTIES TIMEOUT 1200 LABELS packaging
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
elseif(NOT BLK_SANITIZERS)
  add_test(NAME swift COMMAND ${CMAKE_COMMAND} ${swift_check} ${swift_script})
  set_tests_properties(swift PROPERTIES TIMEOUT 1200 LABELS packaging
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
  add_test(NAME sample_swift_exact COMMAND ${CMAKE_COMMAND}
    -D "EXPECTED=src/text/tree.c rounds once, and is not in"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
    "-DROOT=${PROJECT_SOURCE_DIR}" "-DEXACT=${exact_joined},src/text/tree.c" -DONLY_LISTS=ON
    ${swift_script})
endif()
