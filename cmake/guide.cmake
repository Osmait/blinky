# The code of each page of `docs/guide/` is a program: it is built as the rest, it runs, and it has
# to print what the page says. The code of `web.md` is JavaScript, and `cmake/web.cmake` has it.
if(CMAKE_SYSTEM_NAME STREQUAL "Generic" OR BLK_SANITIZERS MATCHES "fuzzer")
  return()
endif()

blinky_program(guide tools/guide/main.c)
set(guide_folder "${PROJECT_BINARY_DIR}/guide_pages")
file(MAKE_DIRECTORY "${guide_folder}")

# A program with the code of a page, `ARGN` being what builds it besides.
function(blinky_guide_program name page)
  add_custom_command(OUTPUT "${guide_folder}/${name}.c"
    COMMAND guide c "${PROJECT_SOURCE_DIR}/${page}" "${guide_folder}/${name}.c"
    DEPENDS guide "${PROJECT_SOURCE_DIR}/${page}" VERBATIM)
  add_executable(${name} ${ARGN} "${guide_folder}/${name}.c")
  target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/docs/guide")
  target_compile_definitions(${name} PRIVATE _POSIX_C_SOURCE=200809L)
  target_compile_options(${name} PRIVATE -pthread)
  target_link_options(${name} PRIVATE -pthread)
  target_link_libraries(${name} PRIVATE blinky_grammars blinky_large blinky_lsp blinky_together
    blinky_vim blinky_warnings)
endfunction()

foreach(page IN ITEMS start memory threads frame person places direction code marks find snippets diff servers typing
    together vim large)
  blinky_guide_program(guide_${page} "docs/guide/${page}.md")
  add_test(NAME guide_${page} COMMAND ${CMAKE_COMMAND} -D "PROGRAM=$<TARGET_FILE:guide_${page}>"
    -D "GUIDE=$<TARGET_FILE:guide>" -D "PAGE=${PROJECT_SOURCE_DIR}/docs/guide/${page}.md"
    -D "FOLDER=${guide_folder}" -P "${PROJECT_SOURCE_DIR}/cmake/check_guide.cmake")
  set_tests_properties(guide_${page} PROPERTIES TIMEOUT 60 ENVIRONMENT "${sanitizer_environment}")
endforeach()

# A page that says another thing, and pages whose blocks nobody would read.
blinky_guide_program(sample_guide_output tests/samples/guide/output.md)
add_test(NAME sample_guide_output COMMAND ${CMAKE_COMMAND} -D "EXPECTED=And it prints:"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND}
  -D "PROGRAM=$<TARGET_FILE:sample_guide_output>" -D "GUIDE=$<TARGET_FILE:guide>"
  -D "PAGE=${PROJECT_SOURCE_DIR}/tests/samples/guide/output.md" -D "FOLDER=${guide_folder}"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_guide.cmake")
foreach(sample IN ITEMS "language:a block without a language" "end:a block without an end"
    "empty:no block of that language" "zero:a line with a zero")
  string(REGEX REPLACE ":.*" "" name "${sample}")
  string(REGEX REPLACE ".*:" "" expected "${sample}")
  add_test(NAME sample_guide_${name} COMMAND ${CMAKE_COMMAND} -D "EXPECTED=${expected}"
    -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- $<TARGET_FILE:guide> c
    "${PROJECT_SOURCE_DIR}/tests/samples/guide/${name}.md" "${guide_folder}/sample_${name}.c")
endforeach()
