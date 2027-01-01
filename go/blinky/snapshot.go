package blinky

// #include "bridge.h"
import "C"

import (
	"io"
	"runtime"
	"sync"
)

// Snapshot is the text of a document as it was in one moment. Taking one costs the same for any size,
// because nothing is copied, and any goroutine reads it while somebody types.
//
// A document has 16 of them at most. While one is open, what it has cannot be used again, so it is not
// something to keep.
type Snapshot struct {
	raw     *C.blk_bridge_snapshot
	lock    sync.RWMutex // Of `raw`: many read it, and one closes it.
	cleanup runtime.Cleanup
}

// Snapshot takes one.
func (d *Document) Snapshot() (*Snapshot, error) {
	snapshot := &Snapshot{}
	if err := d.use(func(raw *C.blk_bridge_document) error {
		return check(C.blk_bridge_snapshot_take(raw, &snapshot.raw))
	}); err != nil {
		return nil, err
	}
	snapshot.cleanup = runtime.AddCleanup(snapshot,
		func(raw *C.blk_bridge_snapshot) { C.blk_bridge_snapshot_leave(raw) }, snapshot.raw)
	return snapshot, nil
}

// Close gives back what only it had. It waits for who is reading.
func (s *Snapshot) Close() error {
	s.lock.Lock()
	defer s.lock.Unlock()
	if s.raw == nil {
		return ErrClosed
	}
	s.cleanup.Stop()
	C.blk_bridge_snapshot_leave(s.raw)
	s.raw = nil
	return nil
}

func (s *Snapshot) read(body func(reading) error) error {
	s.lock.RLock()
	defer s.lock.RUnlock()
	defer runtime.KeepAlive(s)
	if s.raw == nil {
		return ErrClosed
	}
	return body(readingOf(C.blk_bridge_snapshot_text(s.raw)))
}

// Text is all of it, copied. It panics if it is closed, as all the ones without an error.
func (s *Snapshot) Text() (text string) {
	must(s.read(func(r reading) error { text = r.all(); return nil }))
	return text
}

// TextIn is a part of it, copied.
func (s *Snapshot) TextIn(of Range) (text string, err error) {
	err = s.read(func(r reading) (err error) { text, err = r.text(of); return err })
	return text, err
}

// WriteTo writes all of it without making it one string. Lines end in "\n": the bytes of a file are the
// ones of Document.FileBytes.
func (s *Snapshot) WriteTo(to io.Writer) (written int64, err error) {
	err = s.read(func(r reading) error {
		for {
			var letters *C.uint8_t
			var bytes C.uint64_t
			result := C.blk_text_chunk(r.raw, C.uint64_t(written), &letters, &bytes)
			if result != C.BLK_OK || bytes == 0 {
				return nil
			}
			// A writer may not change nor keep what it is given, but some do.
			count, err := to.Write(append([]byte{}, textOf(letters, bytes)...))
			written += int64(count)
			if err != nil {
				return err
			}
		}
	})
	return written, err
}

// Len is how many bytes it has.
func (s *Snapshot) Len() (bytes int) {
	must(s.read(func(r reading) error { bytes = r.end().Byte; return nil }))
	return bytes
}

// Lines is how many there are: one at least.
func (s *Snapshot) Lines() (lines int) {
	must(s.read(func(r reading) error { lines = r.end().Line + 1; return nil }))
	return lines
}

// Line is where a line is, without its line break.
func (s *Snapshot) Line(line int) (of Range, isThere bool) {
	must(s.read(func(r reading) error { of, isThere = r.line(line); return nil }))
	return of, isThere
}

// Place counts what is before a byte.
func (s *Snapshot) Place(byte int) (found Place, err error) {
	err = s.read(func(r reading) (err error) { found, err = r.place(byte); return err })
	return found, err
}

// PositionOf is the line and the column of a byte.
func (s *Snapshot) PositionOf(byte int, encoding Encoding) (found Position, err error) {
	err = s.read(func(r reading) (err error) { found, err = r.position(byte, encoding); return err })
	return found, err
}

// ByteOf is as the one of Document.
func (s *Snapshot) ByteOf(position Position, encoding Encoding) (found int, err error) {
	err = s.read(func(r reading) (err error) { found, err = r.byte(position, encoding); return err })
	return found, err
}

// Search is where a text is, from the start to the end.
func (s *Snapshot) Search(pattern string, flags SearchFlags) (found []Range, err error) {
	err = s.read(func(r reading) (err error) { found, err = r.search(pattern, flags); return err })
	return found, err
}
