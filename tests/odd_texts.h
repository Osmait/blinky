// What texts have that breaks an editor. Every generator takes from here: the simulator, the
// fuzzers, the tests that go over every command and the new cases of Vim (`oracle/odd.mjs` reads
// this file). When an error needed something that is not here, it comes here, and all of them have
// it. Each one is ODD(name, text), with `\x` for the bytes that are not letters of English.
//
// Who includes it says what ODD is before.
#pragma once

// Letters: of two, three and four bytes, of several code points, without width, from right to left.
ODD("a letter", "a")
ODD("two bytes", "\xC3\xA9")
ODD("wide", "\xE4\xBD\xA0")
ODD("four bytes", "\xF0\x9F\x98\x80")
ODD("a mark over a letter", "e\xCC\x81")
ODD("a mark alone", "\xCC\x81")
ODD("a family", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7")
ODD("without width", "\xE2\x80\x8B")
ODD("from right to left", "\xD7\x90\xD7\x91")
ODD("a control", "\x01")
ODD("a blank that does not break", "\xC2\xA0")

// Words and blanks.
ODD("a word", "word")
ODD("two words", "one two")
ODD("a word by parts", "fooBar_baz")
ODD("a number", "41")
ODD("a space", " ")
ODD("many spaces", "    ")
ODD("a tab", "\t")
ODD("blanks at the end of a line", "x \t\n")
ODD("a long line", "a long line that has to wrap, with (some) more words in it ")

// Lines.
ODD("a line break", "\n")
ODD("empty lines", "\n\n\n")
ODD("a line of blanks", "\n  \n")
ODD("a line break of Windows", "\r\n")
ODD("a return alone", "o\r")
ODD("a strange line break", "\xE2\x80\xA8")
ODD("a line with indentation", "\n\tx\n")
ODD("the same line twice", "foo\nfoo\n")

// Code.
ODD("an open bracket", "(")
ODD("a close bracket", ")")
ODD("an open brace", "{")
ODD("a close brace", "}")
ODD("a pair", "[a]")
ODD("a quote", "\"")
ODD("another quote", "'")
ODD("a string", "\"a b\"")
ODD("a comment", "// b\n")
ODD("the start of a comment", "/*")
ODD("the end of a comment", "*/")
ODD("a block", "if (a) {\n  b();\n}\n")
ODD("a tag", "<p>a</p>")
ODD("a backslash", "\\")
ODD("a dollar", "$1")
