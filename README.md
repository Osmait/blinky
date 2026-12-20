# editor-core

An embeddable code editor core in C11, with the behaviour of Monaco. It draws nothing: an app gives it commands
and memory, and gets back the rows to paint.

**There is no editor yet.** What exists is the plan, the checks, and the first pieces of the `base` layer. The
name and the prefix `ed_` are provisional, and the license is not chosen.

- [PLAN.md](PLAN.md): what is built, in which order, and when each phase is done.
- [AGENTS.md](AGENTS.md): how to work here.
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/MEMORY.md](docs/MEMORY.md),
  [docs/STYLE.md](docs/STYLE.md).

It needs clang 23 with its tools, gcc with 32-bit support, CMake 3.25 and Ninja:

```
cmake -P cmake/ci.cmake
```
