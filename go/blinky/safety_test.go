package blinky_test

import (
	"errors"
	"runtime"
	"strings"
	"sync"
	"testing"
	"time"
	"unsafe"

	"github.com/Osmait/blinky/go/blinky"
)

// panics answers what a function panicked with, or "".
func panics(body func()) (said string) {
	defer func() {
		switch failed := recover().(type) {
		case string:
			said = failed
		case error:
			said = failed.Error()
		}
	}()
	body()
	return ""
}

func TestAFrameIsReadAfterTheNextOne(t *testing.T) {
	document, editor := written(t, "one\n", "")
	view := seen(t, editor, 20, 4)
	old := must(view.Frame())(t)
	// The memory of a frame is not always the one of the frame before.
	for range 4 {
		must(editor.Type(strings.Repeat("many letters ", 1000)))(t)
		must(view.Frame())(t)
	}
	same(t, old.Rows[0].Text+old.Rows[0].Pieces[0].Text, "oneone")
	_, err := view.Letters(&old.Rows[0])
	same(t, err, error(blinky.ErrStale))
	_, err = view.LeftOf(&old.Rows[0], 0)
	same(t, err, error(blinky.ErrStale))

	// A row of another view of the same text.
	other := must(blinky.NewEditor(document))(t)
	defer other.Close()
	beside := seen(t, other, 20, 4)
	defer beside.Close()
	row := &must(view.Frame())(t).Rows[0]
	must(beside.Frame())(t)
	_, err = beside.Letters(row)
	same(t, err, error(blinky.ErrStale))
}

func TestWhatIsClosedIsAnError(t *testing.T) {
	document, editor := written(t, "one", "")
	view := must(blinky.NewView(editor, blinky.Cells(20, 4)))(t)
	finder := must(blinky.NewFinder(editor))(t)
	snapshot := must(document.Snapshot())(t)

	// Nothing closes while something is over it.
	same(t, document.Close(), error(blinky.ErrBusy))
	same(t, editor.Close(), error(blinky.ErrBusy))
	same(t, document.Text(), "one")
	fine(t, view.Close())
	same(t, editor.Close(), error(blinky.ErrBusy))
	fine(t, finder.Close())
	fine(t, editor.Close())
	same(t, document.Close(), error(blinky.ErrBusy))
	same(t, snapshot.Text(), "one")
	fine(t, snapshot.Close())
	fine(t, document.Close())

	for _, one := range []interface{ Close() error }{view, finder, editor, document, snapshot} {
		same(t, one.Close(), error(blinky.ErrClosed))
	}
	_, err := view.Frame()
	same(t, err, error(blinky.ErrClosed))
	_, err = editor.Type("a")
	same(t, err, error(blinky.ErrClosed))
	_, err = document.Undo()
	same(t, err, error(blinky.ErrClosed))
	_, err = finder.Next()
	same(t, err, error(blinky.ErrClosed))
	_, err = snapshot.TextIn(blinky.Range{})
	same(t, err, error(blinky.ErrClosed))
	same(t, panics(func() { document.Text() }), "blinky: it is closed")
	same(t, panics(func() { editor.Selection() }), "blinky: it is closed")
	same(t, panics(func() { snapshot.Text() }), "blinky: it is closed")
}

func TestAnEditorHasOneView(t *testing.T) {
	_, editor := written(t, "one", "")
	view := seen(t, editor, 20, 4)
	_, err := blinky.NewView(editor, blinky.Cells(20, 4))
	same(t, err, error(blinky.ErrBusy))
	fine(t, view.Close())
	seen(t, editor, 20, 4)
	finder := must(blinky.NewFinder(editor))(t)
	defer finder.Close()
	_, err = blinky.NewFinder(editor)
	same(t, err, error(blinky.ErrBusy))
}

func TestWhoMeasuresMayNotUseTheEditor(t *testing.T) {
	document, editor := written(t, "one", "")
	view := must(blinky.NewMeasuredView(editor, blinky.Pixels(100, 100, 10, 5),
		func(string, blinky.Font) float64 { return float64(editor.Selection().Cursor + 1) }))(t)
	defer view.Close()
	said := panics(func() { _, _ = view.Frame() })
	same(t, strings.Contains(said, "what measures its letters"), true)
	// It went through C, and the document is as it was.
	same(t, document.Text(), "one")
}

