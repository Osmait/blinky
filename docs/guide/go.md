# In an app of Go

`github.com/Osmait/blinky/go/blinky` is a package for Go 1.24 or later: a text, an editor over it, and the rows to paint. It paints nothing. It has no
dependencies, and `go build` compiles the C that it has inside, with cgo: it needs `gcc` or `clang`, as any package of Go with C.

## From nothing to an editor

```sh
mkdir hello && cd hello
go mod init hello
go get github.com/Osmait/blinky/go/blinky@main
```

There is no version with the package yet: until there is one, it is the branch `main`. This goes in `main.go`:

<!-- output
105 pixels
-->

```go
package main

import (
	"fmt"
	"log"

	"github.com/Osmait/blinky/go/blinky"
)

func run() error {
	golang, _ := blinky.FindLanguage("go")
	document, err := blinky.NewDocument("func hello() {\n}\n", blinky.Options{Language: golang})
	if err != nil {
		return err
	}
	defer document.Close()
	editor, err := blinky.NewEditor(document)
	if err != nil {
		return err
	}
	defer editor.Close()

	// The end of the first line, and then what a person would type.
	if err := editor.Select(blinky.At(14)); err != nil {
		return err
	}
	if _, err := editor.Type("\nprintln(\"hi\")"); err != nil {
		return err
	}

	view, err := blinky.NewView(editor, blinky.Cells(40, 10))
	if err != nil {
		return err
	}
	defer view.Close()
	frame, err := view.Frame()
	if err != nil {
		return err
	}
	for _, row := range frame.Rows {
		fmt.Print(row.Line+1, " ")
		for _, piece := range row.Pieces {
			fmt.Printf("%q<%s>", piece.Text, piece.Colour)
		}
		fmt.Println()
	}

	if _, err := editor.Do(blinky.DoUndo); err != nil {
		return err
	}
	fmt.Printf("After undo: %q\n", document.Text())
	return nil
}

func main() {
	if err := run(); err != nil {
		log.Fatal(err)
	}
}
```

`go run .` compiles all of it the first time, which takes about a minute, and prints what is on the screen, with the name of each colour:

```output
1 "func"<keyword.func.go>" "<>"hello"<identifier.go>"("<delimiter.parenthesis.go>")"<delimiter.parenthesis.go>" "<>"{"<delimiter.curly.go>
2 "\t"<>"println"<identifier.go>"("<delimiter.parenthesis.go>"\"hi\""<string.go>")"<delimiter.parenthesis.go>
3 "}"<delimiter.curly.go>
4 
After undo: "func hello() {\n\tprintln()\n}\n"
```

`Type` is what a person types: Enter indented, and `(` and `"` brought the other one. Undo goes back by words, as in Monaco. The names of the
colours are the ones of Monaco. A theme looks for the longest start that it knows: `keyword.go`, and then `keyword`.

## What there is

| Type | What it is |
| --- | --- |
| `Document` | A text with its undo, its language, its marks, and the bytes of its file |
| `Editor` | The cursors over a document. `Do` and `Run` do each command, `Type` and `Paste` write |
| `View` | A screen: `Frame`, the scroll, what is under the mouse, and where a cursor is |
| `Frame` | What is on it: rows, and in each one its pieces with their colour, its selections and its marks |
| `Finder` | The box to find and replace |
| `Snapshot` | A text as it was, for another goroutine |
| `Settings`, `Look` | How it writes, and how large the screen and the letters are |

Places are bytes of UTF-8, as in a `string`. `Place` and `PositionOf` give the others, as the ones of a language server. A command with something more is a
`Command`: `editor.Run(blinky.Command{Do: blinky.DoWordRight, Words: blinky.WordEnd, Selecting: true})`.

An error is a `blinky.Error`, as `blinky.ErrInvalid`, and `errors.Is` knows it. Having nothing to do is not one: `Do(DoUndo)` answers `false`. What has no
error to give, as `document.Text()`, panics if its object is closed.

## What cannot go wrong

- **`Close` gives the memory back at once**, and what is over something goes first: a document with an editor is `ErrBusy`, and nothing happened. After it, each
  call is `ErrClosed`. What nobody closes goes with the garbage collector, in any order.
- **A frame is a copy.** It stays as it is after the next key, and another goroutine may paint it. Only `view.Letters` and `view.LeftOf` ask about a row, and if its
  letters are not on the screen any more, that is `ErrStale`.
- **One goroutine at a time** has a document, with its editors and its views. An app keeps them in one goroutine, or puts a `sync.Mutex` around them. Two at once panic,
  and the memory is never wrong. What goes to another one is a `Snapshot`.
- **An editor has one view and one finder**: a second one is `ErrBusy`. Another view of the same text is another `Editor`.

## Letters of any width

In a window, the app measures. The function is asked once for each letter, and may not use the document nor its editors:

```go
// width is where an app asks its fonts.
func width(letter string, _ blinky.Font) float64 {
	if letter == "i" {
		return 3.5
	}
	return 7.5
}

func inAWindow(editor *blinky.Editor) error {
	view, err := blinky.NewMeasuredView(editor, blinky.Pixels(800, 600, 18, 7.5), width)
	if err != nil {
		return err
	}
	defer view.Close()
	frame, err := view.Frame()
	if err != nil {
		return err
	}
	fmt.Println(frame.Rows[0].Width, "pixels")
	return nil
}
```

<!-- go
func init() {
	document, err := blinky.NewDocument("func hello() {\n}\n", blinky.Options{})
	if err != nil {
		log.Fatal(err)
	}
	defer document.Close()
	editor, err := blinky.NewEditor(document)
	if err != nil {
		log.Fatal(err)
	}
	defer editor.Close()
	if err := inAWindow(editor); err != nil {
		log.Fatal(err)
	}
}
-->

`SetLook` is for another size of the window, and `Reveal(editor.Selection().Range(), blinky.RevealNearest)` goes where the cursor is after each key.

## The rest of Blinky

What the package does not have, as completion, the comparison of two texts, hints or snippets, is in `blinky.h`. `WithPointer` of a document, an editor or a view gives
the object of C, only until the function returns, to an app that has cgo of its own. [examples/go/raw](../../examples/go/raw/main.go) is a whole one. In another
module, the folder of the header is where Go left it:

```sh
CGO_CFLAGS="-I$(go list -m -f '{{.Dir}}' github.com/Osmait/blinky)/include" go build
```

With the raw functions the care is the one of C, which [the other pages](README.md) explain. The modules, as the one of Vim, and the colours by tree-sitter are not in the
package.

## The time and the size

The C is compiled once, and then Go keeps it. A program has some 7 MB more. `go mod vendor` takes the C too. As there is cgo, a program for another system needs a
compiler of C for it, as `CC="zig cc -target aarch64-linux-gnu"`.
