# 0025: A package for Python, over a layer that other languages share

- Status: accepted on December 31, 2026
- Follows: ADR 0007, which tried the header from other languages, and 0022, the crates for Rust
- Code: `python/`, `bridge/`, `tools/bindings/`, `cmake/python.cmake`, `cmake/bridge.cmake`

## Context

An app in Python had to build the shared library, write each struct for `ctypes`, and be careful with what it kept alive. It should
install one package and type a letter.

What makes it different from C or Rust: a place in a `str` counts letters and not bytes, a collector destroys things when it wants and in
the order that it wants, and each call costs a hundred times more.

## What was measured

A prototype of each kind over the same library, with Python 3.14, gcc `-O2`, in a computer with other work. The best of several times:

| | `ctypes` | Extension in C |
| --- | --- | --- |
| A frame of 60 rows of 200 columns, with 838 pieces and their colours | 0.571 ms | 0.108 ms |
| 10,000 keys, each one a call | 122 ms | 97 ms |
| Opening 10 MB of C++ | 4.7 ms | The same: it is one call |

Opening is all of the core, and a key nearly all. A frame is hundreds of small objects, and there it is five times.

## Decision

1. **An extension in C with the stable ABI**, `abi3`, from Python 3.11 on: one wheel for each system, for all the versions that come. `ctypes` was
   simpler to build, but it is slower where it is seen, and a mistake in a struct is a wrong read of memory in place of an error of the compiler.
2. **`bridge/` has what is the same in every language**, in C and over `blinky.h`, as an app: the loop of a command that asks for widths, colours or
   memory, how a document grows, folds, find, and what is below. `web/` had most of it, but with one global state and with doubles. Python,
   Swift (ADR 0023), Go (ADR 0024) and Kotlin (ADR 0026) have only a thin layer over it, and its tests run in C, with sanitizers, and with threads. Its names have
   the prefix of the core, `blk_bridge_`, because in Swift and in Go it is linked into the program of somebody else.
   - **Places** are the ones of a string of the language. The bridge turns them into bytes, and refuses one in the middle of a letter.
   - **Who may call** is said when a document opens: one thread, as in Python, where `adopt` takes it to another one; or any thread but one call at a time,
     for languages whose actors and goroutines go from one thread to another. Each call says it is in. Whoever is not one of them, or calls from inside
     of a function that measures letters, is refused, and never waits.
   - **What was forgotten** may be left by any thread and in any order. It is only marked, and goes in the next call of the document, or when nobody is left.
     Who measures may be in the middle of it, so the bridge says with `forget` when its memory can go.
3. **`blinky.raw` has all of the header**, with `ctypes`, written by a tool in C: `tools/bindings`. It opens the same file as the extension, so an app mixes
   both. The tests `bindings` and `python_raw` fail when it is old: the first one writes it again, and the second one compares each struct
   with `blk_layout_json`.
4. **The package builds itself**, with a backend of PEP 517 in `python/backend/`, of the standard library alone. Building needs a C compiler and nothing
   to download: neither `setuptools` nor CMake. The compiler has to know the extensions of GCC, as `gcc` and `clang` do. The one of Microsoft does not.
5. **The C is not copied in git.** The backend takes it from the repository, one level above `python/`, and puts it inside of the `sdist`, where it looks first. So `pip
   install` works from a clone, from `git+https://...#subdirectory=python`, from a wheel and from an `sdist`.
6. **All the languages, and the modules for Vim, language servers, large files and several people, go in the wheel**, as who installs one cannot choose. Who builds it can:
   `BLINKY_LANGUAGES=python,json` and `BLINKY_MODULES=vim`. The modules only have the raw face. tree-sitter is not there: its sources need CMake.

7. **Python is only in `python/` and `examples/python/`.** `tidy` refuses it elsewhere, as a tool of the repository is still in C.

## The places of a text

**A place is what `str` counts: code points.** `document.text[place]` is the letter there. So the usual mistake, giving to one what the other one
counted, cannot be written with the face of the package: it never says a byte. Who has bytes, or the units of UTF-16 of a language server, asks for the place:
`document.place_of_byte(12)`, `document.place(line, column, Encoding.UTF16)`. One in the middle of a letter is a `ValueError` and not the letter before it.

It costs something: a place of a text with letters of several bytes is looked for in its lines. If all of the text is ASCII, it is free.

A document has `\n` in each line break, as a file that `open` reads. So places are the ones of `document.text`, and not the ones of a string with `\r\n` that somebody gave.

## The types

| Type | What it is |
| --- | --- |
| `Document` | The text, its undo, its colours and its marks |
| `Editor` | The cursors, the commands, the folds and the find of a document |
| `View` | The rows of an editor that are on the screen. Each editor has one |
| `Frame`, `Row`, `Piece`, ... | Tuples with names, which are copies. They are good for ever |
| `Snapshot` | The text as it was, for any thread |

- **`close`, or `with`**, and else the collector. An object that is closed raises `Closed`. A document with something alive raises `Busy`.
- **Nothing to do is `False`** and not an error. What failed is an exception: `Error`, or the one that Python already has, as `ValueError` or `MemoryError`.
- **A row that is not on the screen any more** raises `Stale` when somebody asks a view about it.
- **Each object holds the one below it**, so nobody has to keep the document.
- The GIL stays taken in every call: they are short, and a document is of one thread.

## Wheels

One for each system and processor: `cp311-abi3-manylinux_2_28_x86_64` and its like. Here only the one of this computer was made, and that same file passes the tests in
Python 3.12, 3.13 and 3.14. For the others:

- **Linux**: in the images of `manylinux`, with `python -m build` or `uv build`, and then `auditwheel repair`, which gives the name.
- **macOS**: `ARCHFLAGS="-arch arm64 -arch x86_64"` and `MACOSX_DEPLOYMENT_TARGET=11.0`. The backend reads both.
- **Windows**: with `clang` from LLVM and the libraries of Visual Studio, or `gcc` from MinGW. `CC` chooses it.

Nothing does it alone: a workflow would come with the decision to publish.

## What was left out

- **`async`, `tkinter`, `Qt`.** The package paints nothing.
- **Python without the GIL.** There `abi3` does not exist before 3.15, and the wheel does not install. From the sources it is refused with a message.
- **Faces for proposals, language servers, Vim, comparing texts and several people.** They have the raw one.
- **The name.** `blinky` in the registry was not looked at. The proposal is `blinky-editor`, whose module is `blinky`.

## When this is looked at again

When somebody writes an app over `blinky.raw` for something that many apps need, it gets a face. When 3.15 is everywhere, `abi3t` gives the same without the GIL.
