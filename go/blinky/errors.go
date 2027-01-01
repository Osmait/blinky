package blinky

// #include "bridge.h"
import "C"

import "fmt"

// Error says why something was not done. Unless a function says something else, nothing changed.
type Error int32

const (
	// ErrLimitReached: a limit that was given when the object was made is full, as the one of the
	// cursors.
	ErrLimitReached Error = C.BLK_LIMIT_REACHED
	// ErrInvalid: a place outside of the text or inside of a letter, or another mistake of the app.
	ErrInvalid Error = C.BLK_INVALID
	// ErrSnapshotHoldsMemory: there would be room without the oldest Snapshot.
	ErrSnapshotHoldsMemory Error = C.BLK_SNAPSHOT_HOLDS_MEMORY
	// ErrOutOfMemory: the system gave none.
	ErrOutOfMemory Error = C.BLK_OUT_OF_MEMORY
	// ErrBusy: something else uses it. A document cannot be closed while something of it is open, and an
	// editor has one View and one Finder at most.
	ErrBusy Error = C.BLK_BUSY
	// ErrNeedsWidths: what measures the letters answered a width that is not one.
	ErrNeedsWidths Error = C.BLK_NEEDS_WIDTHS
	// ErrUnsupported: this version does not have it.
	ErrUnsupported Error = C.BLK_UNSUPPORTED
	// ErrStale: it was asked of a Row whose letters are not on the screen any more, or that is of
	// another View.
	ErrStale Error = C.BLK_BRIDGE_STALE
	// ErrClosed: it was closed before.
	ErrClosed Error = -200
)

func (e Error) Error() string {
	switch e {
	case ErrLimitReached:
		return "blinky: a limit is full"
	case ErrInvalid:
		return "blinky: a place or a value is not right"
	case ErrSnapshotHoldsMemory:
		return "blinky: a snapshot holds the memory that it needs"
	case ErrOutOfMemory:
		return "blinky: there is no memory"
	case ErrBusy:
		return "blinky: something else uses it"
	case ErrNeedsWidths:
		return "blinky: a letter has no width"
	case ErrUnsupported:
		return "blinky: this version does not have it"
	case ErrStale:
		return "blinky: the row is not on the screen any more"
	case ErrClosed:
		return "blinky: it is closed"
	}
	return fmt.Sprintf("blinky: %s (%d)", C.GoString(C.blk_result_name(C.blk_result(e))), int32(e))
}

func check(result C.blk_result) error {
	if result == C.BLK_OK {
		return nil
	}
	return Error(result)
}

// done answers false if there was nothing to do, which is not an error.
func done(result C.blk_result) (bool, error) {
	if result == C.BLK_NOTHING_TO_DO {
		return false, nil
	}
	return result == C.BLK_OK, check(result)
}
