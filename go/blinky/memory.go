package blinky

// #include "bridge.h"
import "C"

import (
	"math"
	"runtime"
	"slices"
	"sync/atomic"
	"unsafe"
)

func init() {
	// Before the core stops the program, because it is wrong or is used wrong, it says why.
	C.blk_bridge_failures_written()
}

// handle is a document in C, which all that is over it uses.
type handle struct {
	raw *C.blk_bridge_document // Nil after Close.
	// used is true while a call of the app is inside, and finds two at once. C has its own, but it goes
	// away with the document.
	used atomic.Bool
}

// use panics when two goroutines are in the same document, or when what measures letters uses the
// editor that asks it.
func (h *handle) use(body func(raw *C.blk_bridge_document) error) error {
	if !h.used.CompareAndSwap(false, true) {
		panic("blinky: a document is used while something else uses it: another goroutine, or " +
			"what measures its letters")
	}
	defer h.used.Store(false)
	if h.raw == nil {
		return ErrClosed
	}
	if err := check(C.blk_bridge_enter(h.raw)); err != nil {
		return err
	}
	defer func() {
		if h.raw != nil {
			C.blk_bridge_exit(h.raw)
		}
	}()
	return body(h.raw)
}

// first is the start of a slice for C, or nil if it has nothing.
func first[T any](slice []T) *T {
	if len(slice) == 0 {
		return nil
	}
	return &slice[0]
}

// piece is a text for C, which only reads it. As it has a pointer of Go, `pin` has to go on until C
// returns.
func piece(pin *runtime.Pinner, text string) C.blk_piece {
	if text == "" {
		return C.blk_piece{}
	}
	letters := unsafe.StringData(text)
	pin.Pin(letters)
	return C.blk_piece{text: (*C.uint8_t)(letters), text_bytes: C.uint64_t(len(text))}
}

// part is a slice over the memory of C.
func part[T any, N C.uint32_t | C.uint64_t](from *T, count N) []T {
	return unsafe.Slice(from, int(count))
}

// collected is what the bridge adds to a list, copied.
func collected[T any](fill func(list *C.blk_bridge_bytes) C.blk_result) ([]T, error) {
	var list C.blk_bridge_bytes
	defer C.blk_bridge_bytes_free(&list)
	if err := check(fill(&list)); err != nil {
		return nil, err
	}
	var one T
	count := list.used / C.uint64_t(unsafe.Sizeof(one))
	return slices.Clone(part((*T)(unsafe.Pointer(list.items)), count)), nil
}

// place is a number of the app for C. What is below zero is not one.
func place(number int) (C.uint64_t, bool) { return C.uint64_t(number), number >= 0 }

func small(number int) (C.uint32_t, bool) {
	return C.uint32_t(number), number >= 0 && number <= math.MaxUint32
}

// near is the closest number that C has.
func near(number int) C.uint32_t {
	return C.uint32_t(min(max(number, 0), math.MaxInt32))
}

// textOf is a text of C, where it is.
func textOf(from *C.uint8_t, bytes C.uint64_t) []byte {
	return unsafe.Slice((*byte)(unsafe.Pointer(from)), int(bytes))
}
