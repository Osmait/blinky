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
| Cursors | `cursors_max` (10,000) × 48 bytes | Each one: where its selection started and its kind (letter, word or line), the place of the cursor, the columns it wants to keep when it goes up or down (both ends), and on which side of a cut or a hint it is. 10,000 is the limit of Monaco (`multiCursorLimit`) |
| Anchors | 2 × `cursors_max` in the document, and `cursors_max` × 20 bytes | Both ends of each selection follow edits that the editor did not make, as the tracked ranges of Monaco. They are taken in the order of the text, after the ones of the main cursor, so each cursor has the number of its own |
| Edits of one command | `edits_max` (16,384) × 168 bytes | A command over many cursors, or over many lines, as indenting a selection, makes one edit for each. "Commands that edit" says what each one holds |
| Text of one command | `text_bytes_max` (1 MiB) | What a command writes that nobody gave it: indentation, a closing bracket, the lines that move or are copied |
| Cursors that undo gives back | `undo_selections_max` (16,384) × 16 bytes | Before and after each group of undo, as the edit stack of Monaco keeps them |
| Cursors that cursor undo gives back | 2 × `cursor_undo_selections_max` × 16 bytes, and `cursors_max` × 16 | The two stacks of `cursorUndo` and `cursorRedo`, and the selections before the last call, which also say if a command has something to show. Zero leaves the stacks out |
| Room of the patterns | 1.6 MiB, the one of a lexer | Words, Enter and the rules of indentation run patterns of the language |
| Occurrences | 4 × `find_bytes_max` (64 KiB), and `cursors_max` × 16 bytes | What find searches, what the occurrences of a selection search (`MultiCursorSession`), room to compare the texts of two selections, and the selections that the occurrences set last. Zero leaves them out |

With the defaults, 19.9 MiB, of which the system only gives what is touched: 7.5 of the snippets (`snippets.md`), 4.6
that grow with `cursors_max`, 2.6 of the edits, 1 of the text of a command, 1.2 of `sort_lines_max` (100,000), 0.5 of
cursor undo, 0.3 of undo and 0.3 of `line_bytes_max`. An editor with 100 cursors and small commands takes 1.4 MiB.

## Memory of the line colours

| What | How much | Why |
| --- | --- | --- |
| The state before each line | `lines_max` × 4 bytes | D11: the state is kept for the whole file, so a command knows the tokens of any line without colouring from the start. One more than the lines: the last is the state after the text |
| Up to where it is right | 4 bytes | An edit moves it up to its first line |
| The old states after some edits | `kept_max` (1,024, or 2 more than `edits_max` of the document) × 8 bytes | The lines after an edit keep their old states until they are coloured again: when the line before them ends in the state that they start with, all of them are right again, as in Monaco. Each edit of a command leaves one stretch of them, up to the next edit, so a key with 1,000 cursors colours 1,000 lines. Without room the last stretch goes, and its lines wait for all the ones before them |
| A copy of a line | 60,000 bytes | The lexer reads a line in one piece. A longer one has no colours, as in Monaco |
| The tokens of one line | `tokens_max` (20,000) × 32 bytes | As the lexer gives them, and as a command reads them: one for each letter of the longest line that has colours, so none is cut. The system gives only what a long line touches |
| Places of a line that is cut | 18.5 KiB | Remove Brackets with many cursors in one line: 512 places of it, and the ones around the last cut |
| A lexer | 1.6 MiB | Phase 2a |

The stretches are in `src/base/stretches.h`: the ones after the last edit are at the other end of the room and count from
the end of the text, so an edit beside it costs the same however many there are. The states of the lines move in the same
way while the changes of a command are followed: once for all of them, and not once for each cursor.

A command that reads a line whose state before it is right colours it again, which costs no step: only the lines that
move the right states down cost one, and a command may colour `command_lines` (1,000) of them. A question
about brackets asks the bracket tree of the document (`docs/budgets/brackets.md`); without one, it colours every line
before its place again. One listener hears the tokens of each line as they are made, so that the tree does not colour
it twice. When the lexer has no room for a new
state, it forgets the ones that no line uses, and if that is not enough the line has no colours and the next one starts
in the same state, as a line that is too long. To look for the states in use reads the state of every line. If that
leaves nearly no room, it is not done again until 64 lines more, and one for each 1,024 that it read, have been coloured,
or until an edit. If not, a text with more states than the limit would read them all for each line.

A line without room is not right, so the first one is remembered (`short_first`, 4 bytes). The lines before it take all
the room by themselves, and an edit below it changes nothing of that. When an edit takes away one of their states, that
line and all the ones after it are coloured again, as when the text is opened. And the old states after an edit never
leave a line without room: they go first. So a text whose states fit, with room for those 64 lines and more, has the
colours that it has when it is opened again, whatever it had before. While every line has room, an edit costs what it
did. In a text that does not fit, an edit above that line may cost the colours of the rest of the text: 290 ms for
300,000 lines, in the parts that the app asks for.

