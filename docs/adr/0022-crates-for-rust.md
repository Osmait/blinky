# 0022: Two crates for Rust, one with the declarations and one that cannot be used wrong

- Status: accepted on December 31, 2026
- Follows: ADR 0007, which tried the header from Rust with 45 lines written by hand
- Code: `rust/`, `tools/rust/`, `cmake/rust.cmake`

## Context

An app in Rust had to build the library by itself, write the declarations that it needed, and be careful with pointers, sizes and the order
in which things are destroyed. It should add one dependency and type a letter.

ADR 0007 left three things decided: results are numbers and not an `enum`, a frame is a borrow of its view, and destroying a
document can be refused, so it cannot be a `Drop`.

## Decision

1. **Two crates in `rust/`.** `blinky-sys` has the raw declarations and compiles the C. `blinky` is safe and is over it. Their names are
   proposals: nobody asked the registry, and `publish = false` stays until the owner decides.
2. **The declarations are written by a tool in C**, `tools/rust`, from the headers: functions, structs, numbers and comments, and the list of
   grammars. The test `rust_declarations` fails when they are old. `bindgen` would be a dependency, and needs libclang. The tool only reads
   the C that our headers have, and stops at anything else. What it wrote is compared with the library: `blk_layout_json` says the size of
   each struct of `blinky.h` and the place of each field, and a test in Rust looks at all of them. The structs of the modules are not in that JSON:
   there the same test asks the compiler of C, with a `_Static_assert` for each size and each place.
3. **`build.rs` compiles the C**, with the crate `cc`, and needs only a compiler. **The owner approved `cc` on December 31, 2026, as the only
   dependency for building.** There is none when it runs. Without `cc` we would look for the compiler, its flags, the archiver and the target of
   a cross build by ourselves. The files are the ones of the folders and not a list: `tidy` already sees that each file of `src/` is in the build.
4. **The sources are in the crate through links.** Cargo only packs what is under the folder of the crate, so `rust/blinky-sys/c/` has a link to
   `src`, `include`, `grammars` and each module. `cargo package` puts the files in their place, git has one copy, and a dependency by `path` or by
   `git` reads the same. On Windows git may write a link as a small file: then `build.rs` reads the folders of the repository, two levels up.
5. **Features.** A language is `lang-c`, `lang-rust`, ..., and `all-languages` is all of them. A module is `vim`, `lsp`, `together` or `large`.
   What nobody asks for is not compiled. By default there is nothing but the core, which includes the comparison of two texts.
   **tree-sitter is not a feature**: its sources are in the repository as `.tar.xz`, with a patch that CMake applies, and a C compiler opens neither.
6. **The C is optimized also in a debug build of the app**, with `-O2`, unless the app says another level. Without it, typing in a long file is slow,
   and nobody debugs the core from there.

## The safe crate

| Type | What it owns | Between threads |
| --- | --- | --- |
| `Document` | The text, its undo, its colours, brackets, indentation and marks | Stays in its own |
| `Editor` | The cursors and the commands. It keeps its document alive | Stays |
| `View` | The rows on the screen. It keeps its editor alive | Stays |
| `Frame<'_>` | Nothing: it borrows its view, and the text may change meanwhile | Stays |
| `Snapshot` | The text as it was. It keeps the memory of its document alive | `Send` and `Sync` |

- **Nothing goes in the wrong order.** Each one counts who uses it, so an app drops them in any order, and what is under goes last. In C the program
  would stop.
- **`Document::close` is a function**, as ADR 0007 asks. It says `StillUsed` and gives the document back while an editor or a snapshot has it. Only
  dropping it is not an error: the memory goes with the last one that uses it, which may be a snapshot in another thread.
- **A frame lends its text and copies the names of its colours.** The header says that a name is valid until the next frame, and that may be of
  another view of the same document, which a borrow does not see.
- **What the core asks for is given inside**: more memory, the colours of some lines, the width of a letter. In C each app has that loop. The
  crate has the one of `web/`.
- **`NothingToDo` is not an error**: a command answers `Ok(false)`.
- **An error is `Result`.** What the core calls misuse stops the program, and safe code should not be able to do it.
- **The rest has its raw pointer.** `as_ptr` of each type gives it, for the functions of `blinky::sys`, with `unsafe`. The guide has the list of what has a safe
  face.

Places are bytes of the text, `usize`, as in a `String`.

## What was left out

- An `Editor` that goes to another thread. The counts would have to be atomic, and all that is under one document would have to move together.
- `async`, and any terminal or window: the example draws with escapes and without other crates.
- Safe faces for proposals, language servers, Vim, several people, and files larger than memory.
- The compiler of Microsoft: the core needs one that knows the extensions of GCC, as `clang` or `gcc`. `build.rs` says so.

## When to look at this again

If a crate over this one needs something of the raw part to do what the guide does, it goes to the safe one.
