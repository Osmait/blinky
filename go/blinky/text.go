package blinky

// #include "bridge.h"
import "C"

import (
	"runtime"
	"unsafe"
)

// Range is some bytes of a text, or of a row: End is after the last one.
type Range struct{ Start, End int }

// Len is how many bytes it has.
func (r Range) Len() int { return r.End - r.Start }

// Place is one place of a text, counted in every way.
type Place struct {
	Byte int
	Line int // From zero.
	Rune int // Runes before it.
	Unit int // Units of UTF-16 before it.
}

func placeOf(place C.blk_place) Place {
	return Place{int(place.byte), int(place.line), int(place.point), int(place.unit)}
}

// Encoding is what a column counts.
type Encoding uint32

const (
	UTF8  Encoding = C.BLK_ENCODING_UTF8
	UTF16 Encoding = C.BLK_ENCODING_UTF16 // The usual one of a language server.
	UTF32 Encoding = C.BLK_ENCODING_UTF32
)

// Position is a line and a column, both from zero.
type Position struct{ Line, Column int }

// SearchFlags says what a search does with letters and words.
type SearchFlags uint32

const (
	IgnoreCase SearchFlags = C.BLK_BRIDGE_SEARCH_IGNORES_CASE
	WholeWords SearchFlags = C.BLK_BRIDGE_SEARCH_WHOLE_WORDS
)

// reading is a text of the core, while nobody changes it.
type reading struct {
	raw   *C.blk_text
	whole C.blk_bridge_text
}

func readingOf(text C.blk_bridge_text) reading { return reading{text.text, text} }

func (r reading) end() Place { return placeOf(C.blk_text_end(r.raw)) }

func (r reading) all() string {
	text, err := r.text(Range{0, r.end().Byte})
	if err != nil {
		panic(err) // All of a text is always a part of it.
	}
	return text
}

func (r reading) text(of Range) (string, error) {
	start, isStart := place(of.Start)
	end, isEnd := place(of.End)
	if !isStart || !isEnd || of.Start > of.End || of.End > r.end().Byte {
		return "", ErrInvalid
	}
	var bytes C.blk_range
	if err := check(C.blk_bridge_text_range(&r.whole, start, end, &bytes)); err != nil {
		return "", err
	}
	letters := make([]byte, of.Len())
	C.blk_bridge_text_copy(&r.whole, bytes, (*C.uint8_t)(first(letters)))
	return unsafe.String(first(letters), len(letters)), nil // Nobody else has them.
}

func (r reading) line(line int) (Range, bool) {
	var start, end C.uint64_t
	wanted, isPlace := place(line)
	if !isPlace || C.blk_text_line(r.raw, wanted, &start, &end) != C.BLK_OK {
		return Range{}, false
	}
	return Range{int(start), int(end)}, true
}

func (r reading) place(byte int) (Place, error) {
	var found C.blk_place
	wanted, isPlace := place(byte)
	if !isPlace {
		return Place{}, ErrInvalid
	}
	err := check(C.blk_text_place(r.raw, wanted, &found))
	return placeOf(found), err
}

func (r reading) position(byte int, encoding Encoding) (Position, error) {
	var found C.blk_position
	wanted, isPlace := place(byte)
	if !isPlace {
		return Position{}, ErrInvalid
	}
	err := check(C.blk_text_position_of(r.raw, wanted, C.uint32_t(encoding), &found))
	return Position{int(found.line), int(found.column)}, err
}

func (r reading) byte(position Position, encoding Encoding) (int, error) {
	var found C.uint64_t
	line, isLine := place(position.Line)
	column, isColumn := place(position.Column)
	if !isLine || !isColumn {
		return 0, ErrInvalid
	}
	wanted := C.blk_position{line: line, column: column}
	err := check(C.blk_text_position_find(r.raw, wanted, C.uint32_t(encoding), &found))
	return int(found), err
}

func (r reading) search(pattern string, flags SearchFlags) ([]Range, error) {
	var pin runtime.Pinner
	defer pin.Unpin()
	found, err := collected[C.blk_range](func(list *C.blk_bridge_bytes) C.blk_result {
		return C.blk_bridge_text_search(&r.whole, piece(&pin, pattern), C.uint32_t(flags), list)
	})
	ranges := make([]Range, len(found))
	for at, one := range found {
		ranges[at] = Range{int(one.start), int(one.end)}
	}
	return ranges, err
}

func (r reading) file(newline C.uint32_t, hasMark bool) ([]byte, error) {
	return collected[byte](func(list *C.blk_bridge_bytes) C.blk_result {
		return C.blk_bridge_text_save(&r.whole, newline, C.bool(hasMark), list)
	})
}
