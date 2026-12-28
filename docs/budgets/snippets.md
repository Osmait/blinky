# Snippets

Phase 2b. A snippet is a text with places to fill (`for ${1:i} in $2 {$0}`), as `contrib/snippet` of Monaco: the
language of TextMate, with choices, variables and transforms. LSP sends its completions in it.

Four parts, each one checked against Monaco: the tree of a template (`snippet_parse.c`), what a transform writes
(`snippet_change.c`), what the variables are worth (`snippet_variables.c`), and the session, which follows the places
while they are filled (`snippet_insert.c`, `snippet_session.c` and `snippets.c`).

## Memory

The editor owns all of it, reserved when it is made (D6). One room serves a session: every template that is inserted
adds to it, and it is empty again when the session ends.

| What | How much | Why |
| --- | --- | --- |
| Markers | `snippet_markers_max` × 56 bytes | The nodes of the trees: text, placeholder, choice, variable, transform and format. **Each cursor has its own tree**, as in Monaco, because the indentation and the variables of each one are different |
| Cells | 2 × `snippet_markers_max` × 8 bytes | The lists of children. A marker is in one list, or in two while the placeholders without a text take the one of another |
| Text | `snippet_bytes_max` | The templates, what the variables were, and what the transforms wrote. It only grows |
| Defaults | 1,024 × 16 bytes | The first placeholder with a text for each number |
| Stops | `snippet_markers_max` × 32 bytes | A placeholder that the session follows: two anchors, its marker, and its snippet. At most every marker is one |
| Snippets | 2 × `cursors_max` × 40 bytes | One for each cursor: its tree, where its text starts, its stops and the active ones. Twice, because a snippet that goes inside another has one for each cursor until they are joined |
| Selections | `cursors_max` × 16 bytes | The ones that the session saw last: it looks at them again only when they change |
| Ranges | `cursors_max` × 8 bytes | The places of one number, to compare them with the selections |
| Edits of the app | `snippet_edits_max` (1,024) × 40 bytes | The edits of one snippet, with their places as lines and columns |
| Workshop of patterns | 128 KB | A transform has a regular expression. It is compiled when it is used and never kept, so a session holds none |

A template that does not fit answers `BLK_LIMIT_REACHED`, and nothing changes. So does one that grows without end, as
`${1:$2$2}${2:$3$3}…`, which doubles at each step and freezes Monaco, and one that takes more than a number of steps.
Placeholders inside placeholders have no limit but the room.

By default `snippet_markers_max` is 65,536 and `snippet_bytes_max` is 1 MiB, about 7.5 MiB with the rest: 10,000
cursors, the limit of Monaco, with a snippet of six markers. The system only gives what is touched. The core with no
markers has no snippets and takes nothing for them; an app that uses none asks for a few.

The stops also take two anchors each from `anchors_max` of the document. An insertion that would not have them answers
`BLK_LIMIT_REACHED` before it changes anything.

## The tree

The parser of Monaco calls itself for a placeholder inside another. Here the ones that are open are a list through
their parents, so nothing recurses. When something does not close, Monaco goes back and reads it as text; the room goes
back to where it was too.

A `Text` is a range of the text of the room. Most are a range of the template itself: two that touch are joined
without copying, which is the usual case.

**A placeholder without a text takes the one of the first that has it** (`${1:foo} $1`), and that text may have
placeholders that also take theirs. Monaco goes over the children as they were before anything was replaced. That is
seen when two placeholders are inside each other, so the list of a default is copied the first time that one of its
children changes, and never again.

**Many edits are one tree.** Each edit adds its template to the same tree, and a placeholder may take a text from any
other one. What the edits before it left is not read again: a front (`bk_snippet_front`) keeps where they end, the
placeholders that wait for a text, and the last text. So 1,024 edits take about 4 times what 256 take. Two cases read all
of it again, and grow with the square of the edits up to the limit of steps: an edit that fills a placeholder of the
edits before it, and a placeholder that is inside of its own text, which Monaco fills once more with each edit.

**Numbers.** A snippet inside another puts its placeholders between two of the outer one, as 1 + 3/10. Here they are
tenths, in whole numbers, and Monaco makes them 1, 2, 3… again after each time. Both give the same order: compared
for each outer number up to 200 with each inner one up to 400.

