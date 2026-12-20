# Phase 1: how fast the text is

Measured on December 20, 2026, with the protocol of section 10 of `PLAN.md`: a Ryzen 5 5600X, Linux 7.3, gcc with
`-O2 -g`, assertions on. Five rounds, one process for each run, pinned to one core. A run only counts if the computer was
less than 20% busy before and after. Each figure is the median of the five rounds. `bench/text.c` is the program.

## Against the goals

p50 / p99, with the kind of text where it goes worst.

| What | Goal | The worst of the six kinds | Passes |
| --- | --- | --- | --- |
| A key while typing, 100 MiB, new | ≤ 1 / 5 µs | 0.63 / 0.88 µs | Yes |
| A key, each one in another place, 100 MiB, new | ≤ 1 / 5 µs | 0.94 / 1.40 µs | Yes |
| A key while typing, 100 MiB, edited | ≤ 1 / 5 µs | 0.65 / 0.90 µs | Yes |
| A key, each one in another place, 100 MiB, edited | ≤ 1 / 5 µs | 0.96 / 1.42 µs | Yes |
| A key while memory is recovered, 100 MiB | ≤ 4 / 10 µs | 1.97 / 6.02 µs | Yes |
| A key while memory is recovered, 10 MiB | ≤ 4 / 10 µs | 1.71 / 7.25 µs | Yes |
| A key while memory is recovered, 1 MiB | ≤ 4 / 10 µs | 1.52 / 4.13 µs | Yes |
| Open 100 MiB | ≤ 200 ms | 129.2 ms | Yes |
| Search in 100 MiB without a match | ≤ 50 ms | 30.7 ms | Yes |
| The same, ignoring the case, in `huge_line` edited. Added later, with three runs of three kinds and not the whole protocol | ≤ 50 ms | 30.5 ms | Yes |
| Memory in use after opening, 100 MiB | ≤ 1.05 × the text | 1.040 × | Yes |
| Memory reserved, 100 MiB | ≤ 1.5 × the text + 1 MiB | 1.492 × | Yes |
| Allocations after creation | 0 | 0 | Yes |

**The goal of a key is for 100 MiB. At 10 MiB a key in another place each time is slower**, about 1.6 µs at p50. In a small
document there is less room, so almost every key also does a part of the recovery. While typing in one place it is
0.6 µs in all sizes.

**The maxima of that day are noise.** Almost all are near 160 µs, also for lookups that write nothing and that took 5 to
15 µs at most the night before, with the same code. One is not noise: with a snapshot before each key and each key in
another place, at 100 MiB, some keys take more than 0.5 ms. There the nodes of the tree run out, and the key has to join
pieces before it can go on. An app does that only if it edits 100,000 scattered places and takes a snapshot for each one.

**Memory in use depends on the system.** Linux can give pages of 2 MiB, and here it always does. With pages of 4 KiB the
same document uses 1.026 times the text.

## Against libeditor

The same text, read from the same file. libeditor runs as in its own benchmarks, without assertions.

| p50 / p99, the geometric mean of the six kinds | libeditor | Here | Times, p50 |
| --- | --- | --- | --- |
| Open | 73.8 ms / 78.8 ms | 54.7 ms / 55.5 ms | 0.7 |
| A key while typing | 0.03 µs / 0.17 µs | 0.62 µs / 0.85 µs | 18.8 |
| The same with a snapshot before each one | 0.24 µs / 0.43 µs | 1.06 µs / 1.37 µs | 4.4 |
| An edit of a long session | 0.04 µs / 0.60 µs | 0.62 µs / 1.40 µs | 15.5 |
| Where a line starts | 0.16 µs / 0.32 µs | 0.31 µs / 0.56 µs | 1.9 |
| Between bytes and UTF-16 | 0.11 µs / 0.30 µs | 0.48 µs / 0.89 µs | 4.3 |

More than 1.25 times has to be explained:

- **A key.** libeditor has a short way for typing in one place: it makes the last piece longer without going down the
  tree. Its buffer does not write undo, and here each key writes undo, moves the anchors, says what changed, and does a part
  of the recovery. The tree is two thirds of the time. ADR 0004 already decided to start without the short way: the
  limit is met, and it can be added behind the same interface.
- **An edit of a session** is mostly typing, so the reason is the same.
- **Lookups.** A node here has four sums and libeditor has fewer, and the place of a byte is checked because it may come from
  outside.

## All the figures

Times are p50/p95/p99/max in µs, except where it says ms.

