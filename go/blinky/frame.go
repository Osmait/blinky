package blinky

// #include "bridge.h"
import "C"

// Frame is what is on the screen, row by row. It is a copy: any goroutine paints it.
type Frame struct {
	Rows []Row // From the top of the screen to the bottom.
	// IsLate: some colours are not the right ones yet. The next frames go on with them.
	IsLate     bool
	ScrollLeft int // How far the screen is to the right.
	// Cursors are the ones that are on the screen. The main one is not always the first one.
	Cursors []Cursor
}

// Cursor is one in a row of a frame.
type Cursor struct {
	Row    int // Of Frame.Rows.
	Byte   int // Of the text of the row, before which it is.
	IsMain bool
}

// Row is a row of a frame. Its places are bytes of its Text.
type Row struct {
	Text          string
	Line          int  // Where it is, from zero.
	IsFirstOfLine bool // It is where its line starts, which is where its number goes.
	Y             int  // From the top of the screen. The first one may start above it.
	Height        int
	Width         float64 // Of its letters.
	// Stamp is the same number for a row that is painted as before, so an app keeps what it painted. No
	// other View has it.
	Stamp      uint64
	Pieces     []Piece        // All its letters, from the first one to the last one.
	Marks      []RowMark      // What goes behind them. The first ones are painted first.
	Selections []RowSelection // What is selected.
}

// Piece is some letters of a row that are painted in one way.
type Piece struct {
	Text  string
	Range Range // In the text of the row.
	// Colour is what they are, as "keyword.go", or "". A theme looks for the longest start of it that it
	// knows: "keyword.go", and then "keyword".
	Colour string
	Looks  []uint32 // The ones of each Mark that paints letters.
	// BracketLevel is how many pairs are around a bracket, from zero, and then again after BracketLevels.
	// It is -1 for what is not one.
	BracketLevel   int
	IsBracketAlone bool // It is a bracket without the other one.
}

// RowMark is what goes behind some letters of a row.
type RowMark struct {
	Range Range
	Look  uint32 // The one of a Mark, LookBracketMatch, LookFound or LookFoundCurrent.
}

// RowSelection is what is selected in a row.
type RowSelection struct {
	Range  Range
	GoesOn bool // In the next row, so an app paints the line break too.
}

// Letter is one as a person sees it, with all that is joined to it. Its sides are from the start of the text
// of the row.
type Letter struct {
	Range       Range
	Left, Right float64
}

func rangeOf(raw C.blk_row_range) Range { return Range{int(raw.start), int(raw.end)} }

// frameOf copies all that C gave, which only lives there until the next frame. The texts of the rows and of
// the pieces are parts of one string.
func frameOf(
	raw *C.blk_frame, view *C.blk_bridge_view, document *C.blk_bridge_document, units float64,
) *Frame {
	text := string(textOf(raw.text, C.uint64_t(raw.text_bytes)))
	// Most of the pieces have one of a few colours, and each name is made once.
	names := map[C.uint32_t]string{}
	nameOf := func(token C.uint32_t) string {
		name, isKnown := names[token]
		if !isKnown {
			found := C.blk_bridge_document_colour(document, token)
			name = string(textOf(found.text, found.text_bytes))
			names[token] = name
		}
		return name
	}
	pieces := part(raw.pieces, raw.pieces_count)
	looks := part(raw.looks, raw.looks_count)
	marks := part(raw.decorations, raw.decorations_count)
	frame := &Frame{Rows: make([]Row, raw.rows_count), IsLate: raw.is_late != 0,
		ScrollLeft: int(raw.scroll_left)}
	rows := part(raw.rows, raw.rows_count)
	for at := range rows {
		one := &rows[at]
		row := Row{Text: text[one.text : one.text+one.bytes], Line: int(one.line),
			IsFirstOfLine: one.row_in_line == 0, Y: int(int64(one.top) - int64(raw.scroll_top)),
			Height: int(one.height), Width: float64(one.width) / units,
			Stamp: uint64(C.blk_bridge_row_stamp(view, one))}
		row.Pieces = make([]Piece, one.pieces_count)
		for at := range row.Pieces {
			piece := &pieces[int(one.pieces)+at]
			own := looks[piece.looks : piece.looks+piece.looks_count]
			row.Pieces[at] = pieceOf(row.Text, rangeOf(piece._range), nameOf(piece.token), own)
		}
		for _, mark := range marks[one.decorations : one.decorations+one.decorations_count] {
			if mark.row_flags&C.BLK_ROW_IS_HIDDEN == 0 && mark.decoration.paint&^C.BLK_PAINT_TEXT != 0 {
				row.Marks = append(row.Marks, RowMark{rangeOf(mark._range), uint32(mark.decoration.look)})
			}
		}
		frame.Rows[at] = row
	}
	for _, one := range part(raw.selections, raw.selections_count) {
		row := &frame.Rows[one.row]
		row.Selections = append(row.Selections,
			RowSelection{rangeOf(one._range), one.row_flags&C.BLK_ROW_ENDS == 0})
	}
	for _, one := range part(raw.cursors, raw.cursors_count) {
		frame.Cursors = append(frame.Cursors, Cursor{int(one.row), int(one.at), one.selection == 0})
	}
	return frame
}

func pieceOf(text string, of Range, colour string, looks []C.uint32_t) Piece {
	piece := Piece{Text: text[of.Start:of.End], Range: of, Colour: colour, BracketLevel: -1}
	for _, look := range looks {
		switch {
		case look < C.BLK_BRIDGE_LOOK_BRACKET_MATCH:
			piece.Looks = append(piece.Looks, uint32(look))
		case look == C.BLK_BRIDGE_LOOK_BRACKET_ALONE:
			piece.IsBracketAlone = true
		case look >= C.BLK_BRIDGE_LOOK_BRACKET_FIRST &&
			look < C.BLK_BRIDGE_LOOK_BRACKET_FIRST+C.BLK_BRIDGE_LOOK_BRACKETS && piece.BracketLevel < 0:
			piece.BracketLevel = int(look - C.BLK_BRIDGE_LOOK_BRACKET_FIRST)
		}
	}
	return piece
}
