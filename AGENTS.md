# Working on Blinky

For people and for coding agents alike. What was planned is written, so a change now corrects an error, makes something
faster, or adds something small. The checks are here to see the errors that a person would find later: of the first 460
that were reported, nearly all were in code whose checks passed.

`PLAN.md` is the history: what was decided, and why. Read the part that a change touches, such as `D15`, and not all of it.

## An error

1. **Repeat it** with a test that is as small as it can be, and watch it fail for the reason that was reported.
2. **Ask why nobody saw it.** Which check should have? Look for the same mistake in the rest of the code: it is seldom alone.
3. Correct the cause, and not only the case of the report.
4. **Leave something that sees all of its kind**, from the table below, and see it fail without the correction.
5. Say both things in the commit, before its last line. The test `fixes` asks for them:

```
Missed because: the fuzzer never typed while a question was open.
Now caught by: the simulator, which answers and edits in any order.
Fixes #418
```

If all that it leaves is cases that somebody wrote, and no model, simulator, oracle or rule learned the situation, the commit
says why too: `No generator because: the simulator does it already, and its seed 7 fails without the correction.`

Then `cmake -D SINCE=HEAD~1 -P cmake/without.cmake` takes the correction away and runs the tests of the commit: one has to
fail.

| What happened | What sees its kind |
| --- | --- |
| It stops the program, or gives a wrong answer, after some actions in some order | The model of that part, and the fuzzer that it feeds |
| Something changed in the middle: another window, the app, a late answer | The simulator, `tests/simulator/`: teach it the action that was missing. It goes over every pair of them |
| A view answers something else, or stops, because nobody had painted a frame | `tests/api/frame_before_calls.c`: each call that takes a view or an editor, with a frame before it and without one. A new one of the header needs a row there, or a reason in `tests/known/frame_before.txt` |
| It had no room, or no memory, in the middle | `tests/api/room_each_test.c`: each command with every limit just before it fits |
| A command loses a cursor, depends on the order in which they were made, or undo leaves something else | `tests/api/every_command_test.c`: rules for every command, also the ones that come later. Add the rule. What breaks one on purpose is in `tests/known/commands.txt`, with its reason |
| An app destroys, or gives, one object in the place of another one | `tests/api/every_order_test.c`: a row for each kind of the headers, or it fails |
| It is slow, or it stops for seconds | A row in `tests/growth/`: the same work with four times as much text, lines or cursors. `growth_sweep` has every command already: add the text or the cursors that it lacked |
| It loses a text or damages a file | The simulator for the core, and `cmake/check_terminal.cmake` for an example |
| It is not what Monaco or Vim does | A case that was recorded from them, in `parity/` or `tests/vim/`, and the oracle that makes new ones for `cmake/compare.cmake` |
| Nothing had ever called it in a strange moment | `tests/known/untried.txt` has what waits. Teach it to the simulator or to a fuzzer, and take its line out |
| The header or the guide says something that is not so | A guide page: its code is run by a test |
| The code has a case for something strange, and only a test written by hand gets there | A `BK_SEEN(NAME)` of `src/base/seen.h` where the code handles it. The test `seen` fails until a generator gets there, or `tests/known/unseen.txt` says why none does |
| Code that is wrong wherever it is written | A rule in `tools/tidy/`, with a sample that breaks it |

## Something slow

1. Measure before changing anything, with an optimized build, three times. `docs/benchmarks/` says how.
2. Count the work as well as the time: what grows faster than the text is an error, whatever it takes today.
3. Write the row in `tests/growth/` and watch it fail. Then correct it, and say both numbers as they are.

## Something new

1. A new structure starts with a sketch in `docs/budgets/`: how much memory it takes, who owns it, its limits, what is
   refused. What is chosen among several ways gets a record in `docs/adr/`.
2. A slow and simple model, a test against it, as `tests/base/tree_model.c` does, and a fuzzer that the same model feeds.
3. The code, until they pass.
4. The simulator learns the new action, and `tests/growth/` its cost.
5. A page of `docs/guide/` if an app has to do something, and a line in `CHANGELOG.md`.

## Rules that are easy to break

- Never weaken a check, a limit or a criterion to make something pass.
- A new rule comes with a sample that breaks it. A check that never fails checks nothing.
- A check that is skipped says so, and in CI it is an error.
- Silencing a warning needs a comment with the reason, on the line and not for the whole file.
- The core never calls `malloc`, libc, the clock, files or threads. What it needs comes from the app.
- Nothing is allocated after an object is created. `docs/MEMORY.md` says how.
- A layer includes only the ones below. `docs/ARCHITECTURE.md` has the list.
- A new dependency needs the approval of the owner first.
- No scripts: tools are in C and the build is in CMake. JavaScript is only in `oracle/`, `web/`, `examples/web/`,
  `tests/web/` and `site/`. `docs/adr/0015-javascript-for-the-web.md` says why. Each package has its language and nobody
  else: Rust in `rust/`; Swift in `Package.swift`, `swift/`, `examples/swift/` and `tests/swift/`; Go in `sources.go`, `go/` and
  `examples/go/`; Python in `python/` and `examples/python/`; and Kotlin and Java in `kotlin/` and `examples/kotlin/`.
