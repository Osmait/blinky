package blinky

// #include "bridge.h"
import "C"

import (
	"math"
	"runtime"
	"unsafe"
)

// Selection is what a cursor selects, from the place where it started to the one of the cursor. Both are
// the same if there is nothing selected.
type Selection struct{ Anchor, Cursor int }

// At is only a cursor.
func At(byte int) Selection { return Selection{byte, byte} }

// Range is what is selected.
func (s Selection) Range() Range { return Range{min(s.Anchor, s.Cursor), max(s.Anchor, s.Cursor)} }

// Settings is how an editor writes. SettingsOf has the ones that fit a text, and an app changes the ones
// that it wants.
type Settings struct {
	// TabSize is the columns of a tab, which are also the ones of a level. All the editors of a document
	// have the same one: the last that was given.
	TabSize     int
	Tabs        bool // For the indentation, and not spaces.
	ReadOnly    bool // The commands that edit do nothing.
	Overtype    bool // What is typed goes over what is there.
	NoPairs     bool // A bracket or a quote does not bring the other one.
	NoIndenting bool // Enter does not indent as the language says.
	raw         C.blk_editor_settings
}

func settingsOf(raw C.blk_editor_settings) Settings {
	return Settings{
		TabSize:     int(raw.tab_size),
		Tabs:        raw.flags&C.BLK_SETTING_TABS != 0,
		ReadOnly:    raw.flags&C.BLK_SETTING_READ_ONLY != 0,
		Overtype:    raw.flags&C.BLK_SETTING_OVERTYPE != 0,
		NoPairs:     raw.close_brackets == C.BLK_CLOSE_NEVER,
		NoIndenting: raw.auto_indent == C.BLK_INDENT_NONE,
		raw:         raw,
	}
}

// inC has what was in C before, with what the app changed.
func (s Settings) inC() (C.blk_editor_settings, error) {
	raw, was := s.raw, settingsOf(s.raw)
	size, isSmall := small(s.TabSize)
	if !isSmall {
		return raw, ErrInvalid
	}
	raw.size, raw.tab_size = C.uint32_t(unsafe.Sizeof(raw)), size
	if size == 0 {
		raw.tab_size = 4
	}
	raw.flags &^= C.BLK_SETTING_TABS | C.BLK_SETTING_READ_ONLY | C.BLK_SETTING_OVERTYPE
	if s.Tabs {
		raw.flags |= C.BLK_SETTING_TABS
	}
	if s.ReadOnly {
		raw.flags |= C.BLK_SETTING_READ_ONLY
	}
	if s.Overtype {
		raw.flags |= C.BLK_SETTING_OVERTYPE
	}
	if s.NoPairs != was.NoPairs {
		how := C.uint32_t(C.BLK_CLOSE_BY_LANGUAGE)
		if s.NoPairs {
			how = C.BLK_CLOSE_NEVER
		}
		raw.close_brackets, raw.close_quotes, raw.close_comments = how, how, how
	}
	if s.NoIndenting != was.NoIndenting {
		raw.auto_indent = C.BLK_INDENT_FULL
		if s.NoIndenting {
			raw.auto_indent = C.BLK_INDENT_NONE
		}
	}
	return raw, nil
}

// SettingsOf has the indentation that a text already has, or four spaces if it has none. A Makefile and a
// file of Go start with tabs.
func SettingsOf(document *Document) (settings Settings) {
	must(document.use(func(raw *C.blk_bridge_document) error {
		settings = settingsOf(C.blk_bridge_settings_of(raw))
		return nil
	}))
	return settings
}

// Copied is a part of what the cursors copy.
type Copied struct {
	Text string // What goes to the clipboard.
	// IsLine: there was nothing selected, so it is a whole line.
	IsLine bool
}

// Editor has the cursors over a document, and the commands that move them and write. They do what Monaco
// does. Several editors may be over the same document.
type Editor struct {
	document *Document
	raw      *C.blk_bridge_editor
	measure  *measure // Of its view, if somebody measures its letters.
	finding  *finding // Of its finder, if it has one.
	cleanup  runtime.Cleanup
}

// NewEditor has the indentation that the text already has. SetSettings is for another one.
func NewEditor(document *Document) (*Editor, error) {
	editor := &Editor{document: document}
	if err := document.use(func(raw *C.blk_bridge_document) error {
		settings := C.blk_bridge_settings_of(raw)
		return check(C.blk_bridge_editor_open(raw, &settings, &editor.raw))
	}); err != nil {
		return nil, err
	}
	editor.cleanup = runtime.AddCleanup(editor,
		func(raw *C.blk_bridge_editor) { C.blk_bridge_editor_leave(raw) }, editor.raw)
	return editor, nil
}

// Document is the one that it writes in.
func (e *Editor) Document() *Document { return e.document }

