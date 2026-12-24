# Blinky

An embeddable code editor core in C11, with the behaviour of Monaco, named after the cursor. It draws nothing: an app
gives it commands and memory, and gets back the rows to paint.

**It is not finished.** What exists is the text, a document with undo, snapshots, positions, markers and search; the
colours and rules of 95 languages; editing, with many cursors, snippets and the commands of Monaco; a view, with the rows to
paint, wrapping and scrolling; folds and brackets; find and replace; the difference of two texts; completion and hints; and a
client of language servers. An app that uses it every day comes next.
`examples/terminal.c` is an editor to try it, with find and a language server, `examples/window/` one in a window, and
`examples/web/` one in a web page.
The license is MIT.

- [PLAN.md](PLAN.md): what is built, in which order, and when each phase is done.
- [docs/guide/](docs/guide/README.md): how to use it, page by page, in C and in a web page.
- [CHANGELOG.md](CHANGELOG.md): what each version adds, and how to move to it.
- [AGENTS.md](AGENTS.md): how to work here.
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/MEMORY.md](docs/MEMORY.md),
  [docs/STYLE.md](docs/STYLE.md).

It needs clang 23 with its tools, gcc with 32-bit support, CMake 3.25 and Ninja:

```
cmake -P cmake/ci.cmake
```
