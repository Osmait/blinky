package blinky

// #include "bridge.h"
import "C"

import (
	"sync"
	"sync/atomic"
	"unsafe"
)

// Font is the kind of letters that something is painted with.
type Font uint32

const (
	Normal     Font = C.BLK_FONT_NORMAL
	Bold       Font = C.BLK_FONT_BOLD
	Italic     Font = C.BLK_FONT_ITALIC
	BoldItalic Font = C.BLK_FONT_BOLD_ITALIC
)

// measure is what an app measures letters with. C has only its number, and it is only found here
// during a call, so a function that keeps its own view does not keep both for ever.
type measure struct {
	number uintptr
	width  func(letter string, font Font) float64
	units  float64
	// failed is what the function of the app panicked with. It goes on after C returns, as C cannot
	// be left in the middle.
	failed any
}

var (
	measuring sync.Map // Each number, and its measure.
	measures  atomic.Uintptr
)

func newMeasure(width func(letter string, font Font) float64, units float64) *measure {
	return &measure{number: measures.Add(1), width: width, units: units}
}

func (m *measure) during(body func() error) error {
	measuring.Store(m.number, m)
	defer measuring.Delete(m.number)
	m.failed = nil
	err := body()
	if m.failed != nil {
		panic(m.failed)
	}
	return err
}

func (m *measure) measure(letters []C.blk_letter_width) (hasMeasured bool) {
	defer func() {
		if failed := recover(); failed != nil {
			m.failed = failed
		}
	}()
	for at := range letters {
		one := &letters[at]
		bytes := min(int(one.text_bytes), len(one.text))
		// A longer one has only its first bytes, which may end inside of a rune.
		text := C.GoStringN((*C.char)(unsafe.Pointer(&one.text[0])), C.int(bytes))
		one.width = unitsOf(m.width(text, Font(one.font)), m.units)
	}
	return true
}

//export blinky_go_measure
func blinky_go_measure(view C.uintptr_t, letters *C.blk_letter_width, count C.uint32_t) C.uint8_t {
	found, isThere := measuring.Load(uintptr(view))
	if isThere && found.(*measure).measure(part(letters, count)) {
		return 1
	}
	return 0
}
