# Guide

For who puts Blinky inside of an app. Each page is short, and its code is a program: a test builds it, runs it, and
compares what it prints with what the page says.

1. [Getting started](start.md): open a text, edit it, draw it and save it.
2. [Memory and limits](memory.md): what an app has to choose by the size of its files.
3. [Threads and snapshots](threads.md): save or search while somebody types.
4. [The frame](frame.md): what is on the screen, and how to paint it.
5. [Text from right to left](direction.md): Arabic and Hebrew, whose letters the app shapes.
6. [Colours, brackets and folds](code.md): what a document of code has besides its text.
7. [Marks and decorations](marks.md): places that follow the text, errors and breakpoints.
8. [Find and replace](find.md): with a box, or without one.
9. [Snippets and linked ranges](snippets.md): places of a text that are written together.
10. [What changed](diff.md): comparing two texts, and formatting without losing the cursor.
11. [Proposals and language servers](servers.md): completion, and a client of LSP.
12. [While somebody types](typing.md): the arguments of a function, suggestions, an edit somewhere else, the other places of
    a word, a formatter.
13. [Several people in one document](together.md): a module that joins what they write, without a network of its own.
14. [Files larger than memory](large.md): a module with a window over a file of any size.
15. [The keys of Vim](vim.md): a module that an app may start and stop.
16. [In a web page](web.md): the package with the module, and which build to choose.
17. [What is stable](stable.md): what may change, and how you know.

`include/blinky.h` says everything about each function, and these pages only the way through them. The code of all the
pages but the first and the web one starts with [app.h](app.h), which has the allocator and three small helpers. Two whole
apps are in `examples/`: an editor in a terminal, in C, and one in a window, in Zig. `examples/together.c` is small: two
people who type at once over a bad network. `examples/large.c` opens a file of any size in a terminal.
