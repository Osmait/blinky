# Drives the example of large files without a terminal: keys go in from a file, and the saved file
# or the last screen has to be the one expected. The file has 3 MB, three times its window.
#
# Usage: cmake -D PROGRAM=blinky_large_example -D FOLDER=dir [-D PART=paste] -P cmake/check_large.cmake
cmake_minimum_required(VERSION 3.25)
string(ASCII 27 escape)
string(ASCII 2 mark)
string(ASCII 6 find)
string(ASCII 7 go)
string(ASCII 9 tab)
string(ASCII 11 delete)
string(ASCII 13 enter)
string(ASCII 17 quit)
string(ASCII 19 save)
string(ASCII 25 redo)
string(ASCII 26 undo)
string(ASCII 127 back)
set(paste "${escape}[200~")
set(paste_end "${escape}[201~")
set(file "${FOLDER}/large.txt")
string(REPEAT "a line of the start\n" 75000 start) # 20 bytes each one.
string(REPEAT "a line of the end..\n" 75000 end)

function(drive name text keys expected)
  file(WRITE "${file}" "${text}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE result TIMEOUT 40)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${name}: the example answered ${result}\n${output}")
  endif()
  file(SHA256 "${file}" saved)
  string(SHA256 wanted "${expected}")
  if(NOT saved STREQUAL wanted)
    file(SIZE "${file}" bytes)
    message(FATAL_ERROR "${name}: another text was saved, of ${bytes} bytes")
  endif()
  file(GLOB copies "${file}.saving*")
  if(copies)
    message(FATAL_ERROR "${name}: the file of saving is still there")
  endif()
endfunction()

function(show name text keys expected)
  file(WRITE "${file}" "${text}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" --show 60x5 "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_VARIABLE screen ERROR_VARIABLE screen RESULT_VARIABLE result TIMEOUT 40)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${name}: the example answered ${result}\n${screen}")
  endif()
  string(REGEX REPLACE " +\n" "\n" screen "${screen}")
  if(NOT screen STREQUAL expected)
    message(FATAL_ERROR "${name}: the screen has\n${screen}\ninstead of\n${expected}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${FOLDER}")
