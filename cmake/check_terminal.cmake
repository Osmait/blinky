# Drives the terminal example without a terminal: keys go in from a file, and the saved file has to
# be the one expected.
#
# Usage: cmake -D PROGRAM=blinky_terminal -D FOLDER=dir -D PART=editing -P cmake/check_terminal.cmake
cmake_minimum_required(VERSION 3.25)
string(ASCII 27 escape)
string(ASCII 233 latin) # An `é` that is not UTF-8.
string(ASCII 194 155 order) # U+009B, which is an `ESC [` in one letter.
string(ASCII 1 select_all)
string(ASCII 3 copy)
string(ASCII 4 next_match)
string(ASCII 6 find)
string(ASCII 9 tab)
string(ASCII 17 quit)
string(ASCII 18 replace)
string(ASCII 19 save)
string(ASCII 22 paste)
string(ASCII 24 cut)
string(ASCII 26 undo)
string(ASCII 13 enter)

set(seconds 20) # That a run of `drive` may take.
function(drive name text keys expected)
  set(file "${FOLDER}/${name}")
  file(WRITE "${file}" "${text}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" ${server} "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_QUIET RESULT_VARIABLE result TIMEOUT ${seconds})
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
  execute_process(COMMAND "${PROGRAM}" ${server} --show 24x8 "${file}" INPUT_FILE "${file}.keys"
    OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${name}: the example answered ${result}")
  endif()
  # The line of state goes, and the empty rows before it.
  string(REGEX REPLACE "\n+[^\n]*\n$" "" screen "${screen}")
  # And the ones before the proposals.
  string(REGEX REPLACE "\n\n+" "\n" screen "${screen}")
  if(NOT screen STREQUAL expected)
    message(FATAL_ERROR "${name}: the screen is\n${screen}\ninstead of\n${expected}")
  endif()
endfunction()

# The line of state, of 80 columns.
# It runs in the folder of the file: the line of state cuts a long path.
set(size 80x5)
function(state name text keys expected)
  set(file "${FOLDER}/${name}")
  file(WRITE "${file}" "${text}")
  file(WRITE "${file}.keys" "${keys}")
  execute_process(COMMAND "${PROGRAM}" ${server} --show ${size} "${name}" INPUT_FILE "${file}.keys"
    WORKING_DIRECTORY "${FOLDER}" OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${name}: the example answered ${result}")
  endif()
  string(REGEX MATCH "[^\n]*\n$" last "${screen}")
  string(STRIP "${last}" last)
  if(NOT last STREQUAL expected)
    message(FATAL_ERROR "${name}: the state is\n${last}\ninstead of\n${expected}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${FOLDER}")
if(PART STREQUAL "editing")
# Typing, a line that goes up, the end of a line, and C: Enter keeps the indentation.
drive(typing.c "int main(void) {\n    return 0;\n}\n"
  "x${escape}[B${escape}[1;3A${escape}[F;${enter}y${save}${quit}"
  "    return 0;;\n    y\nxint main(void) {\n}\n")
# A paste of the terminal in a file with CRLF, which stays CRLF.
drive(paste.txt "ab\r\ncd\r\n" "${select_all}${escape}[200~one\r\ntwo${escape}[201~${save}${quit}"
  "one\r\ntwo")
# A key that comes in two parts, as the example reads 64 KiB at once.
string(REPEAT "y" 65534 many)
drive(parts.txt "" "${many}y${escape}[Dx${save}${quit}" "${many}xy")
# A sequence that never ends is not a key, and the ones after it are.
string(REPEAT "1" 65534 many)
drive(endless.txt "a" "${escape}[${many}x${save}${quit}" "xa")
# Letters that come together, with one that has to wait for colours: each one goes in once.
string(REPEAT "var a = 1;\n" 2000 many)
drive(together.js "${many}" "${escape}[1;5Fhello(${save}${quit}" "${many}hello()")
drive(together_again.js "${many}" "${escape}[1;5Ff(g(h(${save}${quit}" "${many}f(g(h()))")
# A file that no grammar is for, by its name nor by its first line, has no colours, and the rest is the same.
drive(plain "one" "x${save}${quit}" "xone")
# Each file goes on with the indentation that it has, and a new one with the one that its language needs.
drive(Makefile "all:\n\t@echo a\n" "${escape}[B${escape}[F${enter}@echo b${save}${quit}" "all:\n\t@echo a\n\t@echo b\n")
drive(new.mk "all: x" "${escape}[F${enter}${tab}y${save}${quit}" "all: x\n\ty")
drive(tabs.go "package a\n" "${escape}[1;5F${tab}y${save}${quit}" "package a\n\ty")
drive(two.txt "a\n  b\n  c\n    d\n" "${escape}[1;5F${tab}y${save}${quit}" "a\n  b\n  c\n    d\n  y")
drive(blanks.txt "a" "${tab}${save}${quit}" "    a")
# A tab is as wide as an indentation of the file.
show(tab_width.txt "a\n  b\n  c\n    d\n\te" "" "     1▾a\n     2 │ b\n     3▾│ c\n     4 │ │ d\n     5 │ e")
# Undo, and quitting without saving needs two keys.
drive(undo.txt "a" "b${undo}c${quit}${quit}" "a")
# More undo than what the example reserves at the start: none of it is forgotten.
string(REPEAT "some text of a page\n" 3000 many)
string(REPEAT "${select_all}${escape}[200~${many}${escape}[201~" 30 pastes)
string(REPEAT "${undo}" 30 undos)
drive(undo_much.txt "a" "${pastes}${undos}${save}${quit}" "a")
# One command changes every line of a file, however many they are.
string(REPEAT "a\n" 20000 many)
drive(tab_all.txt "${many}" "${select_all}${tab}${escape}[Z${save}${quit}" "${many}")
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
# A hand that moves before it lets go of the arrow selects nothing, and neither does one that comes from the last line.
set(end "${escape}[1;5F")
drive(click_moved.c "int f() {\n  a;\n}\nlast"
  "${end}${escape}[<0;7;1M${escape}[<32;8;1M${escape}[<0;8;1mZ${save}${quit}" "int f() {\n  a;\n}\nlastZ")
drive(click_state.c "int f() {\n  a;\n}\nlast"
  "${end}${escape}[<0;9;24M${escape}[<32;9;2M${escape}[<0;9;2mZ${save}${quit}" "int f() {\n  a;\n}\nlastZ")
# One that let go over the last line does not go on.
drive(click_let_go.c "int f() {\n  a;\n}\nlast"
  "${escape}[<0;8;1M${escape}[<32;9;1M${escape}[<0;9;24m${end}${escape}[<32;9;2MZ${save}${quit}" "int f() {\n  a;\n}\nlastZ")
# One that starts in the text selects, also through the last line.
drive(click_drag.c "int f() {\n  a;\n}\nlast"
  "${escape}[<0;8;1M${escape}[<32;9;24M${escape}[<32;11;1M${escape}[<0;11;1mZ${save}${quit}" "Z f() {\n  a;\n}\nlast")
# One that ends in the last line selects up to the end of what is seen.
drive(click_drag_out.c "int f() {\n  a;\n}\nlast"
  "${escape}[<0;8;1M${escape}[<32;20;24M${escape}[<0;20;24mZ${save}${quit}" "Z")
# With Alt, with Ctrl and with Shift the wheel is still the wheel. 66 is to a side, and 128 another button.
foreach(button 64 65 66 68 72 80 81 128)
  drive(wheel_${button}.c "int a;\nint b;\nint c;" "${escape}[<${button};12;3MX${save}${quit}"
    "Xint a;\nint b;\nint c;")
endforeach()
# F1 to F5 of the console of Linux write nothing.
foreach(letter A B D E)
  drive(console_${letter}.txt "one" "${escape}[[${letter}x${save}${quit}" "xone")
endforeach()
# One byte that is not UTF-8 takes away only itself, and the example says it. Alt takes a whole letter.
drive(bad_byte.txt "" "abc${latin}def${save}${quit}" "abcdef")
state(bad_byte_told.txt "" "abc${latin}def" "bad_byte_told.txt +  1:7  Not UTF-8: a byte was left out")
drive(bad_byte_end.txt "" "abc${save}${latin}" "abc")
drive(alt_letter.txt "" "${escape}ñabc${save}${quit}" "abc")
state(bad_paste.txt "one" "${escape}[200~abc${latin}def${escape}[201~"
  "bad_paste.txt    1:1  Not UTF-8: nothing was pasted")
elseif(PART STREQUAL "copying")
# Copying and pasting over the same selections changes nothing, whichever cursor was the first one.
drive(copy_matches.txt "key=1\nkey=2\nkey=3\n"
  "${escape}[B${escape}[B${next_match}${next_match}${next_match}${escape}[C${escape}[1;2F${copy}${paste}${save}${quit}"
  "key=1\nkey=2\nkey=3\n")
drive(copy_up.txt "one\ntwo\nthree"
  "${escape}[1;5F${escape}[1;7A${escape}[1;7A${escape}[1;2H${copy}${paste}${save}${quit}" "one\ntwo\nthree")
drive(cut_up.txt "one\ntwo\nthree"
  "${escape}[1;5F${escape}[1;7A${escape}[1;7A${escape}[1;2H${cut}${paste}${save}${quit}" "one\ntwo\nthree")
# Without a selection it is the whole line, which goes above. With several, each cursor gets its own.
drive(copy_line.txt "one\ntwo" "${escape}[C${copy}${paste}${save}${quit}" "one\none\ntwo")
drive(copy_lines.txt "one\ntwo" "${escape}[1;7B${copy}${paste}${save}${quit}" "one\none\ntwo\ntwo")
# Two cursors in one line copy it once, and a selection and a line go together.
drive(copy_mixed.txt "ab\ncd" "${escape}[1;2C${escape}[<8;8;2M${escape}[<8;8;2m${copy}${select_all}${paste}${save}${quit}"
  "a\ncd\n")
elseif(PART STREQUAL "growing")
# A paste that is longer than the room of the document, which grows. What was folded stays so, and the last lines have
# folds too.
string(REPEAT "int name;\n" 110000 many)
set(paste "${escape}f${escape}[1;5F${escape}[200~${many}int g(void) {\n    b();\n}${escape}[201~")
show(grown.c "int f(void) {\n    a();\n}\n" "${paste}${escape}[1;5H"
  "     1▸int f(void) { ⋯\n     3 }\n     4 int name;\n     5 int name;\n     6 int name;\n     7 int name;\n     8 int name;")
show(grown_end.c "int f(void) {\n    a();\n}\n" "${paste}${escape}[A${escape}f"
  "110000 int name;\n110001 int name;\n110002 int name;\n110003 int name;\n110004▸int g(void) { ⋯\n110006 }")
elseif(PART STREQUAL "finding")
# Find takes the word at the cursor, and what is written instead of it moves to the first match. Enter goes on.
state(find.txt "one two one\nTwo one" "${find}" "Find one   1 of 3   Aa ab .* AB")
state(find_next.txt "one two one\nTwo one" "${find}two${enter}" "Find two   2 of 2   Aa ab .* AB")
state(find_back.txt "one two one\nTwo one" "${find}two${escape}[A" "Find two   2 of 2   Aa ab .* AB")
state(find_case.txt "one two one\nTwo one" "${find}two${escape}c" "Find two   1 of 1   [Aa] ab .* AB")
state(find_none.txt "one" "${find}two" "Find two   No results   Aa ab .* AB")
state(find_wrong.txt "one" "${find}${escape}r(" "Find (   Wrong pattern   Aa ab [.*] AB")
# Escape closes it, with the cursor at the match.
state(find_close.txt "one two" "${find}two${escape}" "find_close.txt    1:8")
# Escape and the next key come together when the example was busy: they are still two keys.
drive(find_escapes.txt "one two" "${find}two${escape}${escape}fx${save}${quit}" "one x")
drive(find_escape_save.txt "one two" "x${find}two${escape}${save}${quit}" "xone two")
state(find_console.txt "one two one\nTwo one" "${find}one${escape}[[C${escape}[[C" "Find one   2 of 3   Aa ab .* AB")
state(find_bad_paste.txt "one" "${find}one${escape}[200~abc${latin}def${escape}[201~"
  "Find one   1 of 1   Aa ab .* AB  Not UTF-8: nothing was pasted")
# Replace one, all of them with a pattern, and undo all of it at once.
drive(replace.txt "a b a b" "${replace}x${tab}b${tab}${enter}${enter}${save}${quit}" "a x a x")
drive(replace_all.txt "a1 b22\nc333" "${find}${escape}r([a-z])(\\d+)${tab}$2$1${escape}a${save}${quit}" "1a 22b\n333c")
drive(replace_undo.txt "a1 b22" "${find}${escape}r\\d+${tab}x${escape}a${undo}${save}${quit}" "a1 b22")
# Going from find to replace keeps what was written, and not the match that is selected.
drive(replace_keeps.txt "two tao\ntwo" "${find}${escape}rt.o${replace}x${escape}a${save}${quit}" "x x\nx")
# However many there are, also when the document has to grow for them, or all of them are in one line.
string(REPEAT "one a two a\n" 20000 many)
string(REPEAT "one bbbbbbbb two bbbbbbbb\n" 20000 more)
drive(replace_many.txt "${many}" "${find}a${tab}bbbbbbbb${escape}a${save}${quit}" "${more}")
string(REPEAT "a b " 80000 many)
string(REPEAT "x b " 80000 more)
drive(replace_line.txt "${many}" "${find}a${tab}x${escape}a${save}${quit}" "${more}")
# What does not fit in any document changes nothing, and that is said. It would be more than 4 GiB.
string(REPEAT "a" 1000000 many)
string(REPEAT "b" 4096 long)
state(replace_huge.txt "${many}" "${replace}${tab}a${tab}${long}${escape}a"
  "Find a  Replace bbbbbbbbbbbbb   1 of 19999+    Too much: nothing was replaced")
# Every match gets a cursor. Then the keys are of the text again.
drive(find_all.txt "a b a b" "${find}b${escape}${enter}x${save}${quit}" "a x a x")
# If there are more matches than cursors, that is said.
string(REPEAT "a" 1030 many)
state(find_all_some.txt "${many}" "${find}a${escape}${enter}"
  "find_all_some.txt    1:2  1024 cursors  Without a cursor: 6")
elseif(PART STREQUAL "saving")
# The file that a link names is the one that changes, and the link stays.
file(MAKE_DIRECTORY "${FOLDER}/real")
file(WRITE "${FOLDER}/real/linked.txt" "a")
file(REMOVE "${FOLDER}/link.txt")
file(CREATE_LINK "real/linked.txt" "${FOLDER}/link.txt" SYMBOLIC)
drive(link.txt "a" "b${save}${quit}" "ba")
if(NOT IS_SYMLINK "${FOLDER}/link.txt")
  message(FATAL_ERROR "link.txt: saving put a file in the place of the link")
endif()
# Also when it is not there yet.
file(REMOVE "${FOLDER}/real/new.txt" "${FOLDER}/link_new.txt")
file(CREATE_LINK "real/new.txt" "${FOLDER}/link_new.txt" SYMBOLIC)
file(WRITE "${FOLDER}/link_new.txt.keys" "b${save}${quit}")
execute_process(COMMAND "${PROGRAM}" "${FOLDER}/link_new.txt" INPUT_FILE "${FOLDER}/link_new.txt.keys"
  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY TIMEOUT 20)
if(NOT IS_SYMLINK "${FOLDER}/link_new.txt" OR NOT EXISTS "${FOLDER}/real/new.txt")
  message(FATAL_ERROR "link_new.txt: saving put a file in the place of the link")
endif()
# Bytes that are not UTF-8 are only lost if somebody saves twice, and an edit forgets the first time.
state(latin_told.txt "caf${latin}" "" "latin_told.txt    1:1  Not UTF-8: saving changes it")
state(latin_asked.txt "caf${latin}" "x${save}"
  "…sked.txt +  1:2  Not UTF-8, and some bytes would be lost: Ctrl+S again to save")
drive(latin_kept.txt "caf${latin}" "x${save}${quit}${quit}" "caf${latin}")
drive(latin_edited.txt "caf${latin}" "x${save}y${save}${quit}${quit}" "caf${latin}")
drive(latin_saved.txt "caf${latin}" "x${save}${save}${quit}" "xcaf�")
drive(latin_once.txt "caf${latin}" "x${save}${save}y${save}${quit}" "xycaf�")
# A file whose lines end in several ways has only one after saving, and that is said before.
state(mixed_pairs.txt "a\r\nb\nc\r\n" "" "mixed_pairs.txt    1:1  Its lines end in two ways: saving leaves only CRLF")
state(mixed_breaks.txt "a\nb\nc\r\n" "" "mixed_breaks.txt    1:1  Its lines end in two ways: saving leaves only LF")
state(mixed_returns.txt "50%\r100%\r\nend\r\n" ""
  "mixed_returns.txt    1:1  Its lines end in two ways: saving leaves only CRLF")
state(mixed_none.txt "a\r\nb\r\n" "" "mixed_none.txt    1:1")
drive(mixed_saved.txt "a\r\nb\nc\r\n" "x${save}${quit}" "xa\r\nb\r\nc\r\n")
state(mixed_latin.txt "a\r\ncaf${latin}\n" "" "mixed_latin.txt    1:1  Not UTF-8, and two line endings: saving changes both")
# A folder is not an empty file.
execute_process(COMMAND "${PROGRAM}" --show 80x5 "${FOLDER}/real" INPUT_FILE "${FOLDER}/link.txt.keys"
  OUTPUT_QUIET ERROR_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
if(NOT result EQUAL 1 OR NOT screen MATCHES "cannot read .*real: Is a directory")
  message(FATAL_ERROR "real: the example answered ${result}, and said\n${screen}")
endif()
# A file that cannot be written stays as it is, and the example says why. Its permissions stay too.
set(file "${FOLDER}/kept.txt")
file(REMOVE "${file}")
file(WRITE "${file}" "a")
file(CHMOD "${file}" PERMISSIONS OWNER_READ)
file(WRITE "${file}.keys" "b${save}")
execute_process(COMMAND "${PROGRAM}" --show 200x5 "${file}" INPUT_FILE "${file}.keys"
  OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
file(READ "${file}" saved)
if(NOT result EQUAL 0 OR NOT saved STREQUAL "a" OR NOT screen MATCHES "Cannot save: ")
  message(FATAL_ERROR "kept.txt: it has \"${saved}\", and the screen is\n${screen}")
endif()
drive(private.txt "a" "b${save}${quit}" "ba")
file(CHMOD "${FOLDER}/private.txt" PERMISSIONS OWNER_READ OWNER_WRITE)
execute_process(COMMAND "${PROGRAM}" "${FOLDER}/private.txt" INPUT_FILE "${FOLDER}/private.txt.keys"
  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ls -l "${FOLDER}/private.txt" OUTPUT_VARIABLE listed COMMAND_ERROR_IS_FATAL ANY)
if(NOT listed MATCHES "^-rw-------[@+.]? ") # A mark there says that it has something else too.
  message(FATAL_ERROR "private.txt: others can read it now: ${listed}")
endif()
# What the terminal would obey is not written, in the text or in the name of the file.
show(orders.txt "a${escape}[1mb${order}1mc" "" "     1 a?[1mb?1mc")
state("orders${escape}[1m${order}.txt" "a" "" "orders?[1m?.txt    1:1")
# What there is to say has its room before the path, which loses its start: the name stays.
string(REPEAT "long_folder/" 9 deep)
state(${deep}deep.txt "a" "" "…/long_folder/long_folder/long_folder/long_folder/long_folder/deep.txt    1:1")
state(${deep}asked.txt "a" "x${quit}" "…/long_folder/long_folder/asked.txt +  1:2  Not saved: Ctrl+Q again to quit")
set(size 60x5)
state(${deep}short.txt "a" "x${quit}" "…/short.txt +  1:2  Not saved: Ctrl+Q again to quit")
set(size 40x5)
state(a_name_of_a_file_that_is_long_too.txt "a" "x" "…_of_a_file_that_is_long_too.txt +  1:2")
state(${deep}none.txt "a" "x${quit}" "+  1:2  Not saved: Ctrl+Q again to quit")
# And in the line of find.
state(${deep}found.txt "a" "x${find}a${quit}" "Find a  Not saved: Ctrl+Q again to quit")
set(size 80x5)
# What the example wrote is of nobody else, so saving again asks nothing. Also over a file of two names.
drive(saved_twice.txt "a" "b${save}c${save}${save}d${save}${quit}" "bcda")
# What is beside the file is of somebody else, whatever its name is. Also a link, which names one more.
file(REMOVE "${FOLDER}/beside.txt.blinky-save" "${FOLDER}/named.txt.blinky-save" "${FOLDER}/named.txt")
file(WRITE "${FOLDER}/beside.txt.blinky-save" "precious")
file(WRITE "${FOLDER}/precious.txt" "precious")
file(CREATE_LINK precious.txt "${FOLDER}/named.txt.blinky-save" SYMBOLIC)
drive(beside.txt "a" "b${save}${quit}" "ba")
drive(named.txt "a" "b${save}${quit}" "ba")
foreach(name beside.txt.blinky-save precious.txt)
  file(READ "${FOLDER}/${name}" saved)
  if(NOT saved STREQUAL "precious" OR IS_SYMLINK "${FOLDER}/named.txt")
    message(FATAL_ERROR "${name}: saving another file left it with \"${saved}\"")
  endif()
endforeach()
# A file with two names keeps both.
file(REMOVE "${FOLDER}/two_names.txt" "${FOLDER}/two_names_other.txt")
file(WRITE "${FOLDER}/two_names.txt" "a")
file(CREATE_LINK "${FOLDER}/two_names.txt" "${FOLDER}/two_names_other.txt")
drive(two_names.txt "a" "b${save}c${save}${quit}" "bca")
file(READ "${FOLDER}/two_names_other.txt" saved)
if(NOT saved STREQUAL "bca")
  message(FATAL_ERROR "two_names_other.txt: it has the text of before: \"${saved}\"")
endif()
# A file that can be written is saved, also where no other one can be made.
set(closed "${FOLDER}/closed")
if(EXISTS "${closed}")
  file(CHMOD "${closed}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endif()
file(WRITE "${closed}/file.txt" "a")
file(WRITE "${FOLDER}/closed.keys" "b${save}")
file(CHMOD "${closed}" PERMISSIONS OWNER_READ OWNER_EXECUTE)
execute_process(COMMAND "${PROGRAM}" --show 200x5 "${closed}/file.txt" INPUT_FILE "${FOLDER}/closed.keys"
  OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
file(CHMOD "${closed}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
file(READ "${closed}/file.txt" saved)
if(NOT result EQUAL 0 OR NOT saved STREQUAL "ba" OR NOT screen MATCHES "Saved")
  message(FATAL_ERROR "closed/file.txt: it has \"${saved}\", and the screen is\n${screen}")
endif()
# And one with the longest name that there is.
string(REPEAT "n" 251 longest)
file(WRITE "${FOLDER}/${longest}.txt" "a")
execute_process(COMMAND "${PROGRAM}" "${FOLDER}/${longest}.txt" INPUT_FILE "${FOLDER}/closed.keys"
  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY TIMEOUT 20)
file(READ "${FOLDER}/${longest}.txt" saved)
if(NOT saved STREQUAL "ba")
  message(FATAL_ERROR "The file with the longest name has \"${saved}\"")
endif()
# A new one has the permissions of any new file, and nothing is left of how it was written.
# The other parts write in FOLDER at the same time, so it has a folder of its own.
set(fresh "${FOLDER}/fresh")
file(MAKE_DIRECTORY "${fresh}")
file(REMOVE "${fresh}/fresh.txt" "${fresh}/touched.txt")
execute_process(COMMAND "${CMAKE_COMMAND}" -E touch "${fresh}/touched.txt" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${PROGRAM}" "${fresh}/fresh.txt" INPUT_FILE "${FOLDER}/closed.keys"
  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY TIMEOUT 20)
execute_process(COMMAND ls -l "${fresh}/fresh.txt" "${fresh}/touched.txt" OUTPUT_VARIABLE listed
  COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "(^|\n)-[-rwx]+" modes "${listed}")
string(REPLACE "\n" "" modes "${modes}")
list(REMOVE_DUPLICATES modes)
list(LENGTH modes modes_count)
file(GLOB left "${fresh}/.blinky-*" "${closed}/.blinky-*")
if(NOT modes_count EQUAL 1 OR NOT left STREQUAL "")
  message(FATAL_ERROR "fresh.txt: ${listed}\nand what is left is \"${left}\"")
endif()
elseif(PART STREQUAL "helping")
  # The server of `tests/lsp/pretend_server.c`, which always says the same.
  set(server --server "${SERVER}")
  # What it says that is wrong goes with the text, and goes away with it.
  state(help_wrong.txt "a bad b" "${escape}[C${escape}[C" "help_wrong.txt    1:3  This is bad")
  state(help_count.txt "a bad b" "" "help_count.txt    1:1  1 problem")
  state(help_go.txt "a bad b\nc" "${escape}[B${escape}[19~" "help_go.txt    1:3  This is bad")
  state(help_right.txt "a bad b" "${escape}[C${escape}[C${escape}[3~" "help_right.txt +  1:3")
  # The proposals open with the first letter, and the next ones leave the ones that match.
  show(help_open.txt "x " "${escape}[Fa" "     1 x a\n> f apple\n  k apricot\n  s around")
  show(help_less.txt "x " "${escape}[Fap${escape}[B" "     1 x ap\n  f apple\n> k apricot")
  show(help_close.txt "x " "${escape}[Fap${escape}" "     1 x ap")
  # One goes in with what it needs in another line, all of it one step of undo. A snippet has places.
  drive(help_accept.txt "x\n" "${escape}[Bapr${enter};${save}${quit}" "use apricot;\nx\napricot;")
  drive(help_undo.txt "x\n" "${escape}[Bapr${enter}${undo}${save}${quit}" "x\napr")
  drive(help_snippet.txt "x " "${escape}[Faro${tab}1${tab}2${tab};${save}${quit}" "x around(1, 2);")
  # A server that says what else a proposal changes only when it is asked for that one, and only for the text that it has.
  set(server --server "${SERVER} imports")
  drive(help_import.txt "x\n" "${escape}[Bapr${enter};${save}${quit}" "use apricot;\nx\napricot;")
  drive(help_import_undo.txt "x\n" "${escape}[Bapr${enter}${undo}${save}${quit}" "x\napr")
  drive(help_import_none.txt "x\n" "${escape}[Bap${enter};${save}${quit}" "x\napple;")
  drive(help_import_second.txt "x\n" "${escape}[Bap${escape}[B${enter};${save}${quit}" "use apricot;\nx\napricot;")
  set(server --server "${SERVER}")
  # Where a name is, and what it is until the next key.
  state(help_define.txt "abc def\nghi" "${escape}[B${escape}[24~" "help_define.txt    1:5")
  show(help_words.txt "abc" "${escape}h" "     1 abc\n  It is a fruit\n  or a word")
  show(help_words_gone.txt "abc" "${escape}h${escape}[C" "     1 abc")
  # The server gets a file of 9 MB too, which is more than the usual room of its client.
  string(REPEAT "\"key\": \"value\",\n" 580000 many)
  set(row "\"key\": \"value\",\n")
  show(help_words_large.txt "abc\n${many}" "${escape}h"
    "     1 abc\n     2 ${row}     3 ${row}     4 ${row}     5 ${row}     6 ${row}     7 ${row}  It is a fruit\n  or a word")
  # A server that asks for many settings at once gets an answer for each one.
  set(server --server "${SERVER} settings")
  show(help_settings.txt "abc" "${escape}h" "     1 abc\n  It got 300 settings")
  # A tab is a blank, and what the terminal would obey is not written.
  set(server --server "${SERVER} orders")
  show(help_orders.txt "abc" "${escape}h" "     1 abc\n  struct {\n   X int\n  ?]0;owned?}")
  # A file at the root has a folder and an address too. It is not there, and nothing writes it.
  set(server --server "${SERVER} where")
  file(WRITE "${FOLDER}/help_root.keys" "abc${escape}h")
  execute_process(COMMAND "${PROGRAM}" ${server} --show 80x5 /blinky_check_terminal.c
    INPUT_FILE "${FOLDER}/help_root.keys" OUTPUT_VARIABLE screen RESULT_VARIABLE result TIMEOUT 20)
  if(NOT result EQUAL 0 OR NOT screen MATCHES "It is in file:///blinky_check_terminal.c\n")
    message(FATAL_ERROR "At the root: the example answered ${result}, and the screen is\n${screen}")
  endif()
  # In another file: its line and its name are there however long the path is.
  set(server --server "${SERVER} far")
  state(help_far.txt "abc" "${escape}[24~"
    "help_far.txt    1:1  Line 1234 of …/a_folder/a_folder/a_folder/header.h")
  set(size 40x5)
  state(help_far.txt "abc" "${escape}[24~" "…ar.txt    1:1  Line 1234 of …/header.h")
  set(size 80x5)
elseif(PART STREQUAL "serving")
  # A server that does not read any more is lost, also if it does not end. The one that starts has only its own files.
  set(server --server "${SERVER} deaf")
  state(help_deaf.txt "a bad b" "x" "help_deaf.txt +  1:2  1 problem  The language server ended")
  set(server --server "${SERVER} files")
  state(help_files.txt "a bad b" "" "help_files.txt    1:1  1 problem")
  # What is long is there whole.
  set(server --server "${SERVER} long")
  string(REPEAT "0" 20480 zeros)
  show(help_words_long.txt "abc" "${escape}h" "     1 abc\n  It is long\n  ${zeros}")
  # Many other edits all go in. The ones that cannot be made leave the proposal out, and that is said.
  set(uses "")
  foreach(number RANGE 16)
    string(APPEND uses "use ${number};\n")
  endforeach()
  drive(help_accept_many.txt "x\n" "${escape}[Blas${enter}${save}${quit}" "${uses}x\nlast250")
  drive(help_accept_wrong.txt "x\n" "${escape}[Bwro${enter}${save}${quit}" "x\nwro")
  state(help_accept_said.txt "x\n" "${escape}[Bwro${enter}" "help_accept_said.txt +  2:4  Its other edits are wrong")
  # One that needs more room than the document has gets it.
  set(server --server "${SERVER} large")
  string(REPEAT "123456789\n" 50000 many)
  string(REPEAT "0" 900000 zeros)
  drive(help_accept_large.txt "" "${escape}[200~${many}${escape}[201~lar${enter}${save}${quit}" "${zeros}${many}large")
  # A server that gets only the changes: its client keeps a snapshot of the text, which holds what a paste over all of it
  # would use again. The paste goes in, and the next key does not write over what is still selected.
  set(server --server "${SERVER} changes")
  string(REPEAT "123456789\n" 280000 many)
  string(REPEAT "${select_all}${paste}Z" 2 pastes)
  set(seconds 60) # It takes some 7, without optimizing and with the sanitizers.
  drive(help_paste.txt "${many}" "${select_all}${copy}${pastes}${save}${quit}" "${many}Z")
elseif(PART STREQUAL "vim")
  # The keys are of `blinky_vim`. The arguments go where the ones of the server do.
  set(server --vim)
  # Vim and Neovim answer the same to these two: `cw` is from the cursor, which is at the end of the word.
  drive(vim_edit.txt "one two\nthree" "wcwsix${escape}j.:wq${enter}" "one six\nthresix")
  drive(vim_again.txt "one two\nthree" "wcwsix${escape}j0.:wq${enter}" "one six\nsix")
  drive(vim_quit.txt "one" "x:q${enter}:q!${enter}" "one")
  drive(vim_undo.txt "one two" "dwu:x${enter}" "one two")
  # What comes after a `:w` is done when the file is saved, and it is not in it.
  drive(vim_after.txt "one\ntwo" ":w|d${enter}:q!${enter}" "one\ntwo")
  drive(vim_keys.txt "one\ntwo" "${escape}[B${escape}[C${escape}[3~A${tab}é${escape}:wq${enter}" "one\nto\té")
  # A letter of two characters is one: an emoji with its tone of skin.
  drive(vim_letters.txt "ab👍🏽cd" "r👍🏽wct👍🏽Z${escape}:wq${enter}" "👍🏽Z👍🏽cd")
  drive(vim_console.txt "one two" "${escape}[[Cx:wq${enter}" "ne two")
  drive(vim_bad_byte.txt "one" "ia${latin}b${escape}:wq${enter}" "abone")
  state(vim_bad_paste.txt "one" ":s${escape}[200~abc${latin}def${escape}[201~" ":s")
  state(vim_bad_put.txt "one" "${escape}[200~abc${latin}def${escape}[201~"
    "vim_bad_put.txt    1:1    Not UTF-8: nothing was pasted")
  # The clipboard is the one of the example, and a paste of the terminal is not typed as commands.
  drive(vim_clipboard.txt "one\ntwo" "\"+yyj\"+p:wq${enter}" "one\ntwo\none")
  drive(vim_paste.txt "one" "${escape}[200~dd${escape}[201~:wq${enter}" "ddone")
  drive(vim_paste_insert.txt "one" "A ${escape}[200~dd${escape}[201~${escape}:wq${enter}" "one dd")
  # Two commands that need more room than the document has.
  string(REPEAT "one two\n" 60000 many)
  string(REPEAT "one twenty\n" 60000 more)
  drive(vim_room.txt "${many}" ":%s/two/twenty/${enter}yGPu:wq${enter}" "${more}")
  state(vim_line.txt "one" ":s/o/a" ":s/o/a")
  state(vim_mode.txt "one" "i" "vim_mode.txt    1:1    -- INSERT --")
  state(vim_said.txt "one" "x:q${enter}"
    "vim_said.txt +  1:1    No write since last change (add ! to override)")
  # A command that is longer than the screen shows what is around its cursor.
  set(size 20x5)
  state(vim_long.txt "one" ":s/0123456789/abcdefghijk" ":56789/abcdefghijk")
  state(vim_long_home.txt "one" ":s/0123456789/abcdefghijk${escape}[H" ":s/0123456789/abcdef")
  set(size 80x5)
  state(vim_orders.txt "one" ":s/o/a${order}b" ":s/o/a?b")
  state(vim_visual.txt "one two" "wve" "vim_visual.txt    1:7    -- VISUAL --")
  state(vim_half.txt "one" "2d" "vim_half.txt    1:1  2d")
  state(vim_macro.txt "one" "qa" "vim_macro.txt    1:1    recording @a")
  drive(vim_select.txt "one two" "wvecsix${escape}:x${enter}" "one six")
  drive(vim_block.txt "one\ntwo" "${paste}jIx${escape}:wq${enter}" "xone\nxtwo")
  drive(vim_save.txt "one" "x${save}x:q!${enter}" "ne")
  # Escape and a command that starts as a key of the terminal, all together, as over a slow network.
  drive(vim_escape_o.txt "one" "iab${escape}Onew${escape}:wq${enter}" "new\nabone")
  drive(vim_escape_go.txt "(one" "Ab${escape}[(x:wq${enter}" "oneb")
  drive(vim_escape_end.txt "one" "iab${escape}O" "one")
  # What waits for a key does not take the one after a paste, and a paste over what is selected is the end of Visual mode.
  drive(vim_paste_waits.txt "one two" "d${escape}[200~X Y${escape}[201~w:wq${enter}" "X Yone two")
  drive(vim_paste_count.txt "one two" "2\"a${escape}[200~X${escape}[201~x:wq${enter}" "one two")
  state(vim_paste_block.txt "one\ntwo" "${paste}j${escape}[200~XY${escape}[201~" "vim_paste_block.txt +  2:2")
  state(vim_paste_visual.txt "one two" "vw${escape}[200~XYZ${escape}[201~" "vim_paste_visual.txt +  1:3")
  # The cursor is on the last letter that was pasted, and on the first one after whole lines.
  drive(vim_paste_word.txt "one two" "ll${escape}[200~XYZ${escape}[201~r_:wq${enter}" "onXY_e two")
  drive(vim_paste_empty.txt "\none" "${escape}[200~XYZ${escape}[201~r_:wq${enter}" "XY_\none")
  drive(vim_paste_lines.txt "one two" "${escape}[200~a\nb\n${escape}[201~r_:wq${enter}" "a\nb\n_ne two")
  # Nothing of what is pasted after the first line is a key.
  drive(vim_paste_line.txt "one" ":s/o/${escape}[200~x\nq${escape}[201~${enter}:wq${enter}" "xne")
  # Tab, `>` and a new line have the indentation of the file.
  drive(vim_shift.txt "a\n  b\nc" "G>>A${enter}d${escape}:wq${enter}" "a\n  b\n  c\n  d")
  # More than the usual texts of the events.
  string(REPEAT "one two\n" 9000 long)
  drive(vim_copy_long.txt "${long}end" "\"+yGG\"+p:wq${enter}" "${long}end\n${long}end")
  show(vim_fold.c "int f(void) {\n    a();\n}\nint c;" "jzc" "     1▸int f(void) { ⋯\n     3 }\n     4 int c;")
  # What `:set` changes is drawn, and the cursor of `j` is in the column that is seen.
  set(tabs "\t\treturn 1;\n0123456789012345678901")
  show(vim_tabs.txt "${tabs}" ":set ts=8${enter}"
    "     1 │       │       \n       return 1;\n     2 01234567890123456\n       78901")
  show(vim_tabs_less.txt "${tabs}" ":set ts=2${enter}wjrX" "     1 │ │ return 1;\n     2 0123X567890123456\n       78901")
  # Wider than any that is drawn: the ones of before stay.
  show(vim_tabs_wide.txt "${tabs}" ":set ts=2${enter}:set ts=200${enter}wjrX"
    "     1 │ │ return 1;\n     2 0123X567890123456\n       78901")
  show(vim_wrap.txt "0123456789012345678901" ":set nowrap${enter}" "     1 01234567890123456")
  show(vim_wrap_again.txt "0123456789012345678901" ":set nowrap${enter}:set wrap${enter}"
    "     1 01234567890123456\n       78901")
  state(vim_no_list.txt "one" ":set list${enter}" "vim_no_list.txt    1:1    The example has no 'list'")
  # The proposals, the places of a snippet and what the server says are there as with the other keys.
  set(server --vim --server "${SERVER}")
  drive(vim_accept.txt "x" "oapr${enter};${escape}:wq${enter}" "use apricot;\nx\napricot;")
  drive(vim_snippet.txt "x " "Aaro${tab}1${tab}2${tab};${escape}:wq${enter}" "x around(1, 2);")
  state(vim_accepted.txt "x\ny" "Goapr${enter}" "vim_accepted.txt +  4:8    -- INSERT --")
  drive(vim_snippet_back.txt "x " "Aaro${tab}Q${tab}R${escape}[ZS${escape}:wq${enter}" "x around(S, R)")
  state(vim_define.txt "abc def\nghi" "jgd" "vim_define.txt    1:5")
  state(vim_problem.txt "a bad b\nc" "j]d" "vim_problem.txt    1:3  This is bad")
  show(vim_words.txt "abc" "K" "     1 abc\n  It is a fruit\n  or a word")
elseif(PART STREQUAL "commanding")
  # The lines of `:` that only an app can do.
  set(server --vim)
  # The names that Vim has for all the files and for one that changed: what they throw away is not saved.
  foreach(name qa quita q)
    drive(vim_throw_${name}.txt "one" "x:${name}!${enter}" "one")
    drive(vim_stay_${name}.txt "one" "x:${name}${enter}x:wq${enter}" "e")
  endforeach()
  foreach(name wa up)
    drive(vim_goes_on_${name}.txt "one" "x:${name}${enter}x:q!${enter}" "ne")
  endforeach()
  foreach(name wqa xa exi x)
    drive(vim_ends_${name}.txt "one" "x:${name}${enter}x:w${enter}" "ne")
  endforeach()
  # A command that the example does not have neither saves nor quits, and it says so.
  foreach(name e enew b2 bn bp bN bd on sp vs new vne tabe tabnew colo h)
    drive(vim_unknown_${name}.txt "four" "x:${name}!${enter}x:${name}${enter}x:w${enter}" "r")
  endforeach()
  state(vim_not_here.txt "one" "x:e!${enter}" "vim_not_here.txt +  1:1    There is no :edit here")
  # Neither another name nor some of the lines go over the file that is open.
  set(copy "${FOLDER}/vim_copy_to.txt")
  file(REMOVE "${copy}")
  foreach(name "w ${copy}" "w! ${copy}" "2,3w ${copy}" "w >> ${copy}" "sav ${copy}" "wq ${copy}" "x ${copy}" "up ${copy}"
      "2,3w" "2w!" "2,3wq" "2,3x" "2,3up")
    string(MD5 part "${name}")
    drive(vim_part_${part}.txt "a\nb\nc\nd" "x:${name}${enter}" "a\nb\nc\nd")
  endforeach()
  if(EXISTS "${copy}")
    message(FATAL_ERROR "vim_copy_to.txt: the example wrote it, and it says that it cannot")
  endif()
  state(vim_name_said.txt "one" "x:w other.txt${enter}" "vim_name_said.txt +  1:1    :write takes no name here")
  state(vim_lines_said.txt "a\nb\nc" "x:1,2w${enter}" "vim_lines_said.txt +  1:1    :write is only for the whole file here")
  # All of the lines are the file.
  drive(vim_all_lines.txt "a\nb\nc" "x:%w${enter}" "\nb\nc")
else()
  message(FATAL_ERROR "There is no part ${PART}")
endif()
