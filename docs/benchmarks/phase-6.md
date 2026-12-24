# Phase 6: a frame of the window

G6.2 of `PLAN.md` asks for at most 1 ms p99 of processor in the core for each frame of `examples/window/`.
**The slowest kind of frame takes 0.67 ms.**

Measured on December 24, 2026, at the commit `6eef30b`: a Ryzen 5 5600X, Linux 7.3, Zig 0.17.1 with `-Doptimize=fast`,
assertions on. Five runs of each file, one process for each run, pinned to one core. The files
took turns, but three of the runs of the smallest one were made after the others. A run only counts if the rest of the
computer was less than 20% busy before, during and after. Each figure is the median of the five.

`examples/window/src/bench.zig` is the program. It makes the calls that the window makes for a frame, without gpuzi: 68
rows, the lines that stay at the top, colours, folds, guides, pairs of brackets and the box of find. For a letter it also
types it, with what follows the cursor. Each run has 4,000 frames of each kind, and it counts the time of the processor, not
the one of the clock. The file is `src/view/frame.c`, repeated.

Microseconds:

| Lines | Frame | p50 | p95 | p99 | The slowest |
| --- | --- | --- | --- | --- | --- |
| 1,320 | A letter | 107 | 147 | 152 | 924 |
| 1,320 | A turn of the wheel | 83 | 96 | 108 | 247 |
| 1,320 | A jump | 337 | 371 | 384 | 595 |
| 5,280 | A letter | 86 | 114 | 123 | 981 |
| 5,280 | A turn of the wheel | 80 | 98 | 109 | 256 |
| 5,280 | A jump | 333 | 368 | 380 | 484 |
| 50,160 | A letter | 146 | 176 | 595 | 7,486 |
| 50,160 | A turn of the wheel | 79 | 90 | 94 | 272 |
| 50,160 | A jump | 343 | 388 | 666 | 741 |

Opening the file, with its first frame, takes 4.1, 6.1 and 8.1 ms.

## What is not in these figures

- **A screen may be drawn before its colours are right.** With 50,160 lines it happened in 55 of the 4,000 letters and in 137
  of the 4,000 jumps. The window then colours for up to 4 ms more after that frame, and draws it again. That time is not in the
  table, and it is over 1 ms.
- **The 7.5 ms are of `(` and Enter before the colours have got there.** Those keys depend on whether they are inside of a
  string, so the command colours up to 1,000 lines by itself. It happened in the first 55 letters after going to the middle
  of the file, and in no other. In the window it is less often, for it colours after each late frame, and this program does not.
- What gpuzi does to draw, and the graphics card.
