package blinky_test

import (
	"fmt"
	"strings"
	"testing"

	"github.com/Osmait/blinky/go/blinky"
)

func seen(t *testing.T, editor *blinky.Editor, columns, rows int) *blinky.View {
	t.Helper()
	view := must(blinky.NewView(editor, blinky.Cells(columns, rows)))(t)
	t.Cleanup(func() { _ = view.Close() })
	return view
}

func TestAFrameHasItsColours(t *testing.T) {
	_, editor := written(t, "let a = \"b\"\n", "swift")
	view := seen(t, editor, 20, 4)
	// The colours of the first one may take brackets out of a text, so it may be late.
	must(view.Frame())(t)
	frame := must(view.Frame())(t)
	same(t, frame.IsLate, false)
	same(t, len(frame.Rows), 2)
	row := frame.Rows[0]
	joined := ""
	for _, piece := range row.Pieces {
		joined += piece.Text
	}
	same(t, joined, "let a = \"b\"")
	same(t, row.Pieces[0].Text, "let")
	same(t, strings.HasPrefix(row.Pieces[0].Colour, "keyword"), true)
	same(t, row.IsFirstOfLine && row.Y == 0 && row.Height == 1 && row.Width == 11, true)
	same(t, len(frame.Cursors), 1)
	same(t, frame.Cursors[0], blinky.Cursor{IsMain: true})
	must(editor.Do(blinky.DoSelectAll))(t)
	selected := must(view.Frame())(t).Rows[0].Selections
	same(t, len(selected), 1)
	same(t, selected[0], blinky.RowSelection{Range: blinky.Range{Start: 0, End: 11}, GoesOn: true})
}

func TestBracketsAndMarks(t *testing.T) {
	document, editor := written(t, "f(a[0]) }", "swift")
	view := seen(t, editor, 20, 4)
	for !editor.Rest() {
	}
	fine(t, editor.Select(blinky.At(1)))
	must(document.Mark(blinky.Mark{Range: blinky.Range{Start: 0, End: 1}, Look: 7}))(t)
	must(document.Mark(blinky.Mark{Range: blinky.Range{Start: 2, End: 3}, Look: 8, PaintsLetters: true}))(t)
	row := must(view.Frame())(t).Rows[0]
	levels, alone := "", ""
	for _, piece := range row.Pieces {
		if piece.BracketLevel >= 0 {
			levels += piece.Text + string(rune('0'+piece.BracketLevel))
		}
		if piece.IsBracketAlone {
			alone += piece.Text
		}
		if len(piece.Looks) > 0 {
			same(t, piece.Text, "a")
			same(t, piece.Looks[0], 8)
		}
	}
	same(t, levels, "(0[1]1)0")
	same(t, alone, "}")
	pairs, marks := 0, 0
	for _, mark := range row.Marks {
		if mark.Look == blinky.LookBracketMatch {
			pairs++
		} else if mark.Look == 7 {
			marks++
		}
	}
	same(t, pairs, 2)
	same(t, marks, 1)
}

func TestTheScreenMoves(t *testing.T) {
	document, editor := written(t, strings.Repeat("a line\n", 100), "")
	view := seen(t, editor, 20, 10)
	fine(t, view.ScrollTo(50, 0))
	same(t, must(view.Frame())(t).Rows[0].Line, 50)
	fine(t, view.ScrollBy(-10))
	same(t, must(view.Extent())(t).ScrollTop, 40)
	fine(t, view.ScrollBy(1<<62))
	fine(t, view.ScrollBy(-1<<62))
	same(t, must(view.Extent())(t).ScrollTop, 0)
	fine(t, view.Reveal(blinky.Range{Start: document.Len(), End: document.Len()}, blinky.RevealCenter))
	same(t, must(view.SpotOf(document.Len()))(t).Y >= 0, true)
	fine(t, view.ScrollTo(0, 0))
	hit := must(view.HitAt(5, 3))(t)
	same(t, hit.Line == 3 && !hit.IsPastRow && !hit.IsPastEnd, true)
	must(editor.Run(blinky.Command{Do: blinky.DoMoveTo, At: &hit}))(t)
	same(t, editor.Selection().Cursor, hit.Place)
	same(t, must(view.SpotOf(hit.Place))(t), blinky.Spot{X: 5, Y: 3, Height: 1})
}

func TestTheLookChanges(t *testing.T) {
	_, editor := written(t, "some long words here", "")
	view := seen(t, editor, 40, 10)
	same(t, len(must(view.Frame())(t).Rows), 1)
	look := view.Look()
	look.Width = 10
	fine(t, view.SetLook(look))
	rows := must(view.Frame())(t).Rows
	same(t, len(rows) > 1 && !rows[1].IsFirstOfLine, true)
	look.Wrap = blinky.WrapOff
	fine(t, view.SetLook(look))
	same(t, len(must(view.Frame())(t).Rows), 1)
	look.Wrap, look.Width = 5, 40
	fine(t, view.SetLook(look))
	same(t, len(must(view.Frame())(t).Rows) > 2, true)
}

func TestTheAppMeasures(t *testing.T) {
	_, editor := written(t, "im", "")
	view := must(blinky.NewMeasuredView(editor, blinky.Pixels(300, 100, 20, 8),
		func(letter string, _ blinky.Font) float64 {
			if letter == "i" {
				return 3.5
			}
			return 12.25
		}))(t)
	defer view.Close()
	row := &must(view.Frame())(t).Rows[0]
	letters := must(view.Letters(row))(t)
	same(t, len(letters), 2)
	same(t, letters[1], blinky.Letter{Range: blinky.Range{Start: 1, End: 2}, Left: 3.5, Right: 15.75})
	same(t, row.Width, 15.75)
	same(t, must(view.LeftOf(row, 1))(t), 3.5)
	same(t, must(view.LeftOf(row, 2))(t), 15.75)
	// An editor asks for widths too, to know what is above and below.
	must(editor.Type("new letters\n"))(t)
	must(editor.Do(blinky.DoDown))(t)
	same(t, must(view.Frame())(t).Rows[0].Text, "new letters")
}

func TestATerminalWrapsAtItsWidth(t *testing.T) {
	_, editor := written(t, strings.Repeat("a", 25), "")
	view := seen(t, editor, 10, 4)
	widths := func() string {
		said := ""
		for _, row := range must(view.Frame())(t).Rows {
			said += fmt.Sprint(len(row.Text), " ")
		}
		return said
	}
	// One column stays for the cursor.
	same(t, widths(), "9 9 7 ")
	look := view.Look()
	look.Wrap = 5
	fine(t, view.SetLook(look))
	same(t, widths(), "5 5 5 5 ")
	look.Wrap = 50
	fine(t, view.SetLook(look))
	same(t, widths(), "9 9 7 ")
}

func TestLettersFromRightToLeft(t *testing.T) {
	_, editor := written(t, "אבג", "")
	view := seen(t, editor, 20, 4)
	row := &must(view.Frame())(t).Rows[0]
	letters := must(view.Letters(row))(t)
	same(t, letters[0], blinky.Letter{Range: blinky.Range{Start: 0, End: 2}, Left: 2, Right: 3})
	same(t, must(view.LeftOf(row, 0))(t), 3)
	same(t, must(view.LeftOf(row, 6))(t), 0)
}
