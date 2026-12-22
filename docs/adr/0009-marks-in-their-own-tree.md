# 0009: marks have their own tree

Accepted on 2026-12-21, in phase 3. It ends what D4 left open about decorations.

## Problem

D4 wants one tree for everything, and leaves decorations to choose in phase 3. They need what the tree of the text does
not have:

- A search by range needs the **largest end** below a node. The tree of the text has sums, and a largest number is not
  one: it cannot be found by subtraction, which is how that tree cuts an item (ADR 0008).
- Ranges **overlap**, and their owner asks for one by its number. In the tree of the text an item has no number and no
  way up to the root.
- An edit moves all that comes after it. With sums that is free, if each item keeps the distance to the one before. But
  the end of a range does not go along with that.
- Nobody needs old versions of them. The tree of the text copies nodes to keep its snapshots.

## Decision

`src/text/marks.c` has a binary tree of nodes with indexes, with the last end of what is below and a distance that waits
in the node. It is a treap whose priorities come from the index of each node.

- It is in `text`, because folds (`language`), hints and decorations (`view`) use it, and it only knows about changes of
  the text.
- The document does not own them. It has a list of **followers**, objects that hear each change before and after it.
  These are the first pointers to functions in `text`, besides the allocator: the layers above know the text, and it
  cannot know them. The projection needs to hear the same changes.

## What it costs

- One more tree to test. It has its own model and its own fuzzer.
- A node for each mark is 40 bytes, and a search jumps in memory more than in a B+ tree. If G3.1 shows that it matters,
  the functions of `marks.h` say nothing about the tree, so it can change.
- The length of the tree is a chance, not a promise. The chance does not depend on what the app does, except if it
  chooses the order in which it frees marks to make the tree long, and it would only make itself slow.
