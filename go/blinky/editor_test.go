package blinky_test

import (
	"errors"
	"slices"
	"strings"
	"testing"

	"github.com/Osmait/blinky/go/blinky"
)

// written is a text with an editor over it. Both are closed at the end of the test.
func written(t *testing.T, text, language string) (*blinky.Document, *blinky.Editor) {
	t.Helper()
	options := blinky.Options{}
	if language != "" {
		found, isThere := blinky.FindLanguage(language)
		if !isThere {
			t.Fatalf("there is no %s", language)
		}
		options.Language = found
	}
	document := must(blinky.NewDocument(text, options))(t)
	editor := must(blinky.NewEditor(document))(t)
	t.Cleanup(func() {
		if err := errors.Join(editor.Close(), document.Close()); err != nil && !errors.Is(err, blinky.ErrClosed) {
			t.Error(err)
		}
	})
	return document, editor
}

func must[T any](value T, err error) func(t *testing.T) T {
	return func(t *testing.T) T {
		t.Helper()
		if err != nil {
			t.Fatal(err)
		}
		return value
	}
}

func same[T comparable](t *testing.T, given, wanted T) {
	t.Helper()
	if given != wanted {
		t.Errorf("it is %#v, and not %#v", given, wanted)
	}
}

func fine(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}

func TestTypesAndUndoes(t *testing.T) {
	document, editor := written(t, "one\n", "")
	same(t, must(editor.Do(blinky.DoUndo))(t), false)
	must(editor.Type("a"))(t)
	same(t, document.Text(), "aone\n")
	same(t, document.CanUndo() && !document.CanRedo(), true)
	same(t, must(editor.Do(blinky.DoUndo))(t), true)
	same(t, document.Text(), "one\n")
	same(t, must(editor.Do(blinky.DoRedo))(t), true)
	same(t, editor.Selection(), blinky.At(1))
	same(t, len(editor.Selections()), 1)
}

func TestSettings(t *testing.T) {
	document, editor := written(t, "", "swift")
	must(editor.Type("f("))(t)
	same(t, document.Text(), "f()")
	settings := editor.Settings()
	same(t, settings.NoPairs || settings.Tabs || settings.TabSize != 4, false)
	settings.NoPairs, settings.ReadOnly = true, true
	fine(t, editor.SetSettings(settings))
	same(t, editor.Settings().NoPairs && editor.Settings().ReadOnly, true)
	same(t, must(editor.Type("x"))(t), false)
	fine(t, editor.SetSettings(blinky.Settings{}))
	same(t, editor.Settings().ReadOnly || editor.Settings().NoPairs, false)

	_, other := written(t, "a\n\tb\n\t\tc\n", "")
	same(t, other.Settings().Tabs, true)
}

func TestCommandsHaveWhatTheyNeed(t *testing.T) {
	document, editor := written(t, "some words here", "")
	must(editor.Run(blinky.Command{Do: blinky.DoWordRight, Words: blinky.WordEnd, Selecting: true}))(t)
	same(t, editor.Selection(), blinky.Selection{Anchor: 0, Cursor: 4})
	must(editor.Run(blinky.Command{Do: blinky.DoCase, Case: blinky.UpperCase}))(t)
	same(t, document.Text(), "SOME words here")
	fine(t, editor.Select(blinky.At(3)))
	must(editor.Run(blinky.Command{Do: blinky.DoRight, Count: 3}))(t)
	same(t, editor.Selection(), blinky.At(6))
	word, isThere := editor.WordAt(6)
	same(t, isThere && word == blinky.Range{Start: 5, End: 10}, true)
	_, err := editor.Run(blinky.Command{Do: blinky.DoRight, Count: -1})
	same(t, err, error(blinky.ErrInvalid))
}

func TestEachCursorPastesItsText(t *testing.T) {
	document, editor := written(t, "a\nb", "")
	fine(t, editor.Select(blinky.At(0), blinky.At(2)))
	must(editor.Run(blinky.Command{Do: blinky.DoPaste, Text: "1\n2", Texts: []string{"1", "2"}}))(t)
	same(t, document.Text(), "1a\n2b")
	fine(t, editor.Select(blinky.Selection{Anchor: 0, Cursor: 2}))
	same(t, slices.Equal(editor.Copied(), []blinky.Copied{{Text: "1a"}}), true)
	fine(t, editor.Select(blinky.At(0)))
	same(t, slices.Equal(editor.Copied(), []blinky.Copied{{Text: "1a\n", IsLine: true}}), true)
	same(t, editor.Select(), error(blinky.ErrInvalid))
	same(t, editor.Select(blinky.At(-1)), error(blinky.ErrInvalid))
}

