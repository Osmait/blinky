# 0011: brackets have their own B+ tree, and nodes know what they leave open

- Status: accepted on December 23, 2026, in phase 4
- Plan: D4, D15
- Code: `src/language/bracket_tree.h`, `docs/budgets/brackets.md`

## Problem

D4 leaves brackets to choose in phase 4, between the tree of the text (`src/base/tree.h`) and one of their own. Monaco has
a third way: a syntax tree of pairs, with lists that are (2,3)-trees, and a parser that takes again the nodes that an
edit did not touch.

## What was compared

| | Tree of the text | As Monaco | A tree of their own |
| --- | --- | --- | --- |
| A bracket | 20 bytes, and a slot is all that says which one it is | A node for the pair, one for each text between brackets, and the ones of the lists: more than 60 bytes | 4 bytes, and 1 to say whether it is in the rest |
| What is open at a place | It cannot say it: its sums are numbers that are added and subtracted, and what a run of brackets leaves open is neither | The way down | The rests of the nodes before it |
| Typing `{` without its `}` | One item | All that comes after goes inside of the pair, so its lists are joined again, and pairs without closing are never taken again | One item |
| A change of colours in many lines | | It parses again from there | The items of those lines |
| Old versions | It has them, and nobody asks for them | No | No |
| A deep text | | Recursion, with a limit of 150 | A stack of 150 |

## Decision

`src/language/bracket_tree.c` has a B+ tree whose items are brackets, and each node has the rest of its brackets once the
pairs inside of it are taken out. The parser of Monaco is not there: its answers come from playing rests over a stack.

- The document does not know it. It is one of its **followers**, as the marks (ADR 0009).
- `edit` needs two answers while somebody types, and is below `language`. So `edit/brackets.h` declares what it asks, and
  the tree fills it, as `rows.h` does with the view (D15). Without the tree, or where the tree does not reach, the editor
  reads the text as it did before, with the same answer.
- The line colours have one listener, which hears the tokens of each line when they are made. Coloured twice, a file of
  100 MiB would take twice the 10 seconds of section 10.

## What it costs

- One more tree to test, with its own model and its own fuzzer.
- **Its time is a logarithm in a text whose brackets match, and also in one with some that do not, but not in every
  text.** With thousands that nothing matches, of several kinds and mixed, or with more than 150 open at once, it reads
  the items one by one. Monaco has the same limits: it does not take again a pair without its end.
- A node of 512 bytes is copied nowhere, but it is five or six lines of cache when it is played.