`lines_max` by default is one line for each 8 bytes of room of the document, and 1,000 more. In the real code of phase
2a the states took at most 0.13 times the text. The lines after `lines_max` are plain.

The app owns them: `blk_document_colours` is made once for each document, with its own allocation, and the editors of
that document share it (`blk_editor_colours_set`). It is one of the followers of the document, so it sees every change,
whoever makes it. The states have a hole where the last edit was: the next one moves only the ones between both, so a
thousand edits without a frame, as the ones of a macro, cost a thousand small moves. It lives longer than the editors
that use it, and shorter than its document and its languages.

## Tokens inside a command (D15)

A command that depends on the language asks for the tokens of one line **as the text is now**: closing a quote, Enter,
typing a bracket that changes the indentation, comments. Only three things of each token are used: its kind (plain,
comment, string or regular expression), its language, and whether its brackets are brackets
(`containsBalancedBrackets`).

The editor reads them through one interface, with three sources:

| Source | For |
| --- | --- |
| None | A plain text: every token is plain |
| Line colours | The usual one. The lines from where they are right up to the line asked for are coloured inside the command, with a limit of steps |
| Given | The app gives the tokens of each line (`blk_editor_tokens_set`), as Monaco lets it do. The recorded tests do too |

It is one struct with its kind, and not a table of functions (`src/edit/tokens.h`). A step is a line, and
a long line is as many steps as it is worth: one more for each 256 bytes. So a limit is one of time, for a command, for a
frame and for what the app runs. When the limit of steps is not
enough, the command changes nothing and answers `BLK_NEEDS_TOKENS` with what it needs. The app runs more steps of the
line colours (`blk_document_colours_run`), and calls again, or calls with `BLK_HOW_WITHOUT_TOKENS`. Then a line that is not ready is what Monaco calls a
line that is not cheap to colour (`isCheapToTokenize`): what wanted its tokens is left out, as Monaco leaves it out.
Enter keeps the indentation of the line, a pair does not close, a letter does not indent its line again, an electric
bracket does nothing, and Tab on a blank line goes to the next stop. The bracket tree and comments, which Monaco asks
without that question, read such a line as plain. Both choices are saved in recordings, so a recorded session writes the
same text when it is played (G2.5): the recorder writes `far` for a line that Monaco said is not cheap, and the replay
plays that step without tokens.

A command needs one of two things:

| Need | Asked by |
| --- | --- |
| The tokens of a line as it is now | `shouldAutoClose`: the token of the letter before the place where a pair opens. The pairs of brackets, for a pair that closes and for a bracket typed that changes the indentation: each line from the start of the text up to where the answer is known. Comments: the language at the start of each selection. The rules of indentation and of Enter: each line that they read and has a bracket, as below. And the line of the cursor, as `isCheapToTokenize`, when Enter, a letter that indents, or an electric bracket would do something else than on a line that is not cheap |
| The kind of code of a letter inserted at a column, as `getTokenTypeIfInsertingCharacter` | Whether a quote ends a string: a neutral letter of the pair goes there |

The second one is asked by each cursor, and all of them may be in one line. So `bk_colours` keeps 64 places of the last line
that was asked for, in 1.5 KiB: each one is between two tokens, and says how far somebody looked to get there. What comes
after that does not change it, so another letter further on goes on from there. No place is inside of a token, so they also
keep one long repetition, as the blanks of a line: 12 bytes more. `docs/budgets/monarch.md` says it.

Remove Brackets takes out one pair after the other, and each cursor looks at the text that the ones before it left, with its
colours. So the line would be coloured again for each pair. In its place `bk_lexer_line_keeps` reads it from the last place
before the cut that nobody after it touches, with the bracket and without it, up to where both go on in the same way: with
the same text left and the lexer in the same state. If each letter there is as it was, code or not, nothing else changed.
If it is not so within some 32 bytes, the line is coloured again, as after any edit. So is one of a language with a bracket
of several letters, as `end`, or whose rules go back (`goBack`), and the lines of a pair that opens in one long line and
closes in another one: there is one line kept. For the same reason it stays slow when an app gives the cursors by turns, one in
each of several very long lines and then the next one of each: the order says which pairs go, so nobody can put them in another
one. With 8,000 cursors in five lines it takes some seconds.

The columns and the units of a line are counted from its start, and each cursor that goes down asks for the ones of two
lines. So a command keeps how far it counted in the last two lines of 256 bytes or more (`bk_counted_lines`, 124 bytes in the
stack), and goes on from there. Cursors from left to right read each line once.

An app gives its cursors in any order, and the first one is the main one. So a command goes over them as they are in the
text (`bk_cursors_order`), whatever the order of the app, and leaves what each one does at its own number: the next one of
`bk_cursors_next_put`, or its command (`bk_executor_turns`). Then the main cursor, which one was added last, and which one
wins where two of them edit the same, are the ones that Monaco has. What is remembered of the last line, of the last word or
of the last blank lines is enough then, as nobody comes back to a line. A command that goes to another row of the view does
it in three steps, each one for all the cursors, because the view only has the last line that it read: where each one is in
the rows, where it goes, and where that is in the text. Sorting takes no room of its own, and nearly no time when the
cursors are in order already, or all of them the other way around. `tests/growth/` runs each command with many cursors as
they go in the text, from its end, and by turns in five parts of it.

