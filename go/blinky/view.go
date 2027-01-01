package blinky

// #include "bridge.h"
// #include "measure.h"
import "C"

import (
	"math"
	"runtime"
	"unsafe"
)

// Wrap is where a line that does not fit goes on: a column, or one of these.
type Wrap int

const (
	WrapWidth Wrap = 0  // In the next row.
	WrapOff   Wrap = -1 // In the same row: the screen moves sideways.
)

// Look is how large the screen and the letters are. Cells and Pixels make one.
type Look struct {
	Width, Height int
	Wrap          Wrap // Another one is a column, or before it if it does not fit. Zero is WrapWidth.
	RowsAround    int  // That are kept between the cursor and the ends of the screen.
	// EndsWithText: the last line cannot go up to the top of the screen, as it does in Monaco.
	EndsWithText bool
	raw          C.blk_view_settings
}

func lookOf(raw C.blk_view_settings, width, height int) Look {
	return Look{Width: width, Height: height, RowsAround: int(raw.rows_around),
		EndsWithText: raw.flags&C.BLK_VIEW_PAST_LAST_LINE == 0, raw: raw}
}

// Cells is a terminal: a letter takes one cell, or two if it is wide, and all is counted in cells.
func Cells(columns, rows int) Look {
	return lookOf(C.blk_bridge_look(1, 0), columns, rows)
}

// Pixels is a window, with the width of a letter of a font where all have the same one. With another font,
// NewMeasuredView takes what measures each letter.
func Pixels(width, height, rowHeight int, letterWidth float64) Look {
	if !(letterWidth > 0) {
		// Nothing is as wide as nothing: zero would be the cells of a terminal.
		letterWidth = math.SmallestNonzeroFloat64
	}
	return lookOf(C.blk_bridge_look(near(rowHeight), C.double(letterWidth)), width, height)
}

// unitsOf is a width for C. What is not a number is nothing.
func unitsOf(width, units float64) C.uint32_t {
	wanted := width*units + 0.5
	if !(wanted > 0) {
		return 0
	}
	return C.uint32_t(min(wanted, 1e9))
}

func (l Look) inC() C.blk_view_settings {
	raw := l.raw
	raw.width, raw.height = min(max(near(l.Width), 1), 65535), max(near(l.Height), 1)
	raw.rows_around = near(l.RowsAround)
	raw.flags |= C.BLK_VIEW_PAST_LAST_LINE
	if l.EndsWithText {
		raw.flags &^= C.BLK_VIEW_PAST_LAST_LINE
	}
	raw.wrap = C.BLK_WRAP_OFF
	if l.Wrap >= 0 {
		C.blk_bridge_look_wrap(&raw, near(int(l.Wrap)))
	}
	return raw
}

func (l Look) units() float64 { return max(float64(l.raw.units), 1) }

const (
	// LookBracketMatch is of the two brackets of the pair of the cursor, in Row.Marks. The ones of the
	// app are below it.
	LookBracketMatch uint32 = C.BLK_BRIDGE_LOOK_BRACKET_MATCH
	// LookFound is of what a Finder found.
	LookFound uint32 = C.BLK_BRIDGE_LOOK_FOUND
	// LookFoundCurrent is of the one where the cursor is.
	LookFoundCurrent uint32 = C.BLK_BRIDGE_LOOK_FOUND_CURRENT
	// BracketLevels is how many levels of brackets have a colour of their own. Then it starts again.
	BracketLevels = C.BLK_BRIDGE_LOOK_BRACKETS
)

// Reveal is where View.Reveal leaves what it shows.
type Reveal uint32

const (
	RevealNearest         Reveal = C.BLK_REVEAL_NEAREST // The screen moves as little as it can.
	RevealCenter          Reveal = C.BLK_REVEAL_CENTER
	RevealCenterIfOutside Reveal = C.BLK_REVEAL_CENTER_OUTSIDE // If it was not on the screen.
	RevealTop             Reveal = C.BLK_REVEAL_TOP
	RevealBottom          Reveal = C.BLK_REVEAL_BOTTOM
)

// Hit is what is under a point of the screen, for the commands of the mouse: Command.At.
type Hit struct {
	Place          int // The closest byte of the text.
	Line           int
	IsPastRow      bool // It is after the last letter of its row.
	IsPastEnd      bool // It is below the last row.
	aside, visible C.uint32_t
}

