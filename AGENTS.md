# Working on Blinky

For people and for coding agents alike. `PLAN.md` says what is built and why. Section 8 has the phases.

## A change, step by step

1. Find its code in `PLAN.md`, such as `G1.6` or `D15`, and read that section.
2. For a new structure, write its sketch first in `docs/budgets/`: how much memory it takes, and who owns it.
3. Write the test and watch it fail. A structure is compared with a slow and simple model, as
   `tests/base/tree_model.c` does, and the same model feeds a fuzzer.
4. Write the code until it passes.
5. Run `cmake --workflow --preset check` while working, and `cmake -P cmake/ci.cmake` at the end. Nothing is
   finished while it fails.

## Rules that are easy to break

- Never weaken a check, a limit or a criterion to make something pass.
- A new rule comes with a sample that breaks it. A check that never fails checks nothing.
- Silencing a warning needs a comment with the reason, on the line and not for the whole file.
- The core never calls `malloc`, libc, the clock, files or threads. What it needs comes from the app.
- Nothing is allocated after an object is created. `docs/MEMORY.md` says how.
- A layer includes only the ones below. `docs/ARCHITECTURE.md` has the list.
- `experiments/` is the `phase-0` branch. Its code is thrown away: read it, do not copy it.
- A new dependency needs the approval of the owner first.
- No scripts: tools are in C and the build is in CMake. JavaScript is only in `oracle/`, `web/`, `examples/web/` and
  `tests/web/`. `docs/adr/0015-javascript-for-the-web.md` says why.
- Everything in the repository is written in English.
- Commit or publish only when asked.

## Where things are

| Path | What |
| --- | --- |
| `src/<layer>/` | The core |
| `tests/<layer>/` | One program for each file of `src`, plus models and fuzzers |
| `tests/samples/` | Code that breaks a rule on purpose. Each one must be rejected |
| `tools/tidy/` | The rules of this repository that no compiler checks |
| `tools/promise/` | Compares the stable part of `blinky.h` with the one of each release that `data/api/` keeps |
| `tools/unicode/` | Writes `src/base/unicode_tables.h` from `data/unicode/`, with the target `unicode_tables` |
| `web/` | The package for the web: a layer in C over `blinky.h`, and its JavaScript |
| `docs/guide/` | For who uses Blinky. The code of each page is compiled and run by a test |
| `cmake/` | Warnings, checks, and the list of everything that CI runs |

## Commands

| Command | What it does | Takes |
| --- | --- | --- |
| `cmake --workflow --preset check` | Clang with every rule, and the tests with ASan and UBSan | Seconds |
| `cmake --build build/check --target format` | Formats every file | Less than a second |
| `cmake -P cmake/ci.cmake` | Every preset. GitHub runs the same without `fuzz` | Less than a minute |
| `cmake --workflow --preset fuzz` | Ten seconds of each fuzzer | |
| `cmake -P cmake/night.cmake` | Eight minutes of each fuzzer, for a night. Only here, and never on GitHub | Some two hours |

The other presets are `gcc`, `gcc32`, `msan`, `tsan`, `wasm` and `wasm-fast`. `docs/STYLE.md` says what each one catches.
