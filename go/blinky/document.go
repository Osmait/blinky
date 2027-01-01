// Package blinky is the core of a code editor: a text with its undo, cursors that do what the ones of
// Monaco do, colours for 95 languages, and the rows to paint. It paints nothing.
//
// A Document has the text, an Editor over it has the cursors, and a View over the editor says what is on the
// screen. All the places are bytes of UTF-8, as in a string of Go.
//
// One goroutine at a time uses a document and all that is over it: two at once panic. What goes to another
// goroutine is a Snapshot. Close gives the memory back at once, and what nobody closes goes with the garbage
// collector.
package blinky

// #include "bridge.h"
import "C"

import (
	"runtime"
	"unsafe"
)

// Limits is how much a document may have. All of it is reserved when it is made, and only what is
// used takes memory of the computer. Zero is the usual one.
type Limits struct {
	Cursors int // That an editor may have, up to 100,000. Zero is 10,000. Each one takes some 2 KiB.
	Marks   int // Zero is 10,000. Each one takes 56 bytes.
	Lines   int // That one command may change, if they will be many more than there are now.
	// Bytes that can be written, with their undo, before it asks for more memory. Zero is a quarter of
	// the text, or 1 MiB. It grows by itself.
	Room int
}

// Options is what a document may have from the start. Its zero is a text without a language.
type Options struct {
	Language Language
	Limits   Limits
}

// Newline is how lines end when the text is saved. Inside there is only "\n".
type Newline uint32

const (
	LF   Newline = C.BLK_NEWLINE_LF
	CRLF Newline = C.BLK_NEWLINE_CRLF
)

// Edit is one change: these bytes, for this text.
type Edit struct {
	Range Range
	Text  string
}

// Change is something that the last command changed, to tell it to somebody who has the text too, as a
// language server. The places of each one are the ones of its own moment.
type Change struct{ Start, OldEnd, NewEnd Place }

// Mark is something that is painted over a part of the text and follows it: an error, a match, a
// breakpoint.
type Mark struct {
	Range Range
	// Look is a number of the app, which says how it looks. It is below LookBracketMatch.
	Look uint32
	// PaintsLetters: it comes in Piece.Looks. Without it, it goes behind them, and comes in Row.Marks.
	PaintsLetters bool
	WholeLines    bool   // From one side to the other of each of its lines.
	Grows         bool   // What is written at its ends goes inside.
	Owner         uint32 // To remove them together, with RemoveMarks.
}

// MarkID is which mark it is, of the document that gave it.
type MarkID struct{ index, age C.uint32_t }

func (id MarkID) raw() C.blk_mark { return C.blk_mark{index: id.index, age: id.age} }

// Document is a text and its undo, with its colours, its brackets and its marks.
type Document struct {
	handle          *handle
	replacedInvalid bool
	cleanup         runtime.Cleanup
}

// NewDocument makes one with a text.
func NewDocument(text string, options Options) (*Document, error) {
	return open(text, options)
}

// OpenDocument makes one with the bytes of a file. Its byte order mark and its line endings are kept for
// FileBytes. The bytes are copied.
func OpenDocument(file []byte, options Options) (*Document, error) {
	return open(unsafe.String(first(file), len(file)), options)
}

func open(text string, options Options) (*Document, error) {
	cursors, hasCursors := small(options.Limits.Cursors)
	marks, hasMarks := small(options.Limits.Marks)
	lines, hasLines := small(options.Limits.Lines)
	room, hasRoom := place(options.Limits.Room)
	if !hasCursors || !hasMarks || !hasLines || !hasRoom {
		return nil, ErrInvalid
	}
	var pin runtime.Pinner
	defer pin.Unpin()
	wanted := C.blk_bridge_document_options{
		text:     piece(&pin, text),
		language: options.Language.index(),
		counts:   C.BLK_BRIDGE_COUNTS_BYTES,
		// A goroutine goes from one thread to another.
		callers:     C.BLK_BRIDGE_CALLERS_ONE_AT_A_TIME,
		cursors_max: cursors, marks_max: marks, lines_max: lines, room_bytes: room,
	}
	var raw *C.blk_bridge_document
	if err := check(C.blk_bridge_document_open(&wanted, &raw)); err != nil {
		return nil, err
	}
	document := &Document{
		handle:          &handle{raw: raw},
		replacedInvalid: bool(C.blk_bridge_document_replaced_invalid(raw)),
	}
	document.cleanup = runtime.AddCleanup(document,
		func(raw *C.blk_bridge_document) { C.blk_bridge_document_leave(raw) }, raw)
	return document, nil
}

// Close gives its memory back. It is ErrBusy while an Editor or a Snapshot of it is open, and then it did
// nothing.
func (d *Document) Close() error {
	return d.use(func(raw *C.blk_bridge_document) error {
		if err := check(C.blk_bridge_document_close(raw)); err != nil {
			return err
		}
		d.cleanup.Stop()
		d.handle.raw = nil
		return nil
	})
}

