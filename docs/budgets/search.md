# Search of a literal text

What somebody writes in the search box, without regular expressions. Those come in phase 5a.

## Memory

A search is a struct of the app, under 256 bytes. The pattern and the separators stay in the memory of the app while it
lasts. Nothing is copied or reserved.

## Time

Only places with the first and the last byte of the pattern at the right distance are compared. A vector looks at 16 of
them at once, so the goal is to go over 100 MiB in less than 50 ms, with no match, on one core.

A whole file is too much for one frame, so each call has a limit of work in bytes. If it ends before finding anything, it
says so, and the next call goes on.

**A text that is nearly in every place**, as `aaaza` in a file full of `a`, would take one length by the other: 64 KiB in half
a MiB needed 1,474 calls (#672). So the search counts what it compares at places that are no match, over the first 32
bytes of each one. When that is more than eight times what it goes over, and 8 KiB more, it goes letter by letter for the next
64 KiB, or for four times the pattern, with the Two-Way algorithm of Crochemore and Perrin (`search_repeat.h`). It reads
each letter a few times however long the pattern is, and only needs some numbers, so it reserves nothing. After that it
goes back to the vectors, as the rest of the text may be another one.

**For whole words**, the letters next to a match are often in the piece that was just read, so the tree is only asked at the
ends of a piece. Looking at them counts as 1,024 bytes of work, which is what it takes.

**Without looking at the case** the bytes are the last one of the first letter, and the last one of a later letter. A
letter has up to four ways to be written, such as `s`, `S` and `ſ`, so each byte may be one of four. Some ways have
another size in UTF-8: `K` has one byte, and the sign of Kelvin, which is the same letter, has three. The later letter is
the last one before any of those, so both bytes are always at the same distance. What is found is compared letter by
letter.

## How it decides

| Case | Answer | Where it comes from |
| --- | --- | --- |
| Two matches over the same text | Only the first one. The next one starts after it | `indexOf` with the length of the match, in `textModelSearch.ts` |
| Whole word, and a match that is not one | It is skipped whole | The same |
| Letters in another case | The simple rules of Unicode, one letter for one letter. `ß` is `ẞ` and not `ss` | What JavaScript does with the flags `i` and `u` |
| Where a word ends | A separator, a space, a tab, a line break, or the end of the text, at either side of the edge | `isValidMatch` |
| A range with whole words | What is outside may count or not. The app says which, because Monaco does both | `findMatches` and `findNextMatch` |
| The match before a place | The last one of each line, from the line of the place up | `findPreviousMatch`. The app does it with ranges |

## Letters over two pieces

A match may start in one piece and end in another one. The places where that can happen are the last ones of each piece,
fewer than the length of the pattern. They are compared one by one across the pieces.

## How it is checked

A simple version goes over one array, place by place, with random texts, pieces, patterns, ranges and limits of work, and
each case goes also letter by letter from the start.
