# Sketch: the tree with sums

Plan: step 3 of section 12, D3, D4. What E2 and E1 left: `docs/adr/0004-recover-memory-block-by-block.md` and
`docs/adr/0003-view-as-spans-of-lines.md`.

## What it is

A B+ tree whose items are told apart only by a `slot` of 32 bits, with four sums for each one. It does not know what an
item means. The text will use bytes, lines, code points and UTF-16 units, and the view will use rows.

Versions share nodes. Keeping one costs one reference, and a change copies only the nodes of its path that somebody
else is looking at.

## What changes from E2

In E2 the tree cut an item by calling whoever knew what it was: with macros, or with pointers to functions. Here
**whoever changes the tree says the sums of both ends of the change**. The sums of the two halves are then a subtraction.
The text needs those sums anyway, to say in which line and column each edit was.

So the tree is compiled once, its types are checked, and nothing is called upwards. Two items join when the slot of one
is where the other ends, so the text must not use the last byte of a block.

## Memory

| | |
| --- | --- |
| A node | 496 bytes: 24 items of 20 bytes, and 16 of header |
| Owner | The document. Nodes are named by their index |
| Growing | Only when the app reserves. New chunks of 32 nodes, and a new table of them. The old table stays, because a snapshot may be reading it |
| A change | Up to `8 + 6 × height` nodes. It is checked before starting, so a change never stops half done |
| Stack | Less than 16 KiB, when a range of many leaves is cut |

With pieces of 256 bytes on average, 100 MiB take 400,000 items. In nodes that are two thirds full they are 26,000 nodes,
12 MiB. That is the worst that the recovery of memory allows; a new file has pieces of 64 KiB and needs 2 nodes for
each MiB.

## Time

A change goes down 4 levels with 100 MiB. Each level reads up to 12 cache lines in order: 4 × 12 × 4 ns is about
200 ns when nothing is in the cache. E2 measured 0.71 µs p50 for a whole key in a random place, with its text and its undo.

## How it is checked

- A naive model with the items in an array, and up to four versions alive. The same one feeds the fuzzer.
- `tree_check` of the tests goes over a whole tree and stops the program if a sum, a level or a count is wrong.
- When every version is released, all the nodes are free again.