// Spot is a place of the text in the screen, from its top left corner. It may be outside of it.
type Spot struct{ X, Y, Height int }

// Extent is how much there is, and what part of it is on the screen.
type Extent struct {
	Width int
	// Height is a guess for the lines that nobody saw, until Editor.Rest ends.
	Height                int
	ScrollLeft, ScrollTop int
	RowsSeen              int // Whole rows that fit in the screen.
}

// View has the rows of an editor that are on the screen. It draws nothing: Frame says what goes in each
// one. An editor has one at most.
type View struct {
	editor  *Editor
	raw     *C.blk_bridge_view // Nil after Close.
	look    Look
	cleanup runtime.Cleanup
}

// NewView is where all the letters are as wide as each other, or twice, as in a terminal. It is ErrBusy if
// the editor has a view.
func NewView(editor *Editor, look Look) (*View, error) { return newView(editor, look, nil, 0) }

// NewMeasuredView has the width of each letter, for any font. measure is asked once for each one, which may
// be several runes that are painted as one, and answers how wide it is as Look counts. It may not use the
// document nor what is over it: that panics.
func NewMeasuredView(
	editor *Editor, look Look, width func(letter string, font Font) float64,
) (*View, error) {
	measures := newMeasure(width, look.units())
	return newView(editor, look, measures, measures.number)
}

func newView(editor *Editor, look Look, measures *measure, number uintptr) (*View, error) {
	view := &View{editor: editor, look: look}
	settings := look.inC()
	if err := editor.use(func(raw *C.blk_bridge_editor) error {
		if err := check(C.blinky_go_view_open(raw, &settings, C.uintptr_t(number), &view.raw)); err != nil {
			return err
		}
		editor.measure = measures
		return nil
	}); err != nil {
		return nil, err
	}
	view.cleanup = runtime.AddCleanup(view,
		func(raw *C.blk_bridge_view) { C.blk_bridge_view_leave(raw) }, view.raw)
	return view, nil
}

// Editor is the one that it shows.
func (v *View) Editor() *Editor { return v.editor }

// Look is the one of now.
func (v *View) Look() Look { return v.look }

func (v *View) use(body func(raw *C.blk_bridge_view) error) error {
	return v.editor.use(func(*C.blk_bridge_editor) error {
		defer runtime.KeepAlive(v)
		if v.raw == nil {
			return ErrClosed
		}
		return body(v.raw)
	})
}

// Close gives its memory back, and the editor may have another one.
func (v *View) Close() error {
	return v.use(func(raw *C.blk_bridge_view) error {
		v.cleanup.Stop()
		C.blk_bridge_view_close(raw)
		v.raw, v.editor.measure = nil, nil
		return nil
	})
}

// Frame is what is on the screen now. It is a copy, and stays as it is whatever comes later.
func (v *View) Frame() (frame *Frame, err error) {
	err = v.use(func(raw *C.blk_bridge_view) error {
		var found *C.blk_frame
		if err := check(C.blk_bridge_view_frame(raw, &found)); err != nil {
			return err
		}
		frame = frameOf(found, raw, v.editor.document.handle.raw, v.look.units())
		return nil
	})
	return frame, err
}

// Letters is where each letter of a row is, for what is painted by hand or in a terminal: a tab is as wide
// as it has to be. The row is of a frame of this view, and its letters are still on the screen: if not, it
// is ErrStale.
func (v *View) Letters(row *Row) (letters []Letter, err error) {
	err = v.use(func(raw *C.blk_bridge_view) error {
		found, err := collected[C.blk_row_letter](func(list *C.blk_bridge_bytes) C.blk_result {
			return C.blk_bridge_row_letters(raw, C.uint64_t(row.Stamp), list)
		})
		letters = make([]Letter, len(found))
		units := v.look.units()
		for at, one := range found {
			letters[at] = Letter{rangeOf(one._range), float64(one.left) / units, float64(one.right) / units}
		}
		return err
	})
	return letters, err
}

// LeftOf is how far from the left of a row a cursor goes before one of its bytes, as the one of a Cursor.
// The row, as in Letters.
func (v *View) LeftOf(row *Row, byte int) (float64, error) {
	var left C.uint64_t
	wanted, isSmall := small(byte)
	if !isSmall {
		return 0, ErrInvalid
	}
	if err := v.use(func(raw *C.blk_bridge_view) error {
		return check(C.blk_bridge_row_left(raw, C.uint64_t(row.Stamp), wanted, &left))
	}); err != nil {
		return 0, err
	}
	return float64(left) / v.look.units(), nil
}

