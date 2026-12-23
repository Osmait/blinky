# The headings of a text

Monaco writes the headings of a file over its minimap: the regions, as `// #region Tests`, and the marks, as
`// MARK: Tests`. `src/features/headings.h` finds them, for an app that paints a small picture of a text or a list of its
parts. In Monaco a worker does it, 250 ms after an edit, over the whole text again.

## Shape

- The regions are lines where the mark of the language matches, the same one that folds them. The name is what comes after
  it, without blanks and dashes at its ends. If it starts with a dash, there is a line above.
- The marks come from a pattern of JavaScript that a person may change, with a group `label` and a group `separator`. It
  may go over several lines, so it runs over 100 lines at once, and the next ones start 95 later: a mark of up to 5 lines
  is whole in one of them. These numbers are the ones of Monaco, because with others a pattern may take something else.
- A mark inside of a block comment does not have the end of the comment in its name.
- A mark is a heading only if it is in a comment. The app looks at the colour of its first letter, as this layer does not
  know how much of the text has colours.

`open` starts at the first line, and `next` answers with the next heading, that there is more text, or that there is no
more. The text does not change until then. After an edit it starts again, as in Monaco: a mark may have several lines, so
the lines that changed are not enough.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Where the reading is | Under 1 KiB | The search of a pattern over 100 lines, and what was asked |
| The workshop of the pattern, in the object of the app | Fixed, for 4,096 parts of a pattern | The pattern stays there, and is compiled once |
| The room of the engine, in the object of the app | The usual one of a lexer | What it can take back while it matches |

**Owner**: the app. One object may read one text after another, and is for one thread at a time.

## Limits

- A line where a pattern takes too long is left behind, as in the search of a person (`docs/budgets/find.md`).
- One call may do more than it was asked for once in each line: the start of a mark is looked at from the start of its
  line, to know if it is in a comment. Only the first mark of a line does it, because the next ones are not headings.

## Checks

`parity/recorded/headings.jsonl` has the headings that the code of Monaco finds in texts made by chance, with several
patterns and kinds of comment, and `headings_replay` finds the same ones in steps of one byte and in one step. The tests of
Monaco are by hand in `headings_test.c`.