func TestEditsInAnyOrder(t *testing.T) {
	document, editor := written(t, "one two", "")
	must(editor.Edit(blinky.Edit{Range: blinky.Range{Start: 4, End: 7}, Text: "2"},
		blinky.Edit{Range: blinky.Range{Start: 0, End: 3}, Text: "1"}))(t)
	same(t, document.Text(), "1 2")
	must(editor.Do(blinky.DoUndo))(t)
	same(t, document.Text(), "one two")
}

func TestFolds(t *testing.T) {
	_, editor := written(t, "func f() {\n    a()\n    b()\n}\n", "swift")
	for !editor.Rest() {
	}
	at := func(line int) string {
		isFolded, isThere := editor.FoldAt(line)
		return map[[2]bool]string{{false, true}: "open", {true, true}: "folded"}[[2]bool{isFolded, isThere}]
	}
	same(t, at(0)+at(1), "open")
	same(t, must(editor.ToggleFold(0))(t), true)
	same(t, at(0), "folded")
	must(editor.UnfoldAll())(t)
	same(t, at(0), "open")
	must(editor.FoldAll())(t)
	same(t, at(0), "folded")
}

func TestFindsAndReplaces(t *testing.T) {
	document, editor := written(t, "a cat, a Cat, a dog", "")
	finder := must(blinky.NewFinder(editor))(t)
	defer finder.Close()
	same(t, finder.Current(), -1)
	fine(t, finder.Search("cat", "cow", 0))
	finder.Finish()
	same(t, finder.Count(), 2)
	same(t, finder.IsSearching() || finder.IsPatternWrong(), false)
	match, isThere := finder.Match(1)
	same(t, isThere && match == blinky.Range{Start: 9, End: 12}, true)
	_, isThere = finder.Match(2)
	same(t, isThere, false)
	must(finder.Next())(t)
	same(t, editor.Selection().Range(), blinky.Range{Start: 2, End: 5})
	must(finder.ReplaceAll())(t)
	same(t, document.Text(), "a cow, a cow, a dog")
	must(editor.Do(blinky.DoUndo))(t)
	same(t, document.Text(), "a cat, a Cat, a dog")
	fine(t, finder.Search("dog", "", 0))
	for finder.IsSearching() {
		editor.Rest()
	}
	same(t, finder.Count(), 1)
	fine(t, finder.Search("(", "", blinky.FindRegex))
	same(t, finder.IsPatternWrong(), true)
}

func TestPlacesAreCounted(t *testing.T) {
	document, _ := written(t, "one\naé😀b\n", "")
	same(t, document.Len(), 13)
	same(t, document.Lines(), 3)
	line, _ := document.Line(1)
	same(t, must(document.TextIn(line))(t), "aé😀b")
	_, isThere := document.Line(3)
	same(t, isThere, false)
	same(t, must(document.Place(11))(t), blinky.Place{Byte: 11, Line: 1, Rune: 7, Unit: 8})
	same(t, must(document.PositionOf(11, blinky.UTF16))(t), blinky.Position{Line: 1, Column: 4})
	same(t, must(document.PositionOf(11, blinky.UTF32))(t), blinky.Position{Line: 1, Column: 3})
	same(t, must(document.ByteOf(blinky.Position{Line: 1, Column: 4}, blinky.UTF16))(t), 11)
	same(t, must(document.ByteOf(blinky.Position{Line: 9}, blinky.UTF8))(t), 13)
}

func TestWhatIsWrongIsAnError(t *testing.T) {
	document, _ := written(t, "é", "")
	for name, given := range map[string]error{
		"inside of a letter": func() error { _, err := document.Place(1); return err }(),
		"below zero":         func() error { _, err := document.Place(-1); return err }(),
		"a half":             func() error { _, err := document.TextIn(blinky.Range{Start: 1, End: 2}); return err }(),
		"past the end":       func() error { _, err := document.TextIn(blinky.Range{Start: 0, End: 9}); return err }(),
		"backwards":          func() error { _, err := document.TextIn(blinky.Range{Start: 2, End: 0}); return err }(),
		"an edit":            func() error { _, err := document.Edit(blinky.Edit{Range: blinky.Range{Start: 0, End: 9}}); return err }(),
	} {
		if !errors.Is(given, blinky.ErrInvalid) {
			t.Errorf("%s: %v", name, given)
		}
	}
	same(t, document.Text(), "é")
	same(t, blinky.ErrBusy.Error(), "blinky: something else uses it")
}

