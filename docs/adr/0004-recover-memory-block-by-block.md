# 0004: The text recovers its memory block by block

- Status: accepted on December 19, 2026
- Plan: E2, D2, D3, D4, D5, sections 4 and 7
- Code: `e2/` in the branch `phase-0`

## Context

The persistent piece tree was decided (D3). How it recovers the memory of deleted text was not: libeditor moves all the
live text at once and needs up to 2.25× the text. E2 tried that, and a second design that moves one block at a time.
It also compared the two ways to share the B+ tree: macros, and pointers to functions.

## What was done

Three versions of the same text in C, with the assertions on: all at once with macros, block by block with macros, and
all at once with pointers. Each one ran with 100 MiB of six texts: code, Chinese, emoji, `\r\n`, one huge line, and
short lines. A time only counts if the computer was less than 20% busy before and after.

## Results

Block by block, the worst of the six texts:

| | Limit, p50 / p99 | p50 | p99 |
| --- | --- | --- | --- |
| A key while typing | 1 / 5 µs | 0.37 µs | 0.73 µs |
| A key, each one in another place | 1 / 5 µs | 0.71 µs | 1.37 µs |
| The same with a snapshot before each one | 2 / 10 µs | 1.52 µs | 7.59 µs |
| A key while memory is recovered | 4 / 10 µs | 1.03 µs | 2.95 µs |
| Where a line starts | 2 µs p99 | 0.74 µs | 1.27 µs |
| From UTF-16 to bytes | 2 µs p99 | 0.78 µs | 1.32 µs |
| From bytes to UTF-16 | 2 µs p99 | 0.64 µs | **4.45 µs**, see below |
| Opening | 200 ms | 63 ms | |

**One figure went over its limit.** From bytes to UTF-16, in the text of code, took 4.45 µs p99. The same text ran five
more times with the same rule, and took 0.85 to 0.97 µs. It is taken as noise of the computer, and all six runs are
written here so that anybody can disagree.

| Memory, in the six texts | Limit | Block by block | All at once |
| --- | --- | --- | --- |
| Reserved in a session of 200,000 edits | 1.5× the text + 1 MiB | 1.48× | **2.98×** |
| An empty document | 64 KiB | 63.1 KiB | **83.3 KiB** |
| 1,000 documents of 4 KiB | 100 MiB | 89.1 MiB | **129.5 MiB** |
| Allocations after opening | 0 | 0 | 0 |

Block by block also passes the rest: two complete recoveries, one with a live snapshot that stays intact; deleting
everything and undoing it with the room full; replacing everything, refused with the bytes that are missing and then
accepted; 10 million keys with the room full and none refused; and a snapshot that is never released, which ends in
`SNAPSHOT_HOLDS_MEMORY` with the text intact.

**It is correct** as far as it was tested. It equals a naive model in 422 seeds of random edits, 61 of them with ASan
and UBSan. Two threads read 858 snapshots during 6,000 edits under TSan. The UTF-8 check equals a slow one in 3 million
texts.

**Macros or pointers.** There is no clear difference: in the worst text, a key costs 0.71 µs with macros and 0.78 µs
with pointers, and some lookups are faster with pointers.

### Against libeditor

The same texts and the same edits, on the same computer. These are not limits. More than 1.25× has to be explained.

| p50 / p99 | libeditor | Here | Why |
| --- | --- | --- | --- |
| A key while typing | 0.05 / 0.29 µs | 0.37 / 0.73 µs | libeditor has a short way for typing: it makes the last piece longer without going down the tree. Its buffer does not write undo, and ours does |
| With a snapshot before each key | 0.39 / 0.62 µs | 0.51 / 1.00 µs | The same |
| Where a line starts | 0.25 / 0.81 µs | 0.74 / 1.27 µs | Ours is measured after 100,000 scattered edits |
| From bytes to UTF-16 | 0.18 / 0.52 µs | 0.29 / 0.62 µs | Ours counts up to 256 bytes each time |
| Opening | 168 ms | 63 ms | |

Assertions are not the reason: without them a key costs between 3% and 6% less.

## Decision

1. The text recovers its memory **block by block**. Recovering all at once is out.
2. The shared tree is made with **macros**. Pointers were not slower enough to matter, but with macros the compiler
   checks the types. D4 stays as it was.
3. 1.5× the text is enough, so O10 does not have to be decided.
4. Phase 1 starts without the short way for typing. The limit is met, and it can be added later behind the same
   interface.

## What phase 1 has to take from here

- **A cut letter.** An edit between two steps of a recovery could leave its position inside a letter, and the next step
  cut a piece there. The checker did not look for it. Now it does, but only one random seed of each 80 finds it, so the
  fuzzer has to aim at edits next to the position of a recovery.
- **The model accepts too many refusals.** With eight faults put on purpose, it noticed seven. The eighth reserves too
  little room for the recovery: the model took every refusal as good. The benchmark failed in the six
  texts. The model of phase 1 has to know when a refusal is not allowed.

## What it does not say

- The computer is one desktop, and nothing was measured in WASM or with 32 bits.
- The longest pause of a key was 5 to 8 ms in the test of 10 million keys, and 1.3 to 2.1 ms with snapshots. There is no
  limit for the maximum, and nobody looked for how much of it belongs to the computer.
- An empty document is 0.9 KiB under its limit. Anything that is added to the text has to fit there.