### 100 MiB

| | code | cjk | emoji | crlf | huge_line | short_lines |
| --- | --- | --- | --- | --- | --- | --- |
| UTF-16 to byte, new | 0.47/0.67/0.87/159.09 | 0.47/0.66/0.87/142.95 | 0.48/0.67/0.87/73.65 | 0.47/0.67/0.87/62.19 | 0.51/0.80/0.98/71.89 | 0.48/0.68/0.88/163.70 |
| byte to line and column, new | 0.49/0.65/0.78/157.84 | 0.48/0.62/0.76/157.78 | 0.50/0.65/0.78/74.88 | 0.49/0.64/0.77/146.90 | 0.17/0.27/0.32/70.70 | 0.52/0.68/0.79/160.65 |
| key, each in another place, new | 0.92/1.19/1.38/180.35 | 0.92/1.18/1.35/158.03 | 0.93/1.19/1.35/159.57 | 0.92/1.18/1.35/105.44 | 0.93/1.20/1.39/97.24 | 0.94/1.22/1.40/173.07 |
| key, typing, new | 0.62/0.77/0.86/158.72 | 0.62/0.77/0.84/158.45 | 0.62/0.77/0.85/88.24 | 0.63/0.78/0.85/99.61 | 0.62/0.77/0.88/96.52 | 0.63/0.78/0.87/157.57 |
| open, new | 34.5 ms | 68.4 ms | 67.5 ms | 129.2 ms | 34.2 ms | 34.4 ms |
| search without a match, new | 23.0 ms | 5.8 ms | 5.7 ms | 22.2 ms | 28.7 ms | 15.1 ms |
| start of a line, new | 0.49/0.76/0.95/158.46 | 0.47/0.74/0.92/142.94 | 0.48/0.75/0.93/75.67 | 0.49/0.76/0.94/161.08 | 0.03/0.04/0.04/56.33 | 0.51/0.77/0.96/157.23 |
| memory in use / text, new | 1.04 | 1.04 | 1.04 | 1.02 | 1.04 | 1.04 |
| memory reserved / text, new | 1.492 | 1.492 | 1.492 | 1.492 | 1.492 | 1.492 |
| UTF-16 to byte, edited | 0.52/0.72/0.90/158.76 | 0.52/0.71/0.90/104.82 | 0.54/0.73/0.90/86.77 | 0.52/0.71/0.89/74.53 | 0.54/0.80/0.99/96.10 | 0.53/0.73/0.90/115.64 |
| byte to line and column, edited | 0.57/0.73/0.87/160.45 | 0.57/0.73/0.86/94.93 | 0.59/0.76/0.89/158.76 | 0.58/0.73/0.86/75.54 | 0.43/0.54/0.64/76.11 | 0.61/0.79/0.90/117.44 |
| edit of the session, edited | 0.62/1.11/1.38/158.79 | 0.61/1.12/1.41/149.40 | 0.62/1.13/1.45/158.80 | 0.62/1.13/1.44/74.33 | 0.61/1.12/1.40/89.17 | 0.61/1.13/1.41/182.26 |
| key after a snapshot, another place, edited | 1.88/7.27/12.29/681.83 | 2.39/8.76/12.68/834.75 | 2.67/9.58/12.77/248.75 | 1.79/7.52/12.61/627.89 | 2.00/7.44/12.51/703.35 | 1.90/7.40/12.31/701.35 |
| key after a snapshot, typing, edited | 1.05/1.23/1.43/160.96 | 1.05/1.22/1.32/153.02 | 1.05/1.22/1.31/199.76 | 1.05/1.22/1.35/102.19 | 1.06/1.24/1.39/76.15 | 1.06/1.23/1.36/187.50 |
| key while memory is recovered, edited | 1.90/4.68/5.53/167.59 | 1.97/4.76/5.36/113.47 | 1.89/4.60/5.50/136.69 | 1.76/4.79/5.46/115.98 | 1.95/4.85/6.02/76.13 | 1.88/4.75/5.65/72.84 |
| key, each in another place, edited | 0.93/1.20/1.38/160.57 | 0.96/1.23/1.39/157.53 | 0.95/1.22/1.39/158.02 | 0.94/1.23/1.42/144.05 | 0.92/1.19/1.37/88.49 | 0.95/1.23/1.40/191.92 |
| key, typing, edited | 0.64/0.80/0.90/160.72 | 0.64/0.80/0.86/165.08 | 0.64/0.80/0.86/156.91 | 0.65/0.80/0.87/75.91 | 0.64/0.80/0.88/95.10 | 0.65/0.81/0.88/157.01 |
| redo, edited | 0.94/1.54/1.71/157.47 | 0.94/1.58/1.77/69.96 | 0.93/1.56/1.73/68.82 | 0.96/1.59/1.76/80.10 | 0.94/1.56/1.73/73.16 | 0.94/1.57/1.73/114.45 |
| search without a match, edited | 25.1 ms | 7.5 ms | 7.5 ms | 24.4 ms | 30.7 ms | 16.9 ms |
| start of a line, edited | 0.53/0.80/0.99/157.51 | 0.51/0.77/0.95/75.71 | 0.53/0.79/0.98/157.25 | 0.53/0.79/0.98/95.08 | 0.25/0.34/0.37/72.25 | 0.55/0.82/1.01/141.92 |
| undo, edited | 0.92/1.33/2.83/146.56 | 0.91/1.34/2.78/79.27 | 0.91/1.33/2.80/71.88 | 0.92/1.40/2.86/76.04 | 0.91/1.34/2.81/67.14 | 0.91/1.32/2.81/131.71 |
| nodes in use, edited | 733 | 732 | 736 | 828 | 733 | 733 |
| recoveries, edited | 10 | 10 | 11 | 9 | 10 | 10 |