A pair with no `notIn` closes in every kind of code, so it asks for nothing. A line that a source does not colour is one
plain token whose brackets are brackets, as the default tokens of Monaco.

### The tokens of the app

An app with its own lexer gives a `blk_code_tokens` to each editor (`blk_editor_tokens_set`), and to the brackets of the
document (`blk_document_brackets_tokens_set`). They cost the core nothing:

| What | Whose | How much |
| --- | --- | --- |
| `tokens`: of each line, one after another | The app | 20 bytes each |
| `line_first`: where the ones of each line start, and the end of the last | The app | 4 bytes for each line, and 4 more |
| `inserted`: the kind that a letter would have in a place, when a command asked for it | The app | 16 bytes each |
| What points to them | The editor, and the brackets | One struct inside of each one |

- **Until when they live.** Until the text changes, the app gives others or takes them out with NULL, or the object
  goes. The core never writes in them, and the app does not either while they live.
- **One version.** They are of the text as it was in one version. After an edit no line is ready, and nobody reads the
  arrays: the app may write the next tokens in the same place. A version that is not the one of the text is
  `BLK_INVALID`, so an answer that comes late changes nothing.
- **A line without any token is not ready**, nor the ones from `lines_count` on. A command that needs one changes
  nothing and answers `BLK_NEEDS_TOKENS`. `blk_editor_tokens_need` says which line, and also when what is missing is the
  kind of a letter in a place.
- **They are checked when they are given**, all of them: that they are in order and inside of the arrays, that the first
  one of a line starts at 0 and each one at a letter of its line or at its end, and that each language is one of the
  object. So a mistake is `BLK_INVALID` and never a read out of its place. The same pass finds how many of the first
  lines are ready, which the questions about brackets need, and whether all of them are. With 100,000 lines of 47
  letters and 8 tokens it takes 2.9 ms on the Ryzen 5 5600X, and 0.7 of them do not look at the text.
- **Another language** of the editor leaves every line not ready, because the numbers were of the ones before.
- **They paint nothing.** A row gets its colours from Monarch or from given tokens for painting (`given-tokens.md`).

The bracket tree of Monaco only finds brackets inside plain tokens that have `containsBalancedBrackets`, and a bracket
never crosses the end of a token. Without the bracket tree, each question about brackets reads the text from its
start, so it asks for the tokens of every line before the place. The questions of one command go through one `bk_tokens_ask`,
which keeps the first need; a command that has one stops before it changes anything, also the group of undo.

The rules of indentation and of Enter read a line as `IndentationLineProcessor` gives it: the brackets of the language,
as the regular expression of `getBracketRegExp` finds them, go from its strings, comments and regular expressions. So
`'{'` opens no block. A line without any bracket is the same after that, so its tokens are not asked for: typing in a line
without brackets needs none.

Those rules go up from a line to the one that decides, and in a file where nothing is indented that is the first one. The
text does not change while a command looks at its cursors, so it remembers the lines that say nothing, 40 bytes on the
stack, and each cursor reads only the ones after the cursor above it. Without that, Tab with 8,000 cursors on blank lines
of Ruby took 85 seconds, and now 0.12.

Text typed on the keyboard is one command for each letter, as in Monaco. When a letter needs tokens, or
does not fit, the letters before it went in, and the answer says how many bytes; the app gives the tokens and types the
rest.

A sequence (a paste with indentation, a macro) that needs tokens in the middle stays open, as section 4 says: what it
did so far stays, the answer says `is_open`, and the editor answers `BLK_BUSY` to everything but
`BLK_DO_SEQUENCE_CONTINUE` and `BLK_DO_SEQUENCE_CANCEL`. Its document is locked (`bk_document_lock`, one flag), so
edits, undo, redo and the kind of line break of anyone answer `BLK_BUSY` too. Continuing runs the rest of it; cancelling
undoes all of it. Both do so also if the editor became read-only while it waited, since nobody could take its first part
out of the text later. The editor keeps one flag and the range that the paste wrote. The paste with indentation is the only
sequence so far, and it keeps the two groups of undo of Monaco: the paste, and then its indentation
(`pushUndoStop` before and after `trigger`). An editor that goes while its sequence is open leaves the text as it is
and unlocks its document.

### Occurrences and find

`addSelectionToNextFindMatch` (Ctrl+D) and the four commands beside it search what is selected, or what find searches,
and add or move selections to what they find. Monaco keeps two objects for that, and the editor keeps both, in the
room above:

- **The state of find** (`FindReplaceState`): its text, whether it is revealed, and whether it is a regular
  expression, whole words or the same case. The app changes it, as the find widget does; each change takes away the
  overrides, as in Monaco. A session that started at a caret overrides whole words and case to true and regular
  expressions to false while it lasts, and the app reads both: the options as they are, and as they look.
