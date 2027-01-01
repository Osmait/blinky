# Style

We follow [TigerStyle](https://github.com/tigerbeetle/tigerbeetle/blob/main/docs/TIGER_STYLE.md): safety, then
performance, then the comfort of whoever writes. The codes are the ones of section 5 of `PLAN.md`.

## Checked by a tool

Each rule has a sample that breaks it, in `tools/tidy/samples.c` or `tests/samples/`.

| Rule | Who checks it |
| --- | --- |
| 100 columns and 4 spaces [T3] | `clang-format`, and `line_length` in `tidy` |
| Functions of at most 70 lines, 6 parameters and 4 levels [T4] | `clang-tidy` |
| No recursion, also between files [T5] | `clang-tidy`, over all the files joined in one |
| The strictest warnings [T6] | clang with `-Weverything`, and gcc. `cmake/warnings.cmake` says what is off and why |
| No arrays of variable length [T7] | Compiler |
| No `goto`, `setjmp` or `alloca`, but for `setjmp` in `modules/treesitter/block.c` ([0010](adr/0010-tree-sitter-in-a-block.md)); in the core, no `int`, `long`, `short` or `unsigned` [T7] [T8] | `banned_word` |
| `size_t` only in `src/base` [T8] | `word_size` |
| The `size` of a struct of the app is only looked at in `base/app_struct.h`, with a function that knows its versions ([0013](adr/0013-structs-that-grow.md)) | `size_by_hand` |
| No ignored `bk_result` [T9] | `clang-tidy` |
| Two assertions per function on average, in each file of the core [T10] | `assert_density` |
| `BK_ASSERT(a && b)` is written as two [T14] | `compound_assert` |
| `snake_case` for functions, types and files; capitals for constants and macros [T11] | `clang-tidy`, `file_name` |
| An `if` without braces fits on one line [T11] | `clang-tidy` and `clang-format` |
| No libc, no `malloc`, no shared state [T1] [T13] | `system_include`, and `symbols` on the built library |
| Each file includes what it uses | `clang-tidy` |
| Layers [section 4] | `layer_include`, `unknown_layer` |
| Each `.c` file is built, and each one of the core has its test | `dead_file`, `missing_test` |
| Each function in a header of the core or of a module is called by one of them or by `include/`, and not only by a test | `uncalled`, from `cmake/check_uncalled.cmake` |
| `TODO(#12)`, with its issue | `todo_issue` |
| No scripts: tools are written in C, and the build in CMake. Only `oracle/`, `web/`, `examples/web/`, `tests/web/` and `site/` have JavaScript ([0015](adr/0015-javascript-for-the-web.md)). Each package has its language: `rust/` has Rust ([0022](adr/0022-crates-for-rust.md)); `swift/`, `examples/swift/` and `tests/swift/` have Swift ([0023](adr/0023-a-package-for-swift.md)); `sources.go`, `go/` and `examples/go/` have Go ([0024](adr/0024-a-package-for-go.md)); `python/` and `examples/python/` have Python ([0025](adr/0025-a-package-for-python.md)); `kotlin/` and `examples/kotlin/` have Kotlin and Java ([0026](adr/0026-a-package-for-kotlin.md)) | `script_language` |
| The actions of CI are pinned to a commit | `workflow_pinned` |
| Nothing is downloaded while building [T12] | `dependency_fetched` |
| Each folder of `third_party` has a row in `THIRD_PARTY_NOTICES.md` [T12] | `dependency_unlisted` |
| Each link of a page to a file of the repository goes to one that is there | `dead_link` |
| Each page that says how many languages have colours has the real number | `languages_said`, from `cmake/check_languages.cmake` |
| The comment of a public function says each answer that its body gives, or a helper of its file, or `tests/known/answers.txt` says why not | `answer_unsaid` |
| A commit that solves an issue says why nobody saw it and what sees its kind now, and why no generator learned it if it only leaves cases | `fixes`, from `cmake/check_fixes.cmake` |
| Each strange situation that the code marks with `BK_SEEN` is reached by a model, by the simulator or by a check of every command, or `tests/known/unseen.txt` says why not | `seen`, from `cmake/check_seen.cmake` |
| Each run of the simulator that found an error gets to the `BK_SEEN` of its correction, or says why it has none | `simulator_found`, in `tests/simulator/simulator_test.c` |
| Each function of the public headers is used by a fuzzer, by the simulator or by a model, or `tests/known/untried.txt` says why not | `untried`, from `cmake/check_untried.cmake` |

`clang-tidy` reads a file again only if the file or a header that it includes changed: `cmake --build build/check --target
lint`, or `lint/src_view_frame_c` for one of them. The test `lint` runs all of them.

## Checked while it runs

| Preset | What it catches |
| --- | --- |
| `check` | Memory used after its life or out of its place, and undefined behaviour |
| `msan` | Reading what nobody wrote |
| `tsan` | Two threads over the same data |
| `gcc`, `gcc32` | What only appears in optimized code, or in 32 bits |
| `fuzz` | Orders of actions that nobody thought of. Each run starts from the inputs of the last one, in `build/fuzz/corpus/`. First it gives each fuzzer some seconds of long inputs at random. GitHub does not run it: `cmake -P cmake/night.cmake` does it for longer in this computer |
| `wasm`, `wasm-fast` | Anything that needs an operating system. And the package for the web and the web site, if there is node and `CHROMIUM` |

## Checked by a person

- An assertion states a fact that could be false, and covers both sides of a limit.
- Every loop has a limit that can be pointed at [T15].
- The parent function decides, and the ones it calls compute [T16].
- No abbreviations, and units go last: `latency_us_max` [T17].
- A byte offset, a line and a UTF-16 offset are different struct types [T18].
- A comment says why, in a full sentence [T20].
- Calls through function pointers only go down a layer: no tool sees that recursion [T5].

## Assertion or error

| Situation | What to do |
| --- | --- |
| An invariant of ours is broken | `BK_ASSERT`, on in every build |
| The app breaks the contract | `BK_ASSERT` |
| A file, a server or a person sends something wrong | An `bk_result` |
| A limit is reached | `BK_LIMIT_REACHED`, and nothing changes |