set(middle "here is the needle\n")
if(PART STREQUAL "paste")
  # A paste is one step of undo however long it is, and nothing in it is a key.
  string(REPEAT "a pasted line,${tab}of ${quit}some ${escape}[1m words up to its end\r" 40000 typed)
  string(REPEAT "a pasted line,${tab}of ${quit}some ${escape}[1m words up to its end\n" 40000 pasted)
  drive(pasting "${start}"
    "${paste}${typed}${paste_end}hello${save}${quit}" "${pasted}hello${start}")
  drive(pasting_and_undo "${start}"
    "a${paste}${typed}${paste_end}${undo}${save}${quit}" "a${start}")
  drive(pasting_pairs "one\n" "${paste}a\r\nb\n\rc${paste_end}${save}${quit}" "a\nb\n\ncone\n")
  drive(pasting_an_answer "${start}${middle}${end}"
    "${find}${paste}needle\rand more${paste_end}${enter}pin${save}${quit}"
    "${start}here is the pin\n${end}")
  # A paste that has no room is cut in one place, and the last line says how much of it is missing.
  # Its end would fit, and it is not taken. A letter in each of 230 pages takes most of the room.
  string(REPEAT "some line of a file, of fifty bytes with its end.\n" 1400 part)
  string(REPEAT "${part}" 230 before)
  string(REPEAT "x${part}" 230 after)
  string(REPEAT "a pasted line of some words, up to the end of it\r\n" 60000 pasted)
  set(keys "")
  foreach(index RANGE 229)
    math(EXPR line "${index} * 1400 + 1")
    string(APPEND keys "${go}${line}${enter}x")
  endforeach()
  # The keys are read 4,096 bytes at a time, and here the last two of the paste come alone.
  string(APPEND keys "${go}1${enter}${paste}")
  string(LENGTH "${keys}" bytes)
  math(EXPR bytes "4096 * 700 + 2 - ${bytes}")
  string(SUBSTRING "${pasted}" 0 ${bytes} pasted)
  string(APPEND keys "${pasted}${paste_end}")
  string(REPLACE "\r" "" pasted "${pasted}")
  file(WRITE "${file}" "${before}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" --show 150x5 "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 40)
  if(NOT result EQUAL 0 OR NOT screen MATCHES
      "The last ([0-9]+) bytes of the paste are not there. There is no room for more edits until")
    message(FATAL_ERROR "cutting: the example answered ${result}\n${screen}")
  endif()
  string(LENGTH "${pasted}" bytes)
  math(EXPR bytes "${bytes} - ${CMAKE_MATCH_1}")
  string(SUBSTRING "${pasted}" 0 ${bytes} kept)
  drive(cutting "${before}" "${keys}${save}${quit}" "${kept}${after}")
  file(REMOVE "${file}" "${file}.keys")
  return()
endif()
drive(typing "${start}${middle}${end}"
  "one ${escape}[1;5Ftwo${find}needle${enter}pin${save}${quit}"
  "one ${start}here is the pin\n${end}two")
drive(undo "${start}${middle}${end}"
  "one ${escape}[1;5Ftwo${undo}${undo}${redo}${save}${quit}" "one ${start}${middle}${end}")
# What came back is not selected, so what is typed next does not take its place.
drive(typing_after_redo "one\n" "hello${undo}${redo} world${save}${quit}" "hello worldone\n")
drive(typing_after_undo "one\n" "hello${back}${undo} world${save}${quit}" "hello worldone\n")
# A tab is a letter as the others, also one that is typed.
drive(tabs "one\n" "a${tab}b${tab}${tab}c${save}${quit}" "a\tb\t\tcone\n")
drive(finding_a_tab "ab a\tb\n" "${find}a${tab}b${enter}c${save}${quit}" "ab c\n")
# From the line of the needle to the end, which is half of the file.
drive(deleting "${start}${middle}${end}"
  "${go}75001${enter}${mark}${escape}[1;5F${delete}${save}${quit}" "${start}")
drive(going_on "${start}${middle}${end}"
  "a${save}${find}needle${enter}pin${save}${undo}${save}${quit}" "a${start}${middle}${end}")
# With something that is not saved it asks once more.
drive(leaving "${start}" "a${quit}${quit}" "${start}")
# And any key after that says that somebody goes on, so the next one asks again.
drive(leaving_later "${start}" "a${quit}bc${quit}${save}${quit}" "abc${start}")
drive(leaving_after_moving "${start}" "a${quit}${escape}[B${quit}${save}${quit}" "a${start}")

show(line "${start}${middle}${end}" "${go}75001${enter}"
  "       74999 a line of the start\n       75000 a line of the start\n       75001 here is the needle
       75002 a line of the end..\n1500000 of 3000019 bytes, 150002 lines\n")
show(part "${start}${middle}${end}" "${go}100%${enter}"
  "      149999 a line of the end..\n      150000 a line of the end..\n      150001 a line of the end..
      150002\n3000000 of 3000019 bytes, 150002 lines\n")
# At the end of a line that is much wider than the screen, up to what a view gives of a row.
string(REPEAT "abcdefghi " 420 wide)
show(wide "${wide}" "${escape}[F" "           1 fghi abcdefghi abcdefghi abcdefghi abcdefghi\n\n\n\n4200 of 4200 bytes, 1 lines\n")
string(REPEAT "abcdefghi " 999 wide)
show(widest "${wide}" "${escape}[F" "           1 fghi abcdefghi abcdefghi abcdefghi abcdefghi\n\n\n\n9990 of 9990 bytes, 1 lines\n")
show(nothing "${start}" "${find}needle${enter}"
  "           1 a line of the start\n           2 a line of the start\n           3 a line of the start
           4 a line of the start\nIt is not in the file\n")
file(REMOVE "${file}" "${file}.keys")
