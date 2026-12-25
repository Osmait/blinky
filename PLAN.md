# Blinky: an embeddable code editor core in C, with the features of Monaco

Version 1.6, with the results of phase 0 · December 19, 2026 · Name: **Blinky**, with the prefix `blk_`.

Phase 0 is measured: its results are at the end of section 7 and in `docs/adr/`. Figures marked *libeditor* were measured by that
project on this machine. Figures marked *Monaco* were counted in `src/vs/editor` at the commit of section 6.
What nobody has checked is in section 14.

**Codes.** Each criterion has one in brackets, such as `[G1.2]`, so that a check can point to it.

Sources: the research on Monaco ([plan](https://claude.ai/artifact/Bk5iSBXs85oBkvFkzY9RCS),
[parity and API](https://claude.ai/artifact/XPr3xSEB9Pa5faqj5Ts6Hu)), the code of Monaco, and the
repositories `gpuzi`, `lib-code` (libeditor 0.2.0) and `atomis-native`. The code follows the
[TigerStyle](https://github.com/tigerbeetle/tigerbeetle/blob/main/docs/TIGER_STYLE.md) of TigerBeetle (section 5).

## 1. What we are building

A library in C11 that holds everything a code editor knows and draws nothing: text, cursors, undo, syntax,
folding, wrapping, completion, diff, LSP. An app gives it keys and memory, and gets back the rows to paint.
The model is libghostty-vt.

- **Behaviour** comes from Monaco, which is MIT. Where Monaco and this library differ, it is written down.
- **First app:** gpuzi, through a separate package. **Second:** the native client of atomis.
- **Not in the core:** drawing, fonts, windows, threads, timers, processes, files and network.

**Large features before 1.0:** text from right to left is done (`docs/adr/0016-text-from-right-to-left.md`), and so are editing
together (ADR 0018) and the AI edit suggestions of Monaco (ADR 0019). Files larger than
memory are a window over a document (ADR 0017). `docs/FUTURE.md` has them.

## 2. What changes from the research

The research did not know about libeditor: a core in Zig with a C API of 376 functions, no drawing and no
threads, and about 87,000 lines with tests. The owner decided on December 19 to start a new project in C and
keep libeditor as a reference. Its measurements still answer, or correct, part of the research.

| Research said | What we know now | Effect on the plan |
| --- | --- | --- |
| Phase 0 chooses between line list, piece tree and rope | libeditor measured a persistent piece tree against a rope, with 10 MiB. With a snapshot held, a key costs 314 ns against 621 ns, and memory after 200,000 edits is 1.09× against 1.36×. **While it recovers memory, though, it reaches 2.3× the text** (2.25× by design) | Persistent piece tree, decided. How it recovers memory is not: E2 compares two designs |
| Goal: a key below 1 ms | *libeditor*: 1.8 µs p99 for text and undo at 100 MiB, and 28 to 33 µs p99 to rebuild the frame | 1 ms is too loose. Section 10 sets tighter goals |
| tree-sitter colours each key in under 1 ms | *libeditor*: reparsing 1 MiB of C takes 3.3 ms p50, and 10 MiB takes 43 ms | Parsing never runs inside a key. The key shifts old colours and the parse follows |
| Give tree-sitter an allocator with a limit | tree-sitter does not handle a failed allocation: by default it ends the process. Its allocator is one for the whole process, and it only asks the app every 100 operations. In libeditor, a text of 14 bytes made it grow to 17 GB | Checking between steps is not enough. E7 tests a block of memory that is dropped whole |
| tree-sitter is the main source of colours, also in large files | **Its tree takes 19× the text in C and 25× in TypeScript**, measured for this plan with 10 MiB. A file of 100 MiB would need more than 2 GB | Monarch, the one Monaco uses, is the main source. tree-sitter is an option for finer colours in small files (D11) |
| Regex is an optional module of another project | The language rules of Monaco need it: in 56 language files of VS Code, at least 60 lines use lookahead. What a person writes in find needs more: backreferences, lookbehind and `\p{…}` | One engine of our own for everything (D17) |
| gpuzi lacks undo and IME | Both landed in `main` on December 19 | Two gaps remain: several styles per text, and overlays |

**The hard part is the view, not the text.** libeditor left folds, text inside a line and zones between lines
out of its view on purpose, because each one adds a coordinate system. Here they are in the design from the
first day, so E1 is one of the two experiments that can stop the project.

### What we take from libeditor

| Taken | Not taken |
| --- | --- |
| Design of the piece tree, of snapshots and of background jobs | Its Zig code, as a dependency |
| Benchmarks and their saved results, to compare with | The limits of its view |
| Vim corpus: 22,376 cases checked against Neovim 0.12.5, as JSON | |
| Unicode table generators, LSP design, list of known gaps | |

libeditor stays frozen at 0.2.0, with fixes only. `atomis-native` keeps using it until phase 7, and can go back to
it after that. Whether to archive it is decided later, by the owner (O7).

## 3. Principles

1. Safety, performance and developer experience, in that order. [P1]
2. Monaco decides the behaviour. A difference needs a line in `docs/DIVERGENCES.md` with its reason. [P2]
3. A failed operation changes nothing, including when a limit is reached. [P3]
4. Every resource has a limit that the app can set. [P4]
5. The cost of a key depends on the change, not on the size of the file. [P5]
6. One call returns a whole frame. No call per character. [P6]
7. An optimization needs a measurement before and another after. [P7]
8. No input from a file, a server or a person can make an assertion fail. [P8]

## 4. Architecture

```
 Apps:      gpuzi-code (Zig)  |  terminal example (C)  |  atomis-native (Rust)  |  web (WASM)
                                        |
 API:       one C header per module · opaque handles · allocator of the app
                                        |
 Modules:   lsp        vim        treesitter                       <- optional, each one a library
                                        |
 Core:      features   find, completion model, diff, hints, outline
            view       projection, decorations, rows, scroll, render state
            language   tokens of the file, brackets, folds, guides
            edit       cursors, typing, commands, snippets
            rules      regex, Monarch, and per language: pairs, comments, words, Enter, indentation
            text       piece tree, snapshots, positions, undo, anchors, marks
            base       memory, trees, Unicode, assertions
```

Each layer includes only the ones below. CI checks the includes.

### Decisions

| # | Decision | Reason |
| --- | --- | --- |
| D1 | **C11, and the core does not need libc.** Copying and comparing memory uses the functions of the platform. Only builds without it, such as `wasm32`, bring their own, compiled with `-ffreestanding` | The ones of the platform are faster, and without that flag the compiler turns our `memcpy` into a call to itself |
| D2 | **UTF-8 with byte offsets.** Each tree node also counts lines, code points and UTF-16 units | LSP and Monaco use UTF-16, and converting stays logarithmic |
| D3 | **Persistent piece tree.** A snapshot costs O(1) and any thread can read it | Measured in libeditor; search, diff and parsing read without copying |
| D4 | **One B+ tree with summaries, compiled once**, for the text: whoever changes it gives the sums at both ends, so it needs neither macros nor function pointers (ADR 0008). For the rows it is still a hypothesis, which phase 2 tests. Decorations have their own (ADR 0009), and brackets choose in phase 4 | One tree is less to test, but the text must keep old versions and the others may not need to |
| D5 | **One writer per document.** The library never creates threads. Slow work is `begin`, `run`, `publish`, and `run` may go in another thread | An old result is mapped forward or dropped by its version |
| D6 | **All memory is reserved when a document or a view is created**, from the allocator of the app and by the limits it gives. Only create, open, `reserve` and destroy call the allocator | TigerStyle: no surprise in the middle of a key, and no use after free |
| D7 | **The view is one projection**: folds, hidden lines, injected text, wrapping, zones and rows of different height | Adding them later means rewriting the view |
| D8 | **Widths come from the app**, with a built-in mode for monospace. A width belongs to a grapheme and a kind of font (normal, bold, italic). **Colours never change it**, unless the app turns that on. When some are missing, the function changes nothing and answers `BLK_NEEDS_WIDTHS` with the list; the app gives them in one batch and calls again. The core never calls the app for them. A job uses the ones already known | The core has no fonts, and a call per character is forbidden by P6. Otherwise lines would wrap again when colours arrive. Kerning is left out, and a ligature must be as wide as its letters. Monaco leaves this to the browser, so there is no oracle: it goes to `docs/DIVERGENCES.md` |
| D9 | **Assertions stay on in every mode.** A failure calls a handler of the app and then the program stops. The handler can read the last snapshot of each document, to save it in another file | A library must not corrupt its host in silence, nor lose what a person wrote. The app must say that this copy may be damaged |
| D10 | **CMake is the main build**, plus a thin `build.zig` for gpuzi | C users expect it, and a new Zig version cannot stop the library |
| D11 | **Monarch is the main source of tokens**, and runs inside the core. The state of each line is kept for the whole file, and the tokens only near what is seen. **One language inside another is part of the design from the start**: the state is a stack that says which language it is in. tree-sitter is optional, up to a size. The app can also give tokens (`blk_editor_tokens_set`). No TextMate | It goes line by line, so it can answer inside a key, and it says the same as Monaco. Of the 83 grammars of `monaco-editor`, 10 hold other languages inside, such as HTML and Markdown |
| D12 | **LSP without input or output**: bytes in, bytes out | It works over a process, or over the WebSocket of atomis |
| D13 | **The letters of a person are never normalized.** Only valid UTF-8 is kept; when loading, the app chooses between refusing a bad file and replacing what is wrong with U+FFFD. Cursors move by grapheme (UAX #29), so combined letters and joined emoji are one step | Normalizing would change the file without asking. Monaco has its own table of graphemes: each difference goes to `docs/DIVERGENCES.md` |
| D14 | **The core gives what a screen reader needs**: the text around the cursor, the selection, the line, and what each edit added or removed. The app speaks to the system | Monaco supports screen readers, and adding it later touches every command |
| D15 | **`edit` is written from the first day against two interfaces**: a projection, which at first changes nothing, and a source of tokens. A command decides with the tokens of the text **as it is now**, and Monarch brings the line up to date inside it, with a limit of steps. If that is not enough, it answers `BLK_NEEDS_TOKENS` with the line. The app runs more steps and continues, or asks to go on without tokens. **It never waits for tree-sitter nor uses its answer** | In Monaco the cursor moves in coordinates of the view, and closing pairs, Enter and indentation ask for tokens. The same keys must write the same text, so what is missing is never decided in silence. What the app chooses is saved in recordings |
| D16 | **Offsets take 32 bits inside and 64 in the API.** A document has 4 GiB at most | Nodes are smaller, tree-sitter also uses 32, and the API does not break if that changes |
| D17 | **One regex engine, and it is ours**: for the language rules, for Monarch, and for what a person searches, with lookahead, lookbehind, backreferences and `\p{…}`. It tries options with an explicit stack, and marks the places that already failed. That is usually linear, but **nobody promises it: what is promised is a limit of steps for the whole line**. Until December 22 find was going to use PCRE2, and the owner preferred no dependency ([0012](docs/adr/0012-find-with-our-engine.md)) | Backreferences cannot be done in linear time, and the rules of Ruby, HTML and LaTeX in VS Code use them. In HTML they compare the name of a tag, so the pattern cannot become a list. What differs from JavaScript goes to `docs/DIVERGENCES.md` |
| D18 | **tree-sitter is a private copy, with its names prefixed** | Its allocator is one for the whole process. This way an app that already uses tree-sitter keeps its own |
| D19 | **Inside there is only `\n`.** When loading, `\r\n`, `\r` and mixed files become `\n`. The document remembers its kind, the one of the majority, and saving writes it back. The app is told if the file was mixed | Monaco also counts the three as line breaks and leaves one kind for each file. The tree gets simpler, and a mixed file is saved with one kind, as VS Code does |
| D20 | **Version 1.0 is for Linux with gcc and clang, and for WASM.** The rest of the code avoids what MSVC lacks, but nobody promises it | Those are the apps that exist. MSVC and macOS wait for somebody who needs them |
| D21 | **The core receives commands, not keys.** The app turns keys into commands. Only the `vim` module receives keys | Shortcuts depend on the app and on the system |
| D22 | **An edit of several documents** has a group number that the app gives. Each document undoes its part, and the app asks the others | In Monaco this lives outside the editor, in its undo service. A rename through LSP needs it, so undo has it from phase 1 |
| D23 | **SIMD with the vector extensions of gcc and clang**, only inside `base`, and each function beside a simple version that must give the same | Opening a file counts lines and checks UTF-8 byte by byte. libeditor does the same in Zig, and it also works in WASM |
| D24 | **Languages without a grammar in Monaco have their own**: JSON, Zig, TOML, Make and CMake. The one of Zig comes from atomis | Monaco colours JSON with its own scanner, so that one can be compared. The others have no oracle, and the ledger says so |

### Rules of the API

Taken from libghostty-vt: 0 is success and errors are negative; option structs start with their size;
unknown keys return "not supported"; `NULL` asks how much room is needed; the layout of every struct is
exported as JSON. Every function documents owner, lifetime, allocation and thread. What is not stable yet
sits behind `#define BLK_UNSTABLE`.

- **Render state:** what a frame returns belongs to the view. It stays valid and unchanged until the next
  render of that view or until the view is destroyed, even if the text changes meanwhile.
- **Binary compatibility:** versions 0.x may break it, and the change log says how to migrate. From 1.0 on,
  structs only grow at the end and the value of a constant is never used again. CI compares the JSON of the
  layout with the one of the last version. Versions for each symbol are not needed before 1.0.

### Memory and threads

This contract becomes the first decision record, **before E2**, because it can change the tree.

| Question | Answer |
| --- | --- |
| Who may call what | One thread at a time writes in a document. Any thread may read a snapshot |
| Which objects it covers | All of them: documents, views, language registry, compiled patterns and LSP clients. Each one is created with its limits and does not allocate afterwards |
| What a snapshot sees | It never changes. References are counted with atomics |
| What a snapshot holds | At most one copy of each node, made the first time that the node changes, and the old text that was alive when it was taken |
| How undo keeps what was deleted | It points to the text, without copying it. So text and undo share their room, and deleting a whole file costs almost nothing |
| What memory can be recovered | Only the text that nobody points to: the current version, undo, redo and the snapshots |
| Releasing a snapshot in another thread | It goes into a queue without locks. The writer takes a few nodes back in each edit, with a limit |
| Allocators that are not thread-safe | They work: only the thread of the writer calls the allocator |
| `blk_doc_reserve` with live snapshots | It adds blocks and never moves the ones in use |
| Room to recover memory | It is reserved apart, inside the 1.5×, and no edit may use it. Forgetting undo frees nothing until the recovery runs, so a key that needs room runs some of its steps first |
| A command that answers `BLK_NEEDS_TOKENS` | It is atomic: nothing changed, and the app calls it again |
| A sequence that answers it: a macro, the `.` of Vim, or a paste with indentation | It stays open where it was, with the groups of undo that Monaco makes for it, because the next tokens are those of the text in the middle. Until it ends, the document only accepts continuing or cancelling, and cancelling undoes all of it |
| Destroying a document with live snapshots or jobs | It is refused with `BLK_BUSY`. The app cancels or finishes them first |
| Cancelling a job | An atomic flag that `run` looks at every fixed number of steps. Its memory returns when `run` ends |
| A job that finishes late | `publish` compares versions, and then maps the result or drops it |
| A snapshot that is never released while a person types | At 75% the app is told which snapshot is the oldest, so it cancels that job. If it does not, the room ends and **the edit is refused** with `BLK_SNAPSHOT_HOLDS_MEMORY`. The text stays intact. Nobody can take a snapshot away from a thread that is reading it |
| First touch of the memory | The system clears each page the first time it is used. It is the allocator of the app that decides when, and the core does not touch pages before. Benchmarks say which one they used |

**The core has no clock, so it never promises time.** Every budget is a number of steps. Benchmarks say how long
they take, and that is where the milliseconds of this plan are checked.

### What happens at each limit

| Limit | What happens |
| --- | --- |
| Text and undo | **A key** forgets the oldest steps of undo, and the answer says so. It is only refused when that is not enough: a snapshot that nobody released holds the memory (`BLK_SNAPSHOT_HOLDS_MEMORY`), or the text alone fills the document because the app did nothing after the warning of 75% (`BLK_LIMIT_REACHED`). **Anything larger** that does not fit is refused, nothing is forgotten, and the answer says how many bytes are missing. The app reserves and tries again, or allows forgetting undo |
| Number of steps of undo | The oldest ones are forgotten |
| Snapshots | The next one is refused |
| Tokens, decorations, folds and hints | What does not fit is not added, and the answer says how many are missing. The text does not notice |
| Cursors | The extra ones are not added, and the answer says so |
| Steps of Monarch inside a command | `BLK_NEEDS_TOKENS`. Section "Memory and threads" says what happens to a command and to a sequence |
| Widths of letters | The cache has a fixed size. A letter without room is as wide as a monospaced one, and each frame that has it says so, so the app forgets the ones that are not seen. A frame can never ask for ever |
| Steps of the patterns in one line | Monarch leaves that line without colours, the next one goes on from the same state, and a counter tells the app. A language rule counts as no match |
| Patterns that Monarch makes while it colours | Raw strings in C++ and Rust need one for each delimiter, and more than 20 grammars do something similar. They live in a cache of fixed size, and the oldest one leaves |
| Memory of tree-sitter | Its block is dropped. The document keeps the colours it had, which move with the text, and Monarch replaces them. **If a key filled it, it is tried once more from zero**, without the old tree, as the owner decided on December 22. After that it is not tried again in each key: only when the app asks, or when the file has half the size |
| A message of LSP that is too long | It is dropped, and its request ends with an error |

## 5. TigerStyle from the first commit

TigerStyle puts safety first, then performance, then developer experience. It was written for Zig, so this
section says what each rule means in C. `docs/STYLE.md` will hold the details, and starts from gpuzi's.
Code that arrives without following it does not enter `main`, not even for a while: zero technical debt.

### Memory

This is the rule that shapes the design most.

- **Nothing is allocated after an object is created** [T1]. The app gives a limit for
  each thing apart: text with its undo, snapshots, tokens, decorations, folds, hints and cursors. A function
  tells how much memory they need. One that is full does not take room from the others.
- **A full document refuses the edit and stays as it was.** It warns the app at 75%, so that the app calls
  `blk_doc_reserve` between two events. The table of limits in section 4 is the only rule about when a key or a
  larger edit is refused [T2].
- Tree nodes, snapshots and jobs live in pools inside that block. A snapshot released in another thread goes
  into a queue, and the writer takes it back.
- **Written exception: tree-sitter**, which allocates when it wants. It gets a block that the writer reserves
  before the parse, and it guarantees less than the core: if the block runs out, **its finer colours are lost
  and the text never is**. E7 must show that this is possible.

### Checked by a tool

`tools/tidy.c` and the compilers enforce these. Each rule has a sample that breaks it and must fail.

| Rule | Checked with |
| --- | --- |
| 100 columns and 4 spaces [T3] | `clang-format` |
| Functions of at most 70 lines [T4] | `clang-tidy` |
| No recursion, direct or indirect [T5] | `clang-tidy` over a build that joins every file in one. It does not see calls through function pointers, as in D11 and D15: those only go down a layer, and a person checks it |
| The strictest warnings [T6] | `-Weverything` in clang, with a written list of what is turned off; gcc too. They are errors only in our CI, with the version of the compiler fixed, so a new clang breaks nobody |
| No variable-length arrays, `alloca`, `goto`, `setjmp` or `malloc` [T7]. If E7 needs `setjmp`, it is allowed in one file | Compiler and `tidy` |
| `uint32_t` and `uint64_t`, as D16 says; `size_t` only to call `base` [T8] | `tidy` |
| No ignored result: every function that can fail returns `blk_result` [T9] | `clang-tidy` |
| `BK_ASSERT`, never `assert` from libc, and two per function on average in each file [T10] | `tidy` |
| `snake_case` names, and braces unless the `if` fits on one line [T11] | `clang-tidy`, `tidy` |
| Only the dependencies on the list, pinned by hash, each one with its license in the inventory [T12] | `tidy` |
| No clock, files, threads or random numbers in the core [T13] | `tidy` looks at the includes, and `symbols` at what the library needs once it is built: four functions that copy and compare memory |

### Checked in review

- **Assertions** cover arguments, results and invariants, what is expected and what is not. They come in pairs:
  the same property in two different places. `BK_ASSERT(a && b)` becomes two. Sizes and relations between
  constants use `_Static_assert` [T14].
- **Every loop has a limit** that can be pointed at. Work over a whole file goes in steps, with a budget of
  steps and not of time [T15].
- **Control flow stays in the parent** function, and the ones it calls compute without branching on state [T16].
- **Names** have no abbreviations, and units go last: `latency_us_max`, `offset_bytes` [T17].
- **An index, a count and a size are different things.** Inside the core, a byte offset and a UTF-16 offset are
  different struct types, so mixing them does not compile [T18].
- **An options struct** when two arguments of the same type could be swapped. Callbacks go last [T19].
- **Comments and commits say why**, in full sentences [T20].
- **A sketch before the code**: memory, bandwidth and latency on one page, in `docs/budgets/` [T21].

### Assertion or error

| Situation | What happens |
| --- | --- |
| An invariant of ours is broken | `BK_ASSERT` |
| The app breaks the contract, such as using a document from two threads | `BK_ASSERT`, with a message that says what was wrong |
| A position, pattern, file or server reply is not valid | An error code |
| A limit is reached | `BLK_LIMIT_REACHED`, and nothing changes |
| Tokens or widths are missing | `BLK_NEEDS_TOKENS` or `BLK_NEEDS_WIDTHS`: it is normal, and the app calls again |
| A result arrives for an old version | It is mapped or dropped: it is normal |

An assertion leaves a hot loop only with a measurement and a comment in place.

### Where C asks for a decision

- **Tools are written in C**, not in scripts. TigerBeetle uses one language for everything, and here it is C.
  The exception is **everything that reads Monaco**, which is JavaScript: the oracle, the list of its tests and
  the one that turns its grammars into data.
- **That has a cost:** the generators of Unicode tables of libeditor are in Zig and must be written again, and
  the ledgers need a small JSON reader, which the `lsp` module uses later.
- **Dependencies are a closed list:** tree-sitter with its grammars, in its optional module.
  The core itself has none. The grammars of Monarch are data.
- **`defer` does not exist.** With T1 there is almost nothing to release: a function checks everything first,
  and then changes the state without being able to fail.

## 6. How Monaco is ported

Monaco has about 74,000 lines of common logic and 55,000 for the browser. Its tests are the specification:
about 1,970 in `test` and 1,100 in `contrib`, counted by searching for calls to `test(`.

1. **Pin.** Always with the 40 characters, because GitHub does not open the short form of the first one. Moving
   the pin is a task of its own.
   - VS Code: `efda38e70c05a91a89e6d8261990aa2463b935bd`
   - `monaco-editor`, for the grammars: the package 0.57.0 of npm. Phase 0 used it, and a package never changes. Before,
     the plan said the commit `0418f2436ebd5e7af507e42d78d060091d3d8b80`, which nobody has used
2. **Ledger.** `parity/ledger.json` has one row per feature, option and test: where it is in Monaco, where it
   is here, its tests, and one state among *pending*, *ported*, *different*, *own*, *app*, *after 1.0* and *skipped* (a `test.skip`
   of Monaco, with its reason). CI fails if
   a row of a closed phase is missing or pending. **Moving a row to *after 1.0* needs the approval of the
   owner**, with its date and reason in the row. It also covers what the editor uses from outside
   `src/vs/editor`: the undo service, the fuzzy filter of completion, the diff of `base/common` that ghost text uses, and the
   graphemes. The old algorithm of the diff editor (`legacy`) is out, as the owner decided on December 22. [G-L]
3. **Oracle.** A tool runs Monaco, feeds it random sessions and saves what it answers as JSON, **with the tokens
   of each line**. The C tests give the core those same tokens, so a difference in editing is never
   confused with one in Monarch, which has its own tests. They replay without Node or a browser. This finds what
   ported tests miss; libeditor did the same for Vim with Neovim.
4. **Tests are recorded, not translated.** The helpers of Monaco's tests are changed to save what each one does
   and expects, and the C tests read that. **After each step the whole state is saved**, and not only what the
   test looks at. What cannot be recorded is written by hand, and the ledger says so.
5. **Every area has its sessions.** Besides text, cursor and view, the oracle records folds, brackets, guides,
   find, the order of completion and diff. The generator **avoids the cases that are known to differ**, and each
   of those has its own test. Ignoring them when comparing could hide a real error.
6. **Behaviour, not shape.** Monaco uses recursion (its bracket tree, for example), long functions and memory
   on demand. The C code gives the same answers with an explicit stack, a depth limit and 70 lines at most.
7. **Credit.** `THIRD_PARTY_NOTICES.md` is the inventory: every file ported from Monaco, every grammar with its
   queries, every dependency and every table, with license and version. Zed's editor is GPL: its ideas are
   studied and its code is not copied.

### The 42 features with logic in the core

| Phase | Features of `contrib` |
| --- | --- |
| 2b · Editing (18) | anchorSelect, caretOperations, clipboard, comment, cursorUndo, dnd, editorState, inPlaceReplace, indentation, insertFinalNewLine, lineSelection, linesOperations, linkedEditing, multicursor, snippet, unusualLineTerminators, wordOperations, wordPartOperations |
| 3 · View (1) | longLinesHelper |
| 4 · Language (11) | bracketMatching, colorPicker, folding, links, sectionHeaders, semanticTokens, smartSelect, stickyScroll, tokenization, unicodeHighlighter, wordHighlighter |
| 5a · Find (1) | find |
| 5b · Completion and hints (11) | codeAction, codelens, documentSymbols, format, gotoError, gotoSymbol, inlayHints, inlineCompletions, parameterHints, rename, suggest |

`inlineCompletions` is the largest, with 16,000 lines. Version 1.0 takes only its ghost text. Of the other 18
features, 16 belong to the app and 2 do not apply. `stickyScroll` starts in phase 4 with folds and indentation, as
Monaco does when there are no symbols, and phase 5b adds the symbols.

### What complete LSP means

`parity/lsp.json` is generated from the official list of version 3.18, which has 95 methods: 69 requests and 26
notifications. Each row has the method, the capability that announces it, its state, its tests, and which of
the three layers does the work: core, `lsp` module or app. It follows the same rule as the ledger: a row only
leaves version 1.0 with the approval of the owner.

| Group | Includes |
| --- | --- |
| Life cycle | Start, capabilities, shutdown, exit, and starting again with the documents that were open |
| Text | Opening, full and incremental changes, saving, closing, and edits before saving |
| Navigation | Definition, declaration, type, implementation, references, symbols, hierarchy of calls and of types |
| Editing | Rename, formatting, code actions, edits of the workspace, linked editing |
| Help | Completion, hover, signatures, inline completion |
| Diagnostics | Sent by the server, asked by the client, and of the whole workspace |
| Decoration | Semantic tokens with deltas, hints, code lens, colours, links, folds, inline values |
| Protocol | Cancelling, progress, dynamic registration, messages, settings, files and folders |

Launching and stopping the server is work of the app. The 4 methods of notebooks are in 1.0 too: on December
23, 2026 the owner chose to leave none of the 95 for later (O9). In libeditor, the hierarchies, code lens,
asking for diagnostics and dynamic registration do not exist, so there is no design to start from.

## 7. Phase 0: experiments

Throwaway code in a `phase-0` branch. What stays is a decision record for each one. **The criteria are fixed
here, before measuring.** Comparisons with libeditor run on the same machine, with its cases and its data.

**Critical** means that a failure can stop the project. The order is the one of the table. E3 and E8 go first
because their answer changes the cost of everything else. **E7 and E6 wait until just before phase 4**, because
nothing needs them earlier.

This code never enters `main`, so it does not follow all of section 5. It keeps what is being measured: fixed
memory [T1] [T2], assertions [T10] [T14] and limits in every loop [T15].

| Experiment | Priority | Question | Accepted if |
| --- | --- | --- | --- |
| **E3 oracle** | High | Can Monaco run without a person, answer the same twice, and save its own tests as data? | 1,000 random sessions of text, cursor and view, with their tokens, recorded and repeated with the same result. **At least 80% of the tests of text buffer and cursor are recorded without writing them by hand**, with a table for each suite. First in Node, and if not, in Chromium without a window, as VS Code runs its own tests |
| **E8 gpuzi** | High | Can gpuzi show coloured code today, with one text for each colour? | An outside package shows 60 rows with 10 colours each, invented and without our core, and scrolls them inside the 1 ms of gpuzi. If not, the answer is the list of what gpuzi must change |
| **E2 text in C** | Critical | Does the piece tree on a shared B+ tree work fast inside memory of a fixed size? | **Speed**, at 100 MiB, in each corpus and with assertions on: a key ≤ 1 µs p50 and ≤ 5 µs p99; with a snapshot held ≤ 2 µs and ≤ 10 µs; while memory is recovered ≤ 4 µs and ≤ 10 µs; finding a line or a UTF-16 position ≤ 2 µs p99; opening ≤ 200 ms. **Memory:** nothing allocated after opening, and ≤ 1.5× the text plus 1 MiB reserved in total, for a session of 200,000 edits with its undo or **two complete recoveries, one with a live snapshot**, whichever is longer. Deleting the whole file and undoing it works with the room full. Replacing in the whole file needs about 2×, so it is refused with the bytes that are missing, and works after `reserve`. An empty document takes ≤ 64 KiB, and 1,000 documents of 4 KiB take ≤ 100 MiB. **10 million keys that write and delete, with text and undo full, are never refused.** A snapshot never released plus typing ends as section 4 says. No failures with ASan, UBSan and TSan. **Apart, a report compares it with libeditor**, and what takes more than 1.25× is explained |
| **E1 projection** | Critical | Can folds, injected text, zones and wrapping live in one structure? | With 100,000 lines, 10,000 folds, 10,000 hints, 1,000 zones and **letters of different widths**, a key plus 60 rows costs ≤ 100 µs p99 and ≤ 2× the same without them. Moving the cursor up and down and turning a click into a place cost ≤ 20 µs p99. **Wrapping for the first time, or changing the width, the font or the tab, shows the first frame in ≤ 1 ms p99 at 100 MiB.** The rest is done in steps, with estimated heights, and what is on screen does not move. 1 million random edits equal a naive model; nothing allocated after creation. The wrapped line of 10 MiB is measured apart, for a key and for a change of width, to set its goals |
| **E4 regex and Monarch** | High | Is our engine enough, and fast enough, for the language rules and for Monarch? | It accepts every pattern of the 56 language files and of **the 83 grammars**, also the ones made while colouring and the ones with backreferences. It agrees with V8 on them, has a limit of steps for hostile input, and builds for WASM. **Monarch gives the same tokens as Monaco** in a corpus of three languages: TypeScript, HTML with others inside, and C++ with raw strings. **Speed, in each one:** ≥ 10 MiB/s, a line of up to 1,000 letters in ≤ 100 µs p99, and 100 MiB complete in ≤ 10 s. The state of the lines takes ≤ 0.25× the text, and nothing is allocated while colouring. Apart, a table says what find and the transforms of snippets need, and PCRE2 works inside a fixed block |
| **E5 API** | High | Is the header comfortable from other languages? | The same small program in C, Zig 0.17.1 and Rust; a `wasm32` module with no imports |
| **E7 tree-sitter** | High | Can it run out of memory without harming anybody? | With 64 MiB, the text of 14 bytes that reached 17 GB in libeditor leaves the process alive, the text, the undo and the old colours intact, and another document working. Two documents parse in two threads. An app with its own tree-sitter does not notice ours. If it is asked to **pause**, it stops within the 100 operations between two checks and later continues where it was; if it **runs out**, the block is dropped and it starts from zero when the rule of section 4 allows. WASM, where `setjmp` may not exist, is answered apart. The queries of the grammars use regex too (`#match?`), and our engine must accept them. It also sets the largest file for each language |
| **E6 Monaco** | High | How fast is Monaco with the same data, and how much memory does it take? | Reproducible table with the protocol of section 10, with the limits of Monaco for large files on and off: open, key, 10,000 decorations, scroll, and memory with everything on |

**E2 tries two designs to recover the memory of deleted text.** The tree only adds, so typing and deleting fills it
even if the document does not grow.

| Design | How | What we know |
| --- | --- | --- |
| All at once, as in libeditor | When 25% is garbage, all the live text moves little by little to new blocks, and then the old ones are freed | It needs up to 2.25× the text. Meanwhile a key costs 2.2 to 2.9 µs p50 and 5 to 8 µs p99 |
| Block by block | Each block counts its live bytes. The emptiest one is moved and freed, when no older snapshot remains | It should need a few spare blocks. Nobody has measured it |

A file of 100 MiB would reserve about 225 MiB with the first one and 151 MiB with the goal. What undo points to
cannot be recovered in either of them. The two ways to share the tree (D4) are compared only with the first
design, so E2 builds three versions and not four.

**E1 tries two designs:** one layer per feature, as in Zed, and one projection per line with summaries, closer
to Monaco.

**E7 starts from a measurement:** with 19× to 25× the text, 64 MiB are enough for files of about 3 MiB.

**E7 tries one idea first:** each document gives tree-sitter one block of memory. If it fills up, the parse is
abandoned and the whole block is dropped, with every tree inside. The private copy keeps one current block for each
thread. Every grammar must be compiled with `TREE_SITTER_REUSE_ALLOCATOR`, or its memory would escape the limit.

**E8 stays small:** keyboard, input methods, scroll and clipping already work in the text field of gpuzi.

| Result | Action |
| --- | --- |
| The criteria of E3, E8, E2, E1, E4 and E5 are met | Phase 1 |
| The criteria of E7 and E6 are met | Phase 4 |
| A critical one fails for a known cause | Redesign and repeat, **twice at most** |
| E2 still fails in speed | Return to the owner: the reason to write it in C must be weighed again |
| E2 only fails in what it reserves | Return to the owner: accept up to 2.25×, or allow the text to allocate (O10) |
| E1 still fails | Return to the owner: smaller limits, or folds and zones without injected text |
| E3 fails, also in Chromium | The tests are ported by hand, and G2.2 changes to a fixed set recorded with a person |
| E3 records less than 80% | Return to the owner with the number of tests to write by hand, before phase 1 |
| E7 fails | tree-sitter waits until after 1.0, or the app runs it in another process. Colours come from Monarch either way |
| E6 fails | Phase 4 can start, but nobody says that this is faster until it is measured |
| E5 fails | The header changes and the experiment is repeated before phase 1 |
| E4 fails in what it accepts | Language rules and Monarch use PCRE2 too, and the module stops being optional |
| E4 fails in speed | Return to the owner: a smaller size limit for Monarch, or colours only near what is seen |
| E8 fails | The list goes to the plan of gpuzi. Phases 1 to 5 do not wait |

### Results of phase 0

The criteria were not changed after measuring. E7 was done on December 22, and E6 waits until just
before phase 4, as planned.

| Experiment | Result | Record |
| --- | --- | --- |
| E3 | Passes | [0002](docs/adr/0002-recorded-tests-of-monaco.md) |
| E8 | Passes: 0.71 ms p99 at worst, of 1 ms. There is a list for gpuzi | [0005](docs/adr/0005-coloured-code-in-gpuzi.md) |
| E2 | Passes recovering block by block. One figure of 12 went over its limit once, and did not in five more runs | [0004](docs/adr/0004-recover-memory-block-by-block.md) |
| E1 | Passes with one projection | [0003](docs/adr/0003-view-as-spans-of-lines.md) |
| E4 | Passes, with the grammars of monaco-editor 0.57.0 and not the pinned ones. Our engine is not always linear, so on December 19 the owner changed D17 to a limit of steps for each line | [0006](docs/adr/0006-own-patterns-and-monarch.md) |
| E5 | Passes, with four changes to the rules of the API | [0007](docs/adr/0007-header-from-other-languages.md) |
| E7 | Passes, with a patch of some 80 lines in tree-sitter. The largest file is from 1.5 to 2.25 MiB by language, and not 3 | [0010](docs/adr/0010-tree-sitter-in-a-block.md) |

## 8. Phases and versions

No dates. A phase closes when its criteria pass, its rows in the ledger are complete, and a page explains it
with an example to play with. Before each one, its sketch is written [T21]. T1 to T21 apply in every phase.

| Phase | Delivers | Closes when |
| --- | --- | --- |
| **1 · Text → 0.1** | Base, CI, piece tree, snapshots, positions, undo, anchors, literal search, Unicode, public header | Monaco's tests for the text buffer, edits and undo pass [G1.1]; goals of section 10 for text [G1.2]; 12 hours of fuzzing without failures [G1.3]; an outside C project installs and uses it [G1.4]; `tidy` passes, and each of its samples fails [G1.5]; nothing is allocated after opening [G1.6] |
| **2a · Rules and Monarch → 0.2** | Our regex engine, Monarch, rules per language | The same tokens as Monaco in 11 languages: C, C++, Zig, Rust, Go, JavaScript, TypeScript, Python, HTML, Markdown and JSON [G2.3]; hostile patterns and texts end at their limit of steps [G2.4]; the speed of E4 in all of them [G2.6] |
| **2b · Editing → 0.3** | Cursors, typing, auto-closing, commands, snippets, the interfaces of projection and tokens, and a terminal example without wrapping, in one C file | Monaco's cursor tests without wrapping or folds pass, or are listed as different [G2.1]; 100,000 recorded sessions of that kind equal Monaco [G2.2]; a command or a sequence that answered `BLK_NEEDS_TOKENS` writes, when it continues, the same text as with every token ready, and cancelling a sequence leaves the text as it was [G2.5]; the owner opens, edits and saves a coloured file in the terminal example [G2.7] |
| **3 · View → 0.4** | Projection, decorations, scroll, rows, dirty rows, and the terminal example with wrapping | The frame meets its goals [G3.1]; patching the rows equals rebuilding them over 10 million random steps [G3.2]; **the owner edits real files with the terminal example for a week** [G3.3]; a simulated screen reader hears the right text after every command [G3.4]; the rest of the cursor tests and 100,000 sessions with wrapping, folds and hints equal Monaco [G3.5]; **a coloured file is seen with real fonts**: in gpuzi if E8 passes, or else in a small graphic example [G3.6] |
| **4 · Language → 0.5** | E7 and E6 first. Tokens of the whole file, tree-sitter as an option, bracket tree, folds, indentation, guides, sticky scroll, semantic tokens | tree-sitter colours the 8 languages up to its size, and a table says where it disagrees with Monarch about comments and strings [G4.1]; a key in a file of 52,000 lines with all of it on stays ≤ 1 ms p99 [G4.2]; the terminal example shows colours and folds [G4.3]; the goals against Monaco are met [G4.4]; the sessions of folds, brackets and guides equal Monaco [G4.5] |
| **5a · Find and diff → 0.6** | Find and replace, with our own regex engine, and diff | Monaco's 58 diff fixtures pass [G5.1]; the sessions of find and replace equal Monaco [G5.4] |
| **5b · Completion and hints → 0.7** | Models of completion, hints, ghost text, code actions, rename and symbols, filled by the app | With the same proposals, the order and what is inserted equal Monaco [G5.5]; an edit of several documents is undone in all of them [G5.6] |
| **5c · LSP → 0.8** | The `lsp` module | Every row of `lsp.json` for 1.0 passes its tests against a simulated server [G5.2]; what zls, clangd and rust-analyzer offer also works against them [G5.3] |
| **6 · gpuzi → 0.9** | `gpuzi-code`: keyboard, mouse, selection, IME, completion, hover, find | The owner edits this project with it for a week [G6.1]; ≤ 1 ms p99 of CPU in the core per frame [G6.2] |
| **7 · Vim and atomis → 0.10** | `vim` module; `atomis-native` moves from libeditor | The 22,376 Vim cases pass, with known exceptions listed [G7.1]; the 196 checks of `atomis-native` pass [G7.2]; two weeks of real use with the new core, and libeditor one option away [G7.3] |
| **8 · 1.0** | The rest of the 83 grammars, WASM package, documentation, stable API | The inventory is complete: no row is missing or pending [G8.1]; two versions in a row without breaking the API [G8.2]; two real apps in use [G8.3]; **100% of what was promised for 1.0 passes its tests** [G8.4] |
| **9 · Before 1.0 too** | The four features of `docs/FUTURE.md`, with the rest of the AI suggestions of Monaco | Complete parity: no row says *after 1.0* [G9.1] |

### Where each phase is

On December 25, 2026. A version number comes out when all the phases before it are closed.

| Phase | State | What it waits for |
| --- | --- | --- |
| 1, 2a | Closed | |
| 2b | **Closed by the owner on December 23, 2026** | Nothing. The owner took the use by hand of `docs/by-hand.md` for G2.7 |
| 3 | **Closed by the owner on December 23, 2026**, with five goals of speed not met: `docs/benchmarks/phase-3.md` | Nothing. The owner took the use by hand of `docs/by-hand.md` for G3.3, and not a week of a person |
| 4 | **Closed by the owner on December 23, 2026**, with one goal of section 10 not met: tree-sitter takes from 13 to 53 ms at p95 after a key in C, and not 5 | Nothing. tree-sitter is optional, and Monarch is the one by default |
| 5a, 5b, 5c | Closed on December 23, 2026: their criteria pass. Version 0.8 has all of them | Nothing |
| 6 | The editor is written: `examples/window/`, over gpuzi | G6.1, a week of the owner with it. G6.2 is met: `docs/benchmarks/phase-6.md` |
| 7 | Started: Vim, in `modules/vim/` and in `examples/window/` | G7.1 to G7.3 |
| 8 | Started: the package for the web, the guide of `docs/guide/`, and a review of the API (`docs/api-1.0.md`), with the eight helpers that it asked for (ADR 0020) | Phases 6 and 7, what the owner takes of the review, and the owner |
| 9 | Started on December 25, 2026. The rest of the AI suggestions of Monaco is done: an edit away from the cursor is shown in the nine ways of Monaco, with no difference in 8,426 recorded answers, and `examples/window` uses it (`docs/budgets/next-edit.md`, ADR 0019). Editing together is done: `modules/together/`, with its goals in `docs/budgets/together.md` (ADR 0018). Text from right to left is done in the core, in the suggested edits, in the web package and in `examples/window`, with one goal of speed not met yet: the first frame in Hebrew when the app measures each letter (`docs/budgets/bidi.md`, ADR 0016). Files larger than memory are done as a window: `modules/large/` opens, edits, undoes, saves, finds and deletes in a file of any size with an ordinary document of 1 MiB, with one goal of speed not met, counting lines (`docs/budgets/large.md`, ADR 0017) | Nothing of the four features. The borrowed text, step 9 of ADR 0017, is apart |

What was measured for each criterion of phases 2b to 5c is in `docs/criteria.md`.

### What gpuzi needs first

This work belongs to the gpuzi repository. Its version 0.4.0 has what phase 6 waited for: several styles in one text, and
layers for popups. The window joins its public pieces, and starts the language servers by itself: a thread waits for what each one says.

What it still lacks, and what the window does meanwhile:

| Lacks | Meanwhile |
| --- | --- |
| Notice of a scroll | The sticky lines may be late while the bar is dragged |
| The place of the mouse when no button is down | There are boxes that nobody sees over the names, for the help and the links |
| How many clicks came together | The window counts them |
| A text that says its direction | Each text from right to left starts with U+200F and U+202E, which are not painted |
| Asking before the window closes | What was not saved is kept, and is there the next time |
| Keys that are not a shortcut | Each key of Vim with Control needs an action of its own, and the ones that are not in the list do nothing |

## 9. How it is tested

| What | When |
| --- | --- |
| Ported tests of Monaco and recorded sessions | Every change |
| ASan and UBSan; a 32-bit build; every limit empty, exact and exceeded; creation with each allocation failing | Every change |
| Each structure against a slow and simple model, with fixed seeds | Every change |
| `tidy`, `clang-format`, `clang-tidy` and the strictest warnings of clang and gcc | Every change |
| **Simulator**, as the VOPR of TigerBeetle: one seed drives keys, commands, late replies of a server, snapshots, colours that arrive late and full limits, including one that is never released while somebody types. A failure prints its seed and is cut down to the shortest case | Fixed seeds every change, random ones in a night of `cmake -P cmake/night.cmake`, in the computer of the owner and not on GitHub |
| TSan with a thread that reads snapshots while another edits | Every change |
| MemorySanitizer, which sees reads of memory that nobody wrote. It replaces valgrind, which does not understand our arenas | Every change |
| libFuzzer on text, commands, regex, snippets and LSP; random seeds | Ten seconds in each change, and eight minutes of each one in a night. Only in the computer of the owner, as chosen on December 25, 2026: GitHub runs none |
| Benchmarks against the saved results | Before closing a phase |

- **Memory of this machine:** every test and benchmark runs with a limit (`systemd-run -p MemoryMax=4G`). A
  test of libeditor without one exhausted the memory and closed the session.
- **Comparing with a rebuild is not enough**, because both share code. The naive models are written apart, and
  faults are injected to see that they are caught.

## 10. Performance goals

### Against ourselves

They apply on the Ryzen 5 5600X of this machine. The figures of libeditor are geometric means of six kinds of
text. **The goal applies to each kind**, so that a bad one cannot hide in the mean.

A goal is a limit that a person would notice, or almost, and it can stop a phase. **Being as fast as libeditor is
a report and not a limit**, because it runs without the checks that stay on here. What takes more than 1.25× its
time is explained in writing.

| Measure | *libeditor* today | Goal |
| --- | --- | --- |
| Key in text and undo, 100 MiB | 272 ns p50, 1.84 µs p99 (270 to 280 ns and 1.83 to 1.85 µs by kind) | ≤ 1 µs p50, ≤ 5 µs p99 |
| Key while memory is recovered | 2.2 to 2.9 µs p50, 5 to 8 µs p99 | ≤ 4 µs p50, ≤ 10 µs p99 |
| Key plus frame, 120 × 60 | 23 to 29 µs p50, 28 to 33 µs p99, without folds or hints | What E1 measures plus 15%, and never above 100 µs p99 |
| Key in a wrapped line of 10 MiB | 233 µs p50, 248 µs p99 | What E1 measures plus 15%, and never above 310 µs p99 |
| Change of width at 100 MiB, first frame | 0.20 ms p50, and 0.29 ms with widths from the app | ≤ 1 ms p99 |
| The same in one line of 10 MiB | 32 ms | What E1 measures plus 15% |
| Open 100 MiB | 77 ms | ≤ 200 ms |
| Memory in use after opening | 1.03× the text | ≤ 1.05× |
| Memory reserved for text and undo | Up to 2.25× while it recovers, and undo apart | ≤ 1.5× the text plus 1 MiB in a session of edits. Replacing in the whole file asks for more |
| Memory of everything on, 1 and 10 MiB | Not measured | Less than Monaco in E6, with and without tree-sitter |
| Allocations after creation | 0.1 per key | 0 |
| Matching bracket | Grows with the distance | Logarithmic |
| Key with every feature on, 52,000 lines | Not measured | ≤ 1 ms p99 |
| Features in large files | Not measured | All of them up to 100 MiB with Monarch. tree-sitter only up to the size that E7 sets |
| Work left for later, in the thread of the app | Not measured | The number of steps by default takes ≤ 500 µs per frame |
| tree-sitter up to date after a key in C, in another thread | 3.4 ms p95 at 1 MiB | ≤ 5 ms p95 at 1 MiB. **Not met:** 13 to 53 ms with real code, and the owner closed phase 4 so |
| Monarch in a line of up to 1,000 letters | Does not apply | ≤ 100 µs p99 |
| Monarch in a whole file of 100 MiB | Does not apply | ≤ 10 s, in steps |
| Text in two directions, when it is on | Does not apply | The runs of a row of 120 letters in ≤ 10 µs p50, and a key with its frame in Hebrew in ≤ 100 µs p99. When it is off, a frame runs less than 5% more instructions. `docs/budgets/bidi.md` |
| File of 10 GB, in a window | Does not apply | First screen ≤ 5 ms, a jump ≤ 2 ms and a slide ≤ 1 ms at p99 without the disk, and ≤ 64 MiB of memory. `docs/budgets/large.md` |
| Editing together, when it is on | Does not apply | A key ≤ 1 µs more at p50 and ≤ 5 µs at p99. Joining 10,000 edits with 10,000 of one's own in ≤ 50 ms. `docs/budgets/together.md` |

The figures of a frame go from less to more: E1 is the view alone (100 µs), and G4.2 and G6.2 are the whole core
with every feature on (1 ms).

### Against Monaco

The owner asked for better performance than Monaco, so it is a goal and not a hope [G4.4].

- **No scenario of E6 is slower** than Monaco, at p50 or p99.
- **Opening, a key and a scroll step are at least 2× faster** at p99 in the file of 52,000 lines. The owner
  confirmed the 2× on December 22, 2026, before E6 ran (O8).
- The same functions are on in both, and only the model and the view are counted. Painting is measured apart.
- Until E6 exists, nobody can say that this is faster. On December 23, 2026 it ran with the file of 52,000 lines: both goals are
  met there (`docs/benchmarks/phase-4-monaco.md`). The other texts have not run.

### Protocol

1. **Build:** the one that is shipped, with assertions on. Compiler, version and flags are saved.
2. **Runs:** five for each variant, in alternating order, pinned to one core, after a warm-up. Monaco gets time
   for its compiler to settle.
3. **Data:** the six kinds of text of libeditor (code, Chinese, emoji, CRLF, one huge line, short lines) at 1, 10
   and 100 MiB, new and after 50,000 edits. Seeds and operations are in the repository.
4. **What is saved:** p50, p95, p99 and maximum for each kind, and memory in use, at its peak, reserved and held
   by old versions.
5. **Regression:** more than 15% at p50 or 25% at p99, in any kind and repeated, does not close a phase. Under
   15% is noise on this machine.
6. **libeditor is measured again** the same day, and not copied from its documents.
7. **Recovering memory is forced and saved apart**, because a mean over a whole session hides it.
8. **Monaco turns functions off by itself**: the tokens of a file above 20 MB or 300,000 lines, and the drawing of
   a line after 10,000 letters. They are options, so E6 measures with them on and off. A table never compares
   our complete work with Monaco doing less, without saying so. The sessions of parity use files below those
   limits.
9. The results in which we lose are published too.

## 11. Risks

| Risk | Early sign | Response |
| --- | --- | --- |
| Effort spent again on what libeditor already does | Phase 3 closes with less than libeditor offers | Reuse its designs and data; the owner reviews after phases 0 and 3 |
| Phase 0 grows without end | More than 6 experiments before phase 1, or one that asks for what a phase already asks | Nothing is added to it without removing something |
| The projection is too complex | E1, or repeated failures of G3.2 | No phase 4 until it passes |
| C corrupts memory in silence | Failures only in a long run of the fuzzers | Sanitizers from the first commit, checked indexes, little pointer arithmetic |
| Reserving at the start takes too much for many open files | E2 | Smaller limits by default, and `blk_doc_reserve` when the app sees the warning |
| Recovering block by block does not work | E2 | Return to the owner with the cost of each option (O10) |
| Monarch colours are poorer than those of tree-sitter | The owner does not like them in G3.3 | tree-sitter for small files, and semantic tokens of LSP on top |
| Everything rests on our regex engine | E4, in what it accepts or in speed | The table of section 7 |
| Few tests of Monaco can be saved as data | E3 | The owner decides how many are written by hand, before phase 1 |
| Our engine and JavaScript disagree in find | What V8 answers, over random patterns and texts | Each difference in `docs/DIVERGENCES.md`, with its test |
| A person types and the document is full | The simulator sees a key refused for a reason that is not in section 4 | The rule of section 4, with its room for recovery apart |
| Parity never ends | Rows without a state | The ledger and the list of what waits until after 1.0 |
| Monaco keeps changing | The pin is a year old | Move it once per version at most |
| gpuzi is not ready for phase 6 | E8 returns a long list | Phases 1 to 5 use the terminal example and do not wait |
| Two cores to maintain | Fixes repeated in both | libeditor only gets fixes, until the owner decides about it (O7) |
| Parity closes on paper | Many rows move to *after 1.0* near the end | Each move needs the owner, and G8.4 counts tests, not states |
| A grammar never finishes a text | The 14 bytes of E7 | A budget of work and a block of memory for each document |

## 12. First changes

The harness came first, on December 19, because it does not depend on any experiment: CMake, clang and gcc,
sanitizers, `docs/STYLE.md`, `tidy` with its failing samples, and the part of `base` that the rest stands on:
assertions and an arena that is sealed after creation. The random generator lives with the tests. There was a pool
too. It went because nobody used it: each list of free places needs something of its own (`docs/MEMORY.md`).

After phase 0:

1. Repository: license (O3), notices, `build.zig`, and the rule of `tidy` for dependencies [T12].
2. `base`: what E2 asks for, and creation with each allocation failing.
3. The tree that E2 leaves, with its naive model and its fuzzer.
4. Unicode tables and their generator.
5. Piece tree and snapshots, with the benchmarks of libeditor.
6. Positions, undo and anchors.
7. Both ledgers, Monaco and LSP, and the first tests ported from Monaco.
8. Public header, struct layout as JSON, and the outside project that uses it.

## 13. Open decisions

| # | Decision | Proposal | Needed before |
| --- | --- | --- | --- |
| O1 | Start phase 0 | First the contract of memory, threads and limits as a decision record, then E3, E8, E2, E1, E4 and E5. E3 needs the whole VS Code, its dependencies and a test Chromium | Now |
| O2 | Name and prefix | **Decided on December 20, 2026: Blinky, with `blk_`** | First public header |
| O3 | License | **Decided on December 20, 2026: MIT**, with Microsoft's MIT notice for what is ported | First commit |
| O4 | Who writes the code | The assistant writes and explains each phase, as in gpuzi | Phase 0 |
| O5 | Regex engine | Ours for everything. On December 19 it was going to be PCRE2 for find, and on December 22 the owner chose no dependency | Done |
| O11 | Source of colours and line endings | Monarch first, and `\n` inside (D11, D19). Accepted on December 19 | Done |
| O6 | Replacing Monaco in the web version of atomis | Not before 1.0; decide with the WASM package of phase 8 | Phase 8 |
| O7 | What happens to libeditor | Decide after G7.3, with the experience of real use | End of phase 7 |
| O8 | How much faster than Monaco | **Decided on December 22, 2026: 2× at p99 in opening, a key and scroll**, in the file of 52,000 lines, and no scenario slower. Monaco was not measured yet | Done |
| O9 | Notebooks of LSP after 1.0 | **Decided on December 23, 2026: no, they are done in phase 5c.** The proposal was to wait, because none of the planned apps has them | Done |
| O12 | Where the sources of tree-sitter live | **Decided on December 23, 2026: compressed, in this repository**, so that it builds without downloading anything | Done |
| O13 | What waits until after 1.0 | **Decided again on December 25, 2026:** nothing. The four features of `docs/FUTURE.md`, which waited since December 23, are done before too. 1.0 comes out when the owner trusts it after using it | Done |
| O10 | What to do if 1.5× the text is not enough | Only if E2 fails in that. The 1.5× is a proposal without a measurement behind | After E2 |

## 14. What nobody has checked

- Figures of libeditor in this plan come from its documents. E2 measured its buffer again, in record 0004.
- libeditor was measured with Zig 0.16, which turns off automatic vectorization. C may win there for a reason
  that has nothing to do with the design.
- The test counts are a text search, not a run. The research says 181 options and a quick count gives 179;
  the ledger will settle it.
- Whether the names of tree-sitter and its grammars can be prefixed without changing their code. That is E7.
- Whether tree-sitter can be abandoned in the middle of a parse without leaving anything broken, and whether
  that is possible in WASM. That is E7.
- **Tried for this version:** with gcc and clang, `-ffreestanding` stops `memcpy` from calling itself, and
  `clang-tidy` finds recursion between two files once they are joined in one.
- **Measured for this version:** the memory of tree-sitter 0.27.0. Only two texts were used, repeated up to 10
  MiB, and the one in C had syntax errors.
- Whether the grammars of our own for Zig, TOML, Make and CMake classify well: Monaco has none to compare with.
- **The first frame of libeditor after a change of width was measured with text of code.** With folds, hints and
  zones nobody has measured it.
- The limits of E1, E2 and E4 are proposals. If one is not realistic, it returns to the owner with the data.
- Five outside reviews led to versions 1.2 to 1.6. Nobody has reviewed this one, and what is left to know needs
  code and not another review.
