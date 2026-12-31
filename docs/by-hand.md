# Used by hand

G2.7 and G3.3 ask the owner to use the terminal example with real files. On December 23, 2026 the owner asked Claude to do
it through a terminal that a program drives, with its keyboard and its mouse. This is what was done. It is not a week of use
by a person, and it does not say how it feels. The owner accepted it the same day for both criteria.

**Sessions, reading the screen after each step.** C with clangd, Rust with rust-analyzer, Zig with zls, TypeScript,
Python and Markdown. Typing, brackets, proposals, snippets, several cursors, find and replace, folds, wrapping, the
mouse, the wheel, a window of 12 columns by 4 rows, a file with CRLF, Chinese and joined emoji, and a C file of 6.4 MB.

**Changes of real repositories, done again by hand.** A script takes a file as it was before a commit, moves with the arrows,
selects, types and pastes until it is as after the commit, and compares what the example saved. In between it undoes and
does again, searches, folds everything, uses the mouse and copies. The last round had files that were not used before:

| | |
| --- | --- |
| Files, of six repositories | 300 |
| Equal to the commit | 300 |
| Changes in them | 1,415: 275 typed letter by letter, 1,098 pasted, the others only removed |
| Undone and done again | 459 |

**What it found**, each one with a test that failed before:

- The core stopped if the app read its folds between an edit and the next steps.
- Example: it saved over a file that nobody may write, and put a file in the place of a link.
- Example: Ctrl+R lost what was searched for.
- Example: Escape was lost if the next key came with it, and a key that came in two parts was typed as letters. A long paste
  in a slow terminal could end wrong.

Two fuzzers came out of it, as half of the public functions were in none: `features_fuzz`, with everything of an editor at
once, and `lists_fuzz`. They found two more places where the core stopped: a formatter after a paste with several
cursors, and a help of arguments that names one that is not there.

## The window

On December 24, 2026, Claude used `examples/window/` in a hidden desktop, with a program that moves the mouse and presses the
keys, and looked at pictures of it. A project had files of C, Go, Zig and Rust, each with its server: clangd, gopls, zls and
rust-analyzer. It is not the week of the owner that G6.1 asks for.

**What was done.** Typing, the mouse with two clicks and with drags, folds with their arrow, the tabs, the lists of files and
of symbols, find and replace all, sticky lines, help with a key and with the mouse, a rename, a format, the next problem and
its fix, references, saving one file and all of them. Then a C file of 155,040 lines: writing at its end and in its middle,
and commenting all of it at once and back.

**By chance.** `zig build test -Dsteps=40000 -Dseed=N` presses shortcuts, letters, compositions and the mouse over three files,
and at the end undoes everything and does it again. Six seeds, 240,000 steps, ended with the right text.

**What it found**, all of it in the example:

- The help under the mouse did not come until something else moved, and then did not change its words.
- After a jump far down, a key could wait for the colours of the whole file: 170 ms with 50,000 lines. It goes on without them
  now, as Monaco, and the colours come some milliseconds at a time.
- Commenting the 155,040 lines took 3.1 GB. The allocator of the window filled all that Blinky reserves. Now it takes 314 MB,
  with the window and the driver of the screen.
- The tests of the window did not make a repository of their own, so the first runs by chance wrote over files of this one.
  Each test has its own now, and the one by chance stops if a file is outside.

## The package for the web, from outside

On December 31, 2026, Claude made new projects, installed in each one the file of `npm pack` with `npm install`, without the network, and
opened them in Chromium 158. The tests of the repository do it too without a bundler, in node and in a worker: a bundler and
TypeScript would be dependencies, so these are by hand. The page and the script are the ones of [the guide](guide/page.md).

| With | The module | `@osmait/blinky/fast` |
| --- | --- | --- |
| Files as they are, with a server | Found | Found |
| Vite 8.4.2, its server and what it builds | Found | Found |
| Vite 7.3.1, what it builds | Found | Not tried |
| Vite 7.3.1, its server | Found with `optimizeDeps: { exclude: ["@osmait/blinky"] }`. Without it the error says what to do | The same |
| esbuild 0.28.2, bun 1.3.14 | Found if `blinky.wasm` is copied beside the script | Not tried |

All but esbuild and bun was done again, the same day, when its name became `@osmait/blinky`.

TypeScript 6.0.3 with `strict` and `exactOptionalPropertyTypes` takes the types, with `bundler` and with `nodenext`, and refuses an event and a
colour that do not exist.

`@osmait/blinky/react` was tried in the same way with React 19.3.1: the example of the guide with Vite 8.4.2, its server and what it builds, and its
types in both ways. Installing the package brings no React. Vite says that `"use client"` may be lost in what it builds: it is for who renders in
a server, and in a page nothing is wrong without it.

Nobody has tried webpack, Next, React 18, Firefox or Safari, a real telephone, or a screen reader that a person hears.

## The crates for Rust, from outside

On December 31, 2026, with Rust 1.96 on Linux, without the network and with nothing but the crate `cc` in the cache of cargo. A new project with `cargo new`,
the lines of `Cargo.toml` and the program of [the guide](guide/rust.md), as they are but for the address:

| How it takes the crate | What came out |
| --- | --- |
| By git, from a clone of this repository | It compiled in 20 seconds, and printed what the page says |
| By `path` | The same. A test does it each time |
| From what `cargo package` makes, both crates | They compile from what is packed. A test does it each time |

The tests of both crates were also run with the C and the Rust under AddressSanitizer, with leaks, and the ones of snapshots in other threads under
ThreadSanitizer. Miri cannot go into C. Nobody has tried Windows, macOS or an older Rust: the crates say 1.77.
