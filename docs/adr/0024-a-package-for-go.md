# 0024: A package for Go

- Status: accepted on December 31, 2026
- Follows: ADR 0023, the package for Swift, and ADR 0025, the layer in C that the packages share
- Code: `go.mod`, `sources.go`, `go/blinky/`, `examples/go/`, `cmake/go.cmake`, `cmake/check_go.cmake`

## Context

`go get` of the address of the repository should be all that an app in Go does. Three things of Go are in the way: a module only has what is below its `go.mod`,
cgo only compiles the C that is in the folder of the package, and `go mod vendor` leaves out every folder without a package.

## Decision

1. **`go.mod` is in the root**, so that the module has `src/`, `grammars/` and `bridge/` without a second copy. The module is `github.com/Osmait/blinky`, and an app imports
   `github.com/Osmait/blinky/go/blinky`, with the name `blinky`.
2. **The C is compiled through files that only include it**: `core.c`, `bridge.c` and one for each grammar, in `go/blinky/`. `cmake/check_go.cmake` writes them from the lists
   of CMake (the target `go_written`), and the test `go_lists` fails when they are old. The grammars are not in one file because all of them call their tables `text` and `numbers`.
   Their names end with `_grammar.c`: Go takes a file as `a_mips.c` as only for that computer.
3. **`sources.go` embeds the sources**, in a package that nobody else needs. `go mod vendor` takes the files that a package embeds, so the C comes too. As the variable has no name, the
   linker leaves it out of the program. It is also how Go knows that a file of C changed, because it does not look at what is included.
4. **It is over `bridge/`**, with places in bytes, and any goroutine may call, one at a time, because a goroutine goes from one thread to another.
5. **The commands are written by `tools/names`**, as for Swift. cgo reads the rest of the header.
6. **No dependencies**, neither to run nor for the tests, which use `testing`. They are beside the code, as Go has them, and not in `tests/`.

## How it goes wrong

| What an app does | What happens |
| --- | --- |
| Reads a frame after the next call | Nothing: it is a copy, and `Letters` of an old row is `ErrStale` |
| Uses an object after `Close` | `ErrClosed`, or a panic with it where there is no error to give |
| Closes a document with something alive | `ErrBusy`, and nothing happened |
| Forgets to close | The garbage collector does it, with `runtime.AddCleanup`, in any order |
| Uses a document from two goroutines at once | A panic, which says so |
| Uses the editor from the function that measures | The same panic, which goes through C and arrives to who called |

- **A panic and not a lock** for two goroutines at once: a lock would hide that one of them sees a text that the other one is changing. An app that wants it has `sync.Mutex`.
- **No pointer of Go stays in C.** What is given to a call is pinned until it returns. The function that measures is found by a number that only exists during a call, so one that
  keeps its own view does not keep both for ever. `GOEXPERIMENT=cgocheck2` is quiet.
- **`Finder` is of its editor.** Its end has to be inside of the document, which the garbage collector cannot be, so it leaves word and the next call does it.

## How old

Go 1.24, the first one with `runtime.AddCleanup`. A finalizer would not do it: a function that keeps its view makes a circle, and those never go.

## What was left out

- **The modules**: Vim, language servers, together and large files. Each one would be a package of its own that is joined with this one, as `examples/go/raw` is.
- **Tree-sitter**, for the reason of ADR 0023.
- **Comfortable faces** for the same parts as in Swift. `WithPointer` gives the objects of C, and `examples/go/raw` shows how an app calls the rest.
- **Choosing languages.** cgo has tags for it, and they would be 95.
- **A package without cgo.** It would be the module of WebAssembly with something that runs it, which is a dependency.
- **Smaller downloads.** The module is the whole repository, some 15 MB. A `go.mod` in `parity/` would leave its cases out.

## How it is checked

`go_plain` runs the tests, `go vet`, `gofmt`, both examples, and the code of `docs/guide/go.md` in a module of its own that takes everything from its `vendor`. `go_pointers`
is with `cgocheck2`. In the preset `check` it is `go_asan`, where the C has the address sanitizer, which also tells what nobody gave back, and in `tsan` it is `go_race`. Without Go
they are skipped, and say so; in CI that is an error.

## When this is looked at again

- If each grammar gets private names of its own, one file is enough for all of them.
