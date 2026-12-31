# Asks Monaco and Neovim about cases that nobody has seen, and plays them here. The recorded ones of
# parity/ and tests/vim/ are always the same, and what they leave out was found by people.
#
# Usage: cmake [-D VSCODE=…] [-D DEFINITIONS=…] [-D SEED=…] [-D TIMES=1] [-D ONLY=…] -P cmake/compare.cmake
#
# SEED is the date if it is not given, so that each night has its own cases, and the same one gives
# the same cases again. TIMES is for more of them. ONLY is a pattern with the names of some. VSCODE
# is the compiled copy that oracle/README.md asks for, and build/vscode if it is not given; it says
# what DEFINITIONS is too, which is in build/monaco-editor. The sessions with a whole editor need the
# browser of CHROMIUM, as the tests of the web do, or the one that Playwright downloaded. What is not
# there is left out, and says so. The cases stay in build/compare/. The preset gcc has to be built.
#
# A case that is not the same is an error of Blinky, or a line of docs/DIVERGENCES.md that the oracle
# has to leave out. Then it becomes a test, as small as it can be.
cmake_minimum_required(VERSION 3.25)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(folder "${root}/build/compare")
set(programs "${root}/build/gcc")
if(NOT DEFINED SEED)
  string(TIMESTAMP SEED "%Y%m%d")
endif()
if(NOT DEFINED TIMES)
  set(TIMES 1)
endif()
if(NOT SEED MATCHES "^[1-9][0-9]*$" OR NOT TIMES MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "SEED and TIMES are numbers, and not '${SEED}' and '${TIMES}'")
endif()
if(NOT DEFINED VSCODE)
  set(VSCODE "${root}/build/vscode")
endif()
if(NOT DEFINED DEFINITIONS)
  set(DEFINITIONS "${root}/build/monaco-editor/definitions")
endif()
if("$ENV{CHROMIUM}" STREQUAL "")
  set(chromium "the browser of CHROMIUM")
  file(GLOB browsers "$ENV{HOME}/.cache/ms-playwright/chromium_headless_shell-*/*/chrome-headless-shell")
  if(browsers)
    list(GET browsers -1 chromium)
  endif()
  set(ENV{CHROMIUM} "${chromium}")
endif()
find_program(NODE node)
if(NOT NODE)
  message(FATAL_ERROR "The oracles need Node")
endif()
file(MAKE_DIRECTORY "${folder}")
set(wrong "")
set(skipped "")

