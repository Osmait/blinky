# Each page that says how many languages have colours says how many there are.
#
# Usage: cmake -D ROOT=folder [-D PAGES=a.md,b.md] -P cmake/check_languages.cmake
cmake_minimum_required(VERSION 3.25)
file(STRINGS "${ROOT}/grammars/all.c" all REGEX "blk_grammar_[a-z0-9_]+,")
string(REGEX MATCHALL "blk_grammar_[a-z0-9_]+," all "${all}")
list(REMOVE_DUPLICATES all)
list(LENGTH all count)
if(NOT PAGES)
  # What is of a moment of the past, as the changes and the figures, keeps its number.
  file(GLOB PAGES RELATIVE "${ROOT}" "${ROOT}/README.md" "${ROOT}/*/README.md"
    "${ROOT}/rust/*/README.md" "${ROOT}/go/*/README.md" "${ROOT}/docs/guide/*.md"
    "${ROOT}/site/words.mjs")
  list(REMOVE_ITEM PAGES site/README.md) # The ones that the site itself loads.
endif()
string(REPLACE "," ";" PAGES "${PAGES}")
set(said 0)
foreach(page IN LISTS PAGES)
  file(READ "${ROOT}/${page}" text)
  string(REGEX MATCHALL "[0-9]+[ \n]+languages" numbers "${text}")
  foreach(number IN LISTS numbers)
    math(EXPR said "${said} + 1")
    if(NOT number MATCHES "^${count}[ \n]")
      message(SEND_ERROR "${page} says '${number}', and there are ${count}")
    endif()
  endforeach()
endforeach()
if(said EQUAL 0)
  message(FATAL_ERROR "No page says how many languages there are: this check reads nothing")
endif()
