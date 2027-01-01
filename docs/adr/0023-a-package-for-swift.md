# 0023: A package for Swift

- Status: accepted on December 31, 2026
- Follows: ADR 0007, which tried the header from Swift, and ADR 0015, whose rule of the folders gets another language, and ADR 0025, the layer in C
  that the packages share
- Code: `Package.swift`, `swift/`, `bridge/`, `tools/names/`, `cmake/swift.cmake`, `cmake/check_swift.cmake`

## Context

An app in Swift could import `blinky.h` already, and then had to write the memory, the loop that gives colours and widths, and the
order in which things are destroyed. It should add one dependency and type a letter. Rust has the same (ADR 0022), and Go comes after
(ADR 0024).

## Decision

1. **`Package.swift` is in the root.** SwiftPM only installs from the address of a repository what has its manifest there. The rest is in `swift/`,
   `examples/swift/` and `tests/swift/`, and `tidy` refuses a `.swift` anywhere else (`script_language`), with samples.
2. **The C is compiled where it is.** The target `CBlinky` has the root as its folder and takes `src/`, `grammars/` and `bridge/`, so git has one copy
   and there are no links. Its headers are in `swift/CBlinky/include`, and only include the real ones. `rust/`, which does have links to the sources, is left
   out of each target: SwiftPM goes after them, and made libraries with nothing inside.
3. **Five files go through another one.** They add numbers with a point and need `-ffp-contract=off`. SwiftPM refuses a dependency with flags of its own,
   so `swift/CBlinky/exact.c` includes them after `#pragma STDC FP_CONTRACT OFF`. A test compares the list with the one of CMake.
4. **It is over `bridge/`**, the layer in C of ADR 0025 that Python, Kotlin and Go have too. Swift counts places in bytes, as its `utf8` view does, and says that
   any thread may call, one at a time.
5. **The commands are written by a tool in C**, `tools/names`, from the header, with their comments. `names_swift` fails when they are old. All the rest of the
   header, the compiler of Swift reads by itself, so there is nothing else to write.
6. **The product is `Blinky`**, with the words of the header and of the crate for Rust. `CBlinky` is the raw one, and `withUnsafePointer` of a document, an editor and a
   view gives its object. The modules are the products `CBlinkyVim`, `CBlinkyLsp`, `CBlinkyTogether` and `CBlinkyLarge`: raw, and only compiled if an app asks for them.
7. **No dependencies**, also for the tests: they use the `Testing` that comes with Swift.

## The classes

| Type | What it is | Between actors |
| --- | --- | --- |
| `Document`, `Editor`, `View`, `Finder` | Classes that keep what they are over | They stay in one |
| `Frame`, `Row`, `Piece` | Values, copied from the core | `Sendable` |
| `Snapshot` | A class whose text never changes | `Sendable` |

- **There is no `close`.** ARC ends an object with its last use, and each one keeps the one below, so BUSY and an app that forgets cannot be written.
- **A frame is copied.** Swift has no borrow that could last until the next call for a class, so the choice was a copy or a check in each read. It
  copies the arrays as they are, and makes a `String` only when somebody asks for it.
- **What asks the view about a row** says which one by a number that no other view has. If its letters are not on the screen any more, it is the error `.stale`.
- **Two threads at once stop the program**, with a message. The compiler of Swift 6 refuses it first; an app may say `@unchecked Sendable`, or be of Swift 5.
  An actor by itself was not chosen: each key would be `await`, and a view that paints is in the main one anyway.
- **Having nothing to do is `false`**, and all that fails throws `BlinkyError`, which the functions say with their type.

## How old

- **Swift 6.0**, for its language mode with strict concurrency, and for errors with a type. The tests need 6.2, which has the ones that expect the program to end.
- **macOS 12 and iOS 15**, the first ones where concurrency is in the system, and does not go inside of the app. Nothing newer is used: `aligned_alloc` is of macOS 10.15 and iOS 13.
- **Linux** with glibc. Not Windows: nobody has tried it, and the core needs a compiler with the extensions of GCC, which Swift has there.

## What was left out

- **A view of SwiftUI or AppKit.** It is what people will ask for next, and it needs a Mac to be tried.
- **Tree-sitter.** Its sources are `.tar.xz` files and a patch that CMake applies, and SwiftPM opens neither.
- **Comfortable faces** for completion, the difference, hints, snippets, sticky lines, the ruler, what a screen reader asks for, and the modules.
- **Traits, to choose languages.** They need tools of 6.1. All the 95 languages are always there.
- **Optimizing the C in a debug build.** It needs flags that a dependency may not have, so there it goes slower.

## How it is checked

`ctest -R swift` builds the package with SwiftPM and runs its tests, the example and the code of `docs/guide/swift.md`, and compiles two samples that have to be
refused. In the preset `check` the C has the address sanitizer. Without Swift it is skipped, and says so; in CI that is an error.

## When this is looked at again

- If Swift gets a borrow for what a class gives, a frame would not need a copy.