// SetLook is for another size of the screen, or other letters.
func (v *View) SetLook(look Look) error {
	settings := look.inC()
	return v.use(func(raw *C.blk_bridge_view) error {
		was := v.look.raw
		if look.raw.units != was.units || look.raw.narrow != was.narrow || look.raw.wide != was.wide {
			C.blk_bridge_view_font_changed(raw)
		}
		measures := v.editor.measure
		if measures != nil {
			measures.units = look.units()
		}
		if err := check(C.blk_bridge_view_settings_set(raw, &settings)); err != nil {
			if measures != nil {
				measures.units = v.look.units()
			}
			return err
		}
		v.look = look
		return nil
	})
}

// FontChanged asks for the width of each letter again.
func (v *View) FontChanged() {
	must(v.use(func(raw *C.blk_bridge_view) error { C.blk_bridge_view_font_changed(raw); return nil }))
}

// Extent says how much there is and where the screen is.
func (v *View) Extent() (extent Extent, err error) {
	err = v.use(func(raw *C.blk_bridge_view) error {
		var info C.blk_view_info
		err := check(C.blk_bridge_view_info(raw, &info))
		extent = Extent{int(info.width), int(info.height), int(info.scroll_left),
			int(info.scroll_top), int(info.rows_seen)}
		return err
	})
	return extent, err
}

// ScrollTo moves the screen. Past the end is the end.
func (v *View) ScrollTo(top, left int) error {
	return v.use(func(raw *C.blk_bridge_view) error {
		return check(C.blk_bridge_view_scroll(raw, C.uint64_t(max(top, 0)), C.uint64_t(max(left, 0))))
	})
}

// ScrollBy moves it down so many pixels, or rows in a terminal, as the wheel of a mouse.
func (v *View) ScrollBy(down int) error {
	extent, err := v.Extent()
	if err != nil {
		return err
	}
	last := max(extent.Height-v.look.Height, 0)
	down = min(max(down, -extent.ScrollTop), max(last-extent.ScrollTop, 0))
	return v.ScrollTo(extent.ScrollTop+down, extent.ScrollLeft)
}

// Reveal moves the screen until a part of the text is seen.
func (v *View) Reveal(of Range, how Reveal) error {
	start, isStart := place(of.Start)
	end, isEnd := place(of.End)
	if !isStart || !isEnd {
		return ErrInvalid
	}
	return v.use(func(raw *C.blk_bridge_view) error {
		return check(C.blk_bridge_view_reveal(raw, start, end, C.uint32_t(how)))
	})
}

// HitAt is what is under a point, from the top left corner of the text on the screen.
func (v *View) HitAt(x, y int) (hit Hit, err error) {
	closest := func(number int) C.int32_t {
		return C.int32_t(min(max(number, math.MinInt32), math.MaxInt32))
	}
	err = v.use(func(raw *C.blk_bridge_view) error {
		var found C.blk_view_hit
		err := check(C.blk_bridge_view_hit(raw, closest(x), closest(y), &found))
		hit = Hit{int(found.place), int(found.line), found.is_past_row != 0, found.is_past_end != 0,
			found.aside, found.visible}
		return err
	})
	return hit, err
}

// SpotOf is where a byte of the text is.
func (v *View) SpotOf(byte int) (Spot, error) {
	wanted, isPlace := place(byte)
	if !isPlace {
		return Spot{}, ErrInvalid
	}
	extent, err := v.Extent()
	if err != nil {
		return Spot{}, err
	}
	var box C.blk_view_box
	err = v.use(func(raw *C.blk_bridge_view) error {
		return check(C.blk_bridge_view_box(raw, wanted, &box))
	})
	return Spot{int(box.left) - extent.ScrollLeft, int(box.top) - extent.ScrollTop, int(box.height)}, err
}

// WithPointer gives the blk_view of blinky.h, as the one of Document.
func (v *View) WithPointer(body func(view unsafe.Pointer) error) error {
	return v.use(func(raw *C.blk_bridge_view) error {
		return body(unsafe.Pointer(C.blk_bridge_view_raw(raw)))
	})
}