- **The session** (`MultiCursorSession`): the text it searches, its two options, and the match it found first. It ends
  when the selections change by anything but itself, when the editor loses the focus, when it gains it and the
  setting `selectedTextMatchMode` is not `findOptions`, when that setting changes, and when find changes its case or
  whole words and the session uses those options. Here it ends too when find has the focus and another text, or loses the
  one that the session took from it: Monaco goes on with the text of before. To know whether the selections changed, the editor keeps the ones
  that the session set last and compares them after each call.

The text of a session or of find has at most `find_bytes_max` bytes; a longer one answers `BLK_LIMIT_REACHED`, and
nothing changes. Comparing the texts of the selections in lower case, as `toLowerCase` of JavaScript, copies two of
them at a time into the room. The searches are the literal ones of `text/search.c`, as `findNextMatch`,
`findPreviousMatch` and `findMatches` of Monaco do them: from the end of the last selection to the end of the text,
and then again from the start. A command that would search a regular expression of find (find has the focus, or the
setting is `findOptions`, and find is revealed with a regular expression) waits for the regular expressions of phase
5a, and answers `BLK_UNSUPPORTED` today. One without special letters is the same as its text, so adding and moving to a
match search it, as Monaco does; Monaco also searches `x.y` as a text, and here that is refused.

The editor answers too when a command asks the find widget to show its options (`highlightFindOptions`), so the app
can do it.

## The projection

The editor moves the cursor in the coordinates of the view, as Monaco does: up and down count visible columns of the
view, and home goes to the start of the row. Every move goes through one struct, `bk_moves`, which reads either the
lines of the text or the rows of a view. The view fills an interface with its rows (`rows.h`), so this layer does not
know it (D7). Without a view, each line is a row.

**A cursor belongs to the text.** Monaco keeps two states for each cursor, one of the text and one of the view, and has
to keep them equal. Here there is one. A command that goes by rows changes it to rows, moves it, and changes it back.
The text does not say everything: a place where a line is cut is at the end of a row and at the start of the next one,
and a hint has two sides. What is missing is the `aside` of each place, 4 bytes: how many bytes of hints are between
the place where it is usually seen and where it is, and whether it is at the end of a row. It counts from its line, so
it is still right when the rows above change. Any move that goes by the text makes it zero, as Monaco does.

**The number of a row is a guess** until somebody measures the lines before it. A command measures the lines around
each cursor first, and runs. If it had to look at one more line, the numbers after it moved, so it runs again with
twice as many lines around. Its answer goes to a list apart, and the cursors only take it at the end. When the app has
not said how wide some letter is, the answer is `BK_NEEDS_WIDTHS` and nothing changes.

Which commands go by rows is what Monaco does:

| Go by | Commands |
| --- | --- |
| Rows | Left, right, half a line, up and down, blank lines, the ones inside of a row, column selection, more cursors above and below |
| Either | Up, down, blank lines and more cursors, by rows or by lines (`by`); home and end, which go to the line on the second time |
| Lines | Top, bottom, words, select all, expand line, and everything that edits |

## Places

Inside, a place is a line and a byte of that line, 32 bits each (D16). The API gives places as bytes of the document, and
`blk_text_position_of` converts them to UTF-16 for LSP.

Monaco counts columns in UTF-16 units. A column that is in the middle of a letter does not exist here (D13): the cursor
moves by graphemes, as `prevCharLength` and `nextCharLength` of Monaco do. Visible columns count a tab up to the next
stop, a wide letter of East Asia as two (the table of phase 1), and any other letter as one, as `CursorColumns`.

## Commands that edit

A command over several cursors works as the `CommandExecutor` of Monaco. Each cursor gives its edits, in places of the
text before the command, and a rule for where it ends: after what it wrote, before it, selecting it, or a few columns
from its end. Then:

1. Edits that change nothing are dropped. If two edits of different cursors overlap, the later cursor loses all of its
   edits and the cursor itself, as `_getLoserCursorMap` decides it.
2. The rest go to the document in one batch, sorted by their end, so a group of undo has all of them.
3. Where each edit ended in the new text gives the new place of its cursor. The cursors are then joined as after a move.

| What | How much | Why |
| --- | --- | --- |
| Edits | `edits_max` × 96 bytes | The place of each one before and after, its text, and its cursor, and the places that Monaco compares to find the losers before it brings them into the text |
| Batch for the document | `edits_max` × 40 bytes | What `bk_document_edit` reads |
| Order | `edits_max` × 16 bytes | Two sorts, and the list of the edits that are left while the losers are taken away |
| Each cursor | `cursors_max` × 108 bytes | Its selection before, its first edit, how many, its rule, and the two anchors and the selection of a kept range |
| Text | `text_bytes_max` | What a command writes that nobody gave it |

Typed text is not copied: the edits point to the bytes that the app gave, which live until the call returns.

### Anchors of the cursors

