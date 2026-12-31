# The brackets of a document

Plan: phase 4, D4, D15, and "Matching bracket" of section 10. ADR 0011 says why it is not the tree of the text.

Typing `(` asks whether a `)` that nothing opens comes later, and typing `}` asks for its `{`. The screen asks for the
level of each bracket, and for the pairs around it. Until phase 4 each question read the text from its start.

## What it is

A B+ tree with one item of 4 bytes for each bracket, in the order of the text: which bracket it is, and how far it is
from the one before. So an edit moves everything after it by changing one item and the sums above it.

Each node also has its **rest**: what is left of its brackets when the pairs that close inside of it are taken out. The
rest of `{ ( ) ] [ }` is `]`, because the last `}` closes the first `{` and whatever was open in between. To know what is
open at a place, the rests of the nodes before it are played one after the other, and there are a few for each level of
the tree.

## When a rest can be played instead of its node

The parser of Monaco has a stack. A closing bracket goes to the nearest open one that it can close, and the ones above
that one stay without closing. If there is none, it is unexpected. A bracket opened with 150 open ones around it is text.

- A pair leaves the rest only if the closing one meets no other closing one on its way back. In `( ] )` the `]` may close
  something that was open before the node, and then the `(` is gone when `)` comes. So all three stay in the rest.
- Each node knows how many brackets it opens at once. If with the ones that are already open they may be more than 150,
  its rest is not played, and the walk goes into the node.
- A rest has room for 77 runs of the same bracket. A node with more has none, and the walk goes into it.

So a question takes a time that grows as a logarithm while the brackets that nothing matches are few near each other.

A closing bracket that finds nothing has looked at all the open ones. So a walk remembers, for the last four kinds that
found nothing, how many of the first open ones are not theirs, and the next one of that kind looks only at the others.

## When it cannot

In a text of `[0, 1)` and `(a]` by the thousand, or with more than 150 brackets open at once, no branch near the root has
a rest. There a branch keeps **what it did** the last time that it was read (`src/language/bracket_state.c`): how many of
the open brackets it closed, which ones it left open, and which closing ones had nothing to close. After other brackets
it does the same if:

- the last ones, as many as it closed, are the same;
- none of the others is one that it looked for and did not find;
- nothing gets deeper than 150. If something was too deep, the depth has to be the same too.

If not, it is read again, and the branches below it that would do the same are not. An edit moves the open brackets that
are after it in the branches above it, and only a bracket that comes or goes makes them forget. So the first question
reads all the brackets once, and the next ones a few nodes, unless the edit changes what is open in the rest of the text.

## Memory

| What | How much | Why |
| --- | --- | --- |
| A node | 512 bytes | In a leaf 100 items of 4 bytes, and 100 bytes that say which ones are in its rest. Above, 24 nodes with their sizes, and the rest |
| All of them | `brackets_max` × 11.2 bytes at the worst | Each node but the last ones is at least half full |
| What a branch did | 1,256 bytes, `brackets_max` × 2.3 bytes at the worst | Up to 150 brackets that it closed, and 150 that it left. Only the branches without a rest touch theirs |
| A line | `line_bytes_max` (64 KiB) | A line is copied to look for its brackets. A longer one has none, as in the editor |
| What the languages say | 56 bytes for each text of brackets, and 40 for each language | Which ones open, which ones close them, and with which letters they start |
| The stack of a walk | 150 × 16 bytes, three times | The brackets that are open |
| The last question | 912 bytes | The brackets that were open there. A key and its frame ask several times near the same place, and only the first one walks from the start. An edit before it forgets it |
| Lines that wait to be read again | 16,384 × 8 bytes, or `brackets_max` × 8 if it is less | One stretch for each edit of a command. With more, the closest ones become one with the lines between them |
| The selections of a command | `cursors_max` × 16 bytes, one for each editor | They are worked out before the first one changes |

Real code has from 2 to 6 brackets in each 100 bytes. After the first reading the leaves are full, and then they are
between half full and full:

| Text | Brackets at 4 in 100 | Just opened | Worst after edits | Reserved (1 in 10) |
| --- | --- | --- | --- | --- |
| 1 MiB | 42,000 | 0.2 MiB | 0.5 MiB | 1.3 MiB |
| 10 MiB | 420,000 | 2.1 MiB | 4.5 MiB | 13 MiB |
| 100 MiB | 4,200,000 | 21 MiB | 45 MiB | 135 MiB |

The system only gives the pages that are touched, and a node that nobody used was never touched.

A gap of more than 4,095 bytes has an item without a bracket in it. A text without brackets has 1 for each 4 KiB.

**Owner**: the app, one for each document, as the line colours. It lives longer than the editors and views that use it,
and shorter than its document, its colours and its languages.

## When it does not fit

The text never notices. The last leaves go, and with them all that is known of the lines after them:
`bk_bracket_pairs.lines_known` says how many lines are there. The first lines keep their colours, their pairs and their
guides, and the answer says that the rest are missing. Typing is not guessed: a command that needs a line that is not
there reads the text, as before phase 4, and writes the same.

## Keeping it up to date

- **An edit** reads again the lines that it touched. What comes after is only moved. When there are more edits than room
  for their lines, some lines between them are read too: the ones whose colours nobody knows keep their brackets.
- **Remove Brackets** knows what each pair leaves. If the colours of its lines are as they were
  (`docs/budgets/edit.md`), they are not read again: the tree moved with the text, and lost only that pair.
- **An edit that brings more than 1,024 lines**, as another text for the whole file or a long paste, leaves the lines
  from there on unread. They are read in steps, as when the file was opened, so no question waits for all of them.
  The first line of each edit does not count, so an Enter with many cursors never does it. And up to 4,096 lines are read
  by the next question, in some 3 ms, if the lines below that nobody changed are more: to read those again takes longer.
