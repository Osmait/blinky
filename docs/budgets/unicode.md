# Unicode: what one step of the cursor is

A person sees one letter where the text may have several code points: an `e` and its accent, or a family joined by
invisible letters. Unicode calls it a grapheme (UAX #29). The cursor moves by graphemes (D13).

## Parts

- **`data/unicode/`** has files of Unicode as they were published. Nobody edits them.
- **`tools/unicode/`** reads them and writes `src/base/unicode_tables.c`. A test runs it again and compares, so the table
  is never edited by hand either.
- **`base/grapheme.h`** has the rules. It receives one code point after the other and says where a grapheme ends. It does
  not know where they come from.
- **`text/letters.h`** goes over the code points of a text in both directions, through its pieces.
- **`text/graphemes.h`** joins both: where the grapheme of a place starts, and where the next one does.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Table | 17 KB, constant | Three levels of 64 entries. Most blocks are equal, and are written once |
| State of the rules | 4 bytes | The class of the last letter, and what the three rules that look further back need |
| Cursor of letters | 48 bytes, of the caller | The piece that it is in, so the tree is asked once for each piece |

Nothing is allocated.

## Time

One step reads the letters of one or two graphemes. Going back is harder, because in a row of flags the answer depends on
how many there are before. So it goes back to a place where two letters are always apart, whatever there is before them,
and comes forward from there. In normal text that place is the previous letter.

In a text made on purpose that place can be as far as the start. **It looks at 64 KiB at most**, and from there on it
counts as if the text started there. The answer is always between two letters, and the cursor always moves.

## How it is checked

- All the cases of `GraphemeBreakTest.txt`, which Unicode publishes for this.
- Going back equals a slow version that always starts at the beginning, with random letters of every class.
- The generator stops if a letter has two classes that the rules do not expect together, as a new version of Unicode may
  bring.