# Whether one of them was asked for, and what it needs is there.
function(is_wanted name result)
  set(${result} FALSE PARENT_SCOPE)
  if(DEFINED ONLY AND NOT name MATCHES "${ONLY}")
    return()
  endif()
  foreach(needed IN LISTS ARGN)
    if(NOT EXISTS "${needed}")
      message(STATUS "${name}: SKIPPED, as '${needed}' is not there")
      set(skipped "${skipped};${name}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${result} TRUE PARENT_SCOPE)
endfunction()

# Runs an oracle, and then the program that plays what it wrote.
function(compare name program cases)
  string(TIMESTAMP start "%s")
  # What V8 compiles after some uses of a pattern loses a match now and then, and what it
  # interprets does not: seed 20261227 of `find` has one.
  execute_process(COMMAND "${NODE}" --regexp-interpret-all ${ARGN} WORKING_DIRECTORY "${root}" RESULT_VARIABLE result
    OUTPUT_FILE "${folder}/${name}.asked.txt" ERROR_FILE "${folder}/${name}.asked.txt"
    TIMEOUT 3600)
  if(result EQUAL 0)
    execute_process(COMMAND "${programs}/${program}" ${cases} WORKING_DIRECTORY "${root}"
      RESULT_VARIABLE result OUTPUT_FILE "${folder}/${name}.txt" ERROR_FILE "${folder}/${name}.txt"
      TIMEOUT 3600)
    set(says "${folder}/${name}.txt")
  else()
    set(says "${folder}/${name}.asked.txt")
  endif()
  string(TIMESTAMP end "%s")
  math(EXPR seconds "${end} - ${start}")
  if(result EQUAL 0)
    message(STATUS "${name}: the same, in ${seconds} s")
  else()
    message(STATUS "${name}: NOT THE SAME, in ${seconds} s. ${says} says what")
    set(wrong "${wrong};${name}" PARENT_SCOPE)
  endif()
endfunction()

# Plays the cases of the last oracle again with another program.
function(play name program cases)
  execute_process(COMMAND "${programs}/${program}" ${cases} WORKING_DIRECTORY "${root}"
    RESULT_VARIABLE result OUTPUT_FILE "${folder}/${name}.txt" ERROR_FILE "${folder}/${name}.txt"
    TIMEOUT 3600)
  if(result EQUAL 0)
    message(STATUS "${name}: the same")
  else()
    message(STATUS "${name}: NOT THE SAME. ${folder}/${name}.txt says what")
    set(wrong "${wrong};${name}" PARENT_SCOPE)
  endif()
endfunction()

# The ones that take VSCODE OUTPUT HOW_MANY SEED: name, program and how many.
foreach(one
    "brackets|brackets_replay|300" "completion|completion_replay|2000"
    "completion-near|completion_near_replay|500" "diff|diff_replay|3000"
    "find|find_replay|3000" "finding|finding_replay|200" "fuzzy|fuzzy_replay|5000"
    "ghosts|ghosts_replay|2000" "given|given_replay|300" "globs|lsp_glob_replay|2000"
    "guides|guides_replay|300" "headings|headings_replay|1000" "letters|letters_replay|3000"
    "looks|looks_replay|2000" "monarch|monarch_replay|500" "places|places_replay|3000"
    "replace|replace_replay|3000" "sessions|text_replay|500" "smaller|smaller_replay|1000"
    "suggestions|suggestions_replay|1000" "written|written_replay|1000")
  string(REPLACE "|" ";" one "${one}")
  list(GET one 0 name)
  list(GET one 1 program)
  list(GET one 2 count)
  is_wanted("${name}" wanted "${VSCODE}/out")
  if(wanted)
    math(EXPR count "${count} * ${TIMES}")
    set(output "${folder}/${name}.jsonl")
    compare("${name}" "${program}" "${output}"
      "oracle/${name}.mjs" "${VSCODE}" "${output}" ${count} ${SEED})
  endif()
endforeach()

is_wanted(folds wanted "${VSCODE}/out" "${DEFINITIONS}")
if(wanted)
  math(EXPR count "150 * ${TIMES}")
  compare(folds folds_replay "${folder}/folds.jsonl"
    oracle/folds.mjs "${VSCODE}" "${DEFINITIONS}" "${folder}/folds.jsonl" ${count} ${SEED})
endif()

# Whole sessions of editing, in the browser: name, and what each one asks for.
foreach(one "mix|own:mix-own?0/1/${SEED}/600" "mix-more|own:mix-own?0/1/${SEED}1/300/1"
    "mix-inside|own:mix-own?0/1/${SEED}2/600/0/1"
    "mix-unknown|own:mix-own?0/1/${SEED}3/300/0/2"
    "lines|own:lines-own?0/1/${SEED}" "small|own:small-own?0/1/${SEED}"
    "snippet-sessions|own:snippet-own?0/6/${SEED}")
  string(REPLACE "|" ";" one "${one}")
  list(GET one 0 name)
  list(GET one 1 asked)
  is_wanted("${name}" wanted "${VSCODE}/out" "$ENV{CHROMIUM}")
  if(wanted)
    execute_process(COMMAND "${NODE}" oracle/cursor.mjs "${VSCODE}" "${folder}/${name}.jsonl" "${asked}"
      WORKING_DIRECTORY "${root}" RESULT_VARIABLE result OUTPUT_FILE "${folder}/${name}.asked.txt"
      ERROR_FILE "${folder}/${name}.asked.txt" TIMEOUT 3600)
    if(result EQUAL 0)
      set(ENV{BLINKY_REPLAY_LANGUAGES} "${folder}/${name}-languages.jsonl")
      compare("${name}" cursor_replay "${folder}/${name}-steps.jsonl" oracle/cursor-steps.mjs
        "${folder}/${name}-steps.jsonl" "${folder}/${name}-languages.jsonl" "${folder}/${name}.jsonl")
    else()
      message(STATUS "${name}: NOT ASKED. ${folder}/${name}.asked.txt says why")
      set(wrong "${wrong};${name}")
    endif()
  endif()
endforeach()
is_wanted(completion-sessions wanted "${VSCODE}/out" "$ENV{CHROMIUM}")
if(wanted)
  math(EXPR count "300 * ${TIMES}")
  compare(completion-sessions completion_session_replay "${folder}/completion-sessions.jsonl"
    oracle/cursor.mjs "${VSCODE}" "${folder}/completion-sessions.jsonl"
    "own:completion-own?0/1/${SEED}/${count}")
endif()

# Neovim answers many small runs, so that a case that stops it is only one of them.
find_program(NVIM nvim)
is_wanted(vim wanted "${NVIM}")
if(wanted)
  math(EXPR last "${TIMES} * 4 - 1")
  foreach(part RANGE ${last})
    math(EXPR seed "${SEED} * 1000 + ${part}")
    set(cases "${folder}/vim-${part}.tsv;${root}/tests/known/none.txt;0;1;night")
    compare("vim-${part}" vim_corpus_replay "${cases}"
      oracle/vim-night.mjs "${folder}/vim-${part}.tsv" ${seed} 1000 "${NVIM}")
    # And when each command waits for room once.
    play("vim-waiting-${part}" vim_waiting_replay "${cases}")
  endforeach()
endif()

if(skipped)
  message(STATUS "Left out:${skipped}")
endif()
if(wrong)
  message(FATAL_ERROR "Not as they do it:${wrong}. The seed is ${SEED}")
endif()
message(STATUS "Everything is the same. The seed was ${SEED}")