Monaco keeps a tracked range for each selection, which grows when something is typed at its ends. When the text changes
and that cursor did not do it, as with undo or an edit of the app, the selection is read back from it. Here each cursor
has two anchors in the document: the side before at its start, and the side after at its end. They are placed when a
call to the editor ends, and taken away before the editor edits, so that its own edits do not move them for nothing.
The next call to the editor sees that the version of the document changed, and reads the cursors from them.

Monaco only gives back the selections that undo saved when the editor has the focus. Its tests have none, so they read
the anchors. Both ways are here: an editor with the focus uses the ring below.

### Groups of undo

The document says whether its last group of undo is still open (an element of Monaco that was not closed). An edit of
an editor joins it; any move of a cursor, undo and redo close it. Typing, deleting left and deleting right each close it
when the kind of edit changes, as `shouldPushStackElementBetween` says.

Most commands close that group before they know whether they fit. If one is refused, `bk_editor_do` opens it again and
gives back the kind of the last edit, unless a part of the command stays in the text. Who runs several commands as one,
as replacing all or a proposal, does the same with `bk_editor_group_back`.

### Indentation that nobody typed

Enter writes indentation, and Monaco takes it away again when the next edit leaves that line blank, as the
`trimAutoWhitespace` of its model. The executor keeps the lines that the last command left with only that whitespace,
from the last one to the first, and the version of the document after it. If the next command comes right after (the
version did not change), each of its cursors has an edit on its own lines, and no edit touches one of those lines,
then the line loses its spaces in the same batch.

| What | How much | Why |
| --- | --- | --- |
| Lines to look at | `edits_max` × 12 bytes | Each edit that writes indentation leaves at most a few lines; more than `edits_max` are left as they are |
| Lines to trim | `edits_max` × 4 bytes | The ones that are still only whitespace |
| The line before | Part of `text_bytes_max` | A blank line that gets more whitespace is trimmed only if it changed |

### Enter

Enter writes a line break and the indentation of the new line, as `EnterOperation._enter` of Monaco: the one of the line
above, or what the rules of the language say (`onEnterRules`, the pairs of brackets, `indentationRules`).
Each indentation in between is pure whitespace, so it is kept as two numbers: its width with stops every `tab_size`
(what `shiftIndent` reads) and with stops every `indent_size` (what `normalizeIndentation` reads). Nothing is built
until the end, when the text goes to the executor.

The rules match against whole lines, and the lines are not in one piece in the document, so they are copied:

| What | How much | Why |
| --- | --- | --- |
| Lines | 3 × `line_bytes_max` | The line above, the line of the cursor, and the line where the selection ends |
| Room of the patterns | `pattern_ways_max` × 12 + `pattern_marks_words` × 8 bytes | The same room as the lexer has |

A line longer than `line_bytes_max` gets the rules of no language: the new line keeps the indentation of the one
above. That is in `DIVERGENCES.md`.

### Typing in a language

A letter typed on the keyboard goes through the interceptors of Monaco, in its order (`typeWithInterceptors`): Enter,
indentation as one types (`decreaseIndentPattern` and friends), typing over a character that the editor closed, closing
a pair, surrounding a selection, electric brackets, and at last the plain letter. The first one that applies is the
command. The ones that read the indentation rules share the code of Enter (`indent.c`).

**Brackets.** Closing a bracket asks whether a closing bracket that nothing opens comes later
(`hasUnmatchedClosingBracketAfter`), and an electric bracket asks for the bracket it closes (`findMatchingBracketUp`).
Monaco keeps a tree of pairs for that. Here `brackets.h` declares the two questions, and the tree of `language` answers
them (`docs/budgets/brackets.md`). Without it, or where it does not reach, each question reads the text from its start,
with a stack, and gives the same pairs: a closer that no open bracket accepts
is unexpected, and one that closes an outer bracket leaves the inner ones open. Only plain tokens have brackets, and
without a source of tokens every token is plain.

| What | How much | Why |
| --- | --- | --- |
| Open brackets | 150 × 16 bytes | Monaco reads an open bracket deeper than 150 as text |
| Texts of brackets | 2 × 128 × 8 bytes | Those of `brackets` and `colorizedBracketPairs`, and those of `brackets` alone, grouped as `RichEditBrackets` groups them for electric brackets |
| Groups of pairs | 128 × 4 bytes | Where each pair of `brackets` is, and its group, while the language is set |
| A copy of a line | `line_bytes_max` bytes | The scan reads one line at a time |

That reading takes time in proportion to the text, once for each letter that closes or opens a bracket. With many
cursors, a letter that opens one reads the text once for all of them. With the tree it
grows as a logarithm.

**What the editor closed.** Monaco remembers the characters that it wrote to close a pair, and where that pair is, so
that typing the same character again goes over it, and deleting the open one takes both. Each of those is a range that
never grows when typing at its ends: anchors in the document, with the side after at its start and the side before at
its end. They live through edits, unlike the anchors of the cursors. The pair and its closing character end at the same
place, so three anchors are enough: the start of the pair, the start of the character, and the end of both. Monaco
moves the end of a range back to its start when an edit would leave it before; an anchor does not, so the end is read
as the later of the end and the start. That gives the same places, because each edit moves an end with the side before
no further than a start with the side after at the same place.