func TestTwoGoroutinesAtOncePanic(t *testing.T) {
	document, _ := written(t, "one", "")
	inside, isDone := make(chan bool), make(chan bool)
	go func() {
		_ = document.WithPointer(func(unsafe.Pointer) error {
			inside <- true
			<-isDone
			return nil
		})
		inside <- false
	}()
	<-inside
	said := panics(func() { document.Text() })
	same(t, strings.Contains(said, "another goroutine"), true)
	isDone <- true
	<-inside
	same(t, document.Text(), "one")
}

// An editor has one, so the one that was forgotten has to leave its place.
func TestAFinderThatIsForgottenLeavesItsPlace(t *testing.T) {
	document, editor := written(t, "a cat", "")
	view := seen(t, editor, 20, 4)
	func() {
		finder := must(blinky.NewFinder(editor))(t)
		fine(t, finder.Search("cat", "", 0))
		finder.Finish()
		same(t, len(must(view.Frame())(t).Rows[0].Marks), 1)
	}()
	for turn := 0; len(must(view.Frame())(t).Rows[0].Marks) > 0; turn++ {
		if turn > 1000 {
			t.Fatal("its matches are still there")
		}
		runtime.GC()
		time.Sleep(time.Millisecond)
	}
	finder := must(blinky.NewFinder(editor))(t)
	same(t, finder.Count(), 0)
	fine(t, finder.Close())
	same(t, document.Text(), "a cat")
}

// The garbage collector releases what nobody closed, in any order and while others work.
func TestWhatIsForgottenGoes(t *testing.T) {
	made := 0
	forget := func(document *blinky.Document) {
		editor := must(blinky.NewEditor(document))(t)
		view := must(blinky.NewMeasuredView(editor, blinky.Pixels(100, 100, 10, 5),
			// It keeps the editor, which is a circle.
			func(string, blinky.Font) float64 { _ = editor; made++; return 5 }))(t)
		must(view.Frame())(t)
		must(blinky.NewFinder(editor))(t)
		must(document.Snapshot())(t)
	}
	kept := must(blinky.NewDocument("one", blinky.Options{}))(t)
	for range 50 {
		forget(must(blinky.NewDocument("one", blinky.Options{}))(t))
		// Snapshots are 16 at most, so this only works if the others went.
		for {
			snapshot, err := kept.Snapshot()
			if err == nil {
				fine(t, snapshot.Close())
				break
			}
			if !errors.Is(err, blinky.ErrLimitReached) && !errors.Is(err, blinky.ErrSnapshotHoldsMemory) {
				t.Fatal(err)
			}
			runtime.GC()
		}
		forget(kept)
		must(kept.Edit(blinky.Edit{Text: "a"}))(t)
		runtime.GC()
	}
	same(t, made > 0, true)
	// The editors that were forgotten do not keep it open for ever.
	for turn := 0; ; turn++ {
		err := kept.Close()
		if err == nil {
			break
		}
		if !errors.Is(err, blinky.ErrBusy) || turn > 1000 {
			t.Fatal(err)
		}
		runtime.GC()
		time.Sleep(time.Millisecond)
	}
}

func TestASnapshotIsReadByMany(t *testing.T) {
	document, editor := written(t, "before\nand after", "")
	snapshot := must(document.Snapshot())(t)
	var readers sync.WaitGroup
	for range 4 {
		readers.Add(1)
		go func() {
			defer readers.Done()
			for range 100 {
				var to strings.Builder
				if _, err := snapshot.WriteTo(&to); err != nil || to.String() != "before\nand after" {
					t.Errorf("%q, %v", to.String(), err)
				}
			}
		}()
	}
	for range 100 {
		must(editor.Type("a"))(t)
	}
	readers.Wait()
	fine(t, snapshot.Close())
	same(t, document.Len(), 116)
}