// Close gives its memory back. It is ErrBusy while its View or its Finder are open, and then it did
// nothing. The document stays open.
func (e *Editor) Close() error {
	return e.use(func(raw *C.blk_bridge_editor) error {
		if e.finding != nil {
			return ErrBusy
		}
		if err := check(C.blk_bridge_editor_close(raw)); err != nil {
			return err
		}
		e.cleanup.Stop()
		e.raw = nil
		return nil
	})
}

// use gives the editor of C to body. What it does may measure the letters of its view.
func (e *Editor) use(body func(raw *C.blk_bridge_editor) error) error {
	return e.document.use(func(*C.blk_bridge_document) error {
		defer runtime.KeepAlive(e)
		if e.raw == nil {
			return ErrClosed
		}
		if e.finding != nil && e.finding.isForgotten.Load() {
			C.blk_bridge_find_end(e.raw)
			e.finding = nil
		}
		if e.measure == nil {
			return body(e.raw)
		}
		return e.measure.during(func() error { return body(e.raw) })
	})
}

// do is use for what may have nothing to do.
func (e *Editor) do(body func(raw *C.blk_bridge_editor) C.blk_result) (hasDone bool, err error) {
	err = e.use(func(raw *C.blk_bridge_editor) (err error) {
		hasDone, err = done(body(raw))
		return err
	})
	return hasDone, err
}

// Do does something. It answers false if there was nothing to do, as undo at the start.
func (e *Editor) Do(what Do) (bool, error) { return e.Run(Command{Do: what}) }

// Run does something with all that it needs, as
//
//	editor.Run(blinky.Command{Do: blinky.DoWordRight, Words: blinky.WordEnd, Selecting: true})
//
// What the core asks for in the middle is given here: colours, widths and memory. Only when DoType fails
// with FromKeyboard may some of its letters be written already, because each one is a command.
func (e *Editor) Run(command Command) (hasDone bool, err error) {
	var pin runtime.Pinner
	defer pin.Unpin()
	wanted, err := command.raw(&pin)
	if err != nil {
		return false, err
	}
	return e.do(func(raw *C.blk_bridge_editor) C.blk_result {
		return C.blk_bridge_editor_run(raw, &wanted)
	})
}

// Type is what a person types. Enter is "\n", which indents, and a bracket brings the other one.
func (e *Editor) Type(text string) (bool, error) {
	return e.Run(Command{Do: DoType, FromKeyboard: true, Text: text})
}

// Paste is what comes from the clipboard. If it is what Copied gave of several cursors, Command.Texts
// gives each one its own.
func (e *Editor) Paste(text string) (bool, error) {
	return e.Run(Command{Do: DoPaste, FromKeyboard: true, Text: text})
}

// Edit does changes of the app, as a rename, in any order and with the places of before. They are one step
// of undo, and the cursors go with their text. It answers false also if the editor is read-only: the Edit
// of the document is for that.
func (e *Editor) Edit(edits ...Edit) (bool, error) {
	var pin runtime.Pinner
	defer pin.Unpin()
	parts, err := editsOf(&pin, edits)
	if err != nil {
		return false, err
	}
	return e.do(func(raw *C.blk_bridge_editor) C.blk_result {
		return C.blk_bridge_editor_edit(raw, first(parts), C.uint32_t(len(parts)))
	})
}

// Copied has the parts that the cursors copy, in the order of the text. The clipboard has them with a line
// break between each two. DoCut takes them out.
func (e *Editor) Copied() (parts []Copied) {
	must(e.use(func(raw *C.blk_bridge_editor) error {
		text := readingOf(C.blk_bridge_document_text(e.document.handle.raw))
		found, err := collected[C.blk_copied](func(list *C.blk_bridge_bytes) C.blk_result {
			return C.blk_bridge_editor_copied(raw, list)
		})
		for _, one := range found {
			letters, err := text.text(Range{int(one.start), int(one.end)})
			if err != nil {
				return err
			}
			if one.is_line != 0 {
				letters += "\n"
			}
			parts = append(parts, Copied{letters, one.is_line != 0})
		}
		return err
	}))
	return parts
}

// Selections has all the cursors, the main one first.
func (e *Editor) Selections() (selections []Selection) {
	must(e.use(func(raw *C.blk_bridge_editor) error {
		found, err := collected[C.blk_selection](func(list *C.blk_bridge_bytes) C.blk_result {
			return C.blk_bridge_editor_selections(raw, list)
		})
		for _, one := range found {
			selections = append(selections, Selection{int(one.anchor), int(one.cursor)})
		}
		return err
	}))
	return selections
}

// Selection is the main one.
func (e *Editor) Selection() (selection Selection) {
	must(e.use(func(raw *C.blk_bridge_editor) error {
		var main C.blk_selection
		C.blk_editor_selections(C.blk_bridge_editor_raw(raw), &main, 1)
		selection = Selection{int(main.anchor), int(main.cursor)}
		return nil
	}))
	return selection
}