| What | How much | Why |
| --- | --- | --- |
| Closed characters | `closed_max` × 28 bytes | Three anchors, and the group of the command that wrote it |

They go when a cursor leaves its range, when the range covers more than a line, or when more than `closed_max` are
asked: then the oldest group goes. When there is no room to remember a pair at every cursor, here or in the anchors of the
document, the pair does not close itself: if it did, typing the closing character would write it again.

### Paste and cut

The app has the clipboard. Paste gets the text, whether it was a whole line copied without a selection, the text of
each cursor if the copy had several, and whether it was a column selection. As `PasteOperation` of Monaco, it is one
of four things:

1. A block, when the text was a column selection and there is one cursor: each line goes on a line of its own, from the
   visible column of the cursor, with spaces up to the widest one. The lines past the end of the text go on new lines.
2. One line for each cursor, from the first one in the text to the last, when the texts or the lines are as many as
   the cursors.
3. A whole line before the line of each cursor, while the selections are empty. The cursor stays where it was in the
   text: two anchors in the document keep its selection while the batch edits, and are taken away after it. An empty
   selection follows the text after it, or the text before it at the end of its line; a range never grows at its ends.
   Monaco calls this `trackSelection`.
4. The text, in place of each selection.

The lines of a block need no memory of their own: their spaces and text go to the text of the command, and count
against `text_bytes_max`. The anchors take the room that the anchors of the cursors left before the edit. When the
document has no room for them, the command is refused and nothing changes, so nobody loses the selections. Cut deletes the selections, or the whole line of an empty one, as
`DeleteOperations.cut` does.

### Tab, Outdent and Indent

As `TabOperation` and `ShiftCommand` of Monaco. Tab on a blank line writes the indentation that the rules give it, a
cursor or a part of a line goes to the next stop, and whole lines shift. Each line of a shift has its new
indentation in the text of the command; a line that is off its stops because Enter after the line above writes spaces,
as inside a comment, keeps those spaces. The selection is kept with two anchors, as paste does, but the edits move
none of them.

### Words

As `WordOperations` and `WordPartOperations` of Monaco: moving by words, deleting them, deleting the word under the
cursor, and selecting with a double click and a drag. The finders read the letters of the line from the document, one
at a time, so they need no memory and no line is too long for them. One command reads each line of a cursor a few
times; the classes of the separators below 128 are a mask of 128 bits, made when the command starts.

### Lines

As `linesOperations`, `caretOperations` and `transpose` of Monaco: copying, duplicating, moving, sorting, reversing and
deleting lines, deleting their duplicates, a line before or after, deleting to either edge of the line, joining lines,
moving a letter past the selection, and swapping letters. What they write goes in `text_bytes_max`, as every command.

Moving lines asks the rules of indentation of the language, as `MoveLinesCommand` does on its virtual models: the rules
read line by line through a view, `bk_indent_view` on the stack, that says which line of the text each line is, and
one line that has a text of its own. It needs no more memory.

Sorting keeps an order of the lines, and a merge sort needs as much room again. Deleting duplicates uses the second
half for which lines stay. The app may give a compare, as `Intl.Collator` in Monaco; then each pair of lines is
copied to the room of the rules of the language, so a line longer than `line_bytes_max` stops the sort.

| What | Size | Who has it |
| --- | --- | --- |
| The order of the lines to sort, as much room, and where they start | `sort_lines_max` × 12 bytes | The editor, from the arena |
| The order of the cursors, and as much room | `cursors_max` × 8 bytes | The same |
| The groups of lines that join | `cursors_max` × 16 bytes | The same |

More lines than `sort_lines_max` to sort or to look for duplicates, or a line too long for the compare of the app,
answer `BLK_LIMIT_REACHED` and change nothing.

### Comments

As `LineCommentCommand` and `BlockCommentCommand` of Monaco, with the marks of the language of the editor. A line
comment looks at each line of a selection twice, without keeping anything for it: once to know whether the lines lose
their marks or get them, and again to write them. It reads only the indentation of a line and the mark after it, through
the document, 64 bytes at a time, so its lines have no limit.

A block comment looks for its marks in whole lines, the first and the last of the selection, copied into two of the
three lines of `line_bytes_max` that the editor has. A longer line answers `BLK_LIMIT_REACHED` and changes nothing. The
marks that it writes take a few bytes of `text_bytes_max` for each cursor.

Monaco decides which cursors lose with its ranges before it brings them into the text: a column 0, or the line after the
last one, still touches the edit of another cursor. Each edit keeps those places too, in halves of a byte, only for that.

### Trailing whitespace

As `TrimTrailingWhitespaceCommand` of Monaco: one command, which tracks the first selection, with a delete for each line
that ends in spaces or tabs. It reads each line from its end, 64 bytes at a time, and keeps nothing for it. For a save,
the places of the cursors are sorted in the room of `cursor_order`, and the last one on each line keeps the blanks
before it. Leaving the strings and the regexes asks for the tokens of the lines that end in blanks, and changes nothing
until all of them are ready. The other cursors have no command, so they keep their selections of before, as in Monaco. More lines to trim
than `edits_max` answer `BLK_LIMIT_REACHED` and change nothing.

