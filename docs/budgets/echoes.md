# Echoes: what is equal to the selection or to the word

An editor marks the places of the text that are equal to what is selected, and the ones of the word at the cursor. They
are `SelectionHighlighter` and `WordHighlighter` of Monaco. They are called echoes here, as a mark is a place that
follows the text.

An app has one object for the selection and another one for the word. The ones of the word may come from the server of the
language, which also knows which ones write to it.

## How they are found

They are searched for with the engine of find (`find.md`), in steps, over the text as it was when the search started. A
file of any size may be searched, and there is no limit of time inside of a frame: Monaco does not mark selections in
large files. While a new search goes on after an edit, the marks of before stay and follow the text. If what is selected
is another text, they go at once, as they would be of something else.

## How a view paints them

Without a copy, as the matches of find: they are layers over the marks (`view/layers.h`), one for each kind. A layer asks
for each mark that a row has whether it is seen, so a mark that is selected goes away in the same frame as the cursor
moves, and nothing goes over all of them.

## Memory

For each object, with the limits that the app says:

| What | How much | Why |
| --- | --- | --- |
| The matches | What `finding.md` says for each one | They are the same ones, and follow the edits the same way |
| Whether each one reads or writes | 1 byte for each match | Only for the ones of a server |
| What is searched for | `text_bytes_max` | A copy: the selection changes meanwhile |

## Checks

The tests of Monaco about highlighting (`multicursor.test.ts`) and some more are by hand in `echoes_test.c`.
