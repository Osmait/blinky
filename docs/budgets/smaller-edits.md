# The edits of a formatter, made smaller

A formatter often answers with the whole text again, or with whole lines. If that goes into the document as it is, every
mark and every cursor inside goes to the end, and undo keeps all of it. Monaco compares what goes out with what comes in,
letter by letter, and puts in only what changes (`computeMoreMinimalEdits`). `src/features/smaller_edits.h` does it, over
`src/features/letter_diff.h`, which is `stringDiff` of Monaco. A suggestion in the line needs the second one too.

## Shape

- The edits are put in order, and the ones that touch are one.
- Each one becomes two lists of letters, without the ends that are the same. The shortest way from one to the other comes
  from the algorithm of Myers, from both ends until they meet, as in Monaco and with its same choices.
- Every round is remembered to walk back. When there are more rounds than room, only the middle is known: the text is cut
  there, and each half starts again. The parts that are left are in a list of 64, because each one has at most half the
  changes of the one that it comes from.
- An edit larger than the limit, or that takes more steps than the ones of the app, stays as it is, and the answer says so.

## Memory

With `L` letters for each text, `R` rounds and `E` edits:

| What | How much | With 100,000, 1,447 and 16,384 |
| --- | --- | --- |
| The letters of both texts | `8 * L` | 0.8 MB |
| How far each diagonal goes | `16 * L` | 1.6 MB |
| The rounds | `8 * R * R` | 16.8 MB |
| The changes | `16 * L` | 1.6 MB |
| The text of the edits that touch | `4 * L` | 0.4 MB |
| The edits that come in, and the ones that are left | `100 * E` | 1.6 MB |
| The text that is left to write | What the app says | 1 MiB |

**Owner**: the app. One object is enough for all its documents, and an app that formats now and then may create it for that
and destroy it.

## Time

It grows with the square of what changes. The app says how many letters each edit may look at (`steps_max`), and then the
edit stays as it came. A million of them are some 2 ms in an optimized build on Apple silicon, the 25th of December of 2026,
and up to 6 ms in slower computers. The whole call is in the thread of the document. With a list of objects of JSON that was
in one line, and a formatter that gives it with an indentation of 4:

| The text now | Without a limit | With 50,000,000 | With 10,000,000 |
| --- | --- | --- | --- |
| 10 KB | 160 ms | 115 ms, in one edit | 23 ms, in one edit |
| 21 KB | 635 ms | 110 ms, in one edit | 23 ms, in one edit |
| 43 KB | 2,500 ms | 108 ms, in one edit | 23 ms, in one edit |

The 75 KB of `src/edit/lines.c` with tabs and not spaces take 110 ms, and need more than 10,000,000. So the guide gives
50,000,000. **Zero is no limit, and not a usual number as in other options.** To compare first by lines, and then the
letters of the lines that changed, would keep the small edits in those texts too. It is not done.

## Tests

`parity/recorded/letters.jsonl` and `parity/recorded/smaller.jsonl` have what the code of Monaco answers to texts and edits
made by chance. A slow model looks at every pair of letters, and says how short the answer has to be; it feeds a fuzzer,
with few rounds and with many.

## What is different

In a text with `\r\n`, Monaco compares both letters of a break, and may leave one of them in an edit. Here a break is one
letter.