- Everything in the repository is written in English.
- Commit or publish only when asked.

## Commands

The times are of a computer of 12 threads.

| Command | What it does | Takes |
| --- | --- | --- |
| `cmake -D AREA=vim -P cmake/quick.cmake` | Only the tests of `modules/vim` and `tests/vim` with sanitizers, and the lint of what changed. Also several: `AREA=vim,edit`. **After each change** | A minute or two |
| `cmake -P cmake/quick.cmake` | What changed since `origin/main`: every test with gcc, and the tests and the lint of what changed with sanitizers. **While working** | Some 3 minutes |
| `cmake -P cmake/ci.cmake` | Every preset, one after another. **At the end:** nothing is finished while it fails. GitHub runs each one in its own job, without `fuzz` | Some half an hour |
| `cmake -D COPY=../blinky-check -P cmake/ci.cmake` | The same over the last commit, in a copy of the repository in that folder, and here the work goes on. `-D ONLY=check,gcc` leaves the others out | The same |
| `cmake -D ONLY=vim_fuzz -P cmake/fuzz.cmake` | A minute of the fuzzers with that name, or of the `simulator` with seeds that nobody used. `-D SECONDS=600` for longer. **After changing what they reach** | A minute, and what it takes to build |
| `cmake --build build/check --target format` | Formats every file | Less than a second |
| `cmake --workflow --preset check` | Clang with every rule, and the tests with ASan and UBSan | Some 10 minutes |
| `cmake -P cmake/compare.cmake` | New cases of Monaco and Neovim, other ones each day, played here. It needs the compiled Monaco of `oracle/README.md` | Some 15 minutes |
| `cmake -P cmake/without.cmake` | Takes away the correction of each commit that solves an issue, or says `Now caught by`, since `origin/main`, and says which ones no test sees. **Before publishing** | A minute or two each |
| `node site/build.mjs && node site/serve.mjs` | Makes the web site in `build/site`, and gives it at `http://127.0.0.1:8000/`. The preset `wasm` has to be built before, and it also makes the site and tests it. **After changing `site/`, or the list of the guide** | Some seconds |
| `cmake -P cmake/window.cmake` | The tests of `examples/window`, which no preset builds. It needs `zig` and `build/gpuzi`. For a change of the public API | Some 4 minutes the first time, and then less |
| `cmake -P cmake/night.cmake` | `compare`, every pair of actions, the rules and the cost of every command, `window`, and eight minutes of each fuzzer. Only here, and never on GitHub | A night |

The other presets are `gcc`, `gcc32`, `msan`, `tsan`, `fuzz`, `wasm` and `wasm-fast`. `docs/STYLE.md` says what each one
catches.

## Where things are

| Path | What |
| --- | --- |
| `src/<layer>/` | The core |
| `tests/<layer>/` | One program for each file of `src`, plus models and fuzzers |
| `tests/simulator/` | A whole editor with its windows, its server and an app that interrupts, driven by one seed |
| `tests/growth/` | What each operation costs when there is four times as much of everything |
| `tests/odd_texts.h` | What texts have that breaks an editor. If an error needed something that is not there, it goes there |
| `tests/known/` | What is wrong on purpose, or waits: one format for every check, with the reason of each case. A case that is right by now has to leave |
| `tests/samples/` | Code that breaks a rule on purpose. Each one must be rejected |
| `tools/tidy/` | The rules of this repository that no compiler checks |
| `tools/promise/` | Compares the stable part of `blinky.h` with the one of each release that `data/api/` keeps |
| `tools/rust/` | Writes the raw declarations of `rust/` from the headers, with the target `rust_raw`. **After changing a header** |
| `tools/unicode/` | Writes `src/base/unicode_tables.h` from `data/unicode/`, with the target `unicode_tables` |
| `tools/bindings/` | Writes what the packages for Python and for Kotlin have from the headers, with the target `bindings_write`. **After changing a header** |
| `bridge/` | What the packages of other languages share: a layer in C over `blinky.h`. Its tests are in `tests/bridge/` |
| `swift/` | The package for Swift, whose manifest is `Package.swift`. After changing it, `ctest -R swift` |
| `go/` | The package for Go, whose module is `go.mod`. After a new file of `src/` or `grammars/`, the target `go_written`. After changing it, `ctest -R go_` |
| `python/` | The package for Python: its C, its Python, its tests, and the backend that builds it |
| `kotlin/` | The package for Kotlin and Java, in the JVM and in Android: its C, its Kotlin, its tests, and its builds of Gradle |
| `web/` | The package for the web: a layer in C over `blinky.h`, and its JavaScript |
| `rust/` | The crates for Rust: `blinky-sys`, which compiles the C, and `blinky`, which is safe |
| `site/` | The web site, which a tool there makes from `docs/`: a home page with a Blinky inside, the documentation, and `llms.txt`. `site/README.md` says the rest |
| `docs/guide/` | For who uses Blinky. The code of each page is compiled and run by a test |
| `cmake/` | Warnings, checks, and the list of everything that CI runs |
