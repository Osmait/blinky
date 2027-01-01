package blinky

// #include "bridge.h"
import "C"

import (
	"runtime"
	"unsafe"
)

// Words is what words are, for DoWordLeft and the ones beside it.
type Words uint32

const (
	WordStart      Words = C.BLK_WORD_START
	WordStartFast  Words = C.BLK_WORD_START_FAST
	WordEnd        Words = C.BLK_WORD_END
	WordAccessible Words = C.BLK_WORD_ACCESSIBLE
	WordPart       Words = C.BLK_WORD_PART // Each part of aWordAsThis.
)

// Case is what DoCase writes.
type Case uint32

const (
	UpperCase  Case = C.BLK_CASE_UPPER
	LowerCase  Case = C.BLK_CASE_LOWER
	TitleCase  Case = C.BLK_CASE_TITLE
	SnakeCase  Case = C.BLK_CASE_SNAKE
	CamelCase  Case = C.BLK_CASE_CAMEL
	PascalCase Case = C.BLK_CASE_PASCAL
	KebabCase  Case = C.BLK_CASE_KEBAB
)

// Comment is what DoLineComment does.
type Comment uint32

const (
	ToggleComment Comment = C.BLK_COMMENT_TOGGLE
	AddComment    Comment = C.BLK_COMMENT_ADD
	RemoveComment Comment = C.BLK_COMMENT_REMOVE
)

// Command is something that an editor does, with how it goes. What it does not need stays as zero.
type Command struct {
	Do Do

	Selecting    bool   // It selects as it moves, as with Shift.
	FromKeyboard bool   // So Enter, brackets and quotes do more.
	ByPages      bool   // Up and down go by pages.
	Down         bool   // Lines go down, or are sorted from the last one to the first one.
	How          uint32 // Some of the BLK_HOW_... of blinky.h, for the ones that have no name here.

	Count int    // How many letters or lines. Zero is one.
	Text  string // What is written, for DoType and DoPaste.
	// Texts has the one of each cursor, for DoPaste. They are used if there is one for each, and if not
	// Text is, which has all of them.
	Texts []string
	Place int  // A place of the text, for the commands of the mouse.
	At    *Hit // What is under the mouse, in the place of Place.

	// One of these at most, by what Do is.
	Words   Words
	Case    Case
	Comment Comment
}

func (c *Command) raw(pin *runtime.Pinner) (raw C.blk_editor_command, err error) {
	raw.size = C.uint32_t(unsafe.Sizeof(raw))
	raw.kind = C.uint32_t(c.Do)
	raw.flags = C.uint32_t(c.How)
	flags := []struct {
		isOn bool
		flag C.uint32_t
	}{{c.Selecting, C.BLK_HOW_SELECTING}, {c.FromKeyboard, C.BLK_HOW_KEYBOARD},
		{c.ByPages, C.BLK_HOW_PAGED}, {c.Down, C.BLK_HOW_DOWN}}
	for _, one := range flags {
		if one.isOn {
			raw.flags |= one.flag
		}
	}
	count, isCount := small(c.Count)
	where, isPlace := place(c.Place)
	_, isSmall := small(len(c.Texts))
	if !isCount || !isPlace || !isSmall {
		return raw, ErrInvalid
	}
	raw.count, raw.place = count, where
	if c.At != nil {
		raw.place = C.uint64_t(c.At.Place)
		raw.aside, raw.visible = c.At.aside, c.At.visible
	}
	raw.way = C.uint32_t(c.Words) | C.uint32_t(c.Case) | C.uint32_t(c.Comment)
	text := piece(pin, c.Text)
	raw.text, raw.text_bytes = text.text, text.text_bytes
	if len(c.Texts) > 0 {
		texts := make([]C.blk_piece, len(c.Texts))
		for at, one := range c.Texts {
			texts[at] = piece(pin, one)
		}
		pin.Pin(&texts[0])
		raw.texts, raw.texts_count = &texts[0], C.uint32_t(len(texts))
	}
	return raw, nil
}
