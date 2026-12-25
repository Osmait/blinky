# Text from right to left

[ADR 0016](../adr/0016-text-from-right-to-left.md) says what was chosen, and what Monaco does.

## Parts

| Part | What it answers |
| --- | --- |
| `data/unicode/DerivedBidiClass.txt`, `BidiBrackets.txt` | As Unicode published them. `tools/unicode` writes `src/base/unicode_bidi.h` from them |
| `base/bidi.h` | The levels of the letters of a line (UAX #9, up to I2), and the end of a row (L1). It knows no view |
| `view/row_order.h` | The direction of a line, and the runs of a row (L2): from how far a place is in the text to where it is on the screen, and back |
| `view/frame.h`, `showing.h`, `api/view_frame.c` | They ask for the runs of a row that has them |

**A level** is a number for each byte: even goes to the right and odd to the left. **A run** is some letters of a row with
the same level, one after the other in the text and on the screen.

## Who owns the memory

The view owns one `bk_row_order`, made with it. The app says for how many bytes of a line, with `bidi_bytes_max`. It is
not less than the bytes of the longest row (`row_bytes_max`), so a row always fits.

| What | For each byte of a line | With 10,000 |
| --- | --- | --- |
| The text of the line, with its hints | 1 | 10 KB |
| Its classes and its levels | 2 | 20 KB |
| The next letter of its sequence, and the other bracket of its pair | 8 | 78 KB |
| The runs of a row: each letter may be one, as `1`, a tab and `1` from right to left | 24 | 234 KB |
| **All** | **35** | **342 KB** |

With zero there is nothing, but for some pointers and numbers in the view. The tables of classes and of brackets are constant, and take 21 KB.

What it gives is valid until somebody asks for another row.

## Limits, and what is refused

- `bidi_bytes_max` is zero or not less than `row_bytes_max`. Another number is `BLK_INVALID`.
- A direction in the settings of a view without that memory is `BLK_INVALID`.
- A line longer than the memory is not refused: each of its rows is ordered as if it were a line.
- The automatic direction looks at the same number of bytes from the start of the line, without hints. If no letter there
  is strong, it goes from left to right.
- Explicit letters go 125 levels deep, and brackets 63, as UAX #9 says. What is deeper has no effect, and a token that is
  deeper has one level for all of its letters.

## How much work

- A view without that memory asks one thing for each row: whether there is a `bk_row_order`.
- With it, a row that is made looks once at its letters for one that may ask for another order. A row that stays from the
  last frame looks at nothing.
- The levels of a line take time in proportion to its bytes, times the depth of its brackets, which is 63 at most. The
  rows of one line that are made together share them, and so do the questions of an app until something of the line changes:
  its text, its hints, its colours, or what the decorations say.
- A row with runs is one walk over its letters, and one sort by levels.

## Goals

With an optimized build and the assertions on, on the computer of section 10 of `PLAN.md`. They were written before measuring.

| Measure | Goal |
| --- | --- |
| Every measure of `view_bench`, with it off | The same: under the noise of 5% |
| The same with it on and a text without letters from right to left | Under 5% more |
| The levels and the runs of a row of 120 letters of Hebrew and code | ≤ 10 µs p50 |
| A key and its frame, 120 × 60, in Hebrew | ≤ 100 µs p99, the goal of any text |
| The first frame of a screen of 60 rows, all in Hebrew | ≤ 1 ms p99 |

## How it is checked

- The files that Unicode publishes: `BidiCharacterTest.txt`, with its 91,000 cases, and `BidiTest.txt`, with its 490,000
  lines, in every direction that each one asks for. They are in `data/unicode/tests/`, compressed, and CMake unpacks them.
- A model that follows the text of UAX #9 rule by rule, with lists and without any care for time, over random letters of
  each class. A fuzzer feeds the same model, also with tokens that are isolates.
- A model of a row: it puts each letter in its place one by one, by the levels, and all that the runs answer is compared
  with it.
- The places of the cursor and of the letters against Chromium, once and by hand. It is not in the repository.
