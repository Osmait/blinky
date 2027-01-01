# The package for Go, which is `go.mod`, `sources.go` and `go/`. ADR 0024. Go builds it by itself, from the
# files of C beside its own, which only include the ones of `src/`, `bridge/` and `grammars/`.
set(go_files go/blinky/bridge.c go/blinky/core.c go/blinky/measure.c
  go/blinky/abap_grammar.c
  go/blinky/aes_grammar.c
  go/blinky/all_grammar.c
  go/blinky/apex_grammar.c
  go/blinky/azcli_grammar.c
  go/blinky/bat_grammar.c
  go/blinky/bicep_grammar.c
  go/blinky/cameligo_grammar.c
  go/blinky/c_grammar.c
  go/blinky/clojure_grammar.c
  go/blinky/cmake_grammar.c
  go/blinky/coffeescript_grammar.c
  go/blinky/cpp_grammar.c
  go/blinky/csharp_grammar.c
  go/blinky/csp_grammar.c
  go/blinky/css_grammar.c
  go/blinky/cypher_grammar.c
  go/blinky/dart_grammar.c
  go/blinky/dockerfile_grammar.c
  go/blinky/ecl_grammar.c
  go/blinky/elixir_grammar.c
  go/blinky/files_grammar.c
  go/blinky/flow9_grammar.c
  go/blinky/freemarker2_grammar.c
  go/blinky/freemarker2_tag_angle_interpolation_bracket_grammar.c
  go/blinky/freemarker2_tag_angle_interpolation_dollar_grammar.c
  go/blinky/freemarker2_tag_auto_interpolation_bracket_grammar.c
  go/blinky/freemarker2_tag_auto_interpolation_dollar_grammar.c
  go/blinky/freemarker2_tag_bracket_interpolation_bracket_grammar.c
  go/blinky/freemarker2_tag_bracket_interpolation_dollar_grammar.c
  go/blinky/fsharp_grammar.c
  go/blinky/go_grammar.c
  go/blinky/graphql_grammar.c
  go/blinky/handlebars_grammar.c
  go/blinky/hcl_grammar.c
  go/blinky/html_grammar.c
  go/blinky/ini_grammar.c
  go/blinky/java_grammar.c
  go/blinky/javascript_grammar.c
  go/blinky/json_grammar.c
  go/blinky/julia_grammar.c
  go/blinky/kotlin_grammar.c
  go/blinky/less_grammar.c
  go/blinky/lexon_grammar.c
  go/blinky/liquid_grammar.c
  go/blinky/lua_grammar.c
  go/blinky/m3_grammar.c
  go/blinky/makefile_grammar.c
  go/blinky/markdown_grammar.c
  go/blinky/mdx_grammar.c
  go/blinky/mips_grammar.c
  go/blinky/msdax_grammar.c
  go/blinky/mysql_grammar.c
  go/blinky/objective_c_grammar.c
  go/blinky/of_file_grammar.c
  go/blinky/pascal_grammar.c
  go/blinky/pascaligo_grammar.c
  go/blinky/perl_grammar.c
  go/blinky/pgsql_grammar.c
  go/blinky/php_grammar.c
  go/blinky/pla_grammar.c
  go/blinky/plaintext_grammar.c
  go/blinky/postiats_grammar.c
  go/blinky/powerquery_grammar.c
  go/blinky/powershell_grammar.c
  go/blinky/proto_grammar.c
  go/blinky/pug_grammar.c
  go/blinky/python_grammar.c
  go/blinky/qsharp_grammar.c
  go/blinky/razor_grammar.c
  go/blinky/redis_grammar.c
  go/blinky/redshift_grammar.c
  go/blinky/restructuredtext_grammar.c
  go/blinky/r_grammar.c
  go/blinky/ruby_grammar.c
  go/blinky/rust_grammar.c
  go/blinky/sb_grammar.c
  go/blinky/scala_grammar.c
  go/blinky/scheme_grammar.c
  go/blinky/scss_grammar.c
  go/blinky/shell_grammar.c
  go/blinky/sol_grammar.c
  go/blinky/sparql_grammar.c
  go/blinky/sql_grammar.c
  go/blinky/st_grammar.c
  go/blinky/swift_grammar.c
  go/blinky/systemverilog_grammar.c
  go/blinky/tcl_grammar.c
  go/blinky/toml_grammar.c
  go/blinky/twig_grammar.c
  go/blinky/typescript_grammar.c
  go/blinky/typespec_grammar.c
  go/blinky/vb_grammar.c
  go/blinky/verilog_grammar.c
  go/blinky/wgsl_grammar.c
  go/blinky/xml_grammar.c
  go/blinky/yaml_grammar.c
  go/blinky/zig_grammar.c)
if(CMAKE_SYSTEM_NAME STREQUAL "Generic" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  return()
endif()
list(JOIN blinky_sources "," go_sources)
set(go_grammars "")
foreach(file IN LISTS grammars)
  file(RELATIVE_PATH file "${PROJECT_SOURCE_DIR}" "${file}")
  list(APPEND go_grammars "${file}")
endforeach()
list(JOIN go_grammars "," go_grammars)
set(go_lists "-DROOT=${PROJECT_SOURCE_DIR}" "-DSOURCES=${go_sources}" "-DGRAMMARS=${go_grammars}")
set(go_script -P "${PROJECT_SOURCE_DIR}/cmake/check_go.cmake")
add_custom_target(go_written COMMAND ${CMAKE_COMMAND} ${go_lists} -DWRITES=ON ${go_script} VERBATIM)
add_test(NAME go_lists COMMAND ${CMAKE_COMMAND} ${go_lists} -DONLY_LISTS=ON ${go_script})
add_test(NAME sample_go_lists COMMAND ${CMAKE_COMMAND} -D "EXPECTED=core.c is not what CMakeLists.txt says"
  -P "${PROJECT_SOURCE_DIR}/cmake/check_rejected.cmake" -- ${CMAKE_COMMAND} ${go_lists}
  "-DSOURCES=${go_sources},src/text/another.c" -DONLY_LISTS=ON ${go_script})

function(blinky_go kind)
  add_test(NAME go_${kind} COMMAND ${CMAKE_COMMAND} ${go_lists} "-DFOLDER=${PROJECT_BINARY_DIR}/go"
    "-DGUIDE=$<TARGET_FILE:guide>" -DKIND=${kind} ${go_script})
  # They share what Go compiled, and each one uses two processors.
  set_tests_properties(go_${kind} PROPERTIES TIMEOUT 1200 LABELS packaging PROCESSORS 2
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
endfunction()
if(BLK_SANITIZERS MATCHES "address")
  blinky_go(asan)
elseif(BLK_SANITIZERS MATCHES "thread")
  blinky_go(race)
elseif(NOT BLK_SANITIZERS)
  blinky_go(plain)
  blinky_go(pointers)
endif()