### 10 MiB

| | code | cjk | emoji | crlf | huge_line | short_lines |
| --- | --- | --- | --- | --- | --- | --- |
| UTF-16 to byte, new | 0.34/0.44/0.47/155.15 | 0.34/0.42/0.46/93.72 | 0.36/0.44/0.48/93.46 | 0.34/0.44/0.48/94.26 | 0.34/0.44/0.47/127.26 | 0.36/0.48/0.58/96.19 |
| byte to line and column, new | 0.43/0.53/0.56/155.50 | 0.41/0.50/0.53/86.72 | 0.44/0.53/0.56/95.48 | 0.43/0.53/0.56/98.62 | 0.14/0.15/0.17/64.42 | 0.45/0.55/0.59/94.27 |
| key, each in another place, new | 1.56/3.93/4.49/169.15 | 1.56/3.92/4.34/116.50 | 1.57/3.98/4.44/110.81 | 1.55/3.90/4.37/94.48 | 1.55/3.92/4.47/140.78 | 1.57/3.98/4.70/142.59 |
| key, typing, new | 0.62/0.76/0.83/157.87 | 0.62/0.77/0.84/94.67 | 0.62/0.77/0.85/93.82 | 0.62/0.76/0.83/96.92 | 0.62/0.77/0.84/116.48 | 0.61/0.76/0.84/109.89 |
| open, new | 1.6 ms | 5.3 ms | 5.4 ms | 12.1 ms | 1.6 ms | 1.7 ms |
| search without a match, new | 2.2 ms | 0.4 ms | 0.4 ms | 2.2 ms | 2.9 ms | 1.4 ms |
| start of a line, new | 0.33/0.43/0.46/158.55 | 0.31/0.40/0.43/94.79 | 0.33/0.42/0.46/142.81 | 0.34/0.45/0.51/95.97 | 0.03/0.04/0.04/3.89 | 0.35/0.46/0.52/95.31 |
| memory in use / text, new | 1.2 | 1.2 | 1.201 | 1.2 | 1.2 | 1.201 |
| memory reserved / text, new | 1.62 | 1.62 | 1.62 | 1.62 | 1.62 | 1.62 |
| UTF-16 to byte, edited | 0.43/0.56/0.67/143.36 | 0.43/0.55/0.66/94.01 | 0.45/0.58/0.71/95.21 | 0.43/0.55/0.65/76.30 | 0.45/0.63/0.77/96.69 | 0.44/0.57/0.68/96.13 |
| byte to line and column, edited | 0.57/0.68/0.72/158.69 | 0.56/0.66/0.70/95.36 | 0.59/0.70/0.77/96.36 | 0.57/0.68/0.72/75.53 | 0.43/0.48/0.52/93.15 | 0.60/0.72/0.77/97.00 |
| edit of the session, edited | 0.61/0.99/1.20/157.71 | 0.61/0.99/1.23/95.38 | 0.61/1.03/1.28/108.12 | 0.62/1.00/1.27/79.14 | 0.61/0.97/1.18/107.52 | 0.61/1.01/1.22/96.49 |
| key after a snapshot, another place, edited | 2.15/5.10/8.48/167.65 | 2.10/5.23/8.69/199.91 | 2.18/5.51/8.94/175.48 | 2.15/5.29/8.75/126.47 | 2.13/5.08/8.42/171.55 | 2.15/5.13/8.48/168.21 |
| key after a snapshot, typing, edited | 0.94/2.85/5.14/166.61 | 0.95/3.85/7.48/108.76 | 0.95/2.40/5.19/162.83 | 0.94/1.95/4.73/84.14 | 0.94/2.79/5.14/162.02 | 0.94/2.84/5.18/160.61 |
| key while memory is recovered, edited | 1.65/4.21/6.62/162.63 | 1.71/4.25/7.13/117.50 | 1.67/4.27/7.25/174.07 | 1.66/4.47/7.25/97.76 | 1.64/4.21/6.60/158.28 | 1.66/4.24/6.71/162.37 |
| key, each in another place, edited | 1.58/4.00/4.42/163.75 | 1.60/4.07/6.39/99.43 | 1.61/4.15/5.95/128.05 | 1.59/3.99/4.57/98.95 | 1.57/3.99/4.41/173.12 | 1.58/4.02/4.44/173.94 |
| key, typing, edited | 0.65/0.80/0.85/158.96 | 0.64/0.80/0.85/95.12 | 0.65/0.80/0.86/101.10 | 0.64/0.80/0.85/80.81 | 0.64/0.79/0.85/170.17 | 0.65/0.80/0.85/106.23 |
| redo, edited | 0.89/1.38/1.51/153.04 | 0.90/1.39/1.54/95.63 | 0.89/1.42/1.54/101.76 | 0.88/1.38/1.51/74.85 | 0.89/1.38/1.51/85.92 | 0.93/1.45/1.69/95.37 |
| search without a match, edited | 4.3 ms | 2.0 ms | 2.0 ms | 4.4 ms | 5.0 ms | 3.3 ms |
| start of a line, edited | 0.44/0.62/0.75/154.28 | 0.42/0.60/0.75/99.11 | 0.44/0.62/0.76/96.97 | 0.43/0.61/0.75/86.76 | 0.26/0.34/0.37/103.02 | 0.47/0.66/0.82/137.11 |
| undo, edited | 0.90/1.32/2.77/143.55 | 0.90/1.31/2.75/87.13 | 0.89/1.32/2.72/95.93 | 0.91/1.46/2.81/70.70 | 0.91/1.33/2.77/95.76 | 0.90/1.33/2.76/95.45 |
| keys refused by a snapshot, edited | - | 2 | - | - | - | - |
| nodes in use, edited | 664 | 674 | 662 | 757 | 664 | 664 |
| recoveries, edited | 84 | 75 | 77 | 94 | 84 | 84 |

