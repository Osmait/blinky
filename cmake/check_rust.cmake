# Runs one of the checks of the crates of `rust/`. Without cargo, or without the crate `cc`, which is the
# only one that they need, it is skipped and says so. In CI cargo gets it, as `Cargo.lock` says.
#
# Usage: cmake -D DO=test|lint|doc|package|guide -D CARGO=cargo -D ROOT=folder -D FOLDER=folder
#   [-D GUIDE=guide] -P cmake/check_rust.cmake
cmake_minimum_required(VERSION 3.25)
set(how --locked)
if(NOT DEFINED ENV{CI})
  set(how --locked --offline)
  execute_process(COMMAND "${CARGO}" metadata ${how} --format-version 1
    WORKING_DIRECTORY "${ROOT}/rust" OUTPUT_QUIET ERROR_VARIABLE error RESULT_VARIABLE result)
  if(error MATCHES "--offline|offline mode")
    message(STATUS "SKIPPED: cargo does not have the crate cc. `cargo fetch` in rust/ gets it")
    return()
  elseif(NOT result EQUAL 0)
    message(FATAL_ERROR "${error}")
  endif()
endif()

function(cargo folder)
  execute_process(COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${FOLDER}/target" "${CARGO}" ${ARGN}
    WORKING_DIRECTORY "${folder}" COMMAND_ECHO STDOUT RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "cargo ${ARGV1} fails in ${folder}")
  endif()
endfunction()

set(all --workspace --features
  blinky/all-languages,blinky/vim,blinky/lsp,blinky/together,blinky/large)
if(DO STREQUAL "test")
  cargo("${ROOT}/rust" test ${how} ${all})
elseif(DO STREQUAL "lint")
  cargo("${ROOT}/rust" fmt --check)
  cargo("${ROOT}/rust" clippy ${how} ${all} --all-targets -- -D warnings)
  # Who asks for nothing has no warning either.
  cargo("${ROOT}/rust" clippy ${how} --workspace -- -D warnings)
elseif(DO STREQUAL "doc")
  set(ENV{RUSTDOCFLAGS} "-D warnings")
  cargo("${ROOT}/rust" doc ${how} ${all} --no-deps)
elseif(DO STREQUAL "package")
  # What a stranger would get, made and compiled from what is packed. `publish = false`, which stays
  # until the owner says so, does not let cargo pack two that need each other, so this is a copy.
  set(copy "${FOLDER}/package")
  file(REMOVE_RECURSE "${copy}")
  file(COPY "${ROOT}/rust" DESTINATION "${copy}")
  foreach(name IN ITEMS src include grammars modules LICENSE THIRD_PARTY_NOTICES.md)
    file(CREATE_LINK "${ROOT}/${name}" "${copy}/${name}" SYMBOLIC)
  endforeach()
  foreach(crate IN ITEMS blinky-sys blinky)
    file(READ "${copy}/rust/${crate}/Cargo.toml" manifest)
    if(NOT manifest MATCHES "\npublish = false\n")
      message(FATAL_ERROR "${crate} can be published by mistake")
    endif()
    string(REPLACE "\npublish = false\n" "\n" manifest "${manifest}")
    file(WRITE "${copy}/rust/${crate}/Cargo.toml" "${manifest}")
  endforeach()
  cargo("${copy}/rust" package ${how} --workspace --allow-dirty)
elseif(DO STREQUAL "guide")
  # The page, as it is, but for the address: it is the repository that is being tested.
  set(app "${FOLDER}/guide")
  set(page "${ROOT}/docs/guide/rust.md")
  file(MAKE_DIRECTORY "${app}/src")
  execute_process(COMMAND "${GUIDE}" toml "${page}" "${app}/dependencies.toml" COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${GUIDE}" rust "${page}" "${app}/src/main.rs" COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${GUIDE}" output "${page}" "${app}/wanted" COMMAND_ERROR_IS_FATAL ANY)
  file(READ "${app}/dependencies.toml" dependencies)
  set(address "git = \"https://github.com/Osmait/blinky\"")
  if(NOT dependencies MATCHES "${address}")
    message(FATAL_ERROR "${page} does not take the crate from the repository")
  endif()
  string(REPLACE "${address}" "path = \"${ROOT}/rust/blinky\"" dependencies "${dependencies}")
  file(WRITE "${app}/Cargo.toml" "[package]\nname = \"editor\"\nversion = \"0.1.0\"\n"
    "edition = \"2021\"\n\n[workspace]\n${dependencies}")
  file(COPY_FILE "${ROOT}/rust/Cargo.lock" "${app}/Cargo.lock")
  list(REMOVE_ITEM how --locked) # The app is not in that file.
  cargo("${app}" build ${how})
  execute_process(COMMAND "${FOLDER}/target/debug/editor" OUTPUT_VARIABLE given
    COMMAND_ERROR_IS_FATAL ANY)
  file(READ "${app}/wanted" wanted)
  if(NOT given STREQUAL wanted)
    message(FATAL_ERROR "${page} says that its code prints this:\n${wanted}\nAnd it prints:\n${given}")
  endif()
else()
  message(FATAL_ERROR "There is no check '${DO}'")
endif()
