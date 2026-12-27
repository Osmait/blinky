# What is written in a text: addresses, tints and lookalikes

Three readers find things that an editor marks: addresses, as `https://example.com`; colours, as `#ff8800`, which are
called tints here because in the core a colour is the one of a letter; and letters that are not what they seem, as a
Cyrillic `а` in a word of ASCII. In Monaco a worker reads the whole text again after each edit.

## Shape

The three of them have the same one:

- `open` puts a reader at the start of a line. `next` answers with the next thing, or that there is more text to read, or
  that there is no more.
- Each call says how many bytes it may read, and that number goes down, so an app gives it what is left of a frame.
- Nothing is kept but where the reading is. After an edit, the app reads the lines that changed: no address and no tint
  goes from one line to another, and what is known of a word ends with it.

A `blk_scan` also has a number of its text, in the last of its words, so one that goes on in another text is refused.

The app keeps what was found, usually as decorations, which follow the text by themselves. An app may also read only the
lines that are on the screen.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Where a reading of addresses is | 28 bytes | It is a machine of states over the letters |
| Where a reading of tints is | 8 bytes | The place, and the letter before it |
| Where a reading of lookalikes is | 16 bytes | The place, and what is known of the word there |
| The start of a tint, on the stack | 256 bytes | It is read from a copy, as it may be cut between two blocks |
| A word, on the stack | 1 KiB | Whether a letter is of another alphabet depends on its whole word |
| The tables of the letters | 7 KiB of constants | The ones of Monaco, one number for each letter |

Nothing is reserved when an object is created, as there is no object.

## Limits

A tint with more than 256 bytes, as one with hundreds of spaces inside, is not seen. What is known of a word looks at 512
bytes to each side of the letter. Both are in `docs/DIVERGENCES.md`.

## Checks

`parity/recorded/written.jsonl` has what the code of Monaco finds in 4,500 texts made by chance, and how it writes 2,501
colours. `written_replay` reads each text with several budgets. The tests of Monaco are by hand in `addresses_test.c`,
`tints_test.c` and `lookalikes_test.c`, and the first one has a slow model too.