## Variables

They take no memory of their own: a value is copied to the text of the room, and the app keeps what it gives.

The core has no clock, no files and no clipboard, so the app gives those with the snippet: the path, the workspace, the
clipboard, the time with its zone, and two random numbers. What it does not give is unknown, and the variable is worth
what the snippet has inside of it, as in Monaco. The names of days and months are in English.

`$LINE_COMMENT`, and `$TM_CURRENT_WORD` in a text with a language, read the tokens of a line. If they are not ready the
command answers `BLK_NEEDS_TOKENS` and changes nothing.

What the user typed over with a suggestion, which `$TM_SELECTED_TEXT` takes in Monaco when nothing is selected, comes
with the suggestions, in 5b.

## Regular expressions

The ones of a transform run in our engine (ADR 0006). What is wrong for JavaScript makes the transform plain text, as
in Monaco. What JavaScript has and the engine does not (the flag `v`, two groups with the same name) answers
`BLK_UNSUPPORTED`, and nothing changes: writing something else than Monaco would be worse. One that is too large
answers `BLK_LIMIT_REACHED`. The largest part of its room are 8,192 ranges of letters, 64 KiB: a set with `\p{L}`
takes about 690. The copy of a transform
keeps only the flags `g` and `i`, as `Transform.clone`.

## The session

`SnippetSession` and `SnippetController2` of Monaco, in three files:

- **`snippet_insert.c`** makes the edits: for each cursor, or for each edit that the app gives, it reads the template,
  gives it the indentation of its line, and puts the variables. Nothing changes in the text yet, so here is where
  everything that may fail does.
- **`snippet_session.c`** follows the places. The active ones grow when something is typed at their ends, the others do
  not. Going to the next number runs the transforms of the one that is left. A snippet inside another takes the place
  of the active placeholders.
- **`snippets.c`** says when it starts and when it ends: at the last place, when a selection leaves the active places,
  when undo goes back to before it, or when the app asks. It looks after each command that changes the selections.

**What Monaco follows with a decoration are two anchors.** One that never grows and is empty goes after what is typed
there, and its end stays behind: the range is then empty at its start, as Monaco leaves it. When it becomes active both
anchors go to that place.

**The order of the stops** is by snippet, then by number with the final one last, and then as they are in the tree. The
active ones are a range of that list, so typing does not look for them. A snippet that goes inside another sorts the
list again.

**A place that another snippet took is hidden, and not removed**: it keeps its anchors, after the others in the list. Undo
of that snippet puts it back in its tree. The session knows the steps of the last 32 that went inside. With more, the
places that the first of them hid are removed, and its undo ends the session.

**When something does not fit while moving,** the transforms of that place are left out and the session goes on.
The command was done, so it answers `BLK_OK`, and `transforms_left_out` says how many. An insertion is all or nothing.

Differences with Monaco, which are errors there:

- A value with other line breaks than the text (a clipboard with `\r\n` in a text with `\n`) moves the places after
  it one letter for each break, and so does a line break inside of a place of an edit in a text with `\r\n`. Here they
  are right.
- Two edits that share a number, the first one without a text (`$1` and `${1:foo}`): Monaco gives a text to the first
  one after it has made its edit, and then writes the end of both in the second. Here each one writes its own.
- Reading an edit, Monaco copies again the text of the places in the edits before it, and gives other values to the
  variables there, when that text was already written. Here what an edit wrote does not change.
- When a snippet goes inside of another and that runs a transform, Monaco keeps the transform in the group of undo
  before the snippet itself, and undo leaves another text. Here undo gives back the text there was.
- After undo of the whole snippet, Monaco goes on until the selection changes again, and the next place may write a
  transform in a text that has no snippet. Here it ends with the undo.
- After undo of a snippet that went inside of another, Monaco keeps its places, so the next one goes nowhere or writes a
  transform. Here they go, and the ones that they took the place of are there again.
- Two selections that touch and are not in the order of the text swap the places of what they wrote. Here each cursor
  goes to its own.
- Two cursors whose snippets have different places, because a variable had a text for one of them only: Monaco throws
  after it has edited, and the session goes. Here each one keeps its places.
