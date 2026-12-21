# Snippets

Phase 2b. A snippet is a text with places to fill (`for ${1:i} in $2 {$0}`), as `contrib/snippet` of Monaco: the
language of TextMate, with choices, variables and transforms. LSP sends its completions in it.

Four parts, each one checked against Monaco: the tree of a template (`snippet_parse.c`), what a transform writes
(`snippet_change.c`), what the variables are worth (`snippet_variables.c`), and, still to come, the session, which
follows the places while they are filled.

## Memory

The editor will own all of it, reserved when it is made (D6). One room serves a session: every template that is inserted
adds to it, and it is empty again when the session ends.

| What | How much | Why |
| --- | --- | --- |
| Markers | `snippet_markers_max` × 56 bytes | The nodes of the trees: text, placeholder, choice, variable, transform and format. **Each cursor has its own tree**, as in Monaco, because the indentation and the variables of each one are different |
| Cells | 2 × `snippet_markers_max` × 8 bytes | The lists of children. A marker is in one list, or in two while the placeholders without a text take the one of another |
| Text | `snippet_bytes_max` | The templates, what the variables were, and what the transforms wrote. It only grows |
| Defaults | 1,024 × 16 bytes | The first placeholder with a text for each number |
| Workshop of patterns | 128 KB | A transform has a regular expression. It is compiled when it is used and never kept, so a session holds none |

A template that does not fit answers `BLK_LIMIT_REACHED`, and nothing changes. So does one that grows without end, as
`${1:$2$2}${2:$3$3}…`, which doubles at each step and freezes Monaco, and one that takes more than a number of steps.
Placeholders inside placeholders have no limit but the room.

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
in Monaco. What JavaScript has and the engine does not (the flag `v`, some properties of Unicode) answers
`BLK_UNSUPPORTED`, and nothing changes: writing something else than Monaco would be worse. The copy of a transform
keeps only the flags `g` and `i`, as `Transform.clone`.
