# Anchors: places that follow the text

An app keeps some places while the text changes: the start of a selection, a bookmark, where a search began. An anchor
is one byte of the text that moves with every edit, undo and redo.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Each anchor | 12 bytes | Its byte, its age, its two sides, and whether it is in use |
| Each 64 together, a block | 20 bytes | Where the first and the last one are, and how much all of them moved |
| Each 64 blocks, a group | 16 bytes | The same, for its blocks |
| All of them | `anchors_max` × 12.3 bytes | The app chooses the limit. The document reserves them |

They belong to the document. The app has an index and an age, so using one that was removed stops the program and never
reads another one.

## Time

An edit looks at each group of 64 blocks, at the blocks of the groups that it is in the middle of, and at the anchors of
those blocks that it is in the middle of. The others move whole, or stay. The editor adds the ones of its cursors in the
order of the text, and takes them out from the last one to the first, as the last place that was left is the first one that
is given again. So a block has a short piece of the text, whatever the order of the cursors, and a command with 10,000 of
them, which makes 10,000 edits among 20,000 anchors, looks at 5 groups and some 64 blocks for each edit instead of at every
anchor. The pairs that a command closes do the same. Undoing many edits of one line leaves all
the anchors of a block in one place: when what is there goes away, the block moves whole too. If the anchors of a block
are far from each other, an edit costs what it did without blocks: about 1 ns for each one. They are not sorted on
purpose. The thousands of places that come with diagnostics, search results and colours are marks, which have their own
tree (`marks.md`).

## How one moves

The same as the markers of Monaco (`nodeAcceptEdit` in `intervalTree.ts`), so that a selection ends in the same place:

| Where it was | Where it goes |
| --- | --- |
| Before the change, or after it | It stays with its letter |
| Where something is inserted | Its side says it: before the new text, or after it |
| At the start of what is replaced | It stays |
| Inside of it, or at its end with the side before | As many UTF-16 units from the start as it had, if the new text is that long. If not, at its end |
| At the end of what is replaced, with the side after | At the end of the new text |

The side of an anchor may be another one for what other people write (`bk_anchor_add_apart`). A selection, a place of a
snippet that grows and a linked name have what their person writes at their ends, as in Monaco, and not what somebody else
does. Each change has its own side, so what comes of both at once is right too. If all that was between two anchors goes
away and others write there, the first one is after the last one: who has them makes them one place.

An edit can also ask to move them all to the end of the new text. Monaco may leave a marker between the two halves of a
letter. Here it goes to the start of that letter, because a place is never inside one (`docs/DIVERGENCES.md`).

## How it is checked

A simple version with UTF-16 arrays, written from the code of Monaco and not from ours, against random edits, undo and
redo. In half of the sessions some edits are of others.