// use gives the document of C to body, for as long as it runs. All that is done with one goes through
// here, or through the `use` of what is over it.
func (d *Document) use(body func(raw *C.blk_bridge_document) error) error {
	defer runtime.KeepAlive(d)
	return d.handle.use(body)
}

// must is for what has no error to give: only a document that is closed fails there.
func must(err error) {
	if err != nil {
		panic(err)
	}
}

func (d *Document) read(body func(reading) error) error {
	return d.use(func(raw *C.blk_bridge_document) error {
		return body(readingOf(C.blk_bridge_document_text(raw)))
	})
}

func (d *Document) info() (info C.blk_document_info) {
	must(d.use(func(raw *C.blk_bridge_document) error {
		info = C.blk_bridge_document_info(raw)
		return nil
	}))
	return info
}

// Text is all of it, copied. For a long one, or for another goroutine, there is Snapshot. As all the ones
// without an error, it panics if the document is closed.
func (d *Document) Text() (text string) {
	must(d.read(func(r reading) error { text = r.all(); return nil }))
	return text
}

// TextIn is a part of it, copied.
func (d *Document) TextIn(of Range) (text string, err error) {
	err = d.read(func(r reading) (err error) { text, err = r.text(of); return err })
	return text, err
}

// Line is where a line is, without its line break. It answers false if there is no such line.
func (d *Document) Line(line int) (of Range, isThere bool) {
	must(d.read(func(r reading) error { of, isThere = r.line(line); return nil }))
	return of, isThere
}

// Len is how many bytes it has.
func (d *Document) Len() (bytes int) {
	must(d.read(func(r reading) error { bytes = r.end().Byte; return nil }))
	return bytes
}

// Lines is how many there are: one at least.
func (d *Document) Lines() (lines int) {
	must(d.read(func(r reading) error { lines = r.end().Line + 1; return nil }))
	return lines
}

// Place counts what is before a byte.
func (d *Document) Place(byte int) (found Place, err error) {
	err = d.read(func(r reading) (err error) { found, err = r.place(byte); return err })
	return found, err
}

// PositionOf is the line and the column of a byte.
func (d *Document) PositionOf(byte int, encoding Encoding) (found Position, err error) {
	err = d.read(func(r reading) (err error) { found, err = r.position(byte, encoding); return err })
	return found, err
}

// ByteOf always gives a place: the end of the line if the column is too long, and the end of the text if
// there is no such line.
func (d *Document) ByteOf(position Position, encoding Encoding) (found int, err error) {
	err = d.read(func(r reading) (err error) { found, err = r.byte(position, encoding); return err })
	return found, err
}

// Search is where a text is, from the start to the end.
func (d *Document) Search(pattern string, flags SearchFlags) (found []Range, err error) {
	err = d.read(func(r reading) (err error) { found, err = r.search(pattern, flags); return err })
	return found, err
}

// FileBytes has the line endings and the byte order mark that the file had.
func (d *Document) FileBytes() (file []byte, err error) {
	err = d.use(func(raw *C.blk_bridge_document) (err error) {
		info := C.blk_bridge_document_info(raw)
		file, err = readingOf(C.blk_bridge_document_text(raw)).file(info.newline, info.has_mark != 0)
		return err
	})
	return file, err
}

// ReplacedInvalid says that the bytes of its file were not UTF-8. What was not became U+FFFD, and is lost
// if it is saved.
func (d *Document) ReplacedInvalid() bool { return d.replacedInvalid }

// Version goes up with each change.
func (d *Document) Version() uint64 { return uint64(d.info().version) }

// Content is the same number for the same text, also after undo. An app keeps the one of the file, to
// know if there is something to save.
func (d *Document) Content() uint32 { return uint32(d.info().content) }

// CanUndo says if there is something to undo.
func (d *Document) CanUndo() bool { return d.info().can_undo != 0 }

// CanRedo says if there is something to do again.
func (d *Document) CanRedo() bool { return d.info().can_redo != 0 }

// Changes is what the last command, undo or redo changed.
func (d *Document) Changes() (changes []Change) {
	must(d.use(func(raw *C.blk_bridge_document) error {
		found, err := collected[C.blk_change](func(list *C.blk_bridge_bytes) C.blk_result {
			return C.blk_bridge_document_changes(raw, list)
		})
		for _, one := range found {
			changes = append(changes,
				Change{placeOf(one.start), placeOf(one.end_old), placeOf(one.end_new)})
		}
		return err
	}))
	return changes
}

func editsOf(pin *runtime.Pinner, edits []Edit) ([]C.blk_edit, error) {
	parts := make([]C.blk_edit, len(edits))
	if _, isSmall := small(len(edits)); !isSmall {
		return nil, ErrInvalid
	}
	for at, edit := range edits {
		start, isStart := place(edit.Range.Start)
		end, isEnd := place(edit.Range.End)
		if !isStart || !isEnd {
			return nil, ErrInvalid
		}
		text := piece(pin, edit.Text)
		parts[at] = C.blk_edit{start: start, end: end, text: text.text, text_bytes: text.text_bytes}
	}
	return parts, nil
}

