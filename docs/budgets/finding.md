# The box of find and replace

What `FindModelBoundToEditorModel` of Monaco does: the matches that are shown, going from one to another, replacing one or
all, and selecting them. `find.md` is about how a pattern is found, and `search.md` about literals. The code is
`src/features/finding.h`.

## The pieces

| Piece | What it does |
| --- | --- |
| The query | A literal or a pattern, over a part of the text, or from a place and around (`src/features/query.h`) |
| The matches | Two sets of marks (`marks.md`). One is seen, and a search fills the other one (`src/features/matches.h`) |
| The replacement | What goes in the place of a match, already read (`src/features/replace.h`) |
| The parts | Marks where it searches, if it is not all the text |
| The seed | What the box takes from the selections when it opens: the text, and the parts (`src/features/finding_seed.h`) |
| The job | What is being done, a part in each call: a search, the next match, replacing all or selecting all |

**Nothing goes over the text in one call.** The app calls `bk_finding_step` once in each frame. While a search goes
on, the old matches are still seen, and the two sets change places when it ends. So nobody sees half of the matches.

**The matches follow the edits**, and they stay in order. So the next one, the one before and the one where the cursor is
are found by halves, and not one by one as in Monaco.

**What is replaced is one of the matches that are shown.** The next match is not taken from the list to replace it, nor to go
to it when there are more than the ones in the list: a hunt looks for it from the cursor. It goes over the same parts as the
search, with the same ends of words, so nothing out of them is ever selected or written.

**An edit does not search again by itself**, because the core has no clock: the app asks for it some time later. An edit in
the middle of a search starts it again. While all is being replaced the document is locked, and nobody else edits it.

**Replacing all searches in a snapshot.** Its edits go to the document in rounds, all of them in one group of undo. The
places of a round move by what the rounds before wrote. If there is more than one, it goes over all the matches twice: the
first time it only counts what the rounds would write, and asks the document for all of that room. So what does not fit is
refused before the text changes, and `missing_bytes` is for all of it. The searches are fast next to the edits: 400,000
matches took 686 ms, and 694 before it counted them.

**One that stops in the middle is as if nobody had asked for it.** An editor that becomes read-only between two rounds stops it,
or other separators of words. The rounds are undone, and the cursors are where they were before the first one, also without
the focus. Undo alone would give back one of them: as in Monaco, replacing all takes the others away first, and a person who
undoes it later gets the first one. So they are kept in the ring of undo before the first round, 16 bytes each. If they do not
fit in `undo_selections_max`, only the first one comes back. What a cursor remembers of its column, a snippet, linked ranges and
the states of `cursorUndo` end, as with any edit that is undone.

**A view paints the matches without a copy of them.** They are a layer (`src/view/layers.h`): marks of somebody else that
have one look. A frame and the ruler read the layers after the decorations of the app, so the matches cost nothing out of
the screen. The app says how the matches, the one of now, its line and the parts look, when it makes the box.

**The match of now is shown by the view of the editor**, in the center if it was not seen. The box says which one it is, and
the API gives it to the view, because `features` knows nothing of views.

## Memory

| What | Size | With the usual limits |
| --- | --- | --- |
| The matches | 80 bytes for each one | 1.6 MB for 19,999 |
| Each edit of a round | 40 bytes | 640 KB for 16,384 |
| What a round writes | As the app says | |
| Each match that is selected | 16 bytes | 160 KB for 10,000 |
| What is written in the box | 2 bytes for each one, and 14 for the replacement | 256 KB for 16 KiB |
| The pattern and its room | As in `patterns.md` | |

Whoever makes it gives the arena, and nothing is allocated afterwards. It is one more reason for an app to have one box
for all its editors: `bk_finding_close` and `bk_finding_open` take it to another one.

## Goals

**The work of a call is steps of the same length**, some 10 to 50 ns, whatever is searched: one of a pattern, or 256 bytes
of a literal. Looking at the ends of a word, keeping a match and going to another line take some of them. A call goes on
until it has done all of its work, so more work is always fewer calls.

A call of 10,000 steps has the limit of `find.md`: 500 µs. The exceptions are selecting all, where the end is one command of
the editor with all the cursors, and a round of replacing all, which is one edit of the document with as many changes as
`edits_max`, so the app chooses how long it is.

## How it is checked

- What Monaco does in random sessions, step by step: `oracle/finding.mjs` and `finding_replay` [G5.4]. What it writes in the
  place of a match: `oracle/replace.mjs` and `replace_replay`.
- What the box takes from the selections, and what the view paints: `finding_seed_test`, `layers_test` and
  `api_finding_test`, with the tests of the controller of Monaco that are about the text.
- The matches against a list: `matches_test` and `matches_fuzz`.
- What Monaco does not have, such as rounds, limits and edits in the middle of a job: `finding_test`.