### 1 MiB

| | code | cjk | emoji | crlf | huge_line | short_lines |
| --- | --- | --- | --- | --- | --- | --- |
| UTF-16 to byte, new | 0.32/0.42/0.45/141.96 | 0.32/0.40/0.43/156.47 | 0.34/0.42/0.45/158.33 | 0.32/0.42/0.45/95.80 | 0.32/0.42/0.45/94.51 | 0.34/0.43/0.46/155.51 |
| byte to line and column, new | 0.41/0.51/0.54/156.73 | 0.40/0.48/0.51/158.58 | 0.42/0.51/0.54/157.62 | 0.41/0.51/0.53/92.94 | 0.13/0.15/0.15/63.81 | 0.43/0.54/0.57/156.58 |
| key, each in another place, new | 0.74/3.38/3.84/163.83 | 0.74/3.41/3.89/93.72 | 0.75/3.43/3.90/238.15 | 0.74/3.39/3.87/160.71 | 0.74/3.40/3.87/98.89 | 0.75/3.41/3.87/161.40 |
| key, typing, new | 0.60/0.75/1.14/157.99 | 0.59/0.74/1.03/157.73 | 0.59/0.74/1.12/158.88 | 0.59/0.74/1.10/139.32 | 0.60/0.74/0.95/95.44 | 0.59/0.74/1.05/155.55 |
| open, new | 0.2 ms | 0.5 ms | 0.5 ms | 1.2 ms | 0.2 ms | 0.2 ms |
| search without a match, new | 0.2 ms | 0.0 ms | 0.0 ms | 0.2 ms | 0.3 ms | 0.1 ms |
| start of a line, new | 0.32/0.42/0.44/158.28 | 0.30/0.38/0.41/150.40 | 0.31/0.40/0.43/157.97 | 0.32/0.42/0.44/143.29 | 0.03/0.04/0.04/8.50 | 0.33/0.43/0.46/157.11 |
| memory in use / text, new | 2 | 2 | 2 | 2 | 2 | 2 |
| memory reserved / text, new | 3.998 | 3.998 | 3.998 | 3.998 | 3.998 | 3.998 |
| UTF-16 to byte, edited | 0.37/0.48/0.51/145.14 | 0.37/0.47/0.51/92.86 | 0.39/0.50/0.54/161.03 | 0.37/0.48/0.52/157.97 | 0.37/0.48/0.51/98.29 | 0.39/0.50/0.54/143.44 |
| byte to line and column, edited | 0.51/0.62/0.68/173.68 | 0.50/0.61/0.65/96.74 | 0.53/0.64/0.69/157.57 | 0.51/0.63/0.67/157.10 | 0.46/0.59/0.63/95.21 | 0.54/0.66/0.71/158.66 |
| edit of the session, edited | 0.60/1.00/2.61/157.91 | 0.60/1.01/2.89/95.52 | 0.60/1.05/2.97/158.28 | 0.60/1.03/2.96/156.92 | 0.60/1.00/2.65/94.66 | 0.60/1.02/2.66/156.50 |
| key after a snapshot, another place, edited | 1.10/4.31/6.46/235.47 | 1.09/4.32/6.85/109.49 | 1.11/4.36/7.35/172.61 | 1.11/4.36/7.46/112.94 | 1.10/4.32/6.26/168.06 | 1.11/4.33/6.33/162.37 |
| key after a snapshot, typing, edited | 0.83/1.01/1.95/203.25 | 0.83/0.98/2.05/95.49 | 0.84/0.99/2.06/362.03 | 0.83/0.98/2.11/95.95 | 0.83/0.98/1.95/158.02 | 0.83/0.98/1.95/158.11 |
| key while memory is recovered, edited | 1.46/3.48/3.97/161.86 | 1.52/3.65/4.13/98.59 | 1.49/3.58/4.07/161.46 | 1.43/3.48/4.02/85.98 | 1.46/3.49/3.98/160.99 | 1.48/3.51/4.03/154.91 |
| key, each in another place, edited | 0.75/3.46/3.92/202.24 | 0.75/3.46/3.92/160.33 | 0.76/3.49/3.94/162.35 | 0.75/3.45/3.91/137.71 | 0.75/3.48/3.94/161.12 | 0.76/3.49/3.95/162.04 |
| key, typing, edited | 0.60/0.75/1.53/189.19 | 0.59/0.74/1.55/94.90 | 0.60/0.75/1.54/157.74 | 0.60/0.75/1.61/94.29 | 0.60/0.74/1.52/96.31 | 0.60/0.75/1.54/159.54 |
| redo, edited | 0.89/1.28/1.48/66.25 | 0.88/1.29/1.54/3.89 | 0.84/1.28/1.79/6.16 | 0.90/1.28/1.63/42.58 | 0.89/1.28/1.49/3.85 | 0.89/1.29/1.49/3.98 |
| search without a match, edited | 0.9 ms | 0.6 ms | 0.6 ms | 1.1 ms | 1.0 ms | 0.8 ms |
| start of a line, edited | 0.36/0.47/0.51/143.06 | 0.35/0.45/0.48/95.28 | 0.37/0.47/0.51/157.62 | 0.36/0.47/0.51/160.75 | 0.33/0.45/0.49/94.49 | 0.39/0.50/0.54/157.26 |
| undo, edited | 0.88/1.17/2.55/3.91 | 0.87/1.17/2.51/4.28 | 0.88/1.15/2.46/109.71 | 0.89/1.16/2.53/3.61 | 0.88/1.18/2.55/4.08 | 0.89/1.19/2.54/5.35 |
| nodes in use, edited | 226 | 235 | 234 | 309 | 226 | 226 |
| recoveries, edited | 159 | 159 | 155 | 154 | 159 | 159 |

## What was found while measuring

| What | Before | After |
| --- | --- | --- |
| A key after a snapshot, 100 MiB: joining pieces used the blocks kept in reserve | 45 ms at most | Under 1 ms |
| A key while memory is recovered, 10 MiB: up to four expensive moves in one key | 10.8 µs p99 | Under 8 µs |
| Memory in use: the nodes were far from the text, in a page of their own | 1.061 × | 1.041 × |
