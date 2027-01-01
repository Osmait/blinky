package blinky

// #include "bridge.h"
import "C"

import (
	"runtime"
	"sync/atomic"
	"unsafe"
)

// FindFlags is how a Finder looks for a text.
type FindFlags uint32

const (
	FindRegex        FindFlags = C.BLK_FINDING_REGEX // The text is a pattern of JavaScript.
	FindWholeWords   FindFlags = C.BLK_FINDING_WHOLE_WORD
	FindMatchingCase FindFlags = C.BLK_FINDING_MATCHING_CASE
	FindKeepingCase  FindFlags = C.BLK_FINDING_KEEPING_CASE // What is written has the case of what was.
	FindMoving       FindFlags = C.BLK_FINDING_MOVING       // Each search goes to its first match.
)

// Finder finds and replaces in an editor, as the box of Monaco. It goes on with what somebody writes, and
// its matches are in the frames of the view, with LookFound and LookFoundCurrent. An editor has one at
// most, and the matches go away with it.
type Finder struct {
	editor *Editor
	own    *finding // The one that the editor has, until it is closed.
}

// finding is what an editor knows of its Finder. Only a call of the app can end it in C, so the garbage
// collector leaves word, and the next one does it.
type finding struct{ isForgotten atomic.Bool }

// NewFinder is ErrBusy if the editor has one.
func NewFinder(editor *Editor) (*Finder, error) {
	finder := &Finder{editor: editor, own: &finding{}}
	if err := editor.use(func(*C.blk_bridge_editor) error {
		if editor.finding != nil {
			return ErrBusy
		}
		editor.finding = finder.own
		return nil
	}); err != nil {
		return nil, err
	}
	runtime.AddCleanup(finder, func(own *finding) { own.isForgotten.Store(true) }, finder.own)
	return finder, nil
}

func (f *Finder) use(body func(raw *C.blk_bridge_editor) error) error {
	return f.editor.use(func(raw *C.blk_bridge_editor) error {
		defer runtime.KeepAlive(f)
		if f.editor.finding != f.own {
			return ErrClosed
		}
		return body(raw)
	})
}

// Close takes its matches away.
func (f *Finder) Close() error {
	return f.use(func(raw *C.blk_bridge_editor) error {
		C.blk_bridge_find_end(raw)
		f.editor.finding = nil
		return nil
	})
}

// Search looks for another text, and instead is what Replace writes. Editor.Rest goes on with it, and so
// does Finish. After the last match comes the first one.
func (f *Finder) Search(text, instead string, flags FindFlags) error {
	var pin runtime.Pinner
	defer pin.Unpin()
	return f.use(func(raw *C.blk_bridge_editor) error {
		return check(C.blk_bridge_find_ask(raw, C.uint32_t(flags)|C.BLK_FINDING_LOOPING,
			piece(&pin, text), piece(&pin, instead)))
	})
}

// Finish searches until the end.
func (f *Finder) Finish() {
	must(f.use(func(raw *C.blk_bridge_editor) error {
		var state C.blk_finding_state
		state.size = C.uint32_t(unsafe.Sizeof(state))
		C.blk_bridge_find_state(raw, &state)
		return nil
	}))
}

func (f *Finder) state() (state C.blk_finding_state) {
	must(f.use(func(raw *C.blk_bridge_editor) error {
		// All zeros until something is searched.
		state.size = C.uint32_t(unsafe.Sizeof(state))
		C.blk_bridge_find_now(raw, &state)
		return nil
	}))
	return state
}

// Count is how many matches there are, as far as it searched.
func (f *Finder) Count() int { return int(f.state().count) }

// Current is which one the cursor is in, from zero, or the last one before it. It is -1 if there is none.
func (f *Finder) Current() int { return int(f.state().at) - 1 }

// IsSearching says that there is more to search.
func (f *Finder) IsSearching() bool { return f.state().flags&C.BLK_FINDING_IS_BUSY != 0 }

// IsPatternWrong says that the pattern of FindRegex is not right, as most of the time while somebody
// writes it.
func (f *Finder) IsPatternWrong() bool { return f.state().pattern != C.BLK_PATTERN_GOOD }

// Match is where one is now, by its number from zero.
func (f *Finder) Match(index int) (of Range, isThere bool) {
	wanted, isSmall := small(index)
	if !isSmall {
		return Range{}, false
	}
	must(f.use(func(raw *C.blk_bridge_editor) error {
		var match C.blk_range
		if isThere = C.blk_bridge_find_match(raw, wanted, &match) == C.BLK_OK; isThere {
			of = Range{int(match.start), int(match.end)}
		}
		return nil
	}))
	return of, isThere
}

// run ends the search first, and is done when it returns.
func (f *Finder) run(command C.uint32_t, index int) (hasDone bool, err error) {
	wanted, isSmall := small(index)
	if !isSmall {
		return false, ErrInvalid
	}
	err = f.use(func(raw *C.blk_bridge_editor) (err error) {
		hasDone, err = done(C.blk_bridge_find_do(raw, command, wanted))
		return err
	})
	return hasDone, err
}

// Next goes to the next match. As the ones below, it ends the search first.
func (f *Finder) Next() (bool, error) { return f.run(C.BLK_FINDING_NEXT, 0) }

// Previous goes to the one before.
func (f *Finder) Previous() (bool, error) { return f.run(C.BLK_FINDING_PREVIOUS, 0) }

// Go goes to one by its number.
func (f *Finder) Go(index int) (bool, error) { return f.run(C.BLK_FINDING_GO, index) }

// Replace replaces the match of the cursor and goes to the next one, or only goes if it is in none.
func (f *Finder) Replace() (bool, error) { return f.run(C.BLK_FINDING_REPLACE, 0) }

// ReplaceAll replaces all of them in one step of undo. If it fails, none was.
func (f *Finder) ReplaceAll() (bool, error) { return f.run(C.BLK_FINDING_REPLACE_ALL, 0) }

// SelectAll leaves a cursor in each match.
func (f *Finder) SelectAll() (bool, error) { return f.run(C.BLK_FINDING_SELECT_ALL, 0) }