func TestAFileIsAsItWas(t *testing.T) {
	file := "\xEF\xBB\xBFa\r\nb\r\n"
	document := must(blinky.OpenDocument([]byte(file), blinky.Options{}))(t)
	defer document.Close()
	same(t, document.Text(), "a\nb\n")
	same(t, document.Newline(), blinky.CRLF)
	same(t, string(must(document.FileBytes())(t)), file)
	fine(t, document.SetNewline(blinky.LF))
	same(t, string(must(document.FileBytes())(t)), "\xEF\xBB\xBFa\nb\n")
	same(t, document.ReplacedInvalid(), false)
	broken := must(blinky.OpenDocument([]byte{'a', 0xFF}, blinky.Options{}))(t)
	defer broken.Close()
	same(t, broken.ReplacedInvalid(), true)
}

func TestEditsAreOneStep(t *testing.T) {
	document, _ := written(t, "one two", "")
	saved := document.Content()
	must(document.Edit(blinky.Edit{Range: blinky.Range{Start: 0, End: 3}, Text: "1"},
		blinky.Edit{Range: blinky.Range{Start: 4, End: 7}, Text: "2"}))(t)
	same(t, document.Text(), "1 2")
	// The last one of the text is the first one that was made.
	same(t, len(document.Changes()), 2)
	same(t, document.Changes()[0].NewEnd.Byte, 5)
	same(t, must(document.Undo())(t), true)
	same(t, document.Content(), saved)
	same(t, must(document.Undo())(t), false)
	same(t, must(document.Redo())(t), true)
	same(t, document.Text(), "1 2")
}

func TestItGrows(t *testing.T) {
	document, _ := written(t, "", "")
	long := strings.Repeat("a line of some letters\n", 1000)
	for range 200 {
		must(document.Edit(blinky.Edit{Text: long}))(t)
	}
	same(t, document.Len(), 200*len(long))
}

func TestMarksFollowTheirText(t *testing.T) {
	document, _ := written(t, "one two", "")
	mark := must(document.Mark(blinky.Mark{Range: blinky.Range{Start: 4, End: 7}, Look: 5, Owner: 1}))(t)
	must(document.Edit(blinky.Edit{Text: "a "}))(t)
	of, _ := document.MarkRange(mark)
	same(t, of, blinky.Range{Start: 6, End: 9})
	same(t, document.RemoveMark(mark), true)
	same(t, document.RemoveMark(mark), false)
	other := must(document.Mark(blinky.Mark{Range: blinky.Range{Start: 0, End: 1}, Owner: 2}))(t)
	document.RemoveMarks(2)
	_, isThere := document.MarkRange(other)
	same(t, isThere, false)
}

func TestSearches(t *testing.T) {
	document, _ := written(t, "cat Cat concat", "")
	same(t, len(must(document.Search("cat", 0))(t)), 2)
	same(t, len(must(document.Search("cat", blinky.IgnoreCase))(t)), 3)
	same(t, len(must(document.Search("cat", blinky.IgnoreCase|blinky.WholeWords))(t)), 2)
}

func TestLanguages(t *testing.T) {
	cpp, _ := blinky.FindLanguage("C++")
	same(t, cpp.String(), "cpp")
	_, isThere := blinky.FindLanguage("no such")
	same(t, isThere, false)
	golang, _ := blinky.LanguageOfFile("a/b.go", "")
	same(t, golang.String(), "go")
	shell, _ := blinky.LanguageOfFile("run", "#!/bin/sh\r\necho")
	same(t, shell.String(), "shell")
	same(t, blinky.Plain.String(), "plaintext")
	document, _ := written(t, "a", "go")
	same(t, document.Language(), golang)
	fine(t, document.SetLanguage(blinky.Plain))
	same(t, document.Language(), blinky.Plain)
}

func TestTheCommandsAreTheOnesOfTheHeader(t *testing.T) {
	same(t, blinky.DoMoveTo, 0)
	same(t, blinky.DoCase, 69)
}
