# Anchors: places that follow the text

An app keeps some places while the text changes: the start of a selection, a bookmark, where a search began. An anchor
is one byte of the text that moves with every edit, undo and redo.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Each anchor | 12 bytes | Its byte, its age, its side, and whether it is in use |
| All of them | `anchors_max` × 12 bytes | The app chooses the limit. The document reserves them |

They belong to the document. The app has an index and an age, so using one that was removed stops the program and never
reads another one.

## Time

An edit looks at every anchor once, so it costs about 1 ns for each one in use. They are not sorted on purpose: the ones
of an app are tens or hundreds. The thousands of places that come with diagnostics, search results and colours are
decorations, which have their own tree in phase 3. If anchors are still slow then, they can move to it.

## How one moves

The same as the markers of Monaco (`nodeAcceptEdit` in `intervalTree.ts`), so that a selection ends in the same place:

| Where it was | Where it goes |
| --- | --- |
| Before the change, or after it | It stays with its letter |
| Where something is inserted | Its side says it: before the new text, or after it |
| At the start of what is replaced | It stays |
| Inside of it, or at its end with the side before | As many UTF-16 units from the start as it had, if the new text is that long. If not, at its end |
| At the end of what is replaced, with the side after | At the end of the new text |

An edit can also ask to move them all to the end of the new text. Monaco may leave a marker between the two halves of a
letter. Here it goes to the start of that letter, because a place is never inside one (`docs/DIVERGENCES.md`).

## How it is checked

A simple version with UTF-16 arrays, written from the code of Monaco and not from ours, against random edits, undo and
redo.
