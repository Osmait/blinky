# Symbols and problems

A language server gives the symbols of a file and its problems. The app keeps both lists, with their names and messages. The
core says which symbol the cursor is in, which symbols have problems, and which problem is the next one: `OutlineModel` and
`MarkerList` of Monaco. `src/features/outline.h` and `src/features/problems.h` do it.

## Shape

- There is no object. Each function looks at the lists of the app, and writes in the fields that say so.
- The tree is a list, each symbol before the ones inside of it, with how deep it is. The one that a symbol is in comes from
  the ones before it, without recursion.
- A problem goes to the first symbol that it is over, and then to the first one inside of that one. The problems are in
  order, so a symbol finds its first one by halves. Only the last one before it is looked at too, as in Monaco. `reach` says
  when no problem before a place gets to it, so the search back ends soon.

## Memory

Nothing is reserved. A symbol takes 32 bytes, a mark 32 and a problem 32, all of the app.

## Time

A symbol looks at the problems that start inside of it, so a problem is looked at once for each symbol around it. One
problem over the whole file makes every symbol look back until it finds one that is still free.

## Tests

A slow model keeps the list of problems of each symbol, as Monaco does, and compares 20,000 trees made by chance.

Where Monaco compares the place of the cursor with a problem of another file, here the next file is next.