// Select puts the cursors in other places: one at least. The screen stays where it is: View.Reveal goes
// there.
func (e *Editor) Select(selections ...Selection) error {
	wanted := make([]C.blk_selection, len(selections))
	for at, one := range selections {
		anchor, isAnchor := place(one.Anchor)
		cursor, isCursor := place(one.Cursor)
		if !isAnchor || !isCursor {
			return ErrInvalid
		}
		wanted[at] = C.blk_selection{anchor: anchor, cursor: cursor}
	}
	if len(wanted) == 0 || len(wanted) > math.MaxInt32 {
		return ErrInvalid
	}
	return e.use(func(raw *C.blk_bridge_editor) error {
		return check(C.blk_bridge_editor_select(raw, first(wanted), C.uint32_t(len(wanted))))
	})
}

// WordAt is the word at a place, or that ends there. It answers false if there is none.
func (e *Editor) WordAt(byte int) (of Range, isThere bool) {
	wanted, isPlace := place(byte)
	if !isPlace {
		return Range{}, false
	}
	must(e.use(func(raw *C.blk_bridge_editor) error {
		var word C.blk_range
		isThere = C.blk_bridge_editor_word(raw, wanted, &word) == C.BLK_OK
		if isThere {
			of = Range{int(word.start), int(word.end)}
		}
		return nil
	}))
	return of, isThere
}

// Settings has the ones of now.
func (e *Editor) Settings() (settings Settings) {
	must(e.use(func(raw *C.blk_bridge_editor) error {
		settings = settingsOf(C.blk_bridge_editor_settings(raw))
		return nil
	}))
	return settings
}

// SetSettings takes the ones of Settings or of SettingsOf, with what the app changed.
func (e *Editor) SetSettings(settings Settings) error {
	wanted, err := settings.inC()
	if err != nil {
		return err
	}
	return e.use(func(raw *C.blk_bridge_editor) error {
		return check(C.blk_bridge_editor_settings_set(raw, &wanted))
	})
}

// SetFocus says whether it has the keyboard. Undo brings back the cursors of an editor that has it, and
// only then is the pair of a bracket marked. It starts with it, so an app with several editors says it of
// each one.
func (e *Editor) SetFocus(hasFocus bool) {
	must(e.use(func(raw *C.blk_bridge_editor) error {
		C.blk_bridge_editor_focus_set(raw, C.bool(hasFocus))
		return nil
	}))
}

// FoldAt says if something that can be folded starts in a line, and if it is folded.
func (e *Editor) FoldAt(line int) (isFolded, isThere bool) {
	wanted, isLine := small(line)
	if !isLine {
		return false, false
	}
	must(e.use(func(raw *C.blk_bridge_editor) error {
		state := C.blk_bridge_editor_fold_at(raw, wanted)
		isFolded, isThere = state == C.BLK_BRIDGE_FOLD_CLOSED, state != C.BLK_BRIDGE_FOLD_NONE
		return nil
	}))
	return isFolded, isThere
}

// ToggleFold folds what starts in a line, or opens it. It answers false if nothing does.
func (e *Editor) ToggleFold(line int) (bool, error) {
	wanted, isLine := small(line)
	if !isLine {
		return false, ErrInvalid
	}
	return e.do(func(raw *C.blk_bridge_editor) C.blk_result {
		return C.blk_bridge_editor_fold(raw, C.BLK_FOLDS_DO_TOGGLE, &wanted)
	})
}

// FoldAll folds all that can be.
func (e *Editor) FoldAll() (bool, error) {
	return e.do(func(raw *C.blk_bridge_editor) C.blk_result {
		return C.blk_bridge_editor_fold(raw, C.BLK_FOLDS_DO_FOLD_ALL, nil)
	})
}

// UnfoldAll opens all of them.
func (e *Editor) UnfoldAll() (bool, error) {
	return e.do(func(raw *C.blk_bridge_editor) C.blk_result {
		return C.blk_bridge_editor_fold(raw, C.BLK_FOLDS_DO_UNFOLD_ALL, nil)
	})
}

// Rest does some of what is left for when the app has nothing to do: colours, pairs, what can be folded, a
// search, and how high the text is. It takes some milliseconds at most, and answers true when there is no
// more, until something changes.
func (e *Editor) Rest() (isDone bool) {
	must(e.use(func(raw *C.blk_bridge_editor) error {
		isDone = bool(C.blk_bridge_editor_rest(raw))
		return nil
	}))
	return isDone
}

// WithPointer gives the blk_editor of blinky.h, as the one of Document.
func (e *Editor) WithPointer(body func(editor unsafe.Pointer) error) error {
	return e.use(func(raw *C.blk_bridge_editor) error {
		return body(unsafe.Pointer(C.blk_bridge_editor_raw(raw)))
	})
}
