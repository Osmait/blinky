# Where it differs from Monaco

Monaco decides the behaviour. Each difference is here, with its reason and its test.

| What | Monaco | Here | Why | Test |
| --- | --- | --- | --- | --- |
| A place between the two halves of a letter of UTF-16 | It exists, and some markers stay there | The place before that letter | The text is UTF-8, and half a letter is not a place | `anchors_test.c`, `positions_test.c` |
| `\r` inside of the text | A tree of pieces may keep it, alone or with its `\n` | Only `\n` inside, and what is written when saving is one more field of the document | Lines, columns and searches have one rule. The models of Monaco also change every line ending when they open and edit | `source_test.c`, and 37 tests marked in `parity/recorded/text.jsonl` |
| Graphemes | Each pair of letters is judged alone, so a row of flags is one grapheme | UAX #29 whole, with Unicode 18 | The cursor would jump over several flags at once (D13) | `grapheme_test.c` |
| Undo of a line ending in the same group as an edit | The text ends wrong. `one`, `two`, `three` with `NEW` before `three`, and then `\r\n`, goes back to `twoEWthree` | It goes back to what there was | It mixes places counted with one and with two units for each line break | `edit_test.c` |
| A command that changes nothing | It is one more undo, and it forgets the redo | Nothing happens | Nobody expects that undo does nothing | `edit_test.c` |
| Markers inside of a text that is replaced, with `\r\n` | They keep their distance to its start with two units for each line break | One unit, as with `\n` | How a file is saved does not change where its markers are | `anchors_test.c` |
| An emoji in a pattern without the flag `u` | It is two letters, so `.` takes half of it | It is one letter | Half a letter is not a place | `patterns.mjs` leaves them out |
| A word next to many emoji, in a line of more than 1,000 letters | It may start with half an emoji | It starts with a whole one | Half a letter is not a place | `rules.mjs` leaves them out |
| How long it looks for a word | 150 ms | A number of steps | The same line has always the same answer | `language_test.c` |
| JSON with more than 2,000 lists inside of each other | It has colours | That line has none, and the next ones go on as before it | The state of a line has a limit | `lexer_line_test.c` |
| A text that is only `\r` | Two line breaks | One | It is one | `source_test.c` |
| Enter on a line longer than `line_bytes_max` (or with one above it that the rules read) | The rules of the language read the whole line | The new line keeps the indentation of the line, as if the language said nothing | Lines are copied in one piece for the patterns, in memory that the editor has from the start | `indent_test.c` |
| A letter typed on a line longer than `line_bytes_max` | The whole line is read to close a pair, to indent, and for electric brackets; its brackets count | The letter goes in as typed, and the line has no brackets | Lines are copied in one piece, in memory that the editor has from the start | `closing_test.c`, `brackets_test.c` |
| Capitals that are not ASCII in the texts of brackets | `toLowerCase` lowers every letter | Only the letters of ASCII have capitals | The core has no table of lower case letters, and brackets are ASCII in every language of Monaco | `brackets_test.c` |
| Words in languages without spaces (`wordSegmenterLocales`) | With locales, `Intl.Segmenter` splits words by the dictionaries of ICU, as in Japanese, Chinese or Thai | Words end only at separators and blanks; the option does not exist | The dictionaries are megabytes of data and a dependency; the owner left them out of scope on 2026-12-20 | `cursor_replay.c`: the 4 tests with `wordSegmenterLocales` are left out for this option |
| A separator outside the BMP in `wordSeparators` | Each half of its UTF-16 is a separator alone, so another letter with the same first half splits in two | The whole letter is the separator, and no other | Half a letter is not a place, as in the first row | `cursor-own.test.js`: a separator of two units |
| The rules of the language on a line that Monaco has not tokenized yet (`isCheapToTokenize`) | Tab, typing and `ShiftCommand` leave the rules out until its background tokenizer gets there | The rules always apply, up to `line_bytes_max` | The core reads a line when it needs it, so no line is late; tokens from the app ask with `BLK_NEEDS_TOKENS` (D15) | `cursor_replay.c`: no test of Monaco has a line that is not ready |
