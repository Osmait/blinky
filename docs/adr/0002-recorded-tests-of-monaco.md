# 0002: The tests of Monaco, recorded

- Status: accepted on December 19, 2026
- Plan: E3, sections 6 and 7
- Code: `e3/` in the branch `phase-0`. VS Code at `efda38e70c05a91a89e6d8261990aa2463b935bd`

## Context

The core must do what Monaco does. Writing its tests again by hand takes months and copies mistakes, so E3 asked
whether they can be turned into data: which calls were made, and what Monaco answered.

## What was done

A recorder wraps the classes that the tests use. It saves each call from outside, with its arguments, its answer, its
events and the state afterwards. Then the data is read again from JSON and played in a new Monaco. A test counts as
recorded only if every answer, event and state is equal. The list of suites was written before measuring.

| Suite | Recorded | Tests |
| --- | --- | --- |
| `pieceTreeTextBuffer` | 84 | 88 |
| `linesTextBuffer` | 29 | 29 |
| `linesTextBufferBuilder` | 12 | 12 |
| `editableTextModel` | 60 | 62 |
| `editableTextModelAuto` | 4 | 4 |
| `model` | 32 | 32 |
| `modelEditOperation` | 8 | 8 |
| `textChange` | 10 | 10 |
| `textModel` | 40 | 40 |
| `textModelSearch` | 39 | 42 |
| `cursor` | 265 | 270 |
| `cursorMoveCommand` | 51 | 55 |
| `cursorAtomicMoveOperations` | 2 | 2 |
| **Total** | **636 (97.2%)** | **654** |

The criterion was 80%. Text runs in Node and the cursor in Chromium without a window.

**The data is as good as the tests.** Monaco was broken on purpose in eight places. Every recorded test that noticed
one of them was also noticed by its data, with none missed.

**1,000 random sessions** of text, cursor and view, with their tokens, gave the same when they were played again:
82,867 steps. Two recordings made in different processes are equal byte by byte.

## Decision

1. Phases 1 to 3 use recorded tests. The 18 that are left are written by hand: those that edit from inside a listener,
   those that replace a method of the view, and those that call parts of the search from inside.
2. The names that Monaco gives to decorations are a counter of its process. They are saved as names and not as data.
3. The recorder is written again for `main` in phase 1, with the same checks: played again, and against a broken Monaco.
4. The data of `pieceTreeTextBuffer` takes 64 MiB, because each step has the whole text. It is compressed or made
   again in CI, and never committed as it is.

## What it does not say

- Only the suites of text and cursor were measured. Each phase measures its own before relying on it.
- The random sessions use one invented language, short lines and one font. They avoid nothing on purpose yet, so the
  list of known differences of section 6 is still to be applied.
