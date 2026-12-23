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

# The last screen, of 24 columns and 8 rows, without the line of state.
function(show name text keys expected)
  set(file "${FOLDER}/${name}")
  file(WRITE "${file}" "${text}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" --show 24x8 "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${name}: the example answered ${result}")
  endif()
  # The line of state goes, and the empty rows before it.
  string(REGEX REPLACE "\n+[^\n]*\n$" "" screen "${screen}")
  if(NOT screen STREQUAL expected)
    message(FATAL_ERROR "${name}: the screen is\n${screen}\ninstead of\n${expected}")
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
# A line that wraps goes on under its own indentation, and a wide letter takes two cells.
show(wrap.txt "one\n  two three four five\n你好世界你好世界你好\nend" ""
  "     1▾one\n     2 │ two three four \n       │ five\n     3 你好世界你好世界\n       你好\n     4 end")
# Down goes by rows. Alt+Z leaves each line in one row, and the screen goes sideways.
show(rows.txt "a b c d e f g h i j k l m n\nz" "${escape}[B!" "     1 a b c d e f g h \n       !i j k l m n\n     2 z")
show(sideways.txt "a b c d e f g h i j k l m n\nz" "${escape}z${escape}[F"
  "     1  g h i j k l m n\n     2 ")
# The screen follows the cursor, and a page is what is seen.
show(page.txt "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12" "${escape}[6~${escape}[6~x"
  "     6 6\n     7 7\n     8 8\n     9 9\n    10 10\n    11 x11\n    12 12")
# Alt+F folds what is around the cursor, which goes out of it, and typing there goes on. Blank lines have guides too.
show(fold.c "int f(void) {\n    a();\n\n    b();\n}\nint c;" "${escape}[B${escape}f"
  "     1▸int f(void) { ⋯\n     5 }\n     6 int c;")
show(open.c "int f(void) {\n    a();\n\n    b();\n}\nint c;" "${escape}[B${escape}f${escape}jx"
  "     1▾int f(void) {x\n     2 │   a();\n     3 │\n     4 │   b();\n     5 }\n     6 int c;")
# A click on the arrow, and another one.
show(click.c "int f(void) {\n    a();\n}\nint c;" "${escape}[<0;7;1M${escape}[<0;7;1m"
  "     1▸int f(void) { ⋯\n     3 }\n     4 int c;")
