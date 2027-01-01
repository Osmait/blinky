// An editor that types, undoes and prints a frame with its colours: `go run ./examples/go`.
package main

import (
	"fmt"
	"log"
	"strings"

	"github.com/Osmait/blinky/go/blinky"
)

var theme = map[string]string{"keyword": "35", "string": "32", "comment": "90", "number": "33", "type": "36"}

// colour is the one of a terminal for a name as "keyword.go", by its longest start that is in the theme.
func colour(name string) string {
	for name != "" {
		if found, isThere := theme[name]; isThere {
			return found
		}
		name = name[:max(strings.LastIndexByte(name, '.'), 0)]
	}
	return "39"
}

func show(title string, view *blinky.View) error {
	frame, err := view.Frame()
	if err != nil {
		return err
	}
	fmt.Printf("%s:\n", title)
	for _, row := range frame.Rows {
		number := " "
		if row.IsFirstOfLine {
			number = fmt.Sprint(row.Line + 1)
		}
		fmt.Printf(" %s  ", number)
		for _, piece := range row.Pieces {
			fmt.Printf("\x1b[%sm%s", colour(piece.Colour), piece.Text)
		}
		fmt.Println("\x1b[0m")
	}
	return nil
}

func run() error {
	golang, _ := blinky.FindLanguage("go")
	document, err := blinky.NewDocument("// A greeting.\nfunc hello() {\n}\n",
		blinky.Options{Language: golang})
	if err != nil {
		return err
	}
	defer document.Close()
	editor, err := blinky.NewEditor(document)
	if err != nil {
		return err
	}
	defer editor.Close()
	view, err := blinky.NewView(editor, blinky.Cells(60, 8))
	if err != nil {
		return err
	}
	defer view.Close()

	// The end of the second line, and then what a person would type.
	line, _ := document.Line(1)
	if err := editor.Select(blinky.At(line.End)); err != nil {
		return err
	}
	if _, err := editor.Type("\ncount := 2\nprintln(\"hello\", count"); err != nil {
		return err
	}
	if err := show("Typed", view); err != nil {
		return err
	}
	if _, err := editor.Do(blinky.DoUndo); err != nil {
		return err
	}
	return show("After one undo", view)
}

func main() {
	if err := run(); err != nil {
		log.Fatal(err)
	}
}
