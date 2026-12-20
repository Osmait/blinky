# Blinky

An embeddable code editor core in C11, with the behaviour of Monaco, named after the cursor. It draws nothing: an app
gives it commands and memory, and gets back the rows to paint.

**There is no editor yet.** What exists is the plan, the checks, and the text: a document with undo, snapshots,
positions, markers and search, and the colours and rules of 95 languages. The license is MIT.

- [PLAN.md](PLAN.md): what is built, in which order, and when each phase is done.
- [CHANGELOG.md](CHANGELOG.md): what each version adds, and how to move to it.
- [AGENTS.md](AGENTS.md): how to work here.
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/MEMORY.md](docs/MEMORY.md),
  [docs/STYLE.md](docs/STYLE.md).

It needs clang 23 with its tools, gcc with 32-bit support, CMake 3.25 and Ninja:

```
cmake -P cmake/ci.cmake
```
