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

## Cases

`base/letter_case.h` writes a letter in upper or lower case as `toUpperCase` and `toLowerCase` of JavaScript do: the
simple mappings of `UnicodeData.txt`, and the ones of `SpecialCasing.txt` that have no condition, where one letter may
become three. It also says the classes that the regular expressions of the case actions ask for (`\p{L}`, `\p{Lu}`,
`\p{Ll}`, `\p{N}`), and `Cased` and `Case_Ignorable` for the final sigma. The generator writes them to
`src/base/unicode_cases.h`.

| What | How much | Why |
| --- | --- | --- |
| Classes | 29 KB, constant | Three levels of 64, as the graphemes. The middle level counts its blocks in two bytes |
| Mappings | 28 KB, constant | 1,400 runs of letters at the same distance of their cases, looked for by halves |
| Letters that become more | 3 KB, constant | 106 of `SpecialCasing.txt`, in order |

The module of Vim takes only the simple mappings, `bk_letter_upper_simple` and `bk_letter_lower_simple`, which are in the
same runs. The generator writes its emoji too, in `modules/vim/emoji_ranges.h`: the ones with `Emoji` from U+0100 on, 2 KB.

`letter_case_test.c` reads the files of Unicode again, in another way, and compares every code point.

## Direction

`base/bidi.h` has the order of the letters of a line in two directions (UAX #9), and [`bidi.md`](bidi.md) its design. The
generator writes `src/base/unicode_bidi.h` with the class of each letter, in 20 KB and three levels as the others, and the
128 brackets of `BidiBrackets.txt`.

## How it is checked

- All the cases of `GraphemeBreakTest.txt`, which Unicode publishes for this.
- Going back equals a slow version that always starts at the beginning, with random letters of every class.
- All the cases of `BidiTest.txt` and `BidiCharacterTest.txt`, and random lines against a model that writes each rule of
  UAX #9 as it is.
- The generator stops if a letter has two classes that the rules do not expect together, as a new version of Unicode may
  bring.
