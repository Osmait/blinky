# Growing a selection

"Expand selection" goes from a part of a word to the word, to what is inside of each pair of brackets, and so on up to the
whole text. "Shrink" goes back by the same steps. It is `SmartSelectController` of Monaco.

Monaco keeps the ranges of each cursor until the selection changes. Here only where each selection started and how many
steps it took are kept, and the ranges are found again: the tree of brackets answers fast, and an edit cannot leave old
ranges behind.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Where each selection started, what it wants and what the editor showed | 3 selections for each cursor | Two that end being the same one are one in the editor, and shrinking splits them again |
| The steps of each one | 4 bytes for each cursor | |
| Which one is next in the text | 4 bytes for each cursor | They start in the order of the text, so each line is read once |
| The ranges of one cursor | 4,096 × 8 bytes, 32 KiB, once | 1,024 of them at most, each one with two more for its lines |

With more than 1,020 ranges around a cursor, the ones that are farther out are left out, and the whole text is always
there.

## Checks

The cases of `smartSelect.test.ts` are by hand in `grow_ranges_test.c` and `grow_test.c`.
