# Beside Neovim

Measured on December 24, 2026, at the commit `7811eab` (the commands at `4153f1b`): a Ryzen 5 5600X, Linux 7.3, gcc,
assertions on, and Neovim 0.13.0 with `--clean`. Other programs were open, with a load of 2 to 7 on 12 threads, so
differences of a fifth say nothing. The program that gave the keys to both and took the times was never in this repository.

## Commands

The Vim module and Neovim without a screen get the same keys over the same text: 100,000 lines and 3 MB. Milliseconds,
the median of three runs that took turns. **The text at the end is the same, byte by byte, in the 37 cases.**

| Keys | Blinky | Neovim |
| --- | --- | --- |
| `ggdG` | 1.6 | 11.8 |
| `ggdGu` | 1.7 | 14.8 |
| `ggyGGp` | 4.9 | 7.9 |
| `:sort` | 25 | 23 |
| `:sort!` | 24 | 17 |
| `:%s/one/two/` | 105 | 91 |
| `:%s/o/xy/g`, three in each line | 290 | 183 |
| `:%s/\v(one) (of)/\2 \1/` | 147 | 122 |
| `:%s/one/two/` and `u` | 193 | 118 |
| `:g/one/d` | 62 | 83 |
| `:v/7,/d` | 53 | 180 |
| `:%normal! Ax` | 398 | 1,318 |
| `:%join` | 218 | 250 |
| `:%>` | 134 | 108 |
| `gggUG` | 174 | 230 |
| `<C-v>Gld` | 125 | 86 |
| `<C-v>G$Ax` | 97 | 126 |
| A macro, 10,000 times | 55 | 117 |
| `dd`, 5,000 times | 13 | 150 |
| `p`, 5,000 times | 16 | 93 |
| `J`, 1,000 times | 139 | 1,165 |
| `j.`, 5,000 times | 24 | 201 |
| 20,000 letters | 18 | 408 |
| `j`, 20,000 times | 17 | 68 |
| `w`, 20,000 times | 26 | 28 |
| `/` to the last line | 0.3 | 11.3 |
| `n`, 1,000 times | 29 | 277 |
| `*`, 500 times | 10 | 224 |
| 5,000 steps of undo | 34 | 1,318 |

The room of one command was 512 MiB. The usual one is 256 MiB since that evening, and it refuses none of these.

Keys that go to an end of the text because nothing stops them before. Measured on December 25, 2026, over 100,000 lines
of 53 letters without an empty line or the end of a sentence. Milliseconds, the best of nine or more, and of six for the
code of before.

| Keys | Blinky | Before | Neovim |
| --- | --- | --- | --- |
| `}` | 7 | 57 | 3 |
| `{` | 11 | 59 | 4 |
| `]]` | 7 | 54 | 4 |
| `[[` | 11 | 60 | 6 |
| `vip` | 8 | 84 | 4 |
| `)` | 39 | 352 | 88 |
| `(` | 48 | 682 | 80 |

## The whole program

`examples/terminal.c` and Neovim in a terminal of 120 by 40 that answers what they ask. From the key until the last byte
that it draws, p50 and p99 of 40 or 60 keys, the median of three runs. The example has its own keys and not the ones of
Vim, and no language server.

| | Blinky | Neovim |
| --- | --- | --- |
| Open 3 MB | 6 ms | 21 ms |
| Open 53 MB, 1.7 million lines | 41 ms | 86 ms |
| Memory with 3 MB | 6 MB | 16 MB |
| Memory with 53 MB | 68 MB | 72 MB |
| Memory with 53 MB, after 80 letters | from 85 to 89 MB | 75 MB |
| A letter, 3 MB of text | 0.33 and 0.72 ms | 0.22 and 0.45 ms |
| A letter, a header of C with colours | 0.47 and 0.75 ms | 0.29 and 0.54 ms |
| A line down | 0.16 and 0.49 ms | 0.22 and 0.43 ms |
| A page down, text | 0.40 and 0.60 ms | 0.30 and 0.63 ms |
| A page down, a header of C with colours | 0.68 and 0.91 ms | 1.8 and 2.7 ms |

- Opening and its memory were measured again that evening, two runs each, after the example loads only the grammars of its
  file. With the ones of every language it took 46 and 89 ms, and 33 and 89 MB. A file of Markdown still loads all of them.
- The memory is of the night of the same day, two runs each, after the example asks Linux for small pages. With the ones of
  2 MB, that the system gives by itself, it was 28 and 82 MB. The times of the other rows did not change.
- For a letter the example makes three frames: the text, the colours that were late, and the folds.

A terminal that does not answer `CSI 5 n` makes Neovim wait 100 ms, and a program that measures has to answer it.

## Memory of a large command

The core with the Vim module and nothing else, and the whole of Neovim without a screen: MB in use after
`:%s/one/two/`, which changes every line and can be undone. Measured the same day, after the commands need fewer nodes
than they asked for. Before that, the last two were refused.

| Text | Blinky | Neovim |
| --- | --- | --- |
| 2 KB | 1 | 13 |
| 100,000 lines, 3 MB | 20 | 35 |
| 400,000 lines, 12 MB | 75 | 97 |
| 1,700,000 lines, 53 MB | 312 | 371 |

These are with small pages ([Memory and limits](../guide/memory.md)), one run of each. With the ones of 2 MB, Blinky took 21,
39, 92 and 330 MB. Neovim takes the same with both.
