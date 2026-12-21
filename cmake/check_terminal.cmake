# Drives the terminal example without a terminal: keys go in from a file, and the saved file has to
# be the one expected.
#
# Usage: cmake -D PROGRAM=blinky_terminal -D FOLDER=dir -P cmake/check_terminal.cmake
string(ASCII 27 escape)
string(ASCII 1 select_all)
string(ASCII 4 next_match)
string(ASCII 17 quit)
string(ASCII 19 save)
string(ASCII 26 undo)
string(ASCII 13 enter)

function(drive name text keys expected)
  set(file "${FOLDER}/${name}")
  file(WRITE "${file}" "${text}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_QUIET RESULT_VARIABLE result TIMEOUT 20)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${name}: the example answered ${result}")
  endif()
  # In hexadecimal, so that a carriage return counts as any other byte.
  file(READ "${file}" saved_hex HEX)
  string(HEX "${expected}" expected_hex)
  if(NOT saved_hex STREQUAL expected_hex)
    file(READ "${file}" saved)
    message(FATAL_ERROR "${name}: saved\n${saved}\ninstead of\n${expected}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${FOLDER}")
# Typing, a line that goes up, the end of a line, and C: Enter keeps the indentation.
drive(typing.c "int main(void) {\n    return 0;\n}\n"
  "x${escape}[B${escape}[1;3A${escape}[F;${enter}y${save}${quit}"
  "    return 0;;\n    y\nxint main(void) {\n}\n")
# A paste of the terminal in a file with CRLF, which stays CRLF.
drive(paste.txt "ab\r\ncd\r\n" "${select_all}${escape}[200~one\r\ntwo${escape}[201~${save}${quit}"
  "one\r\ntwo")
# Undo, and quitting without saving needs two keys.
drive(undo.txt "a" "b${undo}c${quit}${quit}" "a")
# Ctrl+D selects the word at the caret, and then its next match: typing replaces both.
drive(match.txt "foo bar foo" "${next_match}${next_match}x${save}${quit}" "x bar x")