### Cases

As `AbstractCaseAction` of Monaco: upper, lower, title, snake, camel, pascal and kebab case of each selection, or of the
word at an empty one. The regular expressions of each action are steps that read the letters in order, with at most
three of them at a time; the final sigma looks over letters that are skipped, as ICU does in V8. Each step counts its
bytes first and then writes them, all in `text_bytes_max`: the text of the selection, then each step. When a selection
is done, its last text goes where its copy was, and the rest of the room goes back.

So a selection of n bytes takes up to n + the bytes of every step, at once. Kebab case of ASCII takes 5 n. More than
there is answers `BLK_LIMIT_REACHED` and changes nothing.

### Dropping, the next value, and marks

Four small contributions of Monaco, which keep nothing for each cursor.

- **Dropping a selection** (`DragAndDropCommand`): one command with two edits, the text at its new place and the old one
  that goes. The text is copied into `text_bytes_max`. The app says where the button went down and where it went up, and
  the editor finds the one selection that was there. A click on a selection, which drags nothing, is a command of its
  own that only moves cursors.
- **The next value** (`InPlaceReplaceCommand`): the selection, or the word at it, becomes the next one of its set
  (`true` and `false`, and three more) or a number one more or one less. The line is copied in one of the three of
  `line_bytes_max`, to find the word with the pattern of the language; a longer line has no word. A number is digits in
  a table of 96 bytes on the stack, and not a `double`, so its decimals are exact.
- **The mark of a selection** (`SelectionAnchorController`): one anchor of the document while it is set. It goes after
  what is typed there. The editor gives it back when it is cancelled, used, or when the editor goes.
- **What ends a text or a line**: a line break at the end, as one tracked command; and the line separators U+2028 and
  U+2029, which Monaco removes. They are found a chunk at a time, and each one is an edit of `edits_max`.

### Ranges that change together

`LinkedEditingContribution` of Monaco: the two names of an HTML tag, or whatever ranges the language server says. The
app asks it and gives the ranges, and the core does the rest.

- Each range is two anchors of the document, with the sides that grow when typing at its ends. The one of the cursor
  goes first, and it is the one that the others copy.
- An edit of the editor tells what it changed (`changes` of the document). If all of it is in the first range, then, at
  the end of the command, each of the others gets its text: one command with an edit for each, only of what is not the
  same at the start and at the end, in the same group of undo. Monaco waits for the next turn of its loop; here nothing
  comes between them.
- After any other change, of this editor out of the first range or of somebody else, the ranges are compared: if they do not
  have the same text any more they go, or the next letter would write the whole name where the other one was.
- The first range has to be one word, of the language or of a function that the app gives with the ranges, as the
  server may send a pattern. If it is not, or there is another cursor, or the cursor leaves it, all of them go.
- The first range is copied in one of the three lines of `line_bytes_max`, and each other one in the next, to compare
  them.

| What | Size | Who has it |
| --- | --- | --- |
| The anchors of the ranges, and the ranges that the app gives | `links_max` × 32 bytes | The editor, from the arena |

Ranges over `links_max`, or without room in the document, are refused whole. The usual `links_max` is 1,024. If the others do not fit in `edits_max`,
what was typed stays and the ranges go: the app sees that there are none.

### Composition

An input method writes a letter in steps: `startComposition`, then `compositionType` some times, each one with its text
and the units of UTF-16 before and after the cursor that it takes, then `endComposition`. While it goes on, typing is
plain: no indentation, no pair closes, no selection is surrounded, and overtype takes no place; only a closing character
that the editor wrote is typed over.

Before the first letter the editor copies the line of each cursor, as `CompositionState` of Monaco does at the start.
After each step it adds up, for each cursor, what it took the place of and how much it wrote there. At the end, if the
keyboard ended it, it compares both: what went and what came. A letter that came at every cursor may then close its pair,
go over a closing character, or surround what it took the place of; in overtype, what came takes the place of as many
units after it, up to what another cursor wrote.

Monaco compares the whole lines instead, and guesses. So in overtype it deletes text that nobody wrote over when the
cursor or the text moved meanwhile, when two cursors are in one line, and when a selection was there and nothing was
written. Here the end does nothing if the rest of each line is not as it was, or if a cursor is not where the last step
left it. Where Monaco would find something else than what was written, no pair closes and nothing is surrounded, as in
Monaco.

| What | Size | Who has it |
| --- | --- | --- |
| A line of each cursor | `cursors_max` × 68 bytes | The editor, from the arena |
| The copies of the lines | `compose_bytes_max` bytes | The same |

A selection over two lines, or lines that do not fit in `compose_bytes_max`, leave the end without a comparison, as
Monaco does when a selection covers two lines: the letter is written, and nothing more happens.

## Undo

