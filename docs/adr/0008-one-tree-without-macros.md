# 0008: The tree is compiled once, without macros

- Status: accepted on December 20, 2026
- Plan: D4
- Code: `src/base/tree.h`, `src/text/`
- Changes: the second point of the decision of 0004

## Context

0004 chose macros to share the tree, because with them the compiler checks the types. The tree had to know how to cut an
item in two and how much each half adds up to, and that depends on what the items are.

## What changed

Whoever changes the tree already knows the sums at both ends of the change: to find the place of an edit, the text has
just looked inside its pieces. If the tree receives those two sums, cutting an item is a subtraction. It does not have
to know what an item is, so neither macros nor pointers to functions are left.

Two items become one when the second starts where the first ends. With addresses that is a comparison too. The last byte
of each block is never used, so the end of one block is never the start of the next one.

## Decision

1. There is **one tree**, compiled once, in `src/base/tree.c`. `blk_tree_change` carries the sums at both ends.
2. The sums are four numbers of 32 bits. A user that needs fewer leaves the others at zero.
3. The rest of 0004 stays: block by block, and no short way for typing.

## What it costs

- The caller pays for looking for both ends before the change, and it did so already.
- A tree with other sums, such as the heights of the rows, uses the same four or needs another tree. Phase 2 decides it
  with the rows of E1, and D4 already leaves decorations and brackets for later.
- Its speed is measured with the protocol of section 10 before phase 1 closes, against the numbers of 0004.

## How it was checked

- The tree equals a slow list in a test and in a fuzzer, and its tests notice ten faults of ten put on purpose.
- The text equals whole copies of each version in 15,000 random runs and in a fuzzer. Of 30 faults put on purpose, the
  tests notice 29. The other one asks for fewer nodes when there is a snapshot, and what is left is still enough.
- With more random runs two mistakes appeared that 40 runs had not found: a text with `\r\n` was measured with the size
  that it had outside, and undo could be refused because old undo held the memory. Now undo forgets the oldest, as a
  key does, and says so.
