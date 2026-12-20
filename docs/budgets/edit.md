# Editing: cursors and commands

Phase 2b. An editor is the cursors of one person over one document, with the options of that person. It receives
commands (D21): move, select, type, delete, paste, indent, comment, and the rest of section 6. It works in the same
way as the cursor of Monaco (`src/vs/editor/common/cursor/` and the features of 2b in `contrib/`), and it is checked
against it.

## Who owns what

| Object | Who makes it | Holds |
| --- | --- | --- |
| Document | The app, as in phase 1 | Text, undo, anchors |
| Languages | The app, once (phase 2a) | Colours and rules of each language |
| Line colours | The app, one for each document | The state of Monarch before each line, and up to where it is right |
| Editor | The app, one for each view of a document | Cursors, options, the room to build a command, and what undo gives back to the cursors |

Several editors may share a document, as two views of Monaco share a model. Each one only writes when the app calls it,
from the thread that writes the document (D5).

## Memory of an editor

Everything is reserved when it is made (D6). The app chooses the limits; the default ones are in parentheses.

| What | How much | Why |
| --- | --- | --- |
| Cursors | `cursors_max` (10,000) × 40 bytes | Each one: where its selection started and its kind (letter, word or line), the place of the cursor, and the columns it wants to keep when it goes up or down (both ends). 10,000 is the limit of Monaco (`multiCursorLimit`) |
| Anchors | 2 × `cursors_max` in the document | Both ends of each selection follow edits that the editor did not make, as the tracked ranges of Monaco |
| Edits of one command | `edits_max` (16,384) × 40 bytes | A command over many cursors, or over many lines, as indenting a selection, makes one edit for each |
| Text of one command | `text_bytes_max` (1 MiB) | What a command writes that nobody gave it: indentation, a closing bracket, the lines that move or are copied |
| Cursors that undo gives back | `undo_cursors_max` (16,384) × 16 bytes | Before and after each group of undo, as the edit stack of Monaco keeps them |
| Room of the patterns | 1.6 MiB, the one of a lexer | Words, Enter and the rules of indentation run patterns of the language |

With the defaults, about 2.9 MiB, of which the system only gives what is touched. An editor with few cursors and
small commands can ask for much less.

## Memory of the line colours

| What | How much | Why |
| --- | --- | --- |
| The state before each line | `lines_max` × 4 bytes | D11: the state is kept for the whole file, so a command knows the tokens of any line without colouring from the start |
| Up to where it is right | 8 bytes | An edit moves it up to its first line. Lines after it keep their old state until they are coloured again, and they are used only when the state before them is the same as before |
| A lexer | 1.6 MiB | Phase 2a |

`lines_max` by default is one line for each 8 bytes of the document. In the real code of phase 2a the states took at
most 0.13 times the text. A file with more lines keeps colours up to `lines_max`, and the answer says so, so that the
app makes a larger one.

## Tokens inside a command (D15)

A command that depends on the language asks for the tokens of one line **as the text is now**: closing a quote, Enter,
typing a bracket that changes the indentation, comments. Only the kind of each token is used (plain, comment, string or
regular expression) and its language.

The editor reads them through one interface, with three sources:

| Source | For |
| --- | --- |
| None | A plain text: every token is plain |
| Line colours | The usual one. The lines from where they are right up to the line asked for are coloured inside the command, with a limit of steps |
| Given | The app, or a recorded test, gives the tokens of each line |

It is one struct with its kind, and not a table of functions. When the limit of steps is not enough, the command
changes nothing and answers `BLK_NEEDS_TOKENS` with the line. The app runs more steps of the line colours, and calls
again, or calls with `BLK_COMMAND_WITHOUT_TOKENS`, which treats the lines that are not ready as plain. Both are saved in
recordings, so a recorded session writes the same text when it is played (G2.5).

A sequence (a paste with indentation, a macro) that needs tokens in the middle stays open in one group of undo, as
section 4 says. Until it continues or is cancelled, the document only accepts those two.

## The projection

The editor moves the cursor in the coordinates of the view, as Monaco does: up and down count visible columns of the
view, and home goes to the start of the row. In 2b the projection is the same as the text. It is already one struct
that every move goes through, so phase 3 adds wrapping, folds and injected text without changing the commands (D7).

## Places

Inside, a place is a line and a byte of that line, 32 bits each (D16). The API gives places as bytes of the document, and
`blk_text_position_of` converts them to UTF-16 for LSP.

Monaco counts columns in UTF-16 units. A column that is in the middle of a letter does not exist here (D13): the cursor
moves by graphemes, as `prevCharLength` and `nextCharLength` of Monaco do. Visible columns count a tab up to the next
stop, a wide letter of East Asia as two (the table of phase 1), and any other letter as one, as `CursorColumns`.

## Undo

The document keeps the text. The editor keeps, for each group of undo that it made, the selections before the first
edit and after the last one, in a ring of `undo_cursors_max` selections. Undo and redo give back the tag of the group,
and the editor puts its cursors where that group says. A group that is no longer in the ring, or that another editor
made, moves the cursors by their anchors, as Monaco does when its stack has no state.

Typing letters, deleting and pasting are grouped as in Monaco: a group ends when the kind of edit changes, when a
cursor moves, and after a space.

## Limits

| Limit | What happens |
| --- | --- |
| Cursors | The ones over the limit are not added, and the answer says how many |
| Edits or text of one command | Nothing changes. `BLK_LIMIT_REACHED` and how many are missing; the app can make the editor again with more |
| Cursors of undo | The oldest groups lose them, and their undo moves the cursors by anchors |
| Steps of the line colours | `BLK_NEEDS_TOKENS` with the line |
| Lines of the line colours | The lines after `lines_max` are plain, and the answer says so |
| Steps of a pattern of the language | It counts as no match, as in phase 2a |

## How it is checked

- **The tests of Monaco, recorded** (G2.1): `oracle/cursor.mjs` runs them in Chromium without a window and saves each
  step with the text, the selections and the tokens after it. `tests/parity/cursor_replay.c` plays them. Each recorded
  test passes, or is a row of `docs/DIVERGENCES.md` with its reason. What cannot be recorded is written by hand, and the
  ledger says so.
- **Random sessions** (G2.2): 100,000 sessions of commands, without wrapping nor folds, recorded in Monaco and played
  here.
- **`BLK_NEEDS_TOKENS`** (G2.5): every recorded session is also played with the line colours given a few steps at a
  time, continuing or cancelling at random, and must write the same text.
- **A fuzzer** of commands over one editor, which checks after each one that the cursors are sorted, inside the text,
  on the start of a grapheme, and do not overlap, and that nothing was allocated.