The document keeps the text. The editor keeps, for each group of undo that it made, the selections before the first
edit and after the last one, in a ring of `undo_selections_max` selections. Undo and redo give back the tag of the group,
and the editor puts its cursors where that group says. A group that is no longer in the ring, or that another editor
made, moves the cursors by their anchors, as Monaco does when its stack has no state.

Who does several commands and takes all of them back if one is refused keeps the cursors of before the first one in the same
ring (`bk_undo_keep`), and no memory is added. Replacing all does it: `docs/budgets/finding.md`. They push out the oldest ones,
as a group would, and are of use until as many as the ring has are written after them.

Typing letters, deleting and pasting are grouped as in Monaco: a group ends when the kind of edit changes, when a
cursor moves, and after a space.

### Cursor undo

As `CursorUndoRedoController` of Monaco: before each call that changes the selections and edits nothing, the selections
before it go on a stack, unless they are already on top, and the stack of redo empties. An edit, by this editor or
another one, empties both. `cursorUndo` puts the selections now on the stack of redo and takes the ones on top; `cursorRedo`
does the opposite. Each stack keeps 50 states at most, as Monaco, in its own ring of `cursor_undo_selections_max`
selections: the oldest states go when one does not fit, and a state larger than the whole ring empties the stack. The
selections before the call are copied to room of `cursors_max` selections, because the call writes over the cursors.

## Limits

| Limit | What happens |
| --- | --- |
| Cursors | The ones over the limit are not added, and the answer says how many |
| Edits or text of one command | Nothing changes. `BLK_LIMIT_REACHED` and how many are missing; the app can make the editor again with more |
| Cursors of undo | The oldest groups lose them, and their undo moves the cursors by anchors |
| Cursors of cursor undo | The oldest states go; a state larger than the ring empties the stack |
| Lines to trim | Over `edits_max`, nothing changes and `BLK_LIMIT_REACHED` |
| Steps of the line colours | `BLK_NEEDS_TOKENS` with the line |
| Lines of the line colours | The lines after `lines_max` are plain, and the answer says so |
| Steps of a pattern of the language | It counts as no match, as in phase 2a |
| A line for the rules of the language | Longer than `line_bytes_max`: the language says nothing about it |
| Closed characters | Over `closed_max`, the oldest group is forgotten |
| Lines of a composition | Over `compose_bytes_max`, the end of the composition changes nothing |
| Texts of brackets of a language | Over 128 texts, or 64 pairs of `brackets` for electric brackets, the rest are not brackets |
| A line for brackets and pairs | Longer than `line_bytes_max`: it has no brackets, and a letter typed on it does not close a pair, change the indentation, nor act as an electric bracket |

## The API of the editor

`blinky.h` shows the editor behind `#define BLK_UNSTABLE`: it may change in any version until it is stable. Each
editor is one block that the allocator of the app gives, once, when it is made: the struct that the app holds, and
everything of the table of "Memory of an editor". Its limits come in `blk_editor_options`, and zero is the usual one.
Its anchors are in its document, two for each cursor, so the document has to have room for them, and an editor is
destroyed before its document.

| Who | Owns | Until |
| --- | --- | --- |
| The app | The document, the languages, the separators of words, and the text of each command | The editor is destroyed, or the call returns for the text of a command |
| The editor | Its block, its anchors in the document | It is destroyed |

What an editor takes is at the start of this page: 19.9 MiB with the usual limits, and 1.4 MiB with small ones. Its
anchors are two of the document for each cursor: a cursor past the room of anchors of the document still works, but
does not follow the edits of others.

Places are bytes of the text, as everywhere in the API, and the editor turns them into lines and bytes of a line. A
setting that is zero is the one of Monaco: the flags say what differs from it. The commands are the ones of `bk_do`,
with the same numbers, and the ways of words, cases and comments in one field.

## How it is checked

- **The tests of Monaco, recorded** (G2.1): `oracle/cursor.mjs` runs them in Chromium without a window and saves each
  step with the text, the selections and the tokens after it. `tests/parity/cursor_replay.c` plays them. Each recorded
  test passes, or is a row of `docs/DIVERGENCES.md` with its reason. What cannot be recorded is written by hand, and the
  ledger says so.
- **Random sessions** (G2.2): 100,000 sessions of commands, without wrapping nor folds, recorded in Monaco and played
  here.
- **`BLK_NEEDS_TOKENS`** (G2.5): every recorded session is also played with each line of tokens given only when a
  command asks for it (`cursor_replay_waiting`), and must write the same text. And `tests/api/waiting_test.c` gives two
  editors the same commands by chance: one has its line colours ready, and the other gets a few lines at a time, and
  continues or cancels at random. Both must have the same text and selections. One
  thing depends on colours that a command does not ask for: an opening bracket does not close itself when the text
  after it has a closing one too many, and Monaco only looks for that once **every** line has its colours
  (`hasUnmatchedClosingBracketAfter`). Before that it closes, here too. The test types those brackets with every line
  coloured.
- **A fuzzer** of commands over one editor, which checks after each one that the cursors are sorted, inside the text,
  on the start of a grapheme, and do not overlap, and that nothing was allocated.
