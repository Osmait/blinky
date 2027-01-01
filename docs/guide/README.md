# Guide

For who puts Blinky inside of an app. Each page is short, and its code is a program: a test builds it, runs it, and
compares what it prints with what the page says.

1. [Getting started](start.md): open a text, edit it, draw it and save it.
2. [Memory and limits](memory.md): what an app has to choose by the size of its files.
3. [Threads and snapshots](threads.md): save or search while somebody types.
4. [The frame](frame.md): what is on the screen, and how to paint it.
5. [What a person does](person.md): copying, undo, the mouse, the wheel and accents.
6. [Which key does what](keys.md): the usual keys, and the command of each one.
7. [Places, views and files](places.md): going to a line, a file as it was left, a rectangle, two parts of a window.
8. [Text from right to left](direction.md): Arabic and Hebrew, whose letters the app shapes.
9. [Colours, brackets and folds](code.md): what a document of code has besides its text.
10. [Marks and decorations](marks.md): places that follow the text, errors and breakpoints.
11. [Around the text](around.md): the lines that stay at the top, the ruler, and what a screen reader has.
12. [Find and replace](find.md): with a box, or without one.
13. [Snippets and linked ranges](snippets.md): places of a text that are written together.
14. [What changed](diff.md): comparing two texts, and formatting without losing the cursor.
15. [Proposals and language servers](servers.md): completion, and a client of LSP.
16. [While somebody types](typing.md): the arguments of a function, suggestions, an edit somewhere else, the other places of
    a word, a formatter.
17. [Several people in one document](together.md): a module that joins what they write, without a network of its own.
18. [Files larger than memory](large.md): a module with a window over a file of any size.
19. [The keys of Vim](vim.md): a module that an app may start and stop.
20. [An editor in a page](page.md): one that is ready, in an element.
21. [In a web page](web.md): the core alone, for who paints by itself, and which build to choose.
22. [In Rust](rust.md): two crates, one of them safe, that compile the library by themselves.
23. [In an app of Swift](swift.md): a package for macOS, iOS and Linux.
24. [In an app of Go](go.md): a package that `go get` installs.
25. [In Python](python.md): the package, and what it looks after.
26. [In Kotlin and Java](kotlin.md): the same, for the JVM and for Android.
27. [What is stable](stable.md): what may change, and how you know.

`include/blinky.h` says everything about each function, and these pages only the way through them. The code of all the
pages but the first, the two of the web and the ones of other languages starts with [app.h](app.h), which has the allocator and four small helpers. Two whole
apps are in `examples/`: an editor in a terminal, in C, and one in a window, in Zig. `examples/together.c` is small: two
people who type at once over a bad network. `examples/large.c` opens a file of any size in a terminal, and
`examples/python/` has an editor in a terminal in a hundred lines, and `examples/kotlin/` a small one that prints.