// Edit changes several places at once, in order and without two over the same bytes. The places are the
// ones of before, and all of it is one step of undo. Undo does not bring the cursors back: the Edit of an
// Editor does.
func (d *Document) Edit(edits ...Edit) (hasChanged bool, err error) {
	var pin runtime.Pinner
	defer pin.Unpin()
	parts, err := editsOf(&pin, edits)
	if err != nil {
		return false, err
	}
	err = d.use(func(raw *C.blk_bridge_document) (err error) {
		hasChanged, err = done(C.blk_bridge_document_edit(raw, first(parts), C.uint32_t(len(parts))))
		return err
	})
	return hasChanged, err
}

// Undo answers false if there is nothing to undo. DoUndo of an editor also brings its cursors back.
func (d *Document) Undo() (hasChanged bool, err error) {
	err = d.use(func(raw *C.blk_bridge_document) (err error) {
		hasChanged, err = done(C.blk_bridge_document_undo(raw, false))
		return err
	})
	return hasChanged, err
}

// Redo does again what Undo took away.
func (d *Document) Redo() (hasChanged bool, err error) {
	err = d.use(func(raw *C.blk_bridge_document) (err error) {
		hasChanged, err = done(C.blk_bridge_document_undo(raw, true))
		return err
	})
	return hasChanged, err
}

// Newline is how its lines end when it is saved.
func (d *Document) Newline() Newline { return Newline(d.info().newline) }

// SetNewline can be undone.
func (d *Document) SetNewline(newline Newline) error {
	return d.use(func(raw *C.blk_bridge_document) error {
		return check(C.blk_bridge_document_newline_set(raw, C.uint32_t(newline)))
	})
}

// Language is the one of its colours.
func (d *Document) Language() (language Language) {
	must(d.use(func(raw *C.blk_bridge_document) error {
		language = languageOf(C.blk_bridge_document_language(raw))
		return nil
	}))
	return language
}

// SetLanguage is for the document and for all its editors.
func (d *Document) SetLanguage(language Language) error {
	return d.use(func(raw *C.blk_bridge_document) error {
		return check(C.blk_bridge_document_language_set(raw, language.index()))
	})
}

// Mark puts one, which the views of the document paint.
func (d *Document) Mark(mark Mark) (id MarkID, err error) {
	start, isStart := place(mark.Range.Start)
	end, isEnd := place(mark.Range.End)
	if !isStart || !isEnd {
		return id, ErrInvalid
	}
	options := C.blk_decoration_options{marks: C.BLK_MARK_START_AFTER, start: start, end: end}
	options.size = C.uint32_t(unsafe.Sizeof(options))
	options.decoration.look = C.uint32_t(mark.Look)
	options.decoration.owner = C.uint32_t(mark.Owner)
	options.decoration.paint = C.BLK_PAINT_BACK
	if mark.Grows {
		options.marks = C.BLK_MARK_END_AFTER
	}
	if mark.PaintsLetters {
		options.decoration.paint = C.BLK_PAINT_TEXT
	}
	if mark.WholeLines {
		options.decoration.flags = C.BLK_DECORATION_WHOLE_LINE
	}
	err = d.use(func(raw *C.blk_bridge_document) error {
		var added C.blk_mark
		err := check(C.blk_bridge_mark_add(raw, &options, &added))
		id = MarkID{added.index, added.age}
		return err
	})
	return id, err
}

// MarkRange is where a mark is now. It answers false if it was removed.
func (d *Document) MarkRange(id MarkID) (of Range, isThere bool) {
	must(d.use(func(raw *C.blk_bridge_document) error {
		var found C.blk_range
		isThere = C.blk_bridge_mark_get(raw, id.raw(), &found) == C.BLK_OK
		if isThere {
			of = Range{int(found.start), int(found.end)}
		}
		return nil
	}))
	return of, isThere
}

// RemoveMark answers false if it was not there.
func (d *Document) RemoveMark(id MarkID) (wasThere bool) {
	must(d.use(func(raw *C.blk_bridge_document) error {
		wasThere = C.blk_bridge_mark_remove(raw, id.raw()) == C.BLK_OK
		return nil
	}))
	return wasThere
}

// RemoveMarks removes all the ones of an owner.
func (d *Document) RemoveMarks(owner uint32) {
	must(d.use(func(raw *C.blk_bridge_document) error {
		C.blk_bridge_marks_clear(raw, C.uint32_t(owner))
		return nil
	}))
}

// WithPointer gives the blk_document of blinky.h to the C of an app, for what this package does not have.
// It is valid until body returns, which does nothing else with the document, does not destroy it, and
// leaves nothing in it.
func (d *Document) WithPointer(body func(document unsafe.Pointer) error) error {
	return d.use(func(raw *C.blk_bridge_document) error {
		return body(unsafe.Pointer(C.blk_bridge_document_raw(raw)))
	})
}