- **The colours** decide which brackets count: the ones in strings, comments and regular expressions do not. The line
  colours of the document tell their listener each line that they colour, with its tokens, and that line does not wait any
  more. So who runs the colours first colours no line twice. A question that comes before them colours the lines that wait
  only to read their brackets, and the colours do it again: some 5 ms for 1,000 lines. If a `/*` changes the lines after it, each one is told when its colours change, as `handleDidChangeTokens` of
  Monaco. Until then they have the brackets that they had.
- **The call of the app** (`blk_document_brackets_run`) reads no more lines than it is told, whatever waits. The lines of
  a command in thousands of places go first, from the last one. If more wait than it was told, and more than 256 of them
  for their colours, the colours go forward by so many lines instead, and tell the brackets. So an app that only calls
  this one ends too, and thousands of lines are not coloured twice. Between an edit and the next tokens of the app,
  `lines_unread` says how far the only reading of that text went.
- **What is painted** does not wait for thousands of lines. If more than 256 wait for their colours, a frame lets the
  colours go forward, which tell the brackets, up to `colour_lines` of its view. Until all are read it shows the brackets
  that moved with the text, and says that it is late. The guides, the sticky lines and the ruler do the same with
  256 lines. Of the lines without colours, or whose state nobody knows yet, a frame reads 4,096, in some 3 ms: as long as
  it takes to colour its lines. With fewer in each one the right brackets would come much later.
  Commands, and the questions of `blk_document_brackets`, read all of them.
- **A line without colours yet** is one plain token, as the default tokens of Monaco.
- **Tokens of the app** (`blk_document_brackets_tokens_set`): it says which lines have other ones, and the lines of an
  edit are read again without being told. Between an edit and its next tokens, the lines of the edit are plain: they are
  read once for each version of the text and not in each question, and once more when the tokens come. A line that has no
  tokens yet is plain too. Typing does not trust the tree about a place after such a line: it asks the app for its
  tokens, as without the tree. More than 1,024 lines at once are read in steps, as after a long paste.
- The rests are made again only when a question comes, and only the ones of the nodes that changed. Typing a letter that
  is not a bracket changes no rest.

The first reading goes in steps of lines (`bk_bracket_pairs_run`), before the colours: a plain line costs much less than
one with colours. When the colours come, a line that has the same brackets with them is only compared, up to its end: a text without
brackets has items without one, and going on to the next bracket would read all of them for each line.

The app runs the colours first, and then `bk_bracket_pairs_run`. If it only runs the second one after an edit, the lines
below it have the brackets of their old colours until the colours come.

## Guides

The guide of a pair goes at the least indentation of the lines inside of it, which may be the whole file. So each node
also has the least indentation of the lines that start in it. An edit forgets the one of its leaf, and the next question
reads again the lines of that leaf.

## Time

`n` brackets in the document, `k` in what is asked, and `d` open ones around:

| What | Steps |
| --- | --- |
| An edit in a line | log n, and its line |
| What is open at a place; the bracket that `}` closes; whether one after a place closes nothing | log n |
| The brackets of a screen with their level | k + log n, and log n more for each one that closes out of it |
| The pairs around a screen | (k + d) · log n |

## In a frame

`src/view/bracket_looks.c`. One bracket gives another colour to all the ones below, so the brackets of the screen are
not decorations: the tree is asked for a stretch of the text, and the rows take theirs from it.

| What | How much |
| --- | --- |
| The brackets of a stretch | 256 of them, once for a view |
| Of each row that a frame keeps | 16 bytes: a number made of its brackets and their looks, and the version |

The first question of a frame is for one row, and each one after it for twice as much text, up to 16 KiB more. So a key
asks for its line, and a new screen needs few questions. If some bracket changed since the last frame, every row asks, so
the first question is already for 4 KiB. When the rows of a frame are made again, the last answer is still there.

The tree has a **version**, which goes up when some bracket or its pair may be another one, and not when they only
move. A row whose line did not change has the same brackets while the version is the same, and nobody asks. If it
changed, the number of the row says whether they are still the same.

A question may read some lines again, and that uses the memory of the colours. So the frame asks for the colours of its
line again after it. If the brackets that a frame painted changed before it ended, the frame says that it is late.

The pairs of the cursors, `matchBrackets`, are up to 100, as two layers of ranges: the ones beside a cursor, which also
go in the ruler, and the others.

Without the tree, and without colours, an editor keeps the last answers about brackets that nothing opens for up to four
kinds: `src/edit/brackets_kept.h`, 184 bytes. Reading the text for each pair that closes costs the square of the text
when one closes in each line. An edit that takes out no bracket and writes only whole pairs moves the answers, and any
other one forgets them. The editor hears the changes from its first question on, in a list that is not the one of
`BLK_FOLLOWERS_MAX`.

## How it is checked

- `edit/brackets.c`, which reads the text from its start, against random edits with and without colours. What it keeps,
  against a model that reads all the text after each edit.
- A model that keeps the parser of Monaco as it is, with lists and recursion replaced by a stack, for everything else.
  It also feeds a fuzzer.
- `bracket_tree_test.c` goes over the whole tree after each step: sizes, how full each node is, each rest against one made
  again, and what each branch did against its brackets one by one. `bracket_walk_test.c` and `bracket_state_test.c` count
  the items and nodes that a question looks at.
- `frame_model.c` compares the look of each letter of a frame with its bracket in the text, and a frame that keeps rows
  with one made from nothing.
- `parity/recorded/brackets.jsonl`, with what Monaco answers in its own tests and in sessions made by chance.
