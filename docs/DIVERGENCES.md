# Where it differs from Monaco

Monaco decides the behaviour. Each difference is here, with its reason and its test.

| What | Monaco | Here | Why | Test |
| --- | --- | --- | --- | --- |
| A place between the two halves of a letter of UTF-16 | It exists, and some markers stay there | The place before that letter | The text is UTF-8, and half a letter is not a place | `anchors_test.c`, `positions_test.c` |
| `\r` inside of the text | A tree of pieces may keep it, alone or with its `\n` | Only `\n` inside, and what is written when saving is one more field of the document | Lines, columns and searches have one rule. The models of Monaco also change every line ending when they open and edit | `source_test.c`, and 37 tests marked in `parity/recorded/text.jsonl` |
| Graphemes | Each pair of letters is judged alone, so a row of flags is one grapheme | UAX #29 whole, with Unicode 18 | The cursor would jump over several flags at once (D13) | `grapheme_test.c` |
